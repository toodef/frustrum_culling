#include "app.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "png.hpp"

void (*g_set_vsync)(bool enabled) = nullptr;

namespace {
constexpr float COUNT_REPEAT_DELAY = 0.28f;
constexpr float COUNT_REPEAT_INTERVAL = 0.035f;

double now_seconds() {
    using clock = std::chrono::steady_clock;
    static const clock::time_point t0 = clock::now();
    return std::chrono::duration<double>(clock::now() - t0).count();
}

void hud_line(TextBatch& b, const char* text, float x, float y, float scale,
              const float color[4]) {
    const float shadow[4] = {0.0f, 0.0f, 0.0f, 0.55f};
    b.add(text, x + 1.5f, y + 1.5f, scale, shadow);
    b.add(text, x, y, scale, color);
}

uint32_t bit(Key k) { return 1u << static_cast<uint32_t>(k); }
}  // namespace

App::App(const Args& args) : args_(args), mode_(args.mode), ghosts_(args.ghosts), vsync_(args.vsync) {}

bool App::init(int fb_width, int fb_height) {
    fb_width_ = fb_width;
    fb_height_ = fb_height;

    Scene scene = scene_generate(args_.count);
    cloud_count_ = scene.instances.size();
    half_width_ = scene.half_width;
    half_height_ = scene.half_height;
    half_depth_ = scene.half_depth;
    have_cloud_ = true;

    std::printf("cubes       : %zu\n", cloud_count_);
    std::printf("volume      : %.0f x %.0f x %.0f units (random scatter)\n",
                half_width_ * 2.0f, half_height_ * 2.0f, half_depth_ * 2.0f);

    if (!renderer_.init(std::move(scene.instances))) return false;
    if (!text_.init()) return false;

    camera_.aspect = static_cast<float>(fb_width_) / static_cast<float>(fb_height_);
    cull_camera_.aspect = camera_.aspect;
    place_camera(half_width_, half_height_, half_depth_);

    if (args_.frustum_edit) {
        frustum_edit_ = true;
        // keep the --cull-offset pose: it is what makes the wireframe visible
        if (!args_.have_cull_offset) cull_camera_ = camera_;
        std::printf("[F] frustum detached (startup flag)\n");
    }
    return true;
}

void App::resize(int fb_width, int fb_height) {
    fb_width_ = fb_width > 0 ? fb_width : 1;
    fb_height_ = fb_height > 0 ? fb_height : 1;
}

void App::shutdown() { renderer_.shutdown(); }

bool App::init_cull_bench() {
    // A tiny scene so the renderer builds its programs and VAOs; nothing from it
    // is ever drawn in this mode.
    Scene s = scene_generate(1024);
    if (!renderer_.init(std::move(s.instances))) return false;
    fb_width_ = args_.width;
    fb_height_ = args_.height;
    camera_.aspect = static_cast<float>(fb_width_) / static_cast<float>(fb_height_);

    float hw = 1.0f, hh = 1.0f, hd = 1.0f;
    scene_extent(args_.count, hw, hh, hd);
    place_camera(hw, hh, hd);
    return true;
}

