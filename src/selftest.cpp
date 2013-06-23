// CPU-only checks of the frustum math and the scene generator. These mirror the
// Rust unit tests, so a port regression shows up without a GPU.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "camera.hpp"
#include "scene.hpp"

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL  %s\n", what);
        ++g_failures;
    } else {
        std::printf("ok    %s\n", what);
    }
}

bool point_in_clip_space(const Mat4& vp, const Vec3& p) {
    Vec4 c = vp * Vec4{p.x, p.y, p.z, 1.0f};
    return c.x >= -c.w && c.x <= c.w && c.y >= -c.w && c.y <= c.w && c.z >= -c.w &&
           c.z <= c.w;
}

Camera test_camera() {
    Camera cam;
    cam.pos = {13.0f, 7.5f, -42.0f};
    cam.yaw = 0.9f;
    cam.pitch = -0.31f;
    cam.fov_y = 55.0f * 3.14159265358979f / 180.0f;
    cam.aspect = 1.777f;
    cam.z_near = 0.1f;
    cam.z_far = 400.0f;
    return cam;
}

struct XorShift {
    uint64_t s = 0x123456789abcdef1ULL;
    uint32_t next() {
        uint64_t x = s;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        s = x;
        return static_cast<uint32_t>((x * 0x2545F4914F6CDD1DULL) >> 32);
    }
    float next_f() { return static_cast<float>(next()) / 4294967295.0f; }
};

}  // namespace

int run_selftest() {
    g_failures = 0;
    std::printf("frustum culling self-test\n");

    // 1. corners sit on the NDC cube and touch exactly 3 planes
    {
        Camera cam = test_camera();
        Vec4 planes[6];
        Vec3 corners[8];
        cam.frustum_planes(planes);
        cam.frustum_corners(corners);
        Mat4 vp = cam.view_proj();

        bool on_cube = true, three_planes = true, inside_all = true;
        for (int i = 0; i < 8; ++i) {
            Vec4 c = vp * Vec4{corners[i].x, corners[i].y, corners[i].z, 1.0f};
            float ndc[3] = {c.x / c.w, c.y / c.w, c.z / c.w};
            for (float v : ndc) {
                if (std::fabs(std::fabs(v) - 1.0f) > 1e-3f) on_cube = false;
            }
            // distances scale with the frustum size, so the tolerance does too
            const float tol = 1e-4f * (corners[i] - cam.pos).length() + 0.01f;
            int touching = 0;
            for (int p = 0; p < 6; ++p) {
                float d = planes[p].x * corners[i].x + planes[p].y * corners[i].y +
                          planes[p].z * corners[i].z + planes[p].w;
                if (d < -tol) inside_all = false;
                if (std::fabs(d) <= tol) ++touching;
            }
            if (touching != 3) three_planes = false;
        }
        check(on_cube, "frustum corners project onto the NDC cube");
        check(inside_all, "every corner is accepted by all 6 planes");
        check(three_planes, "every corner touches exactly 3 planes");
    }

    // 2. plane test == clip-space test for points, over 20k random samples
    {
        Camera cam = test_camera();
        Vec4 planes[6];
        cam.frustum_planes(planes);
        Mat4 vp = cam.view_proj();
        XorShift rng;

        bool agree = true, radius_adds = true;
        int inside = 0;
        for (int i = 0; i < 20000; ++i) {
            Vec3 p{rng.next_f() * 600.0f - 300.0f, rng.next_f() * 300.0f - 100.0f,
                   rng.next_f() * 600.0f - 300.0f};
            bool by_planes = sphere_inside(planes, p, 0.0f);
            bool by_clip = point_in_clip_space(vp, p);
            if (by_planes != by_clip) agree = false;
            if (by_planes) {
                ++inside;
                if (!sphere_inside(planes, p, 1.0f)) radius_adds = false;
            }
        }
        check(agree, "sphere-vs-planes matches clip-space containment (20k points)");
        check(radius_adds, "a positive radius never removes visibility");
        check(inside > 500, "test camera sees a meaningful number of samples");
    }

    // 3. opposite directions do not overlap in front of the camera
    {
        Camera a = test_camera();
        Camera b = a;
        b.yaw += 3.14159265358979f;
        Vec4 pa[6], pb[6];
        a.frustum_planes(pa);
        b.frustum_planes(pb);
        int both = 0;
        for (int i = 0; i < 20000; ++i) {
            float t = static_cast<float>(i) * 0.7f;
            Vec3 p{std::sin(t) * 150.0f, std::cos(t * 0.3f) * 40.0f + 10.0f,
                   std::cos(t) * 150.0f};
            if (sphere_inside(pa, p, 0.0f) && sphere_inside(pb, p, 0.0f)) ++both;
        }
        check(both == 0, "opposite frustums are disjoint in front");
    }

    // 4. the cloud is deterministic and index-stable
    {
        Scene s1 = scene_generate(2000);
        Scene s2 = scene_generate(2000);
        bool same = s1.instances.size() == s2.instances.size();
        for (size_t i = 0; same && i < s1.instances.size(); ++i) {
            same = std::memcmp(&s1.instances[i], &s2.instances[i], sizeof(Instance)) == 0;
        }
        check(same, "scene generation is deterministic");

        Scene small = scene_generate(1000);
        Scene big = scene_generate(2000);
        bool stable = true;
        for (size_t i = 0; i < small.instances.size(); ++i) {
            const Instance& a = small.instances[i];
            const Instance& b = big.instances[i];
            if (std::memcmp(a.color, b.color, sizeof(a.color)) != 0) stable = false;
            if (std::fabs(a.pos_radius[0] / small.half_width -
                          b.pos_radius[0] / big.half_width) > 1e-3f) {
                stable = false;
            }
        }
        check(stable, "growing the count keeps every existing cube in place");
    }

    std::printf("%s: %d failure(s)\n", g_failures ? "SELFTEST FAILED" : "SELFTEST PASSED",
                g_failures);
    return g_failures == 0 ? 0 : 1;
}
