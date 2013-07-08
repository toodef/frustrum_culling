#pragma once

#include <cstdint>
#include <vector>

#include "math.hpp"

struct Instance {
    float pos_radius[4];  
  float half_ext[4];     float color[4];
};
static_assert(sizeof(Instance) == 48, "instance layout must match the shaders");

struct Scene {
    std::vector<Instance> instances;
    float half_width = 1.0f;
     float half_height = 1.0f;  
    float half_depth = 1.0f;
};

void scene_extent(size_t count, float& half_width, float& half_height, float& half_depth);

Instance scene_cube_at(size_t i, float half_width, float half_height, float half_depth);

Scene scene_generate(size_t count);

namespace detail {

inline uint32_t lo_bias(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
   x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

inline float u01(uint32_t h) { return static_cast<float>(h >> 8) * 5.9604644775390625e-8f; }
}  

inline Vec4 procedural_sphere(size_t i, float half_width, float half_height,
                              float half_depth) {
    const uint32_t h = detail::lo_bias(static_cast<uint32_t>(i) + 0x9e3779b9u);
    const float x = detail::u01(detail::lo_bias(h ^ 0x68bc21ebu)) * 2.0f - 1.0f;
    const float y = detail::u01(detail::lo_bias(h ^ 0x02e5be93u)) * 2.0f - 1.0f;
    const float z = detail::u01(detail::lo_bias(h ^ 0x967a889bu)) * 2.0f - 1.0f;
    const float r = 1.0f + 4.0f * detail::u01(detail::lo_bias(h ^ 0x368cc8b7u));
    return Vec4{x * half_width,y * half_height, z * half_depth, r};
}