// Two symmetric measurements, nothing drawn: the CPU produces a mask with the
// AABB test, the GPU produces the same mask from the same input, and the times
// cover exactly what the question asks for — computing a mask on the CPU versus
// uploading the boxes, running the kernel and pulling the mask back into RAM.
void App::run_cull_bench(int frames) {
    const size_t n = args_.count;
    if (frames < 2) frames = 2;

    float hw = 1.0f, hh = 1.0f, hd = 1.0f;
    scene_extent(n, hw, hh, hd);
    const bool procedural = args_.proc;

    const double gen0 = now_seconds();
    if (!renderer_.mask_bench_init(n, procedural, Vec3{hw, hh, hd})) {
        std::fprintf(stderr, "mask bench init failed\n");
        return;
    }
    const double gen_ms = (now_seconds() - gen0) * 1000.0;

    Vec4 planes[6];
    camera_.frustum_planes(planes);

    // The CPU mask is the reference: it runs first and stays in the renderer, so
    // every GPU frame can be compared against it bit for bit.
    MaskBenchStats ref = renderer_.mask_bench_cpu(planes);

    MaskBenchStats acc;
    for (int f = 0; f < frames; ++f) {
        MaskBenchStats st = renderer_.mask_bench_gpu(planes);
        if (f > 0) {
            acc.upload_ms += st.upload_ms;
            acc.submit_ms += st.submit_ms;
            acc.gpu_ms += st.gpu_ms;
            acc.readback_ms += st.readback_ms;
            acc.expand_ms += st.expand_ms;
            acc.visible = st.visible;
            acc.mask_diff = st.mask_diff;
        }
    }

    const double k = static_cast<double>(frames - 1);
    if (mode_ == CullMode::Cpu) {
        std::printf(
            "MASKBENCH mode=CPU cubes=%zu data=%s frames=%d mask_ms=%.3f visible=%u "
            "bytes=%zu gen_ms=%.0f\n",
            n, procedural ? "proc" : "array", frames - 1, ref.cpu_ms, ref.visible,
            (n + 7) / 8, gen_ms);
    } else {
        const double up = acc.upload_ms / k, sub = acc.submit_ms / k, gpu = acc.gpu_ms / k;
        const double rb = acc.readback_ms / k, ex = acc.expand_ms / k;
        std::printf(
            "MASKBENCH mode=GPU cubes=%zu data=%s frames=%d upload_ms=%.3f submit_ms=%.3f "
            "gpu_ms=%.3f readback_ms=%.3f expand_ms=%.3f total_ms=%.3f visible=%u "
            "cpu_visible=%u mask_diff=%u bytes=%zu gen_ms=%.0f\n",
            n, procedural ? "proc" : "array", frames - 1, up, sub, gpu, rb, ex,
            up + sub + gpu + rb + ex, acc.visible, ref.visible, acc.mask_diff, (n + 7) / 8,
            gen_ms);
    }
    std::fflush(stdout);
}

void App::place_camera(float half_width, float half_height, float half_depth) {
    const float dist = half_depth * 1.5f + half_width * 0.25f;
    const float eye_y = half_height * 0.5f;
    camera_.pos = Vec3{0.0f, eye_y, dist};
    camera_.yaw = 0.0f;
    camera_.pitch = -std::atan(eye_y / dist);
    camera_.z_near = 0.5f;
    // far plane cuts into the cloud so the ghost pass has something to show
    camera_.z_far = dist - half_depth * 0.5f;
    move_speed_ = std::fmin(std::fmax(half_width * 0.22f, 24.0f), 260.0f);
    cull_camera_ = camera_;
    if (args_.have_cull_offset) {
        cull_camera_.yaw += args_.cull_offset_deg * 3.14159265358979f / 180.0f;
        cull_camera_.pos += cull_camera_.forward() * args_.cull_offset_dist;
    }
    std::printf("camera      : eye (%.0f, %.0f, %.0f)  near %.1f  far %.0f\n", camera_.pos.x,
                camera_.pos.y, camera_.pos.z, camera_.z_near, camera_.z_far);
}

void App::rebuild_scene(size_t count) {
    double t0 = now_seconds();
    Scene scene = scene_generate(count);
    const double ms = (now_seconds() - t0) * 1000.0;
    std::printf("cubes       : %zu (regenerated, %.1f ms)\n", scene.instances.size(), ms);

    const float prev_count = static_cast<float>(cloud_count_);
    const float ratio = prev_count > 0 ? static_cast<float>(count) / prev_count : 0.0f;
    const bool reframe = !have_cloud_ || ratio > 1.05f || ratio < 0.95f;

    half_width_ = scene.half_width;
    half_height_ = scene.half_height;
    half_depth_ = scene.half_depth;
    cloud_count_ = scene.instances.size();
    have_cloud_ = true;
    renderer_.set_instances(std::move(scene.instances));

    if (reframe) place_camera(half_width_, half_height_, half_depth_);
    frustum_edit_ = false;
}

void App::toggle_frustum_mode() {
    if (frustum_edit_) {
        camera_ = cull_camera_;
        frustum_edit_ = false;
        std::printf("[F] camera entered the frustum\n");
    } else {
        cull_camera_ = camera_;
        frustum_edit_ = true;
        std::printf("[F] frustum detached: camera frozen, WASD drives the frustum\n");
    }
}

bool App::key_held(Key k) const { return (held_ & bit(k)) != 0; }

long App::count_key_held() const {
    const bool plus = key_held(Key::Plus);
    const bool minus = key_held(Key::Minus);
    if (plus && !minus) return 1000;
    if (minus && !plus) return -1000;
    return 0;
}

