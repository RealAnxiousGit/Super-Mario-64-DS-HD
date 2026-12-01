#include "settings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef SM64HD_HOST_TEST
#include <3ds.h>
#endif

namespace sm64hd {

void settings_detect_hardware(HardwareInfo &hw) {
#ifndef SM64HD_HOST_TEST
    bool n3ds = false;
    APT_CheckNew3DS(&n3ds);
    hw.is_new_3ds = n3ds;

    u8 model = CFG_MODEL_3DS;
    CFGU_GetSystemModel(&model);
    hw.system_model = model;
    hw.is_2ds = (model == CFG_MODEL_2DS || model == CFG_MODEL_N2DSXL);

    if (hw.is_new_3ds) {
        osSetSpeedupEnable(true);
    }
#else
    hw.is_new_3ds = true;
    hw.is_2ds = false;
    hw.system_model = 2;
#endif
}

void settings_set_defaults(Settings &s, const HardwareInfo &hw) {
    s.camera_mode = CAM_FREECAM;
    s.max_fps = 60;
    s.aa_mode = hw.is_new_3ds ? AA_2X : AA_DISABLED;
    s.depth_3d_percent = 60;
    s.aniso_level = AF_4X;
    s.classic_run_button = false;
    s.invert_cam_y = false;
}

void settings_clamp(Settings &s) {
    if (s.camera_mode != CAM_FREECAM && s.camera_mode != CAM_CLASSIC) {
        s.camera_mode = CAM_FREECAM;
    }
    s.max_fps = (s.max_fps <= 30) ? 30 : 60;
    if (s.aa_mode < AA_DISABLED || s.aa_mode > AA_4X) {
        s.aa_mode = AA_DISABLED;
    }
    if (s.depth_3d_percent < 1) s.depth_3d_percent = 1;
    if (s.depth_3d_percent > 100) s.depth_3d_percent = 100;
    if (s.aniso_level < AF_OFF || s.aniso_level > AF_16X) {
        s.aniso_level = AF_4X;
    }
}

int settings_effective_3d_depth(const Settings &s, const HardwareInfo &hw) {
    if (hw.is_2ds || s.aa_mode != AA_DISABLED) {
        return 0;
    }
    return s.depth_3d_percent;
}

bool settings_3d_depth_locked(const Settings &s, const HardwareInfo &hw, const char **reason_out) {
    if (hw.is_2ds) {
        if (reason_out) *reason_out = "Disabled (2DS hardware)";
        return true;
    }
    if (s.aa_mode != AA_DISABLED) {
        if (reason_out) *reason_out = "Disabled while Anti-Aliasing is active";
        return true;
    }
    if (reason_out) *reason_out = nullptr;
    return false;
}

bool settings_load(Settings &s, const HardwareInfo &hw, const char *path) {
    settings_set_defaults(s, hw);
    FILE *fp = std::fopen(path, "r");
    if (!fp) {
        return false;
    }
    char line[128];
    while (std::fgets(line, sizeof(line), fp)) {
        char *eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *k = line;
        const int v = std::atoi(eq + 1);
        if (std::strcmp(k, "camera_mode") == 0) s.camera_mode = static_cast<CameraMode>(v);
        else if (std::strcmp(k, "max_fps") == 0) s.max_fps = v;
        else if (std::strcmp(k, "aa_mode") == 0) s.aa_mode = static_cast<AaMode>(v);
        else if (std::strcmp(k, "depth_3d_percent") == 0) s.depth_3d_percent = v;
        else if (std::strcmp(k, "aniso_level") == 0) s.aniso_level = static_cast<AnisoLevel>(v);
        else if (std::strcmp(k, "classic_run_button") == 0) s.classic_run_button = (v != 0);
        else if (std::strcmp(k, "invert_cam_y") == 0) s.invert_cam_y = (v != 0);
    }
    std::fclose(fp);
    settings_clamp(s);
    return true;
}

bool settings_save(const Settings &s, const char *path) {
    FILE *fp = std::fopen(path, "w");
    if (!fp) {
        return false;
    }
    std::fprintf(fp, "camera_mode=%d\n", static_cast<int>(s.camera_mode));
    std::fprintf(fp, "max_fps=%d\n", s.max_fps);
    std::fprintf(fp, "aa_mode=%d\n", static_cast<int>(s.aa_mode));
    std::fprintf(fp, "depth_3d_percent=%d\n", s.depth_3d_percent);
    std::fprintf(fp, "aniso_level=%d\n", static_cast<int>(s.aniso_level));
    std::fprintf(fp, "classic_run_button=%d\n", s.classic_run_button ? 1 : 0);
    std::fprintf(fp, "invert_cam_y=%d\n", s.invert_cam_y ? 1 : 0);
    std::fclose(fp);
    return true;
}

} // namespace sm64hd
