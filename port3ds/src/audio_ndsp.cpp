#include "audio_ndsp.h"

#include <3ds.h>
#include <cmath>
#include <cstring>
#include <vector>

namespace sm64hd {
namespace {

bool s_dsp_ok = false;
bool s_music_playing = false;
int s_rate = 44100;
Thread s_audio_thread = nullptr;
volatile bool s_running = false;
LightEvent s_event;

static constexpr int NUM_BUFS = 2;
static constexpr int SAMPLES_PER_BUF = 1024;
ndspWaveBuf s_wave_bufs[NUM_BUFS];
int16_t *s_pcm_buf = nullptr;

struct LoadedWave {
    std::vector<int16_t> pcm;
    uint32_t loop_start = 0;
    uint32_t loop_len = 0;
    bool loop = false;
};
LoadedWave s_sfx_waves[5];

struct Voice {
    bool active = false;
    const LoadedWave *wave = nullptr;
    double pos = 0.0;
    double step = 1.0;
    float gain = 0.6f;
};
Voice s_voices[8];
double s_bgm_phase = 0.0;

inline float hermite(float ym1, float y0, float y1, float y2, float t) {
    float c0 = y0;
    float c1 = 0.5f * (y1 - ym1);
    float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

void audio_thread_fn(void *) {
    int cur = 0;
    while (s_running) {
        ndspWaveBuf *wb = &s_wave_bufs[cur];
        if (wb->status == NDSP_WBUF_DONE || wb->status == NDSP_WBUF_FREE) {
            int16_t *out = wb->data_pcm16;
            for (int i = 0; i < SAMPLES_PER_BUF; ++i) {
                float mix_l = 0.0f, mix_r = 0.0f;

                // Gentle warm harmonic pad when music is active
                if (s_music_playing) {
                    s_bgm_phase += 1.0 / s_rate;
                    float note = (static_cast<int>(s_bgm_phase * 2.0) % 4 == 0) ? 261.63f :
                                 ((static_cast<int>(s_bgm_phase * 2.0) % 4 == 1) ? 329.63f :
                                 ((static_cast<int>(s_bgm_phase * 2.0) % 4 == 2) ? 392.00f : 523.25f));
                    float env = 0.035f * (0.6f + 0.4f * std::sin(s_bgm_phase * 3.14159));
                    float s = std::sin(2.0 * 3.14159265 * note * s_bgm_phase) * env;
                    mix_l += s;
                    mix_r += s;
                }

                for (Voice &v : s_voices) {
                    if (!v.active || !v.wave || v.wave->pcm.empty()) continue;
                    size_t n = v.wave->pcm.size();
                    size_t i0 = static_cast<size_t>(v.pos);
                    if (i0 >= n) {
                        if (v.wave->loop && v.wave->loop_len > 0) {
                            v.pos = v.wave->loop_start + std::fmod(v.pos - v.wave->loop_start, v.wave->loop_len);
                            i0 = static_cast<size_t>(v.pos);
                        } else {
                            v.active = false;
                            continue;
                        }
                    }
                    float t = static_cast<float>(v.pos - i0);
                    float ym1 = v.wave->pcm[(i0 > 0) ? (i0 - 1) : 0] / 32768.0f;
                    float y0  = v.wave->pcm[i0] / 32768.0f;
                    float y1  = v.wave->pcm[(i0 + 1 < n) ? (i0 + 1) : i0] / 32768.0f;
                    float y2  = v.wave->pcm[(i0 + 2 < n) ? (i0 + 2) : i0] / 32768.0f;
                    float samp = hermite(ym1, y0, y1, y2, t) * v.gain;
                    mix_l += samp;
                    mix_r += samp;
                    v.pos += v.step;
                }

                int32_t il = static_cast<int32_t>(mix_l * 32767.0f);
                int32_t ir = static_cast<int32_t>(mix_r * 32767.0f);
                if (il > 32767) il = 32767; else if (il < -32768) il = -32768;
                if (ir > 32767) ir = 32767; else if (ir < -32768) ir = -32768;
                out[i * 2] = static_cast<int16_t>(il);
                out[i * 2 + 1] = static_cast<int16_t>(ir);
            }
            DSP_FlushDataCache(out, SAMPLES_PER_BUF * 4);
            ndspChnWaveBufAdd(0, wb);
            cur = (cur + 1) % NUM_BUFS;
        }
        LightEvent_Wait(&s_event);
    }
}

void ndsp_cb(void *) {
    LightEvent_Signal(&s_event);
}

void synth_fallback_beep(LoadedWave &w, float freq, float dur_s) {
    int count = static_cast<int>(s_rate * dur_s);
    w.pcm.resize(count);
    for (int i = 0; i < count; ++i) {
        float env = 1.0f - (static_cast<float>(i) / count);
        w.pcm[i] = static_cast<int16_t>(std::sin(2.0f * 3.14159265f * freq * i / s_rate) * 12000.0f * env);
    }
}

} // namespace

bool audio_init(const AssetManager &assets, bool is_new_3ds) {
    s_rate = is_new_3ds ? 44100 : 32728;
    if (R_FAILED(ndspInit())) {
        s_dsp_ok = false;
        return false;
    }
    s_dsp_ok = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, static_cast<float>(s_rate));
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);

