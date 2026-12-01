#pragma once

#include "assets.h"
#include <vector>

namespace sm64hd {

struct KclHit {
    bool hit = false;
    float y = 0.0f;
    float nx = 0.0f, ny = 1.0f, nz = 0.0f;
    uint32_t attr = 0;
};

// Floor raycast downward from (x, y + step_up, z).
KclHit kcl_find_floor(const std::vector<KclTri> &tris, float x, float y, float z, float step_up = 0.8f);

// Ceiling raycast upward from (x, y, z).
KclHit kcl_find_ceiling(const std::vector<KclTri> &tris, float x, float y, float z, float height = 1.6f);

// Push sphere (x, y + mid_h, z, radius) out of steep walls. Returns number of wall contacts.
int kcl_resolve_walls(const std::vector<KclTri> &tris, float &x, float y, float &z, float radius = 0.45f);

// Raycast for Puppycam collision avoidance; returns fraction t in [0..1].
float kcl_raycast_camera(const std::vector<KclTri> &tris,
                         float ox, float oy, float oz,
                         float tx, float ty, float tz);

// Build a controlled 3D wireframe test arena (flat ground, 25deg slope, walls, ceiling overhang, water pool).
void kcl_build_test_arena(std::vector<KclTri> &out_kcl);

} // namespace sm64hd
