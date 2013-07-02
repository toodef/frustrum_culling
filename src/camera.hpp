#pragma once

#include "math.hpp"
#include "scene.hpp"

struct Camera {
    Vec3 pos{0.0f, 9.0f, 70.0f};
    float yaw = 0.0f;    // radians; 0 = looking down -Z
    float pitch = 0.0f;  // radians, clamped
    float fov_y = 60.0f * 3.14159265358979f / 180.0f;
    float aspect = 16.0f / 9.0f;
    float z_near = 0.5f;
    float z_far = 600.0f;

    Vec3 forward() const {
        float sy = std::sin(yaw), cy = std::cos(yaw);
        float sp = std::sin(pitch), cp = std::cos(pitch);
        return Vec3{cp * sy, sp, -cp * cy}.normalized();
    }
    Vec3 right() const { return forward().cross({0.0f, 1.0f, 0.0f}).normalized(); }

    Mat4 view() const { return mat4_look_to(pos, forward(), {0.0f, 1.0f, 0.0f}); }
    Mat4 proj() const { return mat4_perspective(fov_y, aspect, z_near, z_far); }
    Mat4 view_proj() const { return proj() * view(); }

    void apply_look(float dyaw, float dpitch) {
        yaw += dyaw;
        pitch += dpitch;
        if (pitch > 1.55f) pitch = 1.55f;
        if (pitch < -1.55f) pitch = -1.55f;
    }

    void frustum_planes(Vec4 out[6]) const {
        Mat4 m = view_proj();
        Vec4 r0 = m.row(0), r1 = m.row(1), r2 = m.row(2), r3 = m.row(3);
        Vec4 p[6] = {
            {r3.x + r0.x, r3.y + r0.y, r3.z + r0.z, r3.w + r0.w},  // left
            {r3.x - r0.x, r3.y - r0.y, r3.z - r0.z, r3.w - r0.w},  // right
            {r3.x + r1.x, r3.y + r1.y, r3.z + r1.z, r3.w + r1.w},  // bottom
            {r3.x - r1.x, r3.y - r1.y, r3.z - r1.z, r3.w - r1.w},  // top
            {r3.x + r2.x, r3.y + r2.y, r3.z + r2.z, r3.w + r2.w},  // near
            {r3.x - r2.x, r3.y - r2.y, r3.z - r2.z, r3.w - r2.w},  // far
        };
        for (int i = 0; i < 6; ++i) {
            float len = std::sqrt(p[i].x * p[i].x + p[i].y * p[i].y + p[i].z * p[i].z);
            out[i] = len > 1e-8f ? p[i] * (1.0f / len) : p[i];
        }
    }

    // 8 world-space corners: near NL,NR,TR,TL then far NL,NR,TR,TL
    void frustum_corners(Vec3 out[8]) const {
        Mat4 inv = mat4_inverse(view_proj());
        const float ndc[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                 {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
        for (int i = 0; i < 8; ++i) {
            Vec4 p = inv * Vec4{ndc[i][0], ndc[i][1], ndc[i][2], 1.0f};
            float w = std::fabs(p.w) > 1e-8f ? p.w : 1.0f;
            out[i] = {p.x / w, p.y / w, p.z / w};
        }
    }

    void fly(float fwd, float strafe, float up, float dt, float speed) {
        Vec3 dir = forward() * fwd + right() * strafe + Vec3{0, 1, 0} * up;
        if (dir.dot(dir) > 1e-6f) pos += dir.normalized() * (speed * dt);
    }
};

inline bool sphere_inside(const Vec4 planes[6], const Vec3& c, float radius) {
    for (int i = 0; i < 6; ++i) {
        if (planes[i].x * c.x + planes[i].y * c.y + planes[i].z * c.z + planes[i].w <
            -radius) {
            return false;
        }
    }
    return true;
}

// Axis-aligned box against the six planes. Unlike the sphere test the extent is
// projected onto the plane normal, |nx|*hx + |ny|*hy + |nz|*hz, so unnormalized
// planes are handled correctly. Identical arithmetic to MASK_CS, which is what
// lets the CPU and GPU masks be compared bit for bit.
inline bool box_inside(const Vec4 planes[6], const Vec3& c, float hx, float hy, float hz) {
    for (int i = 0; i < 6; ++i) {
        const Vec4& p = planes[i];
        const float d = p.x * c.x + p.y * c.y + p.z * c.z + p.w;
        const float r = (p.x < 0.0f ? -p.x : p.x) * hx + (p.y < 0.0f ? -p.y : p.y) * hy +
                        (p.z < 0.0f ? -p.z : p.z) * hz;
        if (d < -r) return false;
    }
    return true;
}