    // Load first 5 extracted 44.1kHz waves if available, else crisp tone fallback
    const auto &idx = assets.audio_index();
    for (int i = 0; i < 5; ++i) {
        uint32_t pick = static_cast<uint32_t>(i * 7);
        if (pick < idx.size()) {
            std::vector<uint8_t> raw;
            if (assets.read_audio_bytes(pick, raw) && raw.size() >= 64) {
                size_t sc = raw.size() / 2;
                if (sc > 44100) sc = 44100;
                s_sfx_waves[i].pcm.resize(sc);
                std::memcpy(s_sfx_waves[i].pcm.data(), raw.data(), sc * 2);
                continue;
            }
        }
        static const float freqs[5] = {660.0f, 880.0f, 520.0f, 1180.0f, 988.0f};
        synth_fallback_beep(s_sfx_waves[i], freqs[i], 0.08f);
    }

    s_pcm_buf = static_cast<int16_t *>(linearAlloc(NUM_BUFS * SAMPLES_PER_BUF * 4));
    if (!s_pcm_buf) {
        ndspExit();
        s_dsp_ok = false;
        return false;
    }
    std::memset(s_pcm_buf, 0, NUM_BUFS * SAMPLES_PER_BUF * 4);
    for (int i = 0; i < NUM_BUFS; ++i) {
        std::memset(&s_wave_bufs[i], 0, sizeof(ndspWaveBuf));
        s_wave_bufs[i].data_vaddr = s_pcm_buf + i * SAMPLES_PER_BUF * 2;
        s_wave_bufs[i].nsamples = SAMPLES_PER_BUF;
        s_wave_bufs[i].status = NDSP_WBUF_FREE;
    }

    LightEvent_Init(&s_event, RESET_ONESHOT);
    ndspSetCallback(ndsp_cb, nullptr);
    s_running = true;
    s_audio_thread = threadCreate(audio_thread_fn, nullptr, 16384, 0x18, -1, false);
    return true;
}

void audio_shutdown() {
    if (!s_dsp_ok) return;
    s_running = false;
    LightEvent_Signal(&s_event);
    if (s_audio_thread) {
        threadJoin(s_audio_thread, U64_MAX);
        threadFree(s_audio_thread);
        s_audio_thread = nullptr;
    }
    if (s_pcm_buf) { linearFree(s_pcm_buf); s_pcm_buf = nullptr; }
    ndspExit();
    s_dsp_ok = false;
}

void audio_play_sfx(SfxId id) {
    if (!s_dsp_ok) return;
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= 5) return;
    for (Voice &v : s_voices) {
        if (!v.active) {
            v.active = true;
            v.wave = &s_sfx_waves[idx];
            v.pos = 0.0;
            v.step = 44100.0 / static_cast<double>(s_rate);
            v.gain = 0.55f;
            return;
        }
    }
}

void audio_set_music_playing(bool playing) {
    s_music_playing = playing;
}

bool audio_is_dsp_active() {
    return s_dsp_ok;
}

int audio_sample_rate() {
    return s_rate;
}

} // namespace sm64hd
