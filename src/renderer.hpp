#pragma once

#include <cstdint>
#include <vector>

#include "camera.hpp"
#include "gl_loader.hpp"
#include "scene.hpp"

enum class CullMode { Cpu, Gpu, Gs };

inline const char* cull_mode_label(CullMode m) {
    switch (m) {
        case CullMode::Cpu: return "CPU";
        case CullMode::Gpu: return "GPU";
        case CullMode::Gs: return "GS";
    }
    return "?";
}

inline CullMode next_cull_mode(CullMode m) {
    switch (m) {
        case CullMode::Cpu: return CullMode::Gpu;
        case CullMode::Gpu: return CullMode::Gs;
        case CullMode::Gs: return CullMode::Cpu;
    }
    return CullMode::Cpu;
}

struct FrameStats {
    float cull_ms = 0.0f;    // visibility test only (CPU loop / compute submit / GS submit)
    float upload_ms = 0.0f;  // compacted upload + draw-call submission (CPU path)
    float readback_ms = 0.0f;  // GS mode: blocking wait for the GPU + list download
    float gpu_cull_ms = 0.0f;  // GPU path: compute dispatch alone, measured on the GPU
    uint32_t visible = 0;
    uint32_t ghosts = 0;
    uint32_t total = 0;
    bool gpu_count_is_exact = true;
};

// Ring of GL_TIME_ELAPSED queries: a slot whose result is still pending is never
// reused, so a GPU that runs a few frames behind cannot destroy a result.
class GpuTimer {
   public:
    static constexpr int SLOTS = 8;
    bool init();
    void begin();
    void end();
    float last_ms() const { return last_ms_; }

   private:
    GLuint q_[SLOTS] = {};
    bool issued_[SLOTS] = {};
    int next_ = 0;
    int active_ = -1;
    float last_ms_ = 0.0f;
};

// Timestamps instead of GL_TIME_ELAPSED for the cull kernel: a TIME_ELAPSED
// query cannot be nested inside the frame-wide one App::frame already runs, so
// the kernel is bracketed by two GL_TIMESTAMP counters, which are free-standing.
class GpuStampTimer {
   public:
    static constexpr int SLOTS = 8;
    bool init();
    void begin();
    void end();
    float last_ms() const { return last_ms_; }

   private:
    GLuint q_[SLOTS][2] = {};
    bool issued_[SLOTS] = {};
    int next_ = 0;
    int active_ = -1;
    float last_ms_ = 0.0f;
};

class Renderer {
   public:
    bool init(std::vector<Instance> instances);
    void shutdown();

    // Replace the whole set (density change / [ ] hotkeys).
    void set_instances(std::vector<Instance> instances);
    // Append cubes without touching what is already uploaded.
    void append_instances(const std::vector<Instance>& extra);
    // Drop cubes from the end: pure bookkeeping.
    void truncate_instances(size_t n);

    FrameStats draw(CullMode mode, const Mat4& view_proj, const Mat4& view,
                    const Vec4 planes[6], const float fog[2], bool ghosts,
                    float ghost_alpha);

    void draw_ground(const Mat4& view_proj, const float color[4]);
    void draw_frustum(const Mat4& view_proj, const Vec3 corners[8], const float color[4],
                      int fb_width, int fb_height);

    // ---- cull-only harness ------------------------------------------------
    // Measures the visibility test by itself, with a 16-byte sphere per cube and
    // no drawing at all. Exists so the experiment can be pushed past the 1 GB
    // SSBO / 22M-instance ceiling of the full pipeline.
    bool cull_bench_init(size_t n, bool procedural, bool points_feed, const Vec3& half);
    void cull_bench_upload(const Vec4* spheres, size_t n, size_t first);
    uint32_t cull_bench_cpu(const Vec4* spheres, const Vec4 planes[6], float& ms);
    uint32_t cull_bench_gs(const Vec4 planes[6], float& submit_ms, float& gpu_ms,
                           float& readback_ms);

