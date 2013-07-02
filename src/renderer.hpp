#pragma once

#include <cstdint>
#include <vector>

#include "camera.hpp"
#include "gl_loader.hpp"
#include "scene.hpp"

enum class CullMode { Cpu, Gpu, Mask };

inline const char* cull_mode_label(CullMode m) {
    switch (m) {
        case CullMode::Cpu: return "CPU";
        case CullMode::Gpu: return "GPU";
        case CullMode::Mask: return "MSK";
    }
    return "?";
}

inline CullMode next_cull_mode(CullMode m) {
    switch (m) {
        case CullMode::Cpu: return CullMode::Gpu;
        case CullMode::Gpu: return CullMode::Mask;
        case CullMode::Mask: return CullMode::Cpu;
    }
    return CullMode::Cpu;
}

struct FrameStats {
    float cull_ms = 0.0f;      // test only: CPU loop, or the dispatch submission
    float upload_ms = 0.0f;    // CPU path: compacted upload + draw; mask: expand + gather
    float readback_ms = 0.0f;  // mask mode: blocking download of the bitmask
    float gpu_cull_ms = 0.0f;  // GPU path: the compute dispatch measured on the GPU
    uint32_t visible = 0;
    uint32_t ghosts = 0;
    uint32_t total = 0;
    bool gpu_count_is_exact = true;
};

// Results of one mask-harness frame (see Renderer::mask_bench_*).
struct MaskBenchStats {
    uint32_t visible = 0;
    double cpu_ms = 0.0;       // CPU: AABB test + mask write
    double submit_ms = 0.0;    // CPU: dispatch submission
    double gpu_ms = 0.0;       // GPU: mask kernel
    double readback_ms = 0.0;  // mask download to RAM
    double expand_ms = 0.0;    // mask -> index list on the CPU
    double upload_ms = 0.0;    // boxes pushed to the GPU (array source only)
    uint32_t mask_diff = 0;    // bits where the GPU mask disagrees with the CPU mask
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

    // ---- mask harness ------------------------------------------------------
    // One bit per cube. The CPU computes the same mask with the same AABB test, so
    // the two are comparable bit for bit; nothing is drawn here.
    bool mask_bench_init(size_t n, bool procedural, const Vec3& half);
    MaskBenchStats mask_bench_cpu(const Vec4 planes[6]);
    MaskBenchStats mask_bench_gpu(const Vec4 planes[6]);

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
    FrameStats draw_mask(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                         const float fog[2]);
    // uploads `visible_` and issues the ordinary instanced draw
    void draw_visible(const Mat4& view_proj, const Mat4& view, const float fog[2]);
    void draw_ghosts(const Mat4& view_proj, const Mat4& view, const float fog[2], float alpha);
    void poll_readback();
    void bind_fixed_ssbo();
    void allocate(size_t count);
    void ensure_bench_buffers(size_t n);

    // dispatch the mask kernel over [0, n) in chunks
    void dispatch_mask(const Vec4 planes[6], size_t n, uint32_t base_offset, bool procedural);
    // bits -> compact index list, returns the number of set bits
    uint32_t expand_mask(const uint32_t* words, size_t n, std::vector<uint32_t>& out) const;

    GLuint prog_cpu_ = 0, prog_gpu_ = 0, prog_cull_ = 0, prog_ghost_ = 0, prog_line_ = 0,
           prog_mask_ = 0;
    GLuint vao_cpu_ = 0, vao_gpu_ = 0, vao_line_ = 0, vao_ground_ = 0;
    GLuint cube_vbo_ = 0, inst_vbo_ = 0, cpu_vis_vbo_ = 0, vis_idx_ = 0, flag_buf_ = 0,
           indirect_ = 0, line_vbo_ = 0, ground_vbo_ = 0, mask_buf_ = 0;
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
    GLint u_base_ = -1;
    GLint u_mask_planes_ = -1, u_mask_total_ = -1, u_mask_base_ = -1, u_mask_proc_ = -1,
          u_mask_half_ = -1;
    GLuint max_cull_groups_ = 65535u;  // GL_MAX_COMPUTE_WORK_GROUP_COUNT, x axis

    // mask state
    size_t mask_words_ = 0;
    std::vector<uint32_t> mask_cpu_;    // CPU reference mask
    std::vector<uint32_t> mask_gpu_;    // downloaded mask
    std::vector<uint32_t> idx_buffer_;  // mask -> indices
    GLuint bench_query_ = 0;
    GLuint bench_boxes_ = 0;  // 48-byte Instance records for the array source
    std::vector<Instance> bench_instances_;
    bool bench_procedural_ = false;
    size_t bench_n_ = 0;
    Vec3 bench_half_{1.0f, 1.0f, 1.0f};

    uint32_t last_visible_gpu_ = 0;
    GpuTimer timer_;
    GpuStampTimer cull_timer_;
};
