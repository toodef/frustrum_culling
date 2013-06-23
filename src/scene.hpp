#pragma once

#include <cstdint>
#include <vector>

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