void App::bump_count(long delta, bool log) {
    const long target = std::min<long>(
        std::max<long>(static_cast<long>(args_.count) + delta, 1000), 20000000);
    if (static_cast<size_t>(target) == args_.count) return;
    if (!have_cloud_) {
        args_.count = static_cast<size_t>(target);
        rebuild_scene(args_.count);
        return;
    }

    if (static_cast<size_t>(target) > args_.count) {
        std::vector<Instance> extra;
        extra.reserve(static_cast<size_t>(target) - args_.count);
        for (size_t i = args_.count; i < static_cast<size_t>(target); ++i) {
            extra.push_back(scene_cube_at(i, half_width_, half_height_, half_depth_));
        }
        renderer_.append_instances(extra);
    } else {
        renderer_.truncate_instances(static_cast<size_t>(target));
    }
    args_.count = static_cast<size_t>(target);
    if (log) std::printf("cubes       : %zu (%+ld)\n", args_.count, delta);
}

void App::update_count_repeat(double) {
    const long held = count_key_held();
    if (held == 0) {
        if (count_repeating_) {
            count_repeating_ = false;
            std::printf("cubes       : %zu (hold finished)\n", args_.count);
        }
        return;
    }
    const double now = now_seconds();
    if (!count_repeating_) {
        count_repeating_ = true;
        count_repeat_at_ = now + COUNT_REPEAT_DELAY;
        return;
    }
    if (now >= count_repeat_at_) {
        bump_count(held, false);
        count_repeat_at_ = now + COUNT_REPEAT_INTERVAL;
    }
}

void App::key_down(Key k) {
    const uint32_t b = bit(k);
    const bool first = (held_ & b) == 0;
    held_ |= b;
    if (!first) return;  // auto-repeat events must not re-trigger actions

    switch (k) {
        case Key::M:
            mode_ = next_cull_mode(mode_);
            std::printf("culling path: %s\n", cull_mode_label(mode_));
            break;
        case Key::F:
            toggle_frustum_mode();
            break;
        case Key::G:
            ghosts_ = !ghosts_;
            std::printf("ghost pass: %s\n", ghosts_ ? "on" : "off");
            break;
        case Key::V:
            vsync_ = !vsync_;
            if (g_set_vsync) g_set_vsync(vsync_);
            std::printf("vsync: %s\n", vsync_ ? "on" : "off");
            break;
        case Key::Plus:
            bump_count(1000, true);
            count_repeating_ = true;
            count_repeat_at_ = now_seconds() + COUNT_REPEAT_DELAY;
            break;
        case Key::Minus:
            bump_count(-1000, true);
            count_repeating_ = true;
            count_repeat_at_ = now_seconds() + COUNT_REPEAT_DELAY;
            break;
        case Key::RBracket: {
            size_t n = args_.count * 2;
            if (n > 20000000) n = 20000000;
            args_.count = n;
            rebuild_scene(n);
            break;
        }
        case Key::LBracket: {
            size_t n = args_.count / 2;
            if (n < 1000) n = 1000;
            args_.count = n;
            rebuild_scene(n);
            break;
        }
        default:
            break;
    }
}

void App::key_up(Key k) { held_ &= ~bit(k); }

void App::mouse_look(float dx, float dy) {
    const float scale = 0.0026f;
    if (frustum_edit_) {
        cull_camera_.apply_look(-dx * scale, -dy * scale);
    } else {
        camera_.apply_look(-dx * scale, -dy * scale);
    }
}

