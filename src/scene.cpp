#include "scene.hpp"

#include <cmath>

namespace {

// Deterministic xorshift64* — the same generator the Rust version uses, so both
// builds produce the identical cloud.
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed | 1u) {}
    uint32_t next_u32() {
        uint64_t x = s;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        s = x;
        return static_cast<uint32_t>((x * 0x2545F4914F6CDD1DULL) >> 32);
    }
    float f32() { return static_cast<float>(next_u32()) / 4294967295.0f; }
    float range(float a, float b) { return a + (b - a) * f32(); }
};

// splitmix64 finaliser: seeds cube #i from i alone.
uint64_t mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

constexpr uint64_t SCENE_SEED = 0x5EED0BADC0FFEE11ULL;

void hsv_to_rgb(float h, float s, float v, float out[3]) {
    h = (h - std::floor(h)) * 6.0f;
    int i = static_cast<int>(std::floor(h));
    float f = h - static_cast<float>(i);
    float p = v * (1.0f - s);
    float q = v * (1.0f - s * f);
    float t = v * (1.0f - s * (1.0f - f));
    switch (((i % 6) + 6) % 6) {
        case 0: out[0] = v; out[1] = t; out[2] = p; break;
        case 1: out[0] = q; out[1] = v; out[2] = p; break;
        case 2: out[0] = p; out[1] = v; out[2] = t; break;
        case 3: out[0] = p; out[1] = q; out[2] = v; break;
        case 4: out[0] = t; out[1] = p; out[2] = v; break;
        default: out[0] = v; out[1] = p; out[2] = q; break;
    }
}

constexpr float AVG_EDGE = 3.4f;
constexpr float SPACING = 4.2f;

}  // namespace

void scene_extent(size_t count, float& half_width, float& half_height, float& half_depth) {
    const float volume_per_cube = (AVG_EDGE * SPACING) * (AVG_EDGE * SPACING) * (AVG_EDGE * SPACING);
    float e = std::cbrt(static_cast<float>(count) * volume_per_cube);
    half_width = e * 0.5f;
    half_height = e * 0.22f;
    half_depth = e * 0.5f;
}

Instance scene_cube_at(size_t i, float half_width, float half_height, float half_depth) {
    Rng rng(mix64(static_cast<uint64_t>(i) ^ SCENE_SEED));

    // 2% landmarks, the rest ordinary
    float edge = (rng.f32() < 0.02f) ? AVG_EDGE * rng.range(3.0f, 7.0f)
                                     : AVG_EDGE * rng.range(0.35f, 1.7f);
    float half = edge * 0.5f;
    float hx = half * rng.range(0.8f, 1.2f);
    float hy = half * rng.range(0.8f, 1.2f);
    float hz = half * rng.range(0.8f, 1.2f);

    float x = rng.range(-half_width, half_width);
    float y = rng.range(-half_height, half_height);
    float z = rng.range(-half_depth, half_depth);

    float radius = std::sqrt(hx * hx + hy * hy + hz * hz);
    float hue = rng.f32();
    float sat = rng.range(0.45f, 0.9f);
    float val = rng.range(0.55f, 1.0f);
    float rgb[3];
    hsv_to_rgb(hue, sat, val, rgb);

    Instance inst{};
    inst.pos_radius[0] = x;
    inst.pos_radius[1] = y;
    inst.pos_radius[2] = z;
    inst.pos_radius[3] = radius;
    inst.half_ext[0] = hx;
    inst.half_ext[1] = hy;
    inst.half_ext[2] = hz;
    inst.half_ext[3] = 0.0f;
    inst.color[0] = rgb[0];
    inst.color[1] = rgb[1];
    inst.color[2] = rgb[2];
    inst.color[3] = 1.0f;
    return inst;
}

Scene scene_generate(size_t count) {
    Scene s;
    scene_extent(count, s.half_width, s.half_height, s.half_depth);
    s.instances.resize(count);
    for (size_t i = 0; i < count; ++i) {
        s.instances[i] = scene_cube_at(i, s.half_width, s.half_height, s.half_depth);
    }
    return s;
}
