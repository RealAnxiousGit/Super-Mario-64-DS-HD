#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sm64hd {

static constexpr const char *ASSET_DIR = "sdmc:/3ds/Super Mario 64 DS HD";

struct Vertex {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    uint32_t abgr;
};

struct DrawBatch {
    uint32_t tex_id;
    uint32_t wrap_flags;
    uint32_t first_vert;
    uint32_t vert_count;
};

struct KclTri {
    float v0[3];
    float v1[3];
    float v2[3];
    float nrm[3];
    uint32_t attr;
};

struct StageAsset {
    std::string name;
    std::vector<DrawBatch> batches;
    std::vector<Vertex> verts;
    std::vector<KclTri> kcl;
    void *vbo_linear = nullptr; // linearAlloc'd Vertex buffer on 3DS
};

struct ModelAsset {
    std::string name;
    std::vector<DrawBatch> batches;
    std::vector<Vertex> verts;
    void *vbo_linear = nullptr;
};

struct TextureIndexEntry {
    uint16_t w, h, mips, pad;
    uint32_t offset;
    uint32_t size;
};

struct AudioIndexEntry {
    uint16_t swar;
    uint16_t idx;
    uint16_t loop;
    uint16_t pad;
    uint32_t offset;
    uint32_t size_bytes;
    uint32_t loop_start;
    uint32_t loop_len;
};

class AssetManager {
public:
    bool verify_and_init();
    void shutdown();

    bool load_stage(const char *stage_name, StageAsset &out);
    void free_stage(StageAsset &s);

    bool load_model(const char *model_name, ModelAsset &out);
    void free_model(ModelAsset &m);

    const std::vector<TextureIndexEntry> &tex_index() const { return tex_idx_; }
    bool read_texture_bytes(uint32_t tex_id, std::vector<uint8_t> &out) const;

    const std::vector<AudioIndexEntry> &audio_index() const { return aud_idx_; }
    bool read_audio_bytes(uint32_t aud_id, std::vector<uint8_t> &out) const;

    const char *region_label() const { return region_.c_str(); }
    int stage_count() const { return stage_count_; }

private:
    std::vector<TextureIndexEntry> tex_idx_;
    std::vector<AudioIndexEntry> aud_idx_;
    std::string region_ = "Unknown";
    int stage_count_ = 0;
};

} // namespace sm64hd
