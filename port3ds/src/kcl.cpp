#include "kcl.h"

#include <algorithm>
#include <cmath>

namespace sm64hd {
namespace {

inline void sub3(const float a[3], const float b[3], float o[3]) {
    o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2];
}

inline float dot3(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline void cross3(const float a[3], const float b[3], float o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

bool point_in_tri_xz(float px, float pz, const KclTri &t) {
    const float x0 = t.v0[0], z0 = t.v0[2];
    const float x1 = t.v1[0], z1 = t.v1[2];
    const float x2 = t.v2[0], z2 = t.v2[2];
    const float d0 = (px - x1) * (z0 - z1) - (x0 - x1) * (pz - z1);
    const float d1 = (px - x2) * (z1 - z2) - (x1 - x2) * (pz - z2);
    const float d2 = (px - x0) * (z2 - z0) - (x2 - x0) * (pz - z0);
    const bool has_neg = (d0 < -1e-4f) || (d1 < -1e-4f) || (d2 < -1e-4f);
    const bool has_pos = (d0 > 1e-4f) || (d1 > 1e-4f) || (d2 > 1e-4f);
    return !(has_neg && has_pos);
}

bool ray_tri_intersect(
    const float orig[3], const float dir[3], const KclTri &t, float &t_out
) {
    float e1[3], e2[3], pvec[3], tvec[3], qvec[3];
    sub3(t.v1, t.v0, e1);
    sub3(t.v2, t.v0, e2);
    cross3(dir, e2, pvec);
    float det = dot3(e1, pvec);
    if (std::fabs(det) < 1e-6f) return false;
    float inv_det = 1.0f / det;
    sub3(orig, t.v0, tvec);
    float u = dot3(tvec, pvec) * inv_det;
    if (u < 0.0f || u > 1.0f) return false;
    cross3(tvec, e1, qvec);
    float v = dot3(dir, qvec) * inv_det;
    if (v < 0.0f || u + v > 1.0f) return false;
    float hit_t = dot3(e2, qvec) * inv_det;
    if (hit_t < 0.0f || hit_t > 1.0f) return false;
    t_out = hit_t;
    return true;
}

void push_tri(std::vector<KclTri> &out,
              float x0, float y0, float z0,
              float x1, float y1, float z1,
              float x2, float y2, float z2,
              uint32_t attr) {
    KclTri t{};
    t.v0[0] = x0; t.v0[1] = y0; t.v0[2] = z0;
    t.v1[0] = x1; t.v1[1] = y1; t.v1[2] = z1;
    t.v2[0] = x2; t.v2[1] = y2; t.v2[2] = z2;
    float e1[3], e2[3], n[3];
    sub3(t.v1, t.v0, e1);
    sub3(t.v2, t.v0, e2);
    cross3(e1, e2, n);
    float len = std::sqrt(dot3(n, n));
    if (len > 1e-6f) {
        t.nrm[0] = n[0] / len;
        t.nrm[1] = n[1] / len;
        t.nrm[2] = n[2] / len;
    } else {
        t.nrm[0] = 0.0f; t.nrm[1] = 1.0f; t.nrm[2] = 0.0f;
    }
    t.attr = attr;
    out.push_back(t);
}

void push_quad(std::vector<KclTri> &out,
               float x0, float y0, float z0,
               float x1, float y1, float z1,
               float x2, float y2, float z2,
               float x3, float y3, float z3,
               uint32_t attr) {
    push_tri(out, x0, y0, z0, x1, y1, z1, x2, y2, z2, attr);
    push_tri(out, x0, y0, z0, x2, y2, z2, x3, y3, z3, attr);
}

} // namespace

KclHit kcl_find_floor(const std::vector<KclTri> &tris, float x, float y, float z, float step_up) {
    KclHit best;
    best.y = -1e9f;
    const float max_y = y + step_up;
    for (const KclTri &t : tris) {
        if (t.nrm[1] < 0.35f) continue; // not a walkable floor
        if (!point_in_tri_xz(x, z, t)) continue;
        float d = t.nrm[0] * t.v0[0] + t.nrm[1] * t.v0[1] + t.nrm[2] * t.v0[2];
        float ty = (d - t.nrm[0] * x - t.nrm[2] * z) / t.nrm[1];
        if (ty <= max_y && ty > best.y) {
            best.hit = true;
            best.y = ty;
            best.nx = t.nrm[0];
            best.ny = t.nrm[1];
            best.nz = t.nrm[2];
            best.attr = t.attr;
        }
    }
    return best;
}

KclHit kcl_find_ceiling(const std::vector<KclTri> &tris, float x, float y, float z, float height) {
    KclHit best;
    best.y = 1e9f;
    const float min_y = y + 0.3f;
    const float max_y = y + height;
    for (const KclTri &t : tris) {
        if (t.nrm[1] > -0.35f) continue; // not a ceiling
        if (!point_in_tri_xz(x, z, t)) continue;
        float d = t.nrm[0] * t.v0[0] + t.nrm[1] * t.v0[1] + t.nrm[2] * t.v0[2];
        float ty = (d - t.nrm[0] * x - t.nrm[2] * z) / t.nrm[1];
        if (ty >= min_y && ty <= max_y && ty < best.y) {
            best.hit = true;
            best.y = ty;
            best.nx = t.nrm[0];
            best.ny = t.nrm[1];
            best.nz = t.nrm[2];
            best.attr = t.attr;
        }
    }
    return best;
}

int kcl_resolve_walls(const std::vector<KclTri> &tris, float &x, float y, float &z, float radius) {
    int contacts = 0;
    const float body_y = y + 0.7f;
    for (const KclTri &t : tris) {
        if (std::fabs(t.nrm[1]) >= 0.45f) continue; // floor or ceiling
        float min_y = std::min({t.v0[1], t.v1[1], t.v2[1]});
        float max_y = std::max({t.v0[1], t.v1[1], t.v2[1]});
        if (body_y + 0.5f < min_y || body_y - 0.4f > max_y) continue;

        float min_x = std::min({t.v0[0], t.v1[0], t.v2[0]}) - radius;
        float max_x = std::max({t.v0[0], t.v1[0], t.v2[0]}) + radius;
        float min_z = std::min({t.v0[2], t.v1[2], t.v2[2]}) - radius;
        float max_z = std::max({t.v0[2], t.v1[2], t.v2[2]}) + radius;
        if (x < min_x || x > max_x || z < min_z || z > max_z) continue;

        float nx = t.nrm[0], nz = t.nrm[2];
        float nlen = std::sqrt(nx * nx + nz * nz);
        if (nlen < 1e-5f) continue;
        nx /= nlen;
        nz /= nlen;

        float dist = (x - t.v0[0]) * nx + (z - t.v0[2]) * nz;
        if (dist > -radius && dist < radius) {
            float push = radius - dist;
            if (dist < 0.0f) push = -radius - dist;
            x += nx * push * 0.85f;
            z += nz * push * 0.85f;
            ++contacts;
        }
    }
    return contacts;
}

float kcl_raycast_camera(const std::vector<KclTri> &tris,
                         float ox, float oy, float oz,
                         float tx, float ty, float tz) {
    float orig[3] = {ox, oy, oz};
    float dir[3] = {tx - ox, ty - oy, tz - oz};
    float best_t = 1.0f;
    for (const KclTri &tri : tris) {
        float t = 1.0f;
        if (ray_tri_intersect(orig, dir, tri, t) && t > 0.08f && t < best_t) {
            best_t = t;
        }
    }
    return best_t;
}

void kcl_build_test_arena(std::vector<KclTri> &out_kcl) {
    out_kcl.clear();
    // Main flat arena floor (-20..20, y=0)
    push_quad(out_kcl, -20.0f, 0.0f, -20.0f, -20.0f, 0.0f, 20.0f, 20.0f, 0.0f, 20.0f, 20.0f, 0.0f, -20.0f, 0);
    // 25-degree slope ramp on +X side (x=4..14, y=0..4.5, z=-4..4)
    push_quad(out_kcl, 4.0f, 0.0f, -4.0f, 4.0f, 0.0f, 4.0f, 14.0f, 4.5f, 4.0f, 14.0f, 4.5f, -4.0f, 1);
    // Top platform at y=4.5 (x=14..20, z=-4..4)
    push_quad(out_kcl, 14.0f, 4.5f, -4.0f, 14.0f, 4.5f, 4.0f, 20.0f, 4.5f, 4.0f, 20.0f, 4.5f, -4.0f, 0);
    // Wall block at x=-8..-6, z=-5..5, height=4
    push_quad(out_kcl, -6.0f, 0.0f, -5.0f, -6.0f, 0.0f, 5.0f, -6.0f, 4.0f, 5.0f, -6.0f, 4.0f, -5.0f, 2);
    push_quad(out_kcl, -8.0f, 0.0f, 5.0f, -8.0f, 0.0f, -5.0f, -8.0f, 4.0f, -5.0f, -8.0f, 4.0f, 5.0f, 2);
    // Ceiling overhang at y=2.6 (x=-4..2, z=-12..-7)
    push_quad(out_kcl, -4.0f, 2.6f, -12.0f, 2.0f, 2.6f, -12.0f, 2.0f, 2.6f, -7.0f, -4.0f, 2.6f, -7.0f, 3);
    // Water pool surface at y=0.04 (x=-15..-10, z=6..14), attr=4 (water)
    push_quad(out_kcl, -15.0f, 0.04f, 6.0f, -15.0f, 0.04f, 14.0f, -10.0f, 0.04f, 14.0f, -10.0f, 0.04f, 6.0f, 4);
}

} // namespace sm64hd
