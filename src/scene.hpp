#pragma once

#include <cstdint>
#include <vector>

#include "math.hpp"

// One cube instance: exactly 3 x vec4 = 48 bytes, shared by the CPU path (as
// instanced vertex attributes) and the GPU path (as an std430 vec4[] SSBO).
struct Instance {
    float pos_radius[4];  // xyz centre, w bounding-sphere radius
    float half_ext[4];    // xyz half extents
    float color[4];
};
static_assert(sizeof(Instance) == 48, "instance layout must match the shaders");

struct Scene {
    std::vector<Instance> instances;
    float half_width = 1.0f;
    float half_height = 1.0f;
    float half_depth = 1.0f;
};

// Half-extents of the cloud volume for a given cube count (constant density).
void scene_extent(size_t count, float& half_width, float& half_height, float& half_depth);

// Cube #i of the cloud. Depends only on i and the volume size, so appending a few
// thousand cubes leaves every existing cube exactly where it was.
Instance scene_cube_at(size_t i, float half_width, float half_height, float half_depth);

Scene scene_generate(size_t count);

// Deterministic sphere for cube #i without touching the scene generator: the same
// lowbias32 hash is implemented in GLSL (PROC_POINTS_GS / PROC_TRI_GS), so the
// cull-only harness can test half a billion cubes without storing any of them.
// Inline on purpose: the harness runs it in the hot loop of the CPU comparison.
namespace detail {
// lowbias32 by Chris Wellons
inline uint32_t lo_bias(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
// 2^-24, so the conversion is a single exact multiply on both CPU and GPU
inline float u01(uint32_t h) { return static_cast<float>(h >> 8) * 5.9604644775390625e-8f; }
}  // namespace detail

inline Vec4 procedural_sphere(size_t i, float half_width, float half_height,
                              float half_depth) {
    const uint32_t h = detail::lo_bias(static_cast<uint32_t>(i) + 0x9e3779b9u);
    const float x = detail::u01(detail::lo_bias(h ^ 0x68bc21ebu)) * 2.0f - 1.0f;
    const float y = detail::u01(detail::lo_bias(h ^ 0x02e5be93u)) * 2.0f - 1.0f;
    const float z = detail::u01(detail::lo_bias(h ^ 0x967a889bu)) * 2.0f - 1.0f;
    const float r = 1.0f + 4.0f * detail::u01(detail::lo_bias(h ^ 0x368cc8b7u));
    return Vec4{x * half_width, y * half_height, z * half_depth, r};
}
