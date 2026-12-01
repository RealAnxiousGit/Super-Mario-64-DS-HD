#include "gfx_pica3d.h"

#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "sm64ds_shbin.h"

namespace sm64hd {
namespace {

DVLB_s *s_dvlb = nullptr;
shaderProgram_s s_prog;
int s_uloc_proj = -1;
int s_uloc_mv = -1;
int s_uloc_ldir = -1;
int s_uloc_lcol = -1;
int s_uloc_acol = -1;

C3D_RenderTarget *s_top_left = nullptr;
C3D_RenderTarget *s_top_right = nullptr;
C3D_RenderTarget *s_bottom = nullptr;
C2D_TextBuf s_text_buf = nullptr;

AaMode s_cur_aa = AA_DISABLED;
bool s_cur_wide = false;
GfxStats s_stats{};

struct CachedTex {
    C3D_Tex tex;
    uint32_t last_used = 0;
    bool valid = false;
};
std::unordered_map<uint32_t, CachedTex> s_tex_cache;
uint32_t s_frame_counter = 0;
static constexpr size_t MAX_CACHED_TEXTURES = 64; // Keeps VRAM safely under ~3.5MB

// Scratch linear VBO for wireframe & dynamic primitives
static constexpr size_t SCRATCH_MAX_VERTS = 16384;
Vertex *s_scratch_vbo = nullptr;
size_t s_scratch_used = 0;

// Linear staging buffer for texture uploads (max 256x256x2 + mips < 256KB)
static constexpr size_t TEX_STAGE_SIZE = 256 * 1024;
uint8_t *s_tex_stage = nullptr;
int s_uploads_this_frame = 0;

inline uint32_t abgr_to_rgba(uint32_t abgr) {
    uint32_t a = (abgr >> 24) & 0xFF;
    uint32_t b = (abgr >> 16) & 0xFF;
    uint32_t g = (abgr >> 8) & 0xFF;
    uint32_t r = abgr & 0xFF;
    return (r << 24) | (g << 16) | (b << 8) | a;
}

void create_targets(const Settings &s, const HardwareInfo &hw) {
    s_cur_aa = s.aa_mode;
    const bool allow_wide = (hw.system_model != CFG_MODEL_2DS);
    u32 transfer_flags = GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) |
                         GX_TRANSFER_RAW_COPY(0) |
                         GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
                         GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8);

