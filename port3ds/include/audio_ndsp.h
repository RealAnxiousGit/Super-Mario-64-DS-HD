#pragma once

#include "assets.h"
#include <cstdint>

namespace sm64hd {

enum SfxId : int {
    SFX_MENU_MOVE = 0,
    SFX_MENU_SELECT = 1,
    SFX_JUMP = 2,
    SFX_COIN = 3,
    SFX_STAR = 4,
};

bool audio_init(const AssetManager &assets, bool is_new_3ds);
void audio_shutdown();
void audio_play_sfx(SfxId id);
void audio_set_music_playing(bool playing);
bool audio_is_dsp_active();
int audio_sample_rate();

} // namespace sm64hd
