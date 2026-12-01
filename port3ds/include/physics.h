#pragma once

#include "kcl.h"
#include <cstdint>
#include <vector>

namespace sm64hd {

enum CharacterId : int {
    CHAR_MARIO = 0,
    CHAR_YOSHI = 1,
    CHAR_LUIGI = 2,
    CHAR_WARIO = 3,
};

enum ActionState : int {
    ACT_IDLE = 0,
    ACT_WALK,
    ACT_RUN,
    ACT_JUMP,
    ACT_DOUBLE_JUMP,
    ACT_TRIPLE_JUMP,
    ACT_LONG_JUMP,
    ACT_BACKFLIP,
    ACT_GROUND_POUND,
    ACT_FLUTTER,
    ACT_CROUCH,
    ACT_SWIM,
};

struct InputState {
    float stick_x = 0.0f; // -1..1
    float stick_y = 0.0f; // -1..1
    bool jump_pressed = false;
    bool jump_held = false;
    bool attack_pressed = false;
    bool crouch_held = false;
    bool run_held = false;
};

struct PlayerState {
    CharacterId character = CHAR_MARIO;
    ActionState action = ACT_IDLE;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float prev_x = 0.0f, prev_y = 0.0f, prev_z = 0.0f;
    float vx = 0.0f, vy = 0.0f, vz = 0.0f;
    float yaw = 0.0f;
    float prev_yaw = 0.0f;
    bool grounded = true;
    bool in_water = false;
    int jump_combo = 0;
    int combo_timer = 0;
    int flutter_timer = 0;
    int wall_contacts = 0;
    int ceiling_hits = 0;
};

void player_reset(PlayerState &p, float x, float y, float z, CharacterId ch = CHAR_MARIO);

// Fixed 30Hz physics step.
void player_step(PlayerState &p, const InputState &in, float cam_yaw,
                 const std::vector<KclTri> &kcl, bool classic_run_btn);

// Interpolate position and yaw for 60fps rendering (alpha in [0, 1]).
void player_interp(const PlayerState &p, float alpha, float &ox, float &oy, float &oz, float &oyaw);

const char *character_name(CharacterId ch);
const char *action_name(ActionState a);

} // namespace sm64hd
