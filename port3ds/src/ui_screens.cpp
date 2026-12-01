#include "ui_screens.h"

#include "audio_ndsp.h"
#include "gfx_pica3d.h"

#include <3ds.h>
#include <citro2d.h>
#include <cstdio>

namespace sm64hd {
namespace {

// Mushroom Kingdom Storybook palette (ABGR8888 for citro2d)
constexpr uint32_t COL_PARCHMENT   = 0xFFE0EFF6u; // #F6EFE0
constexpr uint32_t COL_CARD        = 0xFFD2E4EEu; // #EEE4D2
constexpr uint32_t COL_STONE       = 0xFF20232Au; // #2A2320
constexpr uint32_t COL_INK         = 0xFF171A1Fu; // #1F1A17
constexpr uint32_t COL_MUTED       = 0xFF4C545Eu; // #5E544C
constexpr uint32_t COL_MARIO_RED   = 0xFF2028C8u; // #C82820
constexpr uint32_t COL_GOLD_STAR   = 0xFF23B9E8u; // #E8B923
constexpr uint32_t COL_WHITE       = 0xFFFFFFFFu;
constexpr uint32_t COL_BORDER      = 0xFFB0C4D4u;
constexpr uint32_t COL_DIM_ROW     = 0xFFCBD9E4u;

} // namespace

void ui_render_missing_assets_screen() {
    gfx_begin_top_2d(COL_PARCHMENT);
    gfx_draw_rect(0, 0, 400, 38, COL_STONE);
    gfx_draw_rect(0, 38, 400, 3, COL_MARIO_RED);
    gfx_draw_text_centered(200, 10, 0.58f, COL_WHITE, "Super Mario 64 DS HD");

    // Storybook alert card
    gfx_draw_rect(22, 54, 356, 152, COL_CARD);
    gfx_draw_rect_outline(22, 54, 356, 152, 2.0f, COL_STONE);
    gfx_draw_text(36, 66, 0.50f, COL_MARIO_RED, "Assets Not Found");

    // Exact required message wrapped cleanly within 356px card
    gfx_draw_text(36, 92,  0.42f, COL_INK, "Oops! We couldn't find the game's assets.");
    gfx_draw_text(36, 110, 0.42f, COL_INK, "Please make sure you run extract_nds_rom.py");
    gfx_draw_text(36, 128, 0.42f, COL_INK, "on your PC and export the files to");
    gfx_draw_text(36, 146, 0.42f, COL_MARIO_RED, "'/3ds/Super Mario 64 DS HD'");
    gfx_draw_text(36, 164, 0.42f, COL_INK, "before proceeding with the game.");

    gfx_draw_text_centered(200, 216, 0.42f, COL_MUTED, "Press START or B to Exit");

    gfx_begin_bottom_2d(COL_STONE);
    gfx_draw_rect(18, 22, 284, 196, COL_PARCHMENT);
    gfx_draw_rect_outline(18, 22, 284, 196, 2.0f, COL_GOLD_STAR);
    gfx_draw_text(32, 36, 0.50f, COL_STONE, "Quick Setup Guide");
    gfx_draw_text(32, 66, 0.39f, COL_INK, "1. Dump your own SM64DS .nds ROM.");
    gfx_draw_text(32, 88, 0.39f, COL_INK, "2. Run extract_nds_rom.py on PC.");
    gfx_draw_text(32, 110, 0.39f, COL_INK, "3. Export to SD card folder:");
    gfx_draw_text(32, 130, 0.39f, COL_MARIO_RED, "   sdmc:/3ds/Super Mario 64 DS HD");
    gfx_draw_text(32, 154, 0.39f, COL_INK, "4. Relaunch Super Mario 64 DS HD.");
    gfx_draw_text(32, 186, 0.39f, COL_MUTED, "Missing: manifest.json / textures_hd.pak");
}

MainMenuAction ui_step_main_menu(int &cursor, int &selected_slot, const SaveSlot slots[3],
                                 const AssetManager &assets, const HardwareInfo &hw) {
    u32 down = hidKeysDown();
    touchPosition touch{};
    hidTouchRead(&touch);

    if (down & (KEY_DUP | KEY_CPAD_UP)) {
        cursor = (cursor + 2) % 3;
        audio_play_sfx(SFX_MENU_MOVE);
    }
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) {
        cursor = (cursor + 1) % 3;
        audio_play_sfx(SFX_MENU_MOVE);
    }
    if (cursor == 0) {
        if (down & (KEY_DLEFT | KEY_CPAD_LEFT)) {
            selected_slot = (selected_slot + 2) % 3;
            audio_play_sfx(SFX_MENU_MOVE);
        }
        if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT)) {
            selected_slot = (selected_slot + 1) % 3;
            audio_play_sfx(SFX_MENU_MOVE);
        }
    }

    MainMenuAction act = MAIN_NONE;
    if (down & KEY_A) {
        audio_play_sfx(SFX_MENU_SELECT);
        if (cursor <= 1) act = MAIN_START_GAME;
        else act = MAIN_OPEN_SETTINGS;
    } else if (down & KEY_X) {
        audio_play_sfx(SFX_MENU_SELECT);
        act = MAIN_OPEN_SETTINGS;
    }

    if (down & KEY_TOUCH) {
        if (touch.py >= 46 && touch.py <= 116) {
            selected_slot = (touch.px < 110) ? 0 : (touch.px < 210 ? 1 : 2);
            audio_play_sfx(SFX_MENU_MOVE);
        } else if (touch.py >= 130 && touch.py <= 172) {
            audio_play_sfx(SFX_MENU_SELECT);
            act = MAIN_START_GAME;
        } else if (touch.py >= 182 && touch.py <= 222) {
            audio_play_sfx(SFX_MENU_SELECT);
            act = MAIN_OPEN_SETTINGS;
        }
    }

    // Bottom Screen: File Select & Primary Actions
    gfx_begin_bottom_2d(COL_PARCHMENT);
    gfx_draw_rect(0, 0, 320, 34, COL_STONE);
    gfx_draw_rect(0, 34, 320, 3, COL_GOLD_STAR);
    char hdr[64];
    std::snprintf(hdr, sizeof(hdr), "SM64DS HD (%s) | %s",
                  assets.region_label(), hw.is_new_3ds ? "New 3DS" : (hw.is_2ds ? "2DS" : "Old 3DS"));
    gfx_draw_text_centered(160, 9, 0.44f, COL_WHITE, hdr);

    for (int i = 0; i < 3; ++i) {
        float x = 14.0f + i * 100.0f;
        bool sel = (selected_slot == i);
        gfx_draw_rect(x, 48, 92, 68, sel ? COL_CARD : COL_DIM_ROW);
        gfx_draw_rect_outline(x, 48, 92, 68, sel ? 2.5f : 1.0f, sel ? COL_MARIO_RED : COL_BORDER);
        char fn[16];
        std::snprintf(fn, sizeof(fn), "File %c", 'A' + i);
        gfx_draw_text_centered(x + 46, 56, 0.44f, COL_INK, fn);
        char st[32];
        if (slots[i].active) {
            std::snprintf(st, sizeof(st), "* %d Stars", slots[i].stars);
        } else {
            std::snprintf(st, sizeof(st), "New File");
        }
        gfx_draw_text_centered(x + 46, 82, 0.38f, sel ? COL_MARIO_RED : COL_MUTED, st);
    }

    // Start Game button
    gfx_draw_rect(24, 130, 272, 40, (cursor <= 1) ? COL_MARIO_RED : COL_STONE);
    gfx_draw_text_centered(160, 141, 0.50f, COL_WHITE, "Start Adventure");

    // Settings button
    gfx_draw_rect(24, 180, 272, 38, (cursor == 2) ? COL_MARIO_RED : COL_CARD);
    gfx_draw_rect_outline(24, 180, 272, 38, 1.5f, COL_STONE);
    gfx_draw_text_centered(160, 190, 0.46f, (cursor == 2) ? COL_WHITE : COL_INK, "Settings (X)");

    return act;
}

