#pragma once

#include "assets.h"
#include "physics.h"
#include "settings.h"
#include <cstdint>

namespace sm64hd {

struct SaveSlot {
    bool active = false;
    int stars = 0;
    int coins = 0;
    CharacterId character = CHAR_MARIO;
};

struct SettingsMenuState {
    int selected = 0;
    float scroll_y = 0.0f;
    float target_scroll_y = 0.0f;
};

enum PauseAction {
    PAUSE_NONE = 0,
    PAUSE_RESUME,
    PAUSE_OPEN_SETTINGS,
    PAUSE_NEXT_STAGE,
    PAUSE_SWITCH_CHAR,
    PAUSE_SAVE_QUIT,
};

enum MainMenuAction {
    MAIN_NONE = 0,
    MAIN_START_GAME,
    MAIN_OPEN_SETTINGS,
};

void ui_render_missing_assets_screen();

MainMenuAction ui_step_main_menu(int &cursor, int &selected_slot, const SaveSlot slots[3],
                                 const AssetManager &assets, const HardwareInfo &hw);

// Returns true when user requests closing the Settings Menu (B or Save and Return).
bool ui_step_settings_menu(SettingsMenuState &st, Settings &s, const HardwareInfo &hw);

PauseAction ui_step_pause_menu(int &cursor, const char *stage_name, CharacterId ch, int stars);

void ui_render_hud_bottom(const PlayerState &p, const Settings &s, const HardwareInfo &hw,
                          const char *stage_name, int stars, int coins, float fps,
                          bool &settings_tapped, bool &char_tapped, bool &stage_tapped);

} // namespace sm64hd
