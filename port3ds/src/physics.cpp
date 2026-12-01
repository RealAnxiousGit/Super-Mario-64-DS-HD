#include "physics.h"

#include <algorithm>
#include <cmath>

namespace sm64hd {

namespace {
float wrap_angle(float a) {
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}
} // namespace

void player_reset(PlayerState &p, float x, float y, float z, CharacterId ch) {
    p.character = ch;
    p.action = ACT_IDLE;
    p.x = p.prev_x = x;
    p.y = p.prev_y = y;
    p.z = p.prev_z = z;
    p.vx = p.vy = p.vz = 0.0f;
    p.yaw = p.prev_yaw = 0.0f;
    p.grounded = true;
    p.in_water = false;
    p.jump_combo = 0;
    p.combo_timer = 0;
    p.flutter_timer = 0;
    p.wall_contacts = 0;
    p.ceiling_hits = 0;
}

void player_step(PlayerState &p, const InputState &in, float cam_yaw,
                 const std::vector<KclTri> &kcl, bool classic_run_btn) {
    p.prev_x = p.x;
    p.prev_y = p.y;
    p.prev_z = p.z;
    p.prev_yaw = p.yaw;

    // Character multipliers matching SM64DS traits
    float max_speed = 0.34f;
    float jump_vel = 0.44f;
    if (p.character == CHAR_YOSHI) { max_speed = 0.35f; jump_vel = 0.42f; }
    else if (p.character == CHAR_LUIGI) { max_speed = 0.33f; jump_vel = 0.49f; }
    else if (p.character == CHAR_WARIO) { max_speed = 0.30f; jump_vel = 0.40f; }

    float mag = std::sqrt(in.stick_x * in.stick_x + in.stick_y * in.stick_y);
    if (mag > 1.0f) mag = 1.0f;
    const float deadzone = 0.14f;
    float eff_mag = (mag > deadzone) ? ((mag - deadzone) / (1.0f - deadzone)) : 0.0f;
    if (classic_run_btn && !in.run_held && eff_mag > 0.45f) {
        eff_mag = 0.45f;
    }

    if (p.combo_timer > 0) --p.combo_timer;
    else if (p.grounded) p.jump_combo = 0;

    // Movement vector relative to camera forward (+sin(cam_yaw), +cos(cam_yaw))
    if (eff_mag > 0.0f && p.action != ACT_GROUND_POUND) {
        float stick_ang = std::atan2(in.stick_x, in.stick_y);
        float target_yaw = cam_yaw - stick_ang;
        float diff = wrap_angle(target_yaw - p.yaw);
        p.yaw = wrap_angle(p.yaw + diff * 0.35f);

        float spd = eff_mag * max_speed;
        if (in.crouch_held && p.grounded) spd *= 0.35f;
        p.vx = std::sin(p.yaw) * spd;
        p.vz = std::cos(p.yaw) * spd;
        if (p.grounded) {
            p.action = in.crouch_held ? ACT_CROUCH : (eff_mag > 0.65f ? ACT_RUN : ACT_WALK);
        }
    } else if (p.grounded) {
        p.vx *= 0.65f;
        p.vz *= 0.65f;
        if (std::fabs(p.vx) + std::fabs(p.vz) < 0.01f) {
            p.vx = p.vz = 0.0f;
            p.action = in.crouch_held ? ACT_CROUCH : ACT_IDLE;
        }
    } else {
        p.vx *= 0.97f;
        p.vz *= 0.97f;
    }

    // Jumps & mid-air abilities
    if (p.grounded && in.jump_pressed) {
        p.grounded = false;
        if (in.crouch_held && eff_mag > 0.5f) {
            // Long jump
            p.vy = jump_vel * 0.85f;
            p.vx = std::sin(p.yaw) * max_speed * 1.45f;
            p.vz = std::cos(p.yaw) * max_speed * 1.45f;
            p.action = ACT_LONG_JUMP;
        } else if (in.crouch_held) {
            // Backflip
            p.vy = jump_vel * 1.30f;
            p.vx = -std::sin(p.yaw) * max_speed * 0.55f;
            p.vz = -std::cos(p.yaw) * max_speed * 0.55f;
            p.action = ACT_BACKFLIP;
        } else {
            p.jump_combo = (p.combo_timer > 0) ? ((p.jump_combo % 3) + 1) : 1;
            if (p.jump_combo == 3 && eff_mag < 0.55f) p.jump_combo = 1;
            float mult = (p.jump_combo == 1) ? 1.0f : (p.jump_combo == 2 ? 1.15f : 1.38f);
            p.vy = jump_vel * mult;
            p.action = (p.jump_combo == 1) ? ACT_JUMP : (p.jump_combo == 2 ? ACT_DOUBLE_JUMP : ACT_TRIPLE_JUMP);
        }
    } else if (!p.grounded) {
        if (in.crouch_held && p.action != ACT_GROUND_POUND && p.vy < 0.25f) {
            p.action = ACT_GROUND_POUND;
            p.vx = p.vz = 0.0f;
            p.vy = -0.65f;
        } else if (p.character == CHAR_YOSHI && in.jump_held && p.vy < 0.0f && p.flutter_timer < 24) {
            ++p.flutter_timer;
            p.vy = std::min(p.vy + 0.045f, 0.06f);
            p.action = ACT_FLUTTER;
        }
    }

    // Gravity
    const float grav = p.in_water ? 0.010f : 0.026f;
    if (!p.grounded) {
        p.vy -= grav;
        if (p.vy < -0.85f) p.vy = -0.85f;
    }

    // Integrate & resolve KCL collision
    p.x += p.vx;
    p.z += p.vz;
    p.wall_contacts += kcl_resolve_walls(kcl, p.x, p.y, p.z, 0.45f);

    p.y += p.vy;
    KclHit ceil = kcl_find_ceiling(kcl, p.x, p.y, p.z, 1.55f);
    if (ceil.hit && p.vy > 0.0f && p.y + 1.55f >= ceil.y) {
        p.y = ceil.y - 1.55f;
        p.vy = -0.05f;
        ++p.ceiling_hits;
    }

    KclHit flr = kcl_find_floor(kcl, p.x, p.y, p.z, 0.85f);
    if (flr.hit && p.y <= flr.y + 0.05f && p.vy <= 0.05f) {
        p.y = flr.y;
        p.vy = 0.0f;
        if (!p.grounded) {
            p.grounded = true;
            p.combo_timer = 10;
            p.flutter_timer = 0;
        }
        p.in_water = (flr.attr == 4);
        if (p.in_water && eff_mag > 0.05f) p.action = ACT_SWIM;
    } else if (flr.hit && p.grounded && (p.y - flr.y) < 0.65f) {
        p.y = flr.y;
        p.in_water = (flr.attr == 4);
    } else {
        p.grounded = false;
        p.in_water = false;
    }

    // Safety floor / out-of-bounds recovery
    if (p.y < -45.0f) {
        player_reset(p, 0.0f, 1.0f, 0.0f, p.character);
    }
}

void player_interp(const PlayerState &p, float alpha, float &ox, float &oy, float &oz, float &oyaw) {
    ox = p.prev_x + (p.x - p.prev_x) * alpha;
    oy = p.prev_y + (p.y - p.prev_y) * alpha;
    oz = p.prev_z + (p.z - p.prev_z) * alpha;
    float dy = wrap_angle(p.yaw - p.prev_yaw);
    oyaw = wrap_angle(p.prev_yaw + dy * alpha);
}

const char *character_name(CharacterId ch) {
    switch (ch) {
        case CHAR_MARIO: return "Mario";
        case CHAR_YOSHI: return "Yoshi";
        case CHAR_LUIGI: return "Luigi";
        case CHAR_WARIO: return "Wario";
    }
    return "Mario";
}

const char *action_name(ActionState a) {
    switch (a) {
        case ACT_IDLE: return "Idle";
        case ACT_WALK: return "Walk";
        case ACT_RUN: return "Run";
        case ACT_JUMP: return "Jump";
        case ACT_DOUBLE_JUMP: return "Double Jump";
        case ACT_TRIPLE_JUMP: return "Triple Jump";
        case ACT_LONG_JUMP: return "Long Jump";
        case ACT_BACKFLIP: return "Backflip";
        case ACT_GROUND_POUND: return "Ground Pound";
        case ACT_FLUTTER: return "Flutter";
        case ACT_CROUCH: return "Crouch";
        case ACT_SWIM: return "Swim";
    }
    return "Idle";
}

} // namespace sm64hd