    int w = 400, h = 240;
    if (s.aa_mode == AA_4X && allow_wide) {
        w = 800; h = 480;
        transfer_flags |= GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_XY);
        s_cur_wide = false;
    } else if (s.aa_mode == AA_2X && allow_wide) {
        w = 400; h = 480;
        transfer_flags |= GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_X);
        s_cur_wide = false;
    } else {
        w = 400; h = 240;
        transfer_flags |= GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
        s_cur_wide = false;
    }

    s_top_left = C3D_RenderTargetCreate(h, w, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTargetSetOutput(s_top_left, GFX_TOP, GFX_LEFT, transfer_flags);

    if (s.aa_mode == AA_DISABLED && !hw.is_2ds) {
        gfxSetWide(false);
        s_top_right = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
        C3D_RenderTargetSetOutput(s_top_right, GFX_TOP, GFX_RIGHT, transfer_flags);
        gfxSet3D(true);
    } else {
        s_top_right = nullptr;
        gfxSet3D(false);
        gfxSetWide(s_cur_wide);
    }

    s_bottom = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTargetSetOutput(
        s_bottom, GFX_BOTTOM, GFX_LEFT,
        GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
            GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
            GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
            GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
}

void destroy_targets() {
    if (s_top_left) { C3D_RenderTargetDelete(s_top_left); s_top_left = nullptr; }
    if (s_top_right) { C3D_RenderTargetDelete(s_top_right); s_top_right = nullptr; }
    if (s_bottom) { C3D_RenderTargetDelete(s_bottom); s_bottom = nullptr; }
}

void clear_tex_cache() {
    for (auto &kv : s_tex_cache) {
        if (kv.second.valid) C3D_TexDelete(&kv.second.tex);
    }
    s_tex_cache.clear();
}

C3D_Tex *get_or_upload_tex(uint32_t tex_id, const AssetManager &assets, const Settings &s) {
    auto it = s_tex_cache.find(tex_id);
    if (it != s_tex_cache.end() && it->second.valid) {
        it->second.last_used = s_frame_counter;
        // Apply live Anisotropic / Mipmap LOD bias
        float bias = 0.0f;
        switch (s.aniso_level) {
            case AF_OFF: bias = 0.0f; break;
            case AF_2X:  bias = -0.35f; break;
            case AF_4X:  bias = -0.75f; break;
            case AF_8X:  bias = -1.20f; break;
            case AF_16X: bias = -1.75f; break;
        }
        GPU_TEXTURE_FILTER_PARAM mag = (s.aniso_level == AF_OFF) ? GPU_NEAREST : GPU_LINEAR;
        GPU_TEXTURE_FILTER_PARAM min = (s.aniso_level == AF_OFF) ? GPU_NEAREST : GPU_LINEAR;
        C3D_TexSetFilter(&it->second.tex, mag, min);
        if (it->second.tex.maxLevel > 0) {
            C3D_TexSetFilterMipmap(&it->second.tex, GPU_LINEAR);
            C3D_TexSetLodBias(&it->second.tex, bias);
        }
        return &it->second.tex;
    }

    if (tex_id >= assets.tex_index().size()) return nullptr;
    if (s_uploads_this_frame >= 6 || !s_tex_stage) return nullptr;
    if (s_tex_cache.size() >= MAX_CACHED_TEXTURES) {
        uint32_t oldest_id = 0;
        uint32_t oldest_tick = 0xFFFFFFFFu;
        for (const auto &kv : s_tex_cache) {
            if (kv.second.last_used < oldest_tick) {
                oldest_tick = kv.second.last_used;
                oldest_id = kv.first;
            }
        }
        auto oit = s_tex_cache.find(oldest_id);
        if (oit != s_tex_cache.end()) {
            if (oit->second.valid) C3D_TexDelete(&oit->second.tex);
            s_tex_cache.erase(oit);
        }
    }

    const TextureIndexEntry &e = assets.tex_index()[tex_id];
    std::vector<uint8_t> bytes;
    if (!assets.read_texture_bytes(tex_id, bytes) || bytes.empty()) return nullptr;

    CachedTex ct{};
    C3D_TexInitParams params{};
    params.width = e.w;
    params.height = e.h;
    params.maxLevel = (e.mips > 1) ? static_cast<u8>(e.mips - 1) : 0;
    params.format = GPU_RGBA5551;
    params.type = GPU_TEX_2D;
    params.onVram = true;
    if (!C3D_TexInitWithParams(&ct.tex, nullptr, params)) {
        params.onVram = false;
        if (!C3D_TexInitWithParams(&ct.tex, nullptr, params)) {
            return nullptr;
        }
    }

    // C3D_TexUpload uses GX_TextureCopy when onVram=true, requiring linear memory + flushed cache
    size_t copy_sz = (bytes.size() <= TEX_STAGE_SIZE) ? bytes.size() : TEX_STAGE_SIZE;
    std::memcpy(s_tex_stage, bytes.data(), copy_sz);
    GSPGPU_FlushDataCache(s_tex_stage, copy_sz);
    C3D_TexUpload(&ct.tex, s_tex_stage);
    ++s_uploads_this_frame;
    C3D_TexSetWrap(&ct.tex, GPU_REPEAT, GPU_REPEAT);
    ct.last_used = s_frame_counter;
    ct.valid = true;
    s_tex_cache[tex_id] = ct;
    s_stats.active_vram_textures = static_cast<int>(s_tex_cache.size());
    return &s_tex_cache[tex_id].tex;
}

void bind_shader_and_attribs() {
    C3D_BindProgram(&s_prog);
    C3D_AttrInfo *attr = C3D_GetAttrInfo();
    AttrInfo_Init(attr);
    AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);        // inpos
    AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 3);        // innrm
    AttrInfo_AddLoader(attr, 2, GPU_FLOAT, 2);        // intex
    AttrInfo_AddLoader(attr, 3, GPU_UNSIGNED_BYTE, 4);// inclr (ABGR)
}

void setup_texenv(bool textured) {
    C3D_TexEnv *env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    if (textured) {
        C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    } else {
        C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    }
}