    void begin_gpu_timer() { timer_.begin(); }
    void end_gpu_timer() { timer_.end(); }
    float gpu_frame_ms() const { return timer_.last_ms(); }
    float gpu_cull_ms() const { return cull_timer_.last_ms(); }
    size_t count() const { return instances_.size(); }

   private:
    FrameStats draw_cpu(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                        const float fog[2], bool need_flags);
    FrameStats draw_gpu(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                        const float fog[2]);
    FrameStats draw_gs(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                       const float fog[2]);
    // uploads `visible_` and issues the ordinary instanced draw (shared by the
    // CPU path and by the GS path once the list comes back from the GPU)
    void draw_visible(const Mat4& view_proj, const Mat4& view, const float fog[2]);
    void draw_ghosts(const Mat4& view_proj, const Mat4& view, const float fog[2], float alpha);
    void poll_readback();
    void bind_fixed_ssbo();
    void allocate(size_t count);
    void ensure_gs_buffers(size_t n);

    GLuint prog_cpu_ = 0, prog_gpu_ = 0, prog_cull_ = 0, prog_ghost_ = 0, prog_line_ = 0,
           prog_gs_ = 0;
    GLuint vao_cpu_ = 0, vao_gpu_ = 0, vao_line_ = 0, vao_ground_ = 0;
    GLuint cube_vbo_ = 0, inst_vbo_ = 0, cpu_vis_vbo_ = 0, vis_idx_ = 0, flag_buf_ = 0,
           indirect_ = 0, line_vbo_ = 0, ground_vbo_ = 0, gs_stamp_ = 0;
    GLuint rb_bufs_[4] = {};
    GLsync rb_fences_[4] = {};

    size_t inst_capacity_ = 0;
    size_t vis_capacity_ = 0;
    std::vector<Instance> instances_;
    std::vector<Instance> visible_;
    std::vector<uint32_t> flags_;

    // uniform locations
    GLint u_cpu_vp_ = -1, u_cpu_view_ = -1, u_cpu_light_ = -1, u_cpu_fog_ = -1;
    GLint u_gpu_vp_ = -1, u_gpu_view_ = -1, u_gpu_light_ = -1, u_gpu_fog_ = -1;
    GLint u_ghost_vp_ = -1, u_ghost_view_ = -1, u_ghost_light_ = -1, u_ghost_fog_ = -1,
          u_ghost_alpha_ = -1;
    GLint u_planes_ = -1, u_total_ = -1, u_line_vp_ = -1, u_line_color_ = -1,
          u_line_offset_ = -1;
    GLint u_gs_vp_ = -1, u_gs_planes_ = -1, u_gs_frame_ = -1;
    GLint u_base_ = -1;
    GLuint max_cull_groups_ = 65535u;  // GL_MAX_COMPUTE_WORK_GROUP_COUNT, x axis

    // GS path: indices downloaded from the GPU each frame
    std::vector<uint32_t> gs_indices_;
    uint32_t gs_frame_ = 0;

    // cull-only harness state
    struct BenchProg {
        GLuint prog = 0;
        GLint planes = -1;
        GLint half = -1;
        GLint frame = -1;
    };
    BenchProg bench_arr_tri_;   // spheres in an SSBO, 36-vertex feed
    BenchProg bench_proc_pts_;  // spheres hashed from the index, 1-vertex feed
    BenchProg bench_proc_tri_;  // spheres hashed from the index, 36-vertex feed
    GLuint bench_spheres_ = 0;
    GLuint bench_query_ = 0;
    bool bench_procedural_ = false;
    bool bench_points_ = true;
    size_t bench_n_ = 0;
    size_t bench_cap_ = 0;
    Vec3 bench_half_{1.0f, 1.0f, 1.0f};
    uint32_t bench_frame_ = 0;
    std::vector<uint32_t> bench_indices_;

    uint32_t last_visible_gpu_ = 0;
    GpuTimer timer_;
    GpuStampTimer cull_timer_;
    bool gs_buffers_ready_ = false;
};
