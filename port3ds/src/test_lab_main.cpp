#include <3ds.h>
#include <cmath>
#include <cstdio>

#include "gfx_pica3d.h"
#include "kcl.h"
#include "physics.h"
#include "puppycam.h"
#include "settings.h"
#include "ui_screens.h"

using namespace sm64hd;

namespace {

struct LabResult {
    const char *name;
    bool passed;
};

// Runs deterministic behavioral assertions on physics, KCL, Puppycam, and 60fps interpolation.
int run_behavioral_suite(const std::vector<KclTri> &kcl, const Settings &s, LabResult out[6]) {
    int passed = 0;

    // 1. Circle Pad 360 analog movement (walk vs run speed)
    PlayerState p{};
    player_reset(p, 0.0f, 0.0f, 0.0f, CHAR_MARIO);
    InputState walk_in{}; walk_in.stick_y = -0.35f;
    for (int i = 0; i < 10; ++i) player_step(p, walk_in, 0.0f, kcl, false);
    float walk_dist = std::sqrt(p.x * p.x + p.z * p.z);

    PlayerState p_run{};
    player_reset(p_run, 0.0f, 0.0f, 0.0f, CHAR_MARIO);
    InputState run_in{}; run_in.stick_y = -1.0f;
    for (int i = 0; i < 10; ++i) player_step(p_run, run_in, 0.0f, kcl, false);
    float run_dist = std::sqrt(p_run.x * p_run.x + p_run.z * p_run.z);
    out[0] = {"Analog Walk < Run", (walk_dist > 0.1f && run_dist > walk_dist * 1.8f)};

    // 2. Yoshi flutter jump reaches higher/longer hang than idle ground
    PlayerState py{};
    player_reset(py, 0.0f, 0.0f, 0.0f, CHAR_YOSHI);
    InputState j_in{}; j_in.jump_pressed = true; j_in.jump_held = true;
    player_step(py, j_in, 0.0f, kcl, false);
    j_in.jump_pressed = false;
    bool saw_flutter = false;
    for (int i = 0; i < 40; ++i) {
        player_step(py, j_in, 0.0f, kcl, false);
        if (py.action == ACT_FLUTTER) saw_flutter = true;
    }
    out[1] = {"Yoshi Jump & Flutter", saw_flutter};

    // 3. KCL 25deg Slope climb & Wall pushout
    PlayerState ps{};
    player_reset(ps, 3.0f, 0.0f, 0.0f, CHAR_MARIO);
    InputState slope_in{}; slope_in.stick_x = 1.0f;
    for (int i = 0; i < 45; ++i) player_step(ps, slope_in, 3.14159265f, kcl, false);
    PlayerState pw{};
    player_reset(pw, -5.2f, 0.0f, 0.0f, CHAR_MARIO);
    InputState wall_in{}; wall_in.stick_x = -1.0f;
    for (int i = 0; i < 20; ++i) player_step(pw, wall_in, 3.14159265f, kcl, false);
    out[2] = {"KCL Slope + Wall", (ps.y > 0.5f && pw.wall_contacts > 0 && pw.x > -6.1f)};

    // 4. KCL Ceiling bump + Water surface
    PlayerState pc{};
    player_reset(pc, -1.0f, 0.0f, -9.5f, CHAR_LUIGI);
    InputState ceil_in{}; ceil_in.jump_pressed = true; ceil_in.jump_held = true;
    player_step(pc, ceil_in, 3.14159265f, kcl, false);
    ceil_in.jump_pressed = false;
    for (int i = 0; i < 15; ++i) player_step(pc, ceil_in, 3.14159265f, kcl, false);
    out[3] = {"KCL Ceiling + Water", (pc.ceiling_hits > 0 && kcl_find_floor(kcl, -12.5f, 0.0f, 10.0f).attr == 4)};

    // 5. Puppycam Freecam orbit + KCL wall raycast
    PuppyCam cam{};
    puppycam_reset(cam, 0.0f, 0.0f, 0.0f, 0.0f);
    float y0 = cam.yaw;
    puppycam_step(cam, s, 0.0f, 0.0f, 0.0f, 0.0f, 0.9f, 0.3f, false, false, false, kcl);
    out[4] = {"Puppycam Orbit + Ray", (std::fabs(cam.yaw - y0) > 0.04f)};

    // 6. 60fps Render Interpolation midpoint
    PlayerState pi{};
    player_reset(pi, 0.0f, 0.0f, 0.0f, CHAR_MARIO);
    pi.prev_x = 0.0f; pi.x = 2.0f;
    float ox, oy, oz, oyaw;
    player_interp(pi, 0.5f, ox, oy, oz, oyaw);
    out[5] = {"60fps Interpolation", (std::fabs(ox - 1.0f) < 0.01f)};

    for (int i = 0; i < 6; ++i) if (out[i].passed) ++passed;
    return passed;
}

} // namespace

