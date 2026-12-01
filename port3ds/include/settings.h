#pragma once

#include <cstdint>

namespace sm64hd {

enum CameraMode : int {
    CAM_FREECAM = 0, // Puppycam C-Stick / D-Pad free orbit
    CAM_CLASSIC = 1, // Classic DS stepped camera
};

enum AaMode : int {
    AA_DISABLED = 0, // 400x240 native (allows 3D Depth)
    AA_2X       = 1, // 800x240 horizontal SSAA (disables 3D Depth)
    AA_4X       = 2, // 800x480 2x2 FSAA (disables 3D Depth)
};

enum AnisoLevel : int {
    AF_OFF = 0,
    AF_2X  = 1,
    AF_4X  = 2,
    AF_8X  = 3,
    AF_16X = 4,
};

struct HardwareInfo {
    bool is_new_3ds;
    bool is_2ds;
    uint8_t system_model;
};

struct Settings {
    CameraMode camera_mode;
    int max_fps;          // 30 or 60
    AaMode aa_mode;
    int depth_3d_percent; // 1..100
    AnisoLevel aniso_level;
    bool classic_run_button;
    bool invert_cam_y;
};

void settings_detect_hardware(HardwareInfo &hw);
void settings_set_defaults(Settings &s, const HardwareInfo &hw);
void settings_clamp(Settings &s);

// Returns effective 3D depth (0 when on 2DS hardware or when AA is enabled).
int settings_effective_3d_depth(const Settings &s, const HardwareInfo &hw);
bool settings_3d_depth_locked(const Settings &s, const HardwareInfo &hw, const char **reason_out);

bool settings_load(Settings &s, const HardwareInfo &hw, const char *path);
bool settings_save(const Settings &s, const char *path);

} // namespace sm64hd