void App::frame(double dt_in) {
    ++frame_index_;
    // Movement and key-repeat use a clamped step so a hitch cannot teleport the
    // camera; the FPS counter and the benchmark must see the real frame time.
    const double dt = (dt_in > 0.1) ? 0.1 : dt_in;
    const double frame_start = now_seconds();

    fps_accum_ += dt_in;
    ++fps_frames_;
    if (frame_index_ > 30) {
        bench_time_ += dt_in;
        ++bench_frames_;
    }
    if (fps_accum_ >= 0.2 || fps_frames_ >= 30) {
        fps_value_ = static_cast<float>(fps_frames_ / fps_accum_);
        fps_ms_ = static_cast<float>(1000.0 * fps_accum_ / fps_frames_);
        fps_accum_ = 0.0;
        fps_frames_ = 0;
    }

    // ---- movement ----
    float f = 0.0f, r = 0.0f, u = 0.0f;
    if (key_held(Key::W)) f += 1.0f;
    if (key_held(Key::S)) f -= 1.0f;
    if (key_held(Key::D)) r += 1.0f;
    if (key_held(Key::A)) r -= 1.0f;
    if (key_held(Key::Space)) u += 1.0f;
    if (key_held(Key::Ctrl)) u -= 1.0f;
    const float speed = key_held(Key::Shift) ? move_speed_ * 3.3f : move_speed_;

    update_count_repeat(dt);

    if (frustum_edit_) {
        cull_camera_.fly(f, r, u, static_cast<float>(dt), speed);
    } else {
        camera_.fly(f, r, u, static_cast<float>(dt), speed);
        cull_camera_ = camera_;
    }

    camera_.aspect = static_cast<float>(fb_width_) / static_cast<float>(fb_height_);
    cull_camera_.aspect = camera_.aspect;

    Vec4 planes[6];
    cull_camera_.frustum_planes(planes);
    const Mat4 view_proj = camera_.view_proj();
    const Mat4 view = camera_.view();
    const float fog[2] = {camera_.z_far * 0.30f, camera_.z_far * 0.95f};

    glViewport(0, 0, fb_width_, fb_height_);
    glClearColor(0.035f, 0.045f, 0.070f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    renderer_.begin_gpu_timer();
    const float ground[4] = {0.055f, 0.065f, 0.095f, 1.0f};
    renderer_.draw_ground(view_proj, ground);
    stats_ = renderer_.draw(mode_, view_proj, view, planes, fog, ghosts_, ghost_alpha_);
    if (frame_index_ > 30) {
        bench_cull_sum_ += stats_.cull_ms;
        bench_gpu_cull_sum_ += (mode_ == CullMode::Gpu) ? stats_.gpu_cull_ms : 0.0f;
        bench_upload_sum_ += stats_.upload_ms;
        bench_readback_sum_ += stats_.readback_ms;
    }

    if (frustum_edit_) {
        Vec3 corners[8];
        cull_camera_.frustum_corners(corners);
        const float magenta[4] = {1.0f, 0.35f, 0.90f, 1.0f};
        renderer_.draw_frustum(view_proj, corners, magenta, fb_width_, fb_height_);
    }

    draw_hud();
    text_.draw(hud_, static_cast<float>(fb_width_), static_cast<float>(fb_height_));
    renderer_.end_gpu_timer();

    // CPU cost of the frame, measured before the swap so GPU backpressure does
    // not inflate it
    const float cpu_ms = static_cast<float>((now_seconds() - frame_start) * 1000.0);
    cpu_frame_ms_ = (cpu_frame_ms_ <= 0.0f) ? cpu_ms : cpu_frame_ms_ * 0.9f + cpu_ms * 0.1f;
}

void App::draw_hud() {
    const float white[4] = {0.93f, 0.96f, 1.0f, 1.0f};
    const float dim[4] = {0.55f, 0.60f, 0.70f, 1.0f};
    float mode_color[4] = {1.0f, 0.72f, 0.30f, 1.0f};
    if (mode_ == CullMode::Gpu) {
        mode_color[0] = 0.40f; mode_color[1] = 1.0f; mode_color[2] = 0.62f;
    } else if (mode_ == CullMode::Mask) {
        mode_color[0] = 1.0f; mode_color[1] = 0.45f; mode_color[2] = 0.45f;
    }

    const float s = 2.0f;
    const float line_h = 20.0f;
    float y = 14.0f;
    char buf[256];
    hud_.clear();

    const float gpu_ms = renderer_.gpu_frame_ms();
    const bool cpu_bound = cpu_frame_ms_ > gpu_ms * 1.05f;
    float bound_color[4] = {0.45f, 0.85f, 1.0f, 1.0f};
    if (cpu_bound) { bound_color[0] = 1.0f; bound_color[1] = 0.60f; bound_color[2] = 0.25f; }

    std::snprintf(buf, sizeof buf, "FPS %5.0f   %5.2f ms/frame   [%s]", fps_value_, fps_ms_,
                  cpu_bound ? "CPU-BOUND" : "GPU-BOUND");
    hud_line(hud_, buf, 16.0f, y, s, bound_color);
    y += line_h;

    std::snprintf(buf, sizeof buf, "CULLING [M] %-3s  CUBES %7u  VISIBLE %s%7u (%.1f%%)",
                  cull_mode_label(mode_), stats_.total,
                  stats_.gpu_count_is_exact ? "" : "~", stats_.visible,
                  stats_.total ? 100.0f * stats_.visible / stats_.total : 0.0f);
    hud_line(hud_, buf, 16.0f, y, s, mode_color);
    y += line_h;

    std::snprintf(buf, sizeof buf, "CPU FRAME %6.2f ms     GPU FRAME %6.2f ms", cpu_frame_ms_,
                  gpu_ms);
    hud_line(hud_, buf, 16.0f, y, s, white);
    y += line_h;

    if (mode_ == CullMode::Cpu) {
        std::snprintf(buf, sizeof buf, "CPU CULL %6.2f ms test + %5.2f ms upload", stats_.cull_ms,
                      stats_.upload_ms);
    } else if (mode_ == CullMode::Gpu) {
        std::snprintf(buf, sizeof buf, "GPU KERNEL %6.2f ms (GL_TIMESTAMP) + indirect draw",
                      stats_.gpu_cull_ms);
    } else {
        std::snprintf(buf, sizeof buf,
                      "MASK PASS %5.2f ms  DOWNLOAD %5.2f ms  EXPAND %5.2f ms (%zu KB)",
                      stats_.cull_ms, stats_.readback_ms, stats_.upload_ms,
                      (static_cast<size_t>(stats_.total) + 7) / 8 / 1024);
    }
    hud_line(hud_, buf, 16.0f, y, s, white);
    y += line_h;

    if (ghosts_) {
        std::snprintf(buf, sizeof buf, "GHOSTS [G] ON   %7u culled cubes drawn at alpha %.2f",
                      stats_.ghosts, ghost_alpha_);
    } else {
        std::snprintf(buf, sizeof buf, "GHOSTS [G] OFF  (only frustum contents are drawn)");
    }
    const float ghost_color[4] = {0.62f, 0.78f, 1.0f, 1.0f};
    hud_line(hud_, buf, 16.0f, y, s, ghosts_ ? ghost_color : dim);
    y += line_h + 6.0f;

    if (frustum_edit_) {
        const float magenta[4] = {1.0f, 0.42f, 0.92f, 1.0f};
        hud_line(hud_, "FRUSTUM MODE: camera frozen, WASD flies the wireframe frustum", 16.0f, y,
                 s, magenta);
        y += line_h;
        hud_line(hud_, "press F again: camera steps into the frustum and takes over WASD", 16.0f,
                 y, s, magenta);
    } else {
        hud_line(hud_, "press F: freeze camera and fly the frustum as a wireframe", 16.0f, y, s,
                 dim);
    }
    y += line_h;

    const char* controls_a = "M cull | G ghosts | F frustum | V vsync | +/- 1000 cubes | [ ] x2";
    const char* controls_b = "WASD fly | LMB look | SPACE/CTRL up | SHIFT boost | ESC quit";
    float controls_scale = 1.5f;
    if (TextBatch::width(controls_a, controls_scale) > fb_width_ - 32.0f ||
        TextBatch::width(controls_b, controls_scale) > fb_width_ - 32.0f) {
        controls_scale = 1.0f;
    }
    hud_line(hud_, controls_a, 16.0f, y, controls_scale, dim);
    y += 18.0f * controls_scale;
    hud_line(hud_, controls_b, 16.0f, y, controls_scale, dim);
}

void App::save_screenshot(const char* path) const {
    std::vector<unsigned char> pixels(static_cast<size_t>(fb_width_) * fb_height_ * 4, 255);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, fb_width_, fb_height_, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    const size_t row = static_cast<size_t>(fb_width_) * 4;
    std::vector<unsigned char> flipped(pixels.size());
    for (int y = 0; y < fb_height_; ++y) {
        std::memcpy(flipped.data() + static_cast<size_t>(fb_height_ - 1 - y) * row,
                    pixels.data() + static_cast<size_t>(y) * row, row);
    }
    for (size_t i = 3; i < flipped.size(); i += 4) flipped[i] = 255;

    if (png_write_rgba(path, fb_width_, fb_height_, flipped.data())) {
        std::printf("screenshot: %s\n", path);
    } else {
        std::fprintf(stderr, "screenshot failed: %s\n", path);
    }
}
