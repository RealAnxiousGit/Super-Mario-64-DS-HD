#include <3ds.h>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "assets.h"
#include "audio_ndsp.h"
#include "gfx_pica3d.h"
#include "kcl.h"
#include "physics.h"
#include "puppycam.h"
#include "settings.h"
#include "ui_screens.h"

using namespace sm64hd;

namespace {

enum AppScreen {
    SCR_MISSING_ASSETS = 0,
    SCR_MAIN_MENU,
    SCR_SETTINGS,
    SCR_PLAYING,
    SCR_PAUSE,
};

struct CourseInfo {
    const char *id;
    const char *label;
    float spawn_x, spawn_y, spawn_z;
    float star_x, star_y, star_z;
};

static const CourseInfo kCourses[] = {
    {"main_castle",     "Castle Grounds",       0.0f,  2.0f,  32.0f,   0.0f,  4.0f,  -8.0f},
    {"castle_1f",       "Castle Lobby (1F)",    0.0f,  1.0f,  14.0f,   0.0f,  3.0f, -10.0f},
    {"bombhei_map",     "Bob-omb Battlefield", -24.0f, 2.0f,  24.0f,  12.0f, 14.0f, -12.0f},
    {"battan_king_map", "Whomp's Fortress",     0.0f,  2.0f,  20.0f,   0.0f, 18.0f,  -8.0f},
    {"kaizoku_irie",    "Jolly Roger Bay",      0.0f,  3.0f,  24.0f, -10.0f,  2.0f, -18.0f},
    {"snow_land",       "Cool Cool Mountain",   0.0f, 16.0f,  16.0f,   6.0f,  4.0f, -14.0f},
    {"desert_land",     "Shifting Sand Land",   0.0f,  2.0f,  26.0f,   0.0f, 10.0f,   0.0f},
    {"koopa1_map",      "Bowser in Dark World", 0.0f,  2.0f,  22.0f,   0.0f,  4.0f, -22.0f},
};
static constexpr int NUM_COURSES = sizeof(kCourses) / sizeof(kCourses[0]);

void load_save_slots(SaveSlot slots[3]) {
    char path[256];
    std::snprintf(path, sizeof(path), "%s/save.bin", ASSET_DIR);
    FILE *fp = std::fopen(path, "rb");
    if (!fp) return;
    std::fread(slots, sizeof(SaveSlot), 3, fp);
    std::fclose(fp);
}

void save_slots_to_sd(const SaveSlot slots[3]) {
    char path[256];
    std::snprintf(path, sizeof(path), "%s/save.bin", ASSET_DIR);
    FILE *fp = std::fopen(path, "wb");
    if (!fp) return;
    std::fwrite(slots, sizeof(SaveSlot), 3, fp);
    std::fclose(fp);
}

} // namespace