bool ui_step_settings_menu(SettingsMenuState &st, Settings &s, const HardwareInfo &hw) {
    static constexpr int ITEM_COUNT = 9;
    static constexpr float ROW_H = 44.0f;
    static constexpr float VIEW_H = 166.0f;

    u32 down = hidKeysDown();
    touchPosition touch{};
    hidTouchRead(&touch);

    const char *lock_reason = nullptr;
    const bool depth_locked = settings_3d_depth_locked(s, hw, &lock_reason);

    if (down & (KEY_DUP | KEY_CPAD_UP)) {
        st.selected = (st.selected + ITEM_COUNT - 1) % ITEM_COUNT;
        audio_play_sfx(SFX_MENU_MOVE);
    }
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) {
        st.selected = (st.selected + 1) % ITEM_COUNT;
        audio_play_sfx(SFX_MENU_MOVE);
    }

    int delta = 0;
    if (down & (KEY_DLEFT | KEY_CPAD_LEFT)) delta = -1;
    if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT)) delta = 1;

    bool activate = (down & KEY_A) != 0;
    if (delta != 0 || activate) {
        switch (st.selected) {
            case 0: // Camera Mode
                s.camera_mode = (s.camera_mode == CAM_FREECAM) ? CAM_CLASSIC : CAM_FREECAM;
                audio_play_sfx(SFX_MENU_SELECT);
                break;
            case 1: // Max Framerate
                s.max_fps = (s.max_fps == 60) ? 30 : 60;
                audio_play_sfx(SFX_MENU_SELECT);
                break;
            case 2: { // Anti-Aliasing
                int next = (static_cast<int>(s.aa_mode) + (delta < 0 ? 2 : 1)) % 3;
                s.aa_mode = static_cast<AaMode>(next);
                gfx_apply_settings(s, hw);
                audio_play_sfx(SFX_MENU_SELECT);
                break;
            }
            case 3: // 3D Depth (1-100%)
                if (!depth_locked) {
                    int step = (delta != 0) ? delta * 5 : 5;
                    s.depth_3d_percent += step;
                    if (s.depth_3d_percent > 100) s.depth_3d_percent = 1;
                    if (s.depth_3d_percent < 1) s.depth_3d_percent = 100;
                    audio_play_sfx(SFX_MENU_MOVE);
                }
                break;
            case 4: { // Anisotropic Filtering
                int next = (static_cast<int>(s.aniso_level) + (delta < 0 ? 4 : 1)) % 5;
                s.aniso_level = static_cast<AnisoLevel>(next);
                audio_play_sfx(SFX_MENU_SELECT);
                break;
            }
            case 5: // Classic Run Button
                s.classic_run_button = !s.classic_run_button;
                audio_play_sfx(SFX_MENU_SELECT);
                break;
            case 6: // Invert Camera Y
                s.invert_cam_y = !s.invert_cam_y;
                audio_play_sfx(SFX_MENU_SELECT);
                break;
            case 7: // Reset to Defaults
                if (activate) {
                    settings_set_defaults(s, hw);
                    gfx_apply_settings(s, hw);
                    audio_play_sfx(SFX_MENU_SELECT);
                }
                break;
            case 8: // Save and Return
                if (activate) {
                    char path[256];
                    std::snprintf(path, sizeof(path), "%s/settings.ini", ASSET_DIR);
                    settings_save(s, path);
                    audio_play_sfx(SFX_MENU_SELECT);
                    return true;
                }
                break;
        }
    }

    if (down & KEY_B) {
        char path[256];
        std::snprintf(path, sizeof(path), "%s/settings.ini", ASSET_DIR);
        settings_save(s, path);
        audio_play_sfx(SFX_MENU_SELECT);
        return true;
    }

    // Smooth spring-damped vertical scroll calculation
    float item_top = st.selected * ROW_H;
    float item_bot = item_top + ROW_H;
    if (item_top < st.target_scroll_y) st.target_scroll_y = item_top;
    if (item_bot > st.target_scroll_y + VIEW_H) st.target_scroll_y = item_bot - VIEW_H;
    float max_scroll = ITEM_COUNT * ROW_H - VIEW_H;
    if (st.target_scroll_y < 0.0f) st.target_scroll_y = 0.0f;
    if (st.target_scroll_y > max_scroll) st.target_scroll_y = max_scroll;
    st.scroll_y += (st.target_scroll_y - st.scroll_y) * 0.24f;

    // Render Settings Menu on Top Screen (400x240)
    gfx_begin_top_2d(COL_PARCHMENT);

    static const char *const kLabels[ITEM_COUNT] = {
        "Camera Mode",
        "Max Framerate",
        "Anti-Aliasing",
        "3D Depth",
        "Anisotropic Filtering",
        "Classic Run Button",
        "Invert Camera Y",
        "Reset to Hardware Defaults",
        "Save and Return",
    };

    const char *af_names[5] = {"Off", "2x", "4x", "8x", "16x"};
    const char *aa_names[3] = {"Disabled", "2x", "4x"};

    for (int i = 0; i < ITEM_COUNT; ++i) {
        float y = 44.0f + i * ROW_H - st.scroll_y;
        if (y + ROW_H < 36.0f || y > 214.0f) continue;

        bool sel = (i == st.selected);
        bool disabled = (i == 3 && depth_locked);
        uint32_t bg = sel ? COL_MARIO_RED : (disabled ? COL_DIM_ROW : COL_CARD);
        uint32_t fg = sel ? COL_WHITE : (disabled ? COL_MUTED : COL_INK);

        gfx_draw_rect(14, y, 360, ROW_H - 5, bg);
        gfx_draw_rect_outline(14, y, 360, ROW_H - 5, sel ? 2.0f : 1.0f, sel ? COL_GOLD_STAR : COL_BORDER);
        gfx_draw_text(24, y + 10, 0.45f, fg, kLabels[i]);

        char val[48] = "";
        if (i == 0) std::snprintf(val, sizeof(val), "%s", s.camera_mode == CAM_FREECAM ? "Freecam (Puppycam)" : "Classic");
        else if (i == 1) std::snprintf(val, sizeof(val), "%d FPS", s.max_fps);
        else if (i == 2) std::snprintf(val, sizeof(val), "%s", aa_names[s.aa_mode]);
        else if (i == 3) {
            if (depth_locked) std::snprintf(val, sizeof(val), "Locked (Off)");
            else std::snprintf(val, sizeof(val), "%d%%", s.depth_3d_percent);
        } else if (i == 4) std::snprintf(val, sizeof(val), "%s", af_names[s.aniso_level]);
        else if (i == 5) std::snprintf(val, sizeof(val), "%s", s.classic_run_button ? "On" : "Off");
        else if (i == 6) std::snprintf(val, sizeof(val), "%s", s.invert_cam_y ? "On" : "Off");

        if (val[0]) {
            gfx_draw_text(226, y + 10, 0.44f, sel ? COL_GOLD_STAR : (disabled ? COL_MUTED : COL_MARIO_RED), val);
        }
    }

    // Proportional scrollbar rail
    gfx_draw_rect(382, 44, 6, 166, COL_DIM_ROW);
    float thumb_h = 166.0f * (VIEW_H / (ITEM_COUNT * ROW_H));
    float thumb_y = 44.0f + (166.0f - thumb_h) * (st.scroll_y / max_scroll);
    gfx_draw_rect(382, thumb_y, 6, thumb_h, COL_MARIO_RED);

    // Header & Footer bars drawn over scrolled content
    gfx_draw_rect(0, 0, 400, 36, COL_STONE);
    gfx_draw_rect(0, 36, 400, 3, COL_GOLD_STAR);
    gfx_draw_text(14, 9, 0.54f, COL_WHITE, "Settings");
    gfx_draw_text(260, 11, 0.40f, COL_GOLD_STAR,
                  hw.is_new_3ds ? "New 3DS (804MHz)" : (hw.is_2ds ? "2DS" : "Old 3DS"));

    gfx_draw_rect(0, 214, 400, 26, COL_STONE);
    const char *hint = (st.selected == 3 && depth_locked && lock_reason)
                           ? lock_reason
                           : "D-Pad: Navigate / Adjust   A: Toggle   B: Save & Back";
    gfx_draw_text_centered(200, 220, 0.38f, COL_PARCHMENT, hint);

    // Bottom Screen: Detailed Description & Quick Touch Save
    gfx_begin_bottom_2d(COL_PARCHMENT);
    gfx_draw_rect(0, 0, 320, 34, COL_STONE);
    gfx_draw_text_centered(160, 9, 0.45f, COL_WHITE, "Option Details");
    gfx_draw_rect(16, 48, 288, 122, COL_CARD);
    gfx_draw_rect_outline(16, 48, 288, 122, 1.5f, COL_BORDER);
    gfx_draw_text(28, 60, 0.46f, COL_MARIO_RED, kLabels[st.selected]);

    const char *desc1 = "Configure gameplay and PICA200 graphics.";
    const char *desc2 = "Changes apply live and persist to SD.";
    if (st.selected == 0) {
        desc1 = "Freecam: C-Stick / D-Pad 360 orbit.";
        desc2 = "Classic: Traditional DS 8-way camera.";
    } else if (st.selected == 1) {
        desc1 = "60 FPS: Smooth interpolated visuals.";
        desc2 = "30 FPS: Authentic DS frame cadence.";
    } else if (st.selected == 2) {
        desc1 = "2x (800px) / 4x (800x480) hardware SSAA.";
        desc2 = "Automatically disables 3D Depth.";
    } else if (st.selected == 3) {
        desc1 = depth_locked && lock_reason ? lock_reason : "Adjust stereoscopic 3D separation (1-100%).";
        desc2 = "Works with Anti-Aliasing Disabled.";
    } else if (st.selected == 4) {
        desc1 = "Mipmap trilinear + LOD sharpness bias.";
        desc2 = "Higher values sharpen angled surfaces.";
    }
    gfx_draw_text(28, 92, 0.40f, COL_INK, desc1);
    gfx_draw_text(28, 114, 0.40f, COL_MUTED, desc2);

    gfx_draw_rect(24, 182, 272, 40, COL_MARIO_RED);
    gfx_draw_text_centered(160, 193, 0.48f, COL_WHITE, "Save and Return (B)");
    if ((down & KEY_TOUCH) && touch.py >= 182 && touch.py <= 222) {
        char path[256];
        std::snprintf(path, sizeof(path), "%s/settings.ini", ASSET_DIR);
        settings_save(s, path);
        audio_play_sfx(SFX_MENU_SELECT);
        return true;
    }

    return false;
}

