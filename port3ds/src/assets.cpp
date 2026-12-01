#include "assets.h"

#include <cstdio>
#include <cstring>

#ifndef SM64HD_HOST_TEST
#include <3ds.h>
#endif

namespace sm64hd {

namespace {
bool file_exists(const char *path) {
    FILE *fp = std::fopen(path, "rb");
    if (!fp) return false;
    std::fclose(fp);
    return true;
}
} // namespace

bool AssetManager::verify_and_init() {
    char path[256];
    std::snprintf(path, sizeof(path), "%s/manifest.json", ASSET_DIR);
    FILE *mfp = std::fopen(path, "rb");
    if (!mfp) return false;
    char buf[1024];
    size_t n = std::fread(buf, 1, sizeof(buf) - 1, mfp);
    std::fclose(mfp);
    buf[n] = '\0';

    if (std::strstr(buf, "\"format_version\"") == nullptr) return false;
    if (std::strstr(buf, "\"USA\"") != nullptr) region_ = "USA";
    else if (std::strstr(buf, "\"Europe\"") != nullptr) region_ = "Europe";
    else if (std::strstr(buf, "\"Japan\"") != nullptr) region_ = "Japan";
    else if (std::strstr(buf, "\"Korea\"") != nullptr) region_ = "Korea";

    const char *sc = std::strstr(buf, "\"stage_count\":");
    if (sc) stage_count_ = std::atoi(sc + 14);

    std::snprintf(path, sizeof(path), "%s/textures_hd.pak", ASSET_DIR);
    if (!file_exists(path)) return false;

    std::snprintf(path, sizeof(path), "%s/textures_hd.idx", ASSET_DIR);
    FILE *tfp = std::fopen(path, "rb");
    if (!tfp) return false;
    char magic[4];
    uint32_t tcount = 0;
    if (std::fread(magic, 1, 4, tfp) != 4 || std::memcmp(magic, "TXHD", 4) != 0 ||
        std::fread(&tcount, 4, 1, tfp) != 1 || tcount == 0 || tcount > 8192) {
        std::fclose(tfp);
        return false;
    }
    tex_idx_.resize(tcount);
    if (std::fread(tex_idx_.data(), sizeof(TextureIndexEntry), tcount, tfp) != tcount) {
        std::fclose(tfp);
        tex_idx_.clear();
        return false;
    }
    std::fclose(tfp);

    std::snprintf(path, sizeof(path), "%s/audio_hq.idx", ASSET_DIR);
    FILE *afp = std::fopen(path, "rb");
    if (afp) {
        uint32_t acount = 0, seqcount = 0;
        if (std::fread(magic, 1, 4, afp) == 4 && std::memcmp(magic, "AU44", 4) == 0 &&
            std::fread(&acount, 4, 1, afp) == 1 && std::fread(&seqcount, 4, 1, afp) == 1 &&
            acount <= 8192) {
            aud_idx_.resize(acount);
            if (std::fread(aud_idx_.data(), sizeof(AudioIndexEntry), acount, afp) != acount) {
                aud_idx_.clear();
            }
        }
        std::fclose(afp);
    }

    return true;
}

void AssetManager::shutdown() {
    tex_idx_.clear();
    aud_idx_.clear();
}

bool AssetManager::load_stage(const char *stage_name, StageAsset &out) {
    free_stage(out);
    char path[256];
    std::snprintf(path, sizeof(path), "%s/stages/%s.sm64stage", ASSET_DIR, stage_name);
    FILE *fp = std::fopen(path, "rb");
    if (!fp) return false;

    char magic[4];
    uint32_t n_batches = 0, n_verts = 0, kcl_sz = 0;
    if (std::fread(magic, 1, 4, fp) != 4 || std::memcmp(magic, "SMST", 4) != 0 ||
        std::fread(&n_batches, 4, 1, fp) != 1 ||
        std::fread(&n_verts, 4, 1, fp) != 1 ||
        std::fread(&kcl_sz, 4, 1, fp) != 1) {
        std::fclose(fp);
        return false;
    }

    out.name = stage_name;
    out.batches.resize(n_batches);
    if (n_batches && std::fread(out.batches.data(), sizeof(DrawBatch), n_batches, fp) != n_batches) {
        std::fclose(fp);
        return false;
    }

    out.verts.resize(n_verts);
    if (n_verts && std::fread(out.verts.data(), sizeof(Vertex), n_verts, fp) != n_verts) {
        std::fclose(fp);
        return false;
    }

#ifndef SM64HD_HOST_TEST
    if (n_verts > 0) {
        out.vbo_linear = linearAlloc(n_verts * sizeof(Vertex));
        if (out.vbo_linear) {
            std::memcpy(out.vbo_linear, out.verts.data(), n_verts * sizeof(Vertex));
        }
    }
#endif

    if (kcl_sz >= 4) {
        uint32_t tri_count = 0;
        if (std::fread(&tri_count, 4, 1, fp) == 1 && tri_count > 0 && tri_count < 200000) {
            out.kcl.resize(tri_count);
            if (std::fread(out.kcl.data(), sizeof(KclTri), tri_count, fp) != tri_count) {
                out.kcl.clear();
            }
        }
    }

    std::fclose(fp);
    return true;
}

void AssetManager::free_stage(StageAsset &s) {
#ifndef SM64HD_HOST_TEST
    if (s.vbo_linear) {
        linearFree(s.vbo_linear);
        s.vbo_linear = nullptr;
    }
#endif
    s.batches.clear();
    s.verts.clear();
    s.kcl.clear();
}

bool AssetManager::load_model(const char *model_name, ModelAsset &out) {
    free_model(out);
    char path[256];
    std::snprintf(path, sizeof(path), "%s/models/%s.sm64mdl", ASSET_DIR, model_name);
    FILE *fp = std::fopen(path, "rb");
    if (!fp) return false;

    char magic[4];
    uint32_t n_batches = 0, n_verts = 0;
    if (std::fread(magic, 1, 4, fp) != 4 || std::memcmp(magic, "SMMD", 4) != 0 ||
        std::fread(&n_batches, 4, 1, fp) != 1 ||
        std::fread(&n_verts, 4, 1, fp) != 1) {
        std::fclose(fp);
        return false;
    }

    out.name = model_name;
    out.batches.resize(n_batches);
    if (n_batches && std::fread(out.batches.data(), sizeof(DrawBatch), n_batches, fp) != n_batches) {
        std::fclose(fp);
        return false;
    }
    out.verts.resize(n_verts);
    if (n_verts && std::fread(out.verts.data(), sizeof(Vertex), n_verts, fp) != n_verts) {
        std::fclose(fp);
        return false;
    }
#ifndef SM64HD_HOST_TEST
    if (n_verts > 0) {
        out.vbo_linear = linearAlloc(n_verts * sizeof(Vertex));
        if (out.vbo_linear) {
            std::memcpy(out.vbo_linear, out.verts.data(), n_verts * sizeof(Vertex));
        }
    }
#endif
    std::fclose(fp);
    return true;
}

void AssetManager::free_model(ModelAsset &m) {
#ifndef SM64HD_HOST_TEST
    if (m.vbo_linear) {
        linearFree(m.vbo_linear);
        m.vbo_linear = nullptr;
    }
#endif
    m.batches.clear();
    m.verts.clear();
}

bool AssetManager::read_texture_bytes(uint32_t tex_id, std::vector<uint8_t> &out) const {
    if (tex_id >= tex_idx_.size()) return false;
    char path[256];
    std::snprintf(path, sizeof(path), "%s/textures_hd.pak", ASSET_DIR);
    FILE *fp = std::fopen(path, "rb");
    if (!fp) return false;
    const TextureIndexEntry &e = tex_idx_[tex_id];
    out.resize(e.size);
    std::fseek(fp, static_cast<long>(e.offset), SEEK_SET);
    size_t got = std::fread(out.data(), 1, e.size, fp);
    std::fclose(fp);
    return got == e.size;
}

bool AssetManager::read_audio_bytes(uint32_t aud_id, std::vector<uint8_t> &out) const {
    if (aud_id >= aud_idx_.size()) return false;
    char path[256];
    std::snprintf(path, sizeof(path), "%s/audio_hq.pak", ASSET_DIR);
    FILE *fp = std::fopen(path, "rb");
    if (!fp) return false;
    const AudioIndexEntry &e = aud_idx_[aud_id];
    out.resize(e.size_bytes);
    std::fseek(fp, static_cast<long>(e.offset), SEEK_SET);
    size_t got = std::fread(out.data(), 1, e.size_bytes, fp);
    std::fclose(fp);
    return got == e.size_bytes;
}

} // namespace sm64hd