void push_line_box(float cx, float cy, float cz, float rx, float ry, float rz, uint32_t abgr) {
    if (!s_scratch_vbo || s_scratch_used + 36 > SCRATCH_MAX_VERTS) return;
    auto add_tri = [&](float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2,
                       float nx, float ny, float nz) {
        Vertex *v = &s_scratch_vbo[s_scratch_used];
        v[0] = {x0, y0, z0, nx, ny, nz, 0, 0, abgr};
        v[1] = {x1, y1, z1, nx, ny, nz, 0, 0, abgr};
        v[2] = {x2, y2, z2, nx, ny, nz, 0, 0, abgr};
        s_scratch_used += 3;
    };
    float x0 = cx - rx, x1 = cx + rx;
    float y0 = cy,      y1 = cy + ry * 2.0f;
    float z0 = cz - rz, z1 = cz + rz;
    // Front/back/left/right/top/bottom
    add_tri(x0,y0,z1, x1,y0,z1, x1,y1,z1, 0,0,1);  add_tri(x0,y0,z1, x1,y1,z1, x0,y1,z1, 0,0,1);
    add_tri(x1,y0,z0, x0,y0,z0, x0,y1,z0, 0,0,-1); add_tri(x1,y0,z0, x0,y1,z0, x1,y1,z0, 0,0,-1);
    add_tri(x0,y0,z0, x0,y0,z1, x0,y1,z1, -1,0,0); add_tri(x0,y0,z0, x0,y1,z1, x0,y1,z0, -1,0,0);
    add_tri(x1,y0,z1, x1,y0,z0, x1,y1,z0, 1,0,0);  add_tri(x1,y0,z1, x1,y1,z0, x1,y1,z1, 1,0,0);
    add_tri(x0,y1,z1, x1,y1,z1, x1,y1,z0, 0,1,0);  add_tri(x0,y1,z1, x1,y1,z0, x0,y1,z0, 0,1,0);
}

} // namespace

bool gfx_init(const Settings &s, const HardwareInfo &hw) {
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();

    s_text_buf = C2D_TextBufNew(4096);
    s_dvlb = DVLB_ParseFile(const_cast<u32 *>(reinterpret_cast<const u32 *>(sm64ds_shbin)), sm64ds_shbin_size);
    shaderProgramInit(&s_prog);
    shaderProgramSetVsh(&s_prog, &s_dvlb->DVLE[0]);

    s_uloc_proj = shaderInstanceGetUniformLocation(s_prog.vertexShader, "projection");
    s_uloc_mv   = shaderInstanceGetUniformLocation(s_prog.vertexShader, "modelView");
    s_uloc_ldir = shaderInstanceGetUniformLocation(s_prog.vertexShader, "lightDir");
    s_uloc_lcol = shaderInstanceGetUniformLocation(s_prog.vertexShader, "lightColor");
    s_uloc_acol = shaderInstanceGetUniformLocation(s_prog.vertexShader, "ambientColor");

    s_scratch_vbo = static_cast<Vertex *>(linearAlloc(SCRATCH_MAX_VERTS * sizeof(Vertex)));
    s_tex_stage = static_cast<uint8_t *>(linearAlloc(TEX_STAGE_SIZE));
    create_targets(s, hw);
    return true;
}

void gfx_shutdown() {
    clear_tex_cache();
    if (s_tex_stage) { linearFree(s_tex_stage); s_tex_stage = nullptr; }
    if (s_scratch_vbo) { linearFree(s_scratch_vbo); s_scratch_vbo = nullptr; }
    destroy_targets();
    if (s_text_buf) { C2D_TextBufDelete(s_text_buf); s_text_buf = nullptr; }
    shaderProgramFree(&s_prog);
    if (s_dvlb) { DVLB_Free(s_dvlb); s_dvlb = nullptr; }
    C2D_Fini();
    C3D_Fini();
    gfxExit();
}

void gfx_apply_settings(const Settings &s, const HardwareInfo &hw) {
    if (s.aa_mode != s_cur_aa) {
        C3D_FrameSync();
        destroy_targets();
        create_targets(s, hw);
    }
}

void gfx_begin_frame() {
    ++s_frame_counter;
    s_stats.draw_calls = 0;
    s_scratch_used = 0;
    s_uploads_this_frame = 0;
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
}

void gfx_end_frame() {
    C3D_FrameEnd(0);
}

