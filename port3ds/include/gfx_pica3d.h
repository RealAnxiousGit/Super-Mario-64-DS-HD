#pragma once

#include "assets.h"
#include "settings.h"
#include <cstdint>
#include <vector>

namespace sm64hd {

struct GfxStats {
    float fps = 60.0f;
    int active_vram_textures = 0;
    int draw_calls = 0;
};

bool gfx_init(const Settings &s, const HardwareInfo &hw);
void gfx_shutdown();
void gfx_apply_settings(const Settings &s, const HardwareInfo &hw);

void gfx_begin_frame();
void gfx_end_frame();

// Top screen 3D rendering (eye: -1 left/mono, +1 right)
void gfx_begin_top_3d(int eye, const Settings &s, const HardwareInfo &hw,
                      float ex, float ey, float ez,
                      float tx, float ty, float tz,
                      uint32_t clear_rgba);

void gfx_draw_stage(const StageAsset &stage, const AssetManager &assets, const Settings &s);
void gfx_draw_model(const ModelAsset &model, const AssetManager &assets, const Settings &s,
                    float px, float py, float pz, float yaw, float scale = 1.0f);
void gfx_draw_wireframe_arena(const std::vector<KclTri> &kcl,
                              float px, float py, float pz, float yaw,
                              int character_id,
                              float star_x, float star_y, float star_z,
                              float coin_x, float coin_y, float coin_z,
                              float spin_angle);

// Bottom screen 2D rendering via citro2d
void gfx_begin_bottom_2d(uint32_t clear_rgba);
void gfx_begin_top_2d(uint32_t clear_rgba); // For Missing-Assets / Menus / Settings

void gfx_draw_rect(float x, float y, float w, float h, uint32_t abgr);
void gfx_draw_rect_outline(float x, float y, float w, float h, float thick, uint32_t abgr);
void gfx_draw_text(float x, float y, float scale, uint32_t abgr, const char *text);
void gfx_draw_text_centered(float cx, float y, float scale, uint32_t abgr, const char *text);

const GfxStats &gfx_stats();

} // namespace sm64hd
