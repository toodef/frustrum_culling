#pragma once

#include <string>
#include <vector>

#include "camera.hpp"
#include "renderer.hpp"
#include "scene.hpp"
#include "text.hpp"

enum class Key {
    W, A, S, D, Space, Ctrl, Shift,
    M, F, G, V,
    Plus, Minus, LBracket, RBracket,
    Esc,
};

struct Args {
    size_t count = 5000000;
    CullMode mode = CullMode::Cpu;
    bool vsync = false;
    long frames = -1;          // -1 = run forever
    std::string shot;
    int width = 1280;
    int height = 720;
    bool frustum_edit = false;
    bool ghosts = true;
    int msaa = 0;
    bool have_cull_offset = false;
    float cull_offset_deg = 0.0f;
    float cull_offset_dist = 0.0f;
    bool selftest = false;
    bool cull_only = false;  // benchmark harness: measure the test, draw nothing
    bool proc = false;       // harness: hash the sphere from the index, no buffers
    bool gs_tri = false;     // harness: feed 36 vertices per cube instead of 1
};

// Installed by main.cpp (wglSwapIntervalEXT) so the app can flip vsync live.
extern void (*g_set_vsync)(bool enabled);

class App {
   public:
    explicit App(const Args& args);

    bool init(int fb_width, int fb_height);
    // cull-only harness: no scene, no drawing, just the visibility test
    bool init_cull_bench();
    void run_cull_bench(int frames);
    void shutdown();
    void resize(int fb_width, int fb_height);

    void key_down(Key k);
    void key_up(Key k);
    void mouse_look(float dx, float dy);

    void frame(double dt);
    void save_screenshot(const char* path) const;

    bool should_exit() const { return exit_; }
    long frame_index() const { return frame_index_; }
    const FrameStats& stats() const { return stats_; }
    long bench_frames() const { return bench_frames_; }
    double bench_time() const { return bench_time_; }
    float avg_cpu_cull() const {
        return bench_frames_ > 0 ? static_cast<float>(bench_cull_sum_ / bench_frames_) : 0.0f;
    }
    float avg_gpu_cull() const {
        return bench_frames_ > 0 ? static_cast<float>(bench_gpu_cull_sum_ / bench_frames_) : 0.0f;
    }
    float avg_upload() const {
        return bench_frames_ > 0 ? static_cast<float>(bench_upload_sum_ / bench_frames_) : 0.0f;
    }
    float avg_readback() const {
        return bench_frames_ > 0 ? static_cast<float>(bench_readback_sum_ / bench_frames_) : 0.0f;
    }
    size_t cube_count() const { return args_.count; }
    CullMode mode() const { return mode_; }
    float fps() const { return fps_value_; }

   private:
    bool key_held(Key k) const;
    void place_camera(float half_width, float half_height, float half_depth);
    void rebuild_scene(size_t count);
    void toggle_frustum_mode();
    void bump_count(long delta, bool log);
    long count_key_held() const;
    void update_count_repeat(double dt);
    void draw_hud();

    Args args_;
    Renderer renderer_;
    TextRenderer text_;
    TextBatch hud_;

    Camera camera_;
    Camera cull_camera_;
    CullMode mode_;
    bool frustum_edit_ = false;
    bool ghosts_;
    bool vsync_;
    bool exit_ = false;
    float ghost_alpha_ = 0.2f;
    float move_speed_ = 24.0f;

    uint32_t held_ = 0;  // bit per Key
    int fb_width_ = 1280;
    int fb_height_ = 720;

    long frame_index_ = 0;
    double fps_accum_ = 0.0;
    int fps_frames_ = 0;
    float fps_value_ = 0.0f;
    float fps_ms_ = 0.0f;
    float cpu_frame_ms_ = 0.0f;

    double bench_time_ = 0.0;
    long bench_frames_ = 0;
    double bench_cull_sum_ = 0.0;
    double bench_gpu_cull_sum_ = 0.0;
    double bench_upload_sum_ = 0.0;
    double bench_readback_sum_ = 0.0;

    double count_repeat_at_ = 0.0;  // seconds; 0 = not repeating
    bool count_repeating_ = false;

    size_t cloud_count_ = 0;
    float half_width_ = 1.0f, half_height_ = 1.0f, half_depth_ = 1.0f;
    bool have_cloud_ = false;

    FrameStats stats_;
};
