#include "puppycam.h"

#include <algorithm>
#include <cmath>

namespace sm64hd {

void puppycam_reset(PuppyCam &cam, float px, float py, float pz, float player_yaw) {
    cam.yaw = player_yaw + 3.14159265f;
    cam.pitch = 0.34f;
    cam.dist = 7.5f;
    cam.target_x = cam.prev_target_x = px;
    cam.target_y = cam.prev_target_y = py + 1.1f;
    cam.target_z = cam.prev_target_z = pz;
    cam.eye_x = cam.prev_eye_x = px - std::sin(cam.yaw) * std::cos(cam.pitch) * cam.dist;
    cam.eye_y = cam.prev_eye_y = cam.target_y + std::sin(cam.pitch) * cam.dist;
    cam.eye_z = cam.prev_eye_z = pz - std::cos(cam.yaw) * std::cos(cam.pitch) * cam.dist;
}

void puppycam_step(PuppyCam &cam, const Settings &s,
                   float px, float py, float pz, float player_yaw,
                   float cstick_x, float cstick_y,
                   bool classic_rot_left, bool classic_rot_right, bool recenter_pressed,
                   const std::vector<KclTri> &kcl) {
    cam.prev_eye_x = cam.eye_x;
    cam.prev_eye_y = cam.eye_y;
    cam.prev_eye_z = cam.eye_z;
    cam.prev_target_x = cam.target_x;
    cam.prev_target_y = cam.target_y;
    cam.prev_target_z = cam.target_z;

    if (recenter_pressed) {
        cam.yaw = player_yaw + 3.14159265f;
        cam.pitch = 0.34f;
    }

    if (s.camera_mode == CAM_FREECAM) {
        const float dead = 0.14f;
        if (std::fabs(cstick_x) > dead) {
            cam.yaw -= cstick_x * 0.085f;
        }
        if (std::fabs(cstick_y) > dead) {
            float sy = s.invert_cam_y ? -cstick_y : cstick_y;
            cam.pitch = std::max(-0.25f, std::min(1.15f, cam.pitch + sy * 0.06f));
        }
    } else {
        // Classic DS stepped camera (8-way 45deg snap)
        const float step = 3.14159265f / 4.0f;
        if (classic_rot_left) cam.yaw += step;
        if (classic_rot_right) cam.yaw -= step;
        cam.pitch = 0.36f;
    }

    cam.target_x += (px - cam.target_x) * 0.35f;
    cam.target_y += ((py + 1.1f) - cam.target_y) * 0.35f;
    cam.target_z += (pz - cam.target_z) * 0.35f;

    float desired_x = cam.target_x - std::sin(cam.yaw) * std::cos(cam.pitch) * cam.dist;
    float desired_y = cam.target_y + std::sin(cam.pitch) * cam.dist;
    float desired_z = cam.target_z - std::cos(cam.yaw) * std::cos(cam.pitch) * cam.dist;

    float hit_t = kcl_raycast_camera(kcl, cam.target_x, cam.target_y, cam.target_z,
                                     desired_x, desired_y, desired_z);
    float safe_t = std::max(0.25f, hit_t * 0.90f);
    cam.eye_x = cam.target_x + (desired_x - cam.target_x) * safe_t;
    cam.eye_y = cam.target_y + (desired_y - cam.target_y) * safe_t;
    cam.eye_z = cam.target_z + (desired_z - cam.target_z) * safe_t;
}

void puppycam_interp(const PuppyCam &cam, float alpha,
                     float &ex, float &ey, float &ez,
                     float &tx, float &ty, float &tz) {
    ex = cam.prev_eye_x + (cam.eye_x - cam.prev_eye_x) * alpha;
    ey = cam.prev_eye_y + (cam.eye_y - cam.prev_eye_y) * alpha;
    ez = cam.prev_eye_z + (cam.eye_z - cam.prev_eye_z) * alpha;
    tx = cam.prev_target_x + (cam.target_x - cam.prev_target_x) * alpha;
    ty = cam.prev_target_y + (cam.target_y - cam.prev_target_y) * alpha;
    tz = cam.prev_target_z + (cam.target_z - cam.prev_target_z) * alpha;
}

} // namespace sm64hd