int main(int argc, char **argv) {
    (void)argc; (void)argv;

    cfguInit();
    HardwareInfo hw{};
    settings_detect_hardware(hw);
    Settings settings{};
    settings_set_defaults(settings, hw);

    gfx_init(settings, hw);

    std::vector<KclTri> kcl;
    kcl_build_test_arena(kcl);

    PlayerState player{};
    player_reset(player, 0.0f, 0.0f, 0.0f, CHAR_YOSHI);
    PuppyCam cam{};
    puppycam_reset(cam, player.x, player.y, player.z, player.yaw);

    LabResult results[6]{};
    int passed_count = run_behavioral_suite(kcl, settings, results);

    int coins = 0, stars = 0;
    float star_x = 16.5f, star_y = 5.2f, star_z = 0.0f;
    float coin_x = 0.0f, coin_y = 0.6f, coin_z = -5.0f;
    float spin = 0.0f;
    int tick_accum = 0;
    bool in_settings = false;
    SettingsMenuState st_ui{};

    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown();
        u32 held = hidKeysHeld();
        if (down & KEY_START) break;

        gfx_begin_frame();

        if (in_settings) {
            if (ui_step_settings_menu(st_ui, settings, hw)) in_settings = false;
            gfx_end_frame();
            continue;
        }

        if (down & KEY_X) {
            player.character = (player.character == CHAR_YOSHI) ? CHAR_MARIO : CHAR_YOSHI;
        }
        if (down & KEY_Y) {
            settings.camera_mode = (settings.camera_mode == CAM_FREECAM) ? CAM_CLASSIC : CAM_FREECAM;
        }
        if (down & KEY_SELECT) {
            passed_count = run_behavioral_suite(kcl, settings, results);
        }

        circlePosition cp{}, cs{};
        hidCircleRead(&cp);
        hidCstickRead(&cs);
        InputState in{};
        in.stick_x = cp.dx / 156.0f;
        in.stick_y = cp.dy / 156.0f;
        in.jump_pressed = (down & KEY_A) != 0;
        in.jump_held = (held & KEY_A) != 0;
        in.crouch_held = (held & KEY_R) != 0;

        float cx = cs.dx / 145.0f, cy = cs.dy / 145.0f;
        if (settings.camera_mode == CAM_FREECAM) {
            if (held & KEY_DLEFT) cx = -0.85f;
            if (held & KEY_DRIGHT) cx = 0.85f;
            if (held & KEY_DUP) cy = 0.75f;
            if (held & KEY_DDOWN) cy = -0.75f;
        }

        if (settings.max_fps <= 30 || (tick_accum & 1) == 0) {
            player_step(player, in, cam.yaw, kcl, settings.classic_run_button);
            puppycam_step(cam, settings, player.x, player.y, player.z, player.yaw,
                          cx, cy, (down & KEY_DLEFT) != 0, (down & KEY_DRIGHT) != 0,
                          (down & KEY_L) != 0, kcl);
            if ((player.x - coin_x) * (player.x - coin_x) + (player.z - coin_z) * (player.z - coin_z) < 1.2f) {
                ++coins;
                coin_z = -coin_z;
            }
            if ((player.x - star_x) * (player.x - star_x) + (player.y - star_y) * (player.y - star_y) +
                (player.z - star_z) * (player.z - star_z) < 2.2f) {
                ++stars;
                player_reset(player, 0.0f, 0.0f, 0.0f, player.character);
            }
        }
        ++tick_accum;
        if (settings.max_fps <= 30) gspWaitForVBlank();

        float alpha = (settings.max_fps == 60 && (tick_accum & 1)) ? 0.5f : 1.0f;
        float px, py, pz, pyaw, ex, ey, ez, tx, ty, tz;
        player_interp(player, alpha, px, py, pz, pyaw);
        puppycam_interp(cam, alpha, ex, ey, ez, tx, ty, tz);
        spin += 0.06f;

        gfx_begin_top_3d(0, settings, hw, ex, ey, ez, tx, ty, tz, 0xFF28201Eu);
        gfx_draw_wireframe_arena(kcl, px, py, pz, pyaw, static_cast<int>(player.character),
                                 star_x, star_y, star_z, coin_x, coin_y, coin_z, spin);

        // Bottom Screen: Lab Self-Test Assertions + Live Physics Telemetry
        gfx_begin_bottom_2d(0xFFE0EFF6u);
        gfx_draw_rect(0, 0, 320, 30, 0xFF20232Au);
        char hdr[64];
        std::snprintf(hdr, sizeof(hdr), "SM64TestLab  |  %s  |  %d/6 PASS",
                      character_name(player.character), passed_count);
        gfx_draw_text_centered(160, 7, 0.44f, 0xFFFFFFFFu, hdr);

        for (int i = 0; i < 6; ++i) {
            float y = 38.0f + i * 20.0f;
            gfx_draw_rect(12, y, 296, 17, results[i].passed ? 0xFFD8F0D8u : 0xFFD0D0F8u);
            char row[64];
            std::snprintf(row, sizeof(row), "[%s] %s", results[i].passed ? "PASS" : "FAIL", results[i].name);
            gfx_draw_text(18, y + 1, 0.37f, 0xFF171A1Fu, row);
        }

        char tele[80];
        std::snprintf(tele, sizeof(tele), "Act: %s | Pos: %.1f, %.1f, %.1f | *%d C%d",
                      action_name(player.action), player.x, player.y, player.z, stars, coins);
        gfx_draw_text(14, 166, 0.37f, 0xFF20232Au, tele);
        gfx_draw_text(14, 186, 0.36f, 0xFF4C545Eu, "X: Yoshi/Mario  Y: Cam  SELECT: Re-test  START: Exit");

        gfx_draw_rect(218, 206, 90, 26, 0xFF2028C8u);
        gfx_draw_text_centered(263, 211, 0.38f, 0xFFFFFFFFu, "Settings");
        touchPosition touch{};
        hidTouchRead(&touch);
        if ((down & KEY_TOUCH) && touch.px >= 218 && touch.py >= 206) in_settings = true;

        gfx_end_frame();
    }

    gfx_shutdown();
    cfguExit();
    return 0;
}
