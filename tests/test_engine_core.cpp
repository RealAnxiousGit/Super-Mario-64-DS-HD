#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

#include "kcl.h"
#include "physics.h"
#include "puppycam.h"
#include "settings.h"

using namespace sm64hd;

int main() {
    HardwareInfo hw_n3ds{true, false, 2};
    HardwareInfo hw_2ds{true, true, 3};

    // 1. Settings AA / 3D Depth / 2DS lock behavior
    Settings s{};
    settings_set_defaults(s, hw_n3ds);
    assert(s.max_fps == 60);
    assert(s.camera_mode == CAM_FREECAM);
    assert(s.aa_mode == AA_2X);
    assert(settings_effective_3d_depth(s, hw_n3ds) == 0); // AA_2X disables 3D depth

    s.aa_mode = AA_DISABLED;
    s.depth_3d_percent = 75;
    assert(settings_effective_3d_depth(s, hw_n3ds) == 75);
    assert(settings_effective_3d_depth(s, hw_2ds) == 0); // 2DS always disables 3D depth

    const char *reason = nullptr;
    assert(settings_3d_depth_locked(s, hw_2ds, &reason) && reason != nullptr);
    s.aa_mode = AA_4X;
    assert(settings_3d_depth_locked(s, hw_n3ds, &reason) && reason != nullptr);

    // 2. Settings INI roundtrip
    s.camera_mode = CAM_CLASSIC;
    s.max_fps = 30;
    s.aniso_level = AF_16X;
    assert(settings_save(s, "test_settings_tmp.ini"));
    Settings s2{};
    assert(settings_load(s2, hw_n3ds, "test_settings_tmp.ini"));
    assert(s2.camera_mode == CAM_CLASSIC && s2.max_fps == 30 && s2.aniso_level == AF_16X);
    std::remove("test_settings_tmp.ini");

    // 3. KCL arena + Physics + Yoshi Flutter + Puppycam + 60fps Interpolation
    std::vector<KclTri> kcl;
    kcl_build_test_arena(kcl);
    assert(!kcl.empty());

    PlayerState p{};
    player_reset(p, 0.0f, 0.0f, 0.0f, CHAR_YOSHI);
    InputState in{};
    in.stick_y = 1.0f; // Circle Pad UP
    for (int i = 0; i < 15; ++i) player_step(p, in, 3.14159265f, kcl, false);
    assert(p.z < -2.0f);

    // 4. Interpolation midpoint
    p.prev_x = 1.0f; p.x = 3.0f;
    float ox, oy, oz, oyaw;
    player_interp(p, 0.5f, ox, oy, oz, oyaw);
    assert(std::fabs(ox - 2.0f) < 1e-4f);

    // 5. Puppycam Freecam orbit
    PuppyCam cam{};
    puppycam_reset(cam, 0, 0, 0, 0);
    float y0 = cam.yaw;
    s.camera_mode = CAM_FREECAM;
    puppycam_step(cam, s, 0, 0, 0, 0, 0.8f, 0.2f, false, false, false, kcl);
    assert(std::fabs(cam.yaw - y0) > 0.03f);

    std::printf("test_engine_core: ALL 5 ASSERTIONS PASSED\n");
    return 0;
}