PauseAction ui_step_pause_menu(int &cursor, const char *stage_name, CharacterId ch, int stars) {
    static constexpr int N = 5;
    static const char *const kItems[N] = {
        "Resume Game",
        "Settings",
        "Next Course",
        "Switch Character",
        "Save & Quit to Title",
    };

    u32 down = hidKeysDown();
    if (down & (KEY_DUP | KEY_CPAD_UP)) { cursor = (cursor + N - 1) % N; audio_play_sfx(SFX_MENU_MOVE); }
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) { cursor = (cursor + 1) % N; audio_play_sfx(SFX_MENU_MOVE); }

    PauseAction res = PAUSE_NONE;
    if (down & (KEY_B | KEY_START)) {
        audio_play_sfx(SFX_MENU_SELECT);
        res = PAUSE_RESUME;
    } else if (down & KEY_A) {
        audio_play_sfx(SFX_MENU_SELECT);
        if (cursor == 0) res = PAUSE_RESUME;
        else if (cursor == 1) res = PAUSE_OPEN_SETTINGS;
        else if (cursor == 2) res = PAUSE_NEXT_STAGE;
        else if (cursor == 3) res = PAUSE_SWITCH_CHAR;
        else res = PAUSE_SAVE_QUIT;
    }

    gfx_begin_top_2d(COL_PARCHMENT);
    gfx_draw_rect(0, 0, 400, 36, COL_STONE);
    gfx_draw_rect(0, 36, 400, 3, COL_GOLD_STAR);
    char info[64];
    std::snprintf(info, sizeof(info), "Paused  |  %s  |  %s  |  * %d", stage_name, character_name(ch), stars);
    gfx_draw_text_centered(200, 10, 0.44f, COL_WHITE, info);

    for (int i = 0; i < N; ++i) {
        float y = 50.0f + i * 34.0f;
        bool sel = (cursor == i);
        gfx_draw_rect(64, y, 272, 29, sel ? COL_MARIO_RED : COL_CARD);
        gfx_draw_rect_outline(64, y, 272, 29, 1.5f, sel ? COL_GOLD_STAR : COL_BORDER);
        gfx_draw_text_centered(200, y + 6, 0.44f, sel ? COL_WHITE : COL_INK, kItems[i]);
    }

    gfx_begin_bottom_2d(COL_STONE);
    gfx_draw_rect(18, 22, 284, 196, COL_PARCHMENT);
    gfx_draw_text_centered(160, 44, 0.48f, COL_STONE, "Controls");
    gfx_draw_text(32, 78,  0.39f, COL_INK, "Circle Pad: 360 Analog Move");
    gfx_draw_text(32, 98,  0.39f, COL_INK, "C-Stick / D-Pad: Puppycam Orbit");
    gfx_draw_text(32, 118, 0.39f, COL_INK, "A: Jump / Flutter   R: Crouch / Pound");
    gfx_draw_text(32, 138, 0.39f, COL_INK, "L: Recenter Camera  X: Switch Char");
    gfx_draw_text(32, 168, 0.39f, COL_MUTED, "Press B or START to Resume");

    return res;
}