int main(int argc, char **argv) {
    (void)argc; (void)argv;

    cfguInit();
    HardwareInfo hw{};
    settings_detect_hardware(hw);

    Settings settings{};
    char settings_path[256];
    std::snprintf(settings_path, sizeof(settings_path), "%s/settings.ini", ASSET_DIR);
    settings_load(settings, hw, settings_path);

    gfx_init(settings, hw);

    AssetManager assets;
    const bool assets_ok = assets.verify_and_init();
    AppScreen screen = assets_ok ? SCR_MAIN_MENU : SCR_MISSING_ASSETS;
    AppScreen return_screen = SCR_MAIN_MENU;

    StageAsset stage;
    ModelAsset mario_mdl, star_mdl;
    SaveSlot slots[3]{};
    int selected_slot = 0;
    int menu_cursor = 0;
    int pause_cursor = 0;
    int course_idx = 0;
    SettingsMenuState settings_ui{};

    PlayerState player{};
    PuppyCam cam{};
    float spin = 0.0f;
    float fps_est = 60.0f;
    u64 prev_tick = svcGetSystemTick();
    int tick_accum = 0;

    if (assets_ok) {
        audio_init(assets, hw.is_new_3ds);
        load_save_slots(slots);
        assets.load_model("mario", mario_mdl);
        assets.load_model("star", star_mdl);
        assets.load_stage(kCourses[course_idx].id, stage);
        player_reset(player, kCourses[course_idx].spawn_x, kCourses[course_idx].spawn_y,
                     kCourses[course_idx].spawn_z, CHAR_MARIO);
        puppycam_reset(cam, player.x, player.y, player.z, player.yaw);

        char bpath[256];
        std::snprintf(bpath, sizeof(bpath), "%s/boot_test_screen.txt", ASSET_DIR);
        if (FILE *bfp = std::fopen(bpath, "r")) {
            char mode[32] = "";
            if (std::fgets(mode, sizeof(mode), bfp)) {
                if (std::strncmp(mode, "settings", 8) == 0) screen = SCR_SETTINGS;
                else if (std::strncmp(mode, "ingame", 6) == 0) screen = SCR_PLAYING;
            }
            std::fclose(bfp);
        }
    }

    auto switch_course = [&](int idx) {
        course_idx = idx % NUM_COURSES;
        assets.load_stage(kCourses[course_idx].id, stage);
        player_reset(player, kCourses[course_idx].spawn_x, kCourses[course_idx].spawn_y,
                     kCourses[course_idx].spawn_z, player.character);
        puppycam_reset(cam, player.x, player.y, player.z, player.yaw);
    };

    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown();
        u32 held = hidKeysHeld();

        u64 now = svcGetSystemTick();
        float dt_ms = static_cast<float>(now - prev_tick) * 1000.0f / static_cast<float>(SYSCLOCK_ARM11);
        prev_tick = now;
        if (dt_ms > 1.0f && dt_ms < 250.0f) {
            fps_est = fps_est * 0.9f + (1000.0f / dt_ms) * 0.1f;
        }

        if (screen == SCR_MISSING_ASSETS) {
            if (down & (KEY_START | KEY_B)) break;
            gfx_begin_frame();
            ui_render_missing_assets_screen();
            gfx_end_frame();
            continue;
        }

        gfx_begin_frame();

        if (screen == SCR_MAIN_MENU) {
            audio_set_music_playing(false);
            spin += 0.03f;
            float fly_x = std::sin(spin * 0.4f) * 46.0f;
            float fly_z = std::cos(spin * 0.4f) * 46.0f;

            int eye_count = (!hw.is_2ds && settings.aa_mode == AA_DISABLED) ? 2 : 1;
            for (int e = 0; e < eye_count; ++e) {
                int eye = (eye_count == 2) ? (e == 0 ? -1 : 1) : 0;
                gfx_begin_top_3d(eye, settings, hw, fly_x, 22.0f, fly_z, 0.0f, 5.0f, 0.0f, 0xFFE8A864u);
                gfx_draw_stage(stage, assets, settings);
                gfx_draw_model(star_mdl, assets, settings, 0.0f, 9.0f, 0.0f, spin, 0.16f);
            }

            MainMenuAction act = ui_step_main_menu(menu_cursor, selected_slot, slots, assets, hw);
            if (act == MAIN_START_GAME) {
                slots[selected_slot].active = true;
                player.character = slots[selected_slot].character;
                switch_course(0);
                screen = SCR_PLAYING;
            } else if (act == MAIN_OPEN_SETTINGS) {
                return_screen = SCR_MAIN_MENU;
                screen = SCR_SETTINGS;
            }
        } else if (screen == SCR_SETTINGS) {
            if (ui_step_settings_menu(settings_ui, settings, hw)) {
                screen = return_screen;
            }
        } else if (screen == SCR_PAUSE) {
            audio_set_music_playing(false);
            PauseAction pa = ui_step_pause_menu(pause_cursor, kCourses[course_idx].label,
                                                player.character, slots[selected_slot].stars);
            if (pa == PAUSE_RESUME) screen = SCR_PLAYING;
            else if (pa == PAUSE_OPEN_SETTINGS) { return_screen = SCR_PAUSE; screen = SCR_SETTINGS; }
            else if (pa == PAUSE_NEXT_STAGE) { switch_course(course_idx + 1); screen = SCR_PLAYING; }
            else if (pa == PAUSE_SWITCH_CHAR) {
                player.character = static_cast<CharacterId>((static_cast<int>(player.character) + 1) % 4);
                slots[selected_slot].character = player.character;
                screen = SCR_PLAYING;
            } else if (pa == PAUSE_SAVE_QUIT) {
                save_slots_to_sd(slots);
                screen = SCR_MAIN_MENU;
            }
        } else if (screen == SCR_PLAYING) {
            audio_set_music_playing(true);
            if (down & KEY_START) {
                pause_cursor = 0;
                screen = SCR_PAUSE;
            }
            if (down & KEY_X) {
                player.character = static_cast<CharacterId>((static_cast<int>(player.character) + 1) % 4);
                slots[selected_slot].character = player.character;
                audio_play_sfx(SFX_MENU_SELECT);
            }
            if (down & KEY_Y) {
                switch_course(course_idx + 1);
                audio_play_sfx(SFX_MENU_SELECT);
            }

            circlePosition cp{};
            hidCircleRead(&cp);
            circlePosition cstick{};
            hidCstickRead(&cstick);

            InputState in{};
            in.stick_x = cp.dx / 156.0f;
            in.stick_y = cp.dy / 156.0f;
            in.jump_pressed = (down & KEY_A) != 0;
            in.jump_held = (held & KEY_A) != 0;
            in.attack_pressed = (down & KEY_B) != 0;
            in.crouch_held = (held & KEY_R) != 0;
            in.run_held = (held & KEY_B) != 0;

            float cx = cstick.dx / 145.0f;
            float cy = cstick.dy / 145.0f;
            // Old 3DS D-Pad fallback for Puppycam Freecam
            if (settings.camera_mode == CAM_FREECAM) {
                if (held & KEY_DLEFT) cx = -0.85f;
                if (held & KEY_DRIGHT) cx = 0.85f;
                if (held & KEY_DUP) cy = 0.75f;
                if (held & KEY_DDOWN) cy = -0.75f;
            }

            // 30Hz deterministic logic, 60fps interpolated render when max_fps == 60
            bool run_step = (settings.max_fps <= 30) || ((tick_accum & 1) == 0);
            if (run_step) {
                if (in.jump_pressed && player.grounded) audio_play_sfx(SFX_JUMP);
                player_step(player, in, cam.yaw, stage.kcl, settings.classic_run_button);
                puppycam_step(cam, settings, player.x, player.y, player.z, player.yaw,
                              cx, cy, (down & KEY_DLEFT) != 0, (down & KEY_DRIGHT) != 0,
                              (down & (KEY_L | KEY_ZL)) != 0, stage.kcl);

                // Power Star collection check
                const CourseInfo &ci = kCourses[course_idx];
                float dx = player.x - ci.star_x;
                float dy = player.y - ci.star_y;
                float dz = player.z - ci.star_z;
                if (dx * dx + dy * dy + dz * dz < 2.2f * 2.2f) {
                    slots[selected_slot].stars += 1;
                    slots[selected_slot].coins += 10;
                    save_slots_to_sd(slots);
                    audio_play_sfx(SFX_STAR);
                    switch_course(course_idx + 1);
                }
            }
            ++tick_accum;
            if (settings.max_fps <= 30) gspWaitForVBlank();

            float alpha = (settings.max_fps == 60 && (tick_accum & 1)) ? 0.5f : 1.0f;
            float px, py, pz, pyaw, ex, ey, ez, tx, ty, tz;
            player_interp(player, alpha, px, py, pz, pyaw);
            puppycam_interp(cam, alpha, ex, ey, ez, tx, ty, tz);
            spin += 0.05f;

            int eye_count = (!hw.is_2ds && settings.aa_mode == AA_DISABLED) ? 2 : 1;
            for (int e = 0; e < eye_count; ++e) {
                int eye = (eye_count == 2) ? (e == 0 ? -1 : 1) : 0;
                gfx_begin_top_3d(eye, settings, hw, ex, ey, ez, tx, ty, tz, 0xFFE8A864u);
                gfx_draw_stage(stage, assets, settings);
                gfx_draw_model(mario_mdl, assets, settings, px, py, pz, pyaw, 0.07f);
                const CourseInfo &ci = kCourses[course_idx];
                gfx_draw_model(star_mdl, assets, settings, ci.star_x, ci.star_y + std::sin(spin) * 0.25f,
                               ci.star_z, spin, 0.14f);
            }

            bool tap_set = false, tap_chr = false, tap_stg = false;
            ui_render_hud_bottom(player, settings, hw, kCourses[course_idx].label,
                                 slots[selected_slot].stars, slots[selected_slot].coins,
                                 fps_est, tap_set, tap_chr, tap_stg);
            if (tap_set) { return_screen = SCR_PLAYING; screen = SCR_SETTINGS; }
            else if (tap_chr) {
                player.character = static_cast<CharacterId>((static_cast<int>(player.character) + 1) % 4);
                audio_play_sfx(SFX_MENU_SELECT);
            } else if (tap_stg) {
                switch_course(course_idx + 1);
                audio_play_sfx(SFX_MENU_SELECT);
            }
        }

        gfx_end_frame();
    }

    if (assets_ok) {
        save_slots_to_sd(slots);
        assets.free_stage(stage);
        assets.free_model(mario_mdl);
        assets.free_model(star_mdl);
        audio_shutdown();
        assets.shutdown();
    }
    gfx_shutdown();
    cfguExit();
    return 0;
}