void gfx_begin_top_3d(int eye, const Settings &s, const HardwareInfo &hw,
                      float ex, float ey, float ez,
                      float tx, float ty, float tz,
                      uint32_t clear_abgr) {
    C2D_Flush();
    C3D_RenderTarget *rt = (eye > 0 && s_top_right) ? s_top_right : s_top_left;
    C3D_RenderTargetClear(rt, C3D_CLEAR_ALL, abgr_to_rgba(clear_abgr), 0xFFFFFFFFu);
    C3D_FrameDrawOn(rt);

    C3D_DepthMap(true, -1.0f, 0.0f);
    C3D_DepthTest(true, GPU_LEQUAL, GPU_WRITE_ALL);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_AlphaTest(true, GPU_GREATER, 0x10);
    bind_shader_and_attribs();

    float slider = 0.0f;
    if (eye != 0 && !hw.is_2ds && s.aa_mode == AA_DISABLED) {
        slider = osGet3DSliderState() * (s.depth_3d_percent / 100.0f);
    }
    float iod = (eye < 0) ? (-0.18f * slider) : ((eye > 0) ? (0.18f * slider) : 0.0f);

    C3D_Mtx proj;
    // True 5:3 widescreen 400x240 FOV
    Mtx_PerspStereoTilt(&proj, C3D_AngleFromDegrees(54.0f), 400.0f / 240.0f, 0.25f, 450.0f, iod, 3.0f, false);

    C3D_Mtx mv;
    C3D_FVec eye_v = FVec3_New(ex, ey, ez);
    C3D_FVec center_v = FVec3_New(tx, ty, tz);
    C3D_FVec up_v = FVec3_New(0.0f, 1.0f, 0.0f);
    Mtx_LookAt(&mv, eye_v, center_v, up_v, false);

    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_uloc_proj, &proj);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_uloc_mv, &mv);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, s_uloc_ldir, 0.45f, 0.78f, 0.42f, 0.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, s_uloc_lcol, 0.65f, 0.63f, 0.58f, 1.0f);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, s_uloc_acol, 0.45f, 0.45f, 0.48f, 1.0f);
}

void gfx_draw_stage(const StageAsset &stage, const AssetManager &assets, const Settings &s) {
    if (!stage.vbo_linear || stage.verts.empty()) return;
    C3D_BufInfo *buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, stage.vbo_linear, sizeof(Vertex), 4, 0x3210);

    for (const DrawBatch &b : stage.batches) {
        if (b.vert_count == 0) continue;
        C3D_Tex *tex = (b.tex_id != 0xFFFFFFFFu) ? get_or_upload_tex(b.tex_id, assets, s) : nullptr;
        if (tex) {
            C3D_TexBind(0, tex);
            setup_texenv(true);
        } else {
            setup_texenv(false);
        }
        C3D_DrawArrays(GPU_TRIANGLES, static_cast<int>(b.first_vert), static_cast<int>(b.vert_count));
        ++s_stats.draw_calls;
    }
}

void gfx_draw_model(const ModelAsset &model, const AssetManager &assets, const Settings &s,
                    float px, float py, float pz, float yaw, float scale) {
    if (!model.vbo_linear || model.verts.empty()) return;
    // Transform into scratch VBO for simple rigid-body world placement
    if (!s_scratch_vbo || s_scratch_used + model.verts.size() > SCRATCH_MAX_VERTS) return;
    const size_t base = s_scratch_used;
    const float cs = std::cos(yaw) * scale;
    const float sn = std::sin(yaw) * scale;
    for (size_t i = 0; i < model.verts.size(); ++i) {
        Vertex v = model.verts[i];
        float rx = v.x * cs + v.z * sn;
        float rz = -v.x * sn + v.z * cs;
        v.x = rx + px;
        v.y = v.y * scale + py;
        v.z = rz + pz;
        s_scratch_vbo[s_scratch_used++] = v;
    }

    C3D_BufInfo *buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, s_scratch_vbo, sizeof(Vertex), 4, 0x3210);
    for (const DrawBatch &b : model.batches) {
        if (b.vert_count == 0) continue;
        C3D_Tex *tex = (b.tex_id != 0xFFFFFFFFu) ? get_or_upload_tex(b.tex_id, assets, s) : nullptr;
        if (tex) { C3D_TexBind(0, tex); setup_texenv(true); }
        else { setup_texenv(false); }
        C3D_DrawArrays(GPU_TRIANGLES, static_cast<int>(base + b.first_vert), static_cast<int>(b.vert_count));
        ++s_stats.draw_calls;
    }
}

