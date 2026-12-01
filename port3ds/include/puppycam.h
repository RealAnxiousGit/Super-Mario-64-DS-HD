#pragma once

#include "kcl.h"
#include "settings.h"
#include <vector>

namespace sm64hd {

struct PuppyCam {
    float yaw = 0.0f;
    float pitch = 0.34f;
    float dist = 7.5f;
    float eye_x = 0.0f, eye_y = 3.0f, eye_z = -7.5f;
    float prev_eye_x = 0.0f, prev_eye_y = 3.0f, prev_eye_z = -7.5f;
    float target_x = 0.0f, target_y = 1.1f, target_z = 0.0f;
    float prev_target_x = 0.0f, prev_target_y = 1.1f, prev_target_z = 0.0f;
};

void puppycam_reset(PuppyCam &cam, float px, float py, float pz, float player_yaw);

void puppycam_step(PuppyCam &cam, const Settings &s,
                   float px, float py, float pz, float player_yaw,
                   float cstick_x, float cstick_y,
                   bool classic_rot_left, bool classic_rot_right, bool recenter_pressed,
                   const std::vector<KclTri> &kcl);

void puppycam_interp(const PuppyCam &cam, float alpha,
                     float &ex, float &ey, float &ez,
                     float &tx, float &ty, float &tz);

} // namespace sm64hd