void ui_render_hud_bottom(const PlayerState &p, const Settings &s, const HardwareInfo &hw,
                          const char *stage_name, int stars, int coins, float fps,
                          bool &settings_tapped, bool &char_tapped, bool &stage_tapped) {
    settings_tapped = char_tapped = stage_tapped = false;
    u32 down = hidKeysDown();
    touchPosition touch{};
    hidTouchRead(&touch);

    if (down & KEY_TOUCH) {
        if (touch.py >= 186 && touch.py <= 228) {
            if (touch.px >= 12 && touch.px <= 108) char_tapped = true;
            else if (touch.px >= 114 && touch.px <= 206) stage_tapped = true;
            else if (touch.px >= 212 && touch.px <= 308) settings_tapped = true;
        }
    }

    gfx_begin_bottom_2d(COL_PARCHMENT);
    gfx_draw_rect(0, 0, 320, 32, COL_STONE);
    gfx_draw_rect(0, 32, 320, 3, COL_GOLD_STAR);
    char top[64];
    std::snprintf(top, sizeof(top), "* %d   Coins %d   %.0f FPS", stars, coins, fps);
    gfx_draw_text_centered(160, 8, 0.45f, COL_WHITE, top);

    // Minimap radar card
    gfx_draw_rect(14, 44, 152, 132, COL_STONE);
    gfx_draw_rect_outline(14, 44, 152, 132, 2.0f, COL_BORDER);
    // Player dot mapped to radar
    float rx = 90.0f + p.x * 1.6f;
    float rz = 110.0f + p.z * 1.6f;
    if (rx < 20.0f) rx = 20.0f;
    if (rx > 160.0f) rx = 160.0f;
    if (rz < 50.0f) rz = 50.0f;
    if (rz > 170.0f) rz = 170.0f;
    gfx_draw_rect(rx - 4, rz - 4, 8, 8, COL_MARIO_RED);
    gfx_draw_text(20, 48, 0.34f, COL_GOLD_STAR, stage_name);

    // Live Telemetry card
    gfx_draw_rect(174, 44, 132, 132, COL_CARD);
    gfx_draw_rect_outline(174, 44, 132, 132, 1.5f, COL_BORDER);
    char line[48];
    std::snprintf(line, sizeof(line), "Char: %s", character_name(p.character));
    gfx_draw_text(182, 54, 0.39f, COL_INK, line);
    std::snprintf(line, sizeof(line), "Act: %s", action_name(p.action));
    gfx_draw_text(182, 74, 0.37f, COL_MUTED, line);
    std::snprintf(line, sizeof(line), "Cam: %s", s.camera_mode == CAM_FREECAM ? "Freecam" : "Classic");
    gfx_draw_text(182, 96, 0.37f, COL_INK, line);
    std::snprintf(line, sizeof(line), "AA: %s | 3D: %d%%",
                  s.aa_mode == AA_DISABLED ? "Off" : (s.aa_mode == AA_2X ? "2x" : "4x"),
                  settings_effective_3d_depth(s, hw));
    gfx_draw_text(182, 116, 0.35f, COL_MUTED, line);
    std::snprintf(line, sizeof(line), "Pos: %.1f, %.1f", p.x, p.z);
    gfx_draw_text(182, 140, 0.35f, COL_MUTED, line);

    // Bottom Touch Action Bar
    gfx_draw_rect(12,  188, 94, 38, COL_CARD);
    gfx_draw_rect_outline(12, 188, 94, 38, 1.5f, COL_STONE);
    gfx_draw_text_centered(59, 199, 0.40f, COL_INK, "Char (X)");

    gfx_draw_rect(113, 188, 94, 38, COL_CARD);
    gfx_draw_rect_outline(113, 188, 94, 38, 1.5f, COL_STONE);
    gfx_draw_text_centered(160, 199, 0.40f, COL_INK, "Course (Y)");

    gfx_draw_rect(214, 188, 94, 38, COL_MARIO_RED);
    gfx_draw_text_centered(261, 199, 0.40f, COL_WHITE, "Settings");
}

} // namespace sm64hd