void gfx_draw_wireframe_arena(const std::vector<KclTri> &kcl,
                              float px, float py, float pz, float yaw,
                              int character_id,
                              float star_x, float star_y, float star_z,
                              float coin_x, float coin_y, float coin_z,
                              float spin_angle) {
    if (!s_scratch_vbo) return;
    const size_t base = s_scratch_used;

    // Emit arena wireframe/edges as thin ribbon triangles so PICA200 renders crisp lines
    for (const KclTri &t : kcl) {
        if (s_scratch_used + 18 >= SCRATCH_MAX_VERTS) break;
        uint32_t col = 0xFF40D040u; // flat floor green
        if (t.attr == 1) col = 0xFF30A8FFu; // slope amber
        else if (t.attr == 2) col = 0xFF4040E8u; // wall red
        else if (t.attr == 3) col = 0xFFE08040u; // ceiling cyan
        else if (t.attr == 4) col = 0xFFFF9020u; // water blue

        auto emit_edge = [&](const float a[3], const float b[3]) {
            const float w = 0.08f;
            s_scratch_vbo[s_scratch_used++] = {a[0], a[1] + 0.02f, a[2], 0,1,0, 0,0, col};
            s_scratch_vbo[s_scratch_used++] = {b[0], b[1] + 0.02f, b[2], 0,1,0, 0,0, col};
            s_scratch_vbo[s_scratch_used++] = {b[0] + w, b[1] + 0.08f, b[2] + w, 0,1,0, 0,0, col};
        };
        emit_edge(t.v0, t.v1);
        emit_edge(t.v1, t.v2);
        emit_edge(t.v2, t.v0);
    }

    // Player character box (Mario=Red, Yoshi=Green, Luigi=Forest, Wario=Yellow)
    uint32_t pcol = 0xFF2028D8u;
    if (character_id == 1) pcol = 0xFF30C840u;
    else if (character_id == 2) pcol = 0xFF28A028u;
    else if (character_id == 3) pcol = 0xFF20D0E8u;
    push_line_box(px, py, pz, 0.35f, 0.72f, 0.35f, pcol);
    // Facing nose marker
    push_line_box(px + std::sin(yaw) * 0.45f, py + 0.9f, pz + std::cos(yaw) * 0.45f, 0.14f, 0.14f, 0.14f, 0xFFFFFFFFu);

    // Power Star & Coin markers
    push_line_box(star_x, star_y + std::sin(spin_angle) * 0.15f, star_z, 0.35f, 0.35f, 0.35f, 0xFF23B9E8u);
    push_line_box(coin_x, coin_y, coin_z, 0.22f, 0.28f, 0.08f, 0xFF30D8FFu);

    setup_texenv(false);
    GSPGPU_FlushDataCache(s_scratch_vbo, s_scratch_used * sizeof(Vertex));
    C3D_BufInfo *buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, s_scratch_vbo, sizeof(Vertex), 4, 0x3210);
    C3D_DrawArrays(GPU_TRIANGLES, static_cast<int>(base), static_cast<int>(s_scratch_used - base));
    ++s_stats.draw_calls;
}

void gfx_begin_top_2d(uint32_t clear_abgr) {
    C2D_TextBufClear(s_text_buf);
    C2D_Prepare();
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_RenderTargetClear(s_top_left, C3D_CLEAR_ALL, abgr_to_rgba(clear_abgr), 0);
    C2D_SceneBegin(s_top_left);
    C2D_SceneSize(240, 400, true);
    C2D_ViewReset();
}

void gfx_begin_bottom_2d(uint32_t clear_abgr) {
    C2D_TextBufClear(s_text_buf);
    C2D_Prepare();
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_RenderTargetClear(s_bottom, C3D_CLEAR_ALL, abgr_to_rgba(clear_abgr), 0);
    C2D_SceneBegin(s_bottom);
    C2D_SceneSize(240, 320, true);
    C2D_ViewReset();
}

void gfx_draw_rect(float x, float y, float w, float h, uint32_t abgr) {
    C2D_DrawRectSolid(x, y, 0.5f, w, h, abgr);
}

void gfx_draw_rect_outline(float x, float y, float w, float h, float thick, uint32_t abgr) {
    C2D_DrawRectSolid(x, y, 0.5f, w, thick, abgr);
    C2D_DrawRectSolid(x, y + h - thick, 0.5f, w, thick, abgr);
    C2D_DrawRectSolid(x, y, 0.5f, thick, h, abgr);
    C2D_DrawRectSolid(x + w - thick, y, 0.5f, thick, h, abgr);
}

void gfx_draw_text(float x, float y, float scale, uint32_t abgr, const char *text) {
    if (!text || !text[0]) return;
    C2D_Text t;
    C2D_TextParse(&t, s_text_buf, text);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor, x, y, 0.6f, scale, scale, abgr);
}

void gfx_draw_text_centered(float cx, float y, float scale, uint32_t abgr, const char *text) {
    if (!text || !text[0]) return;
    C2D_Text t;
    C2D_TextParse(&t, s_text_buf, text);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor | C2D_AlignCenter, cx, y, 0.6f, scale, scale, abgr);
}

const GfxStats &gfx_stats() {
    return s_stats;
}

} // namespace sm64hd
