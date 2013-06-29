#include "renderer.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>

#include "shaders.hpp"

namespace {
constexpr GLint CUBE_VERTS = 36;

double now_ms() {
    using clock = std::chrono::steady_clock;
    static const clock::time_point t0 = clock::now();
    return std::chrono::duration<double, std::milli>(clock::now() - t0).count();
}

GLuint compile_shader(GLenum kind, const char* src, const char* name) {
    GLuint sh = glCreateShader(kind);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1), '\0');
        glGetShaderInfoLog(sh, len, nullptr, log.data());
        std::fprintf(stderr, "shader compile failed (%s):\n%s\n", name, log.data());
        std::exit(1);
    }
    return sh;
}

GLuint make_program(const char* vs, const char* fs, const char* name) {
    GLuint v = compile_shader(GL_VERTEX_SHADER, vs, name);
    GLuint f = compile_shader(GL_FRAGMENT_SHADER, fs, name);
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1), '\0');
        glGetProgramInfoLog(p, len, nullptr, log.data());
        std::fprintf(stderr, "program link failed (%s):\n%s\n", name, log.data());
        std::exit(1);
    }
    glDetachShader(p, v);
    glDetachShader(p, f);
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

GLuint make_compute_program(const char* cs) {
    GLuint c = compile_shader(GL_COMPUTE_SHADER, cs, "cull");
    GLuint p = glCreateProgram();
    glAttachShader(p, c);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1), '\0');
        glGetProgramInfoLog(p, len, nullptr, log.data());
        std::fprintf(stderr, "compute link failed:\n%s\n", log.data());
        std::exit(1);
    }
    glDetachShader(p, c);
    glDeleteShader(c);
    return p;
}

GLuint make_geometry_program(const char* vs, const char* gs, const char* fs, const char* name) {
    GLuint v = compile_shader(GL_VERTEX_SHADER, vs, name);
    GLuint g = compile_shader(GL_GEOMETRY_SHADER, gs, name);
    GLuint f = compile_shader(GL_FRAGMENT_SHADER, fs, name);
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, g);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1), '\0');
        glGetProgramInfoLog(p, len, nullptr, log.data());
        std::fprintf(stderr, "geometry program link failed (%s):\n%s\n", name, log.data());
        std::exit(1);
    }
    glDetachShader(p, v);
    glDetachShader(p, g);
    glDetachShader(p, f);
    glDeleteShader(v);
    glDeleteShader(g);
    glDeleteShader(f);
    return p;
}

std::vector<float> cube_vertices() {
    // (normal, tangent u, tangent v); every face is CCW seen from outside
    const float faces[6][3][3] = {
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},   {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},  {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},  {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
    };
    const float uv[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    std::vector<float> v;
    v.reserve(36 * 6);
    for (int f = 0; f < 6; ++f) {
        const float* n = faces[f][0];
        const float* u = faces[f][1];
        const float* t = faces[f][2];
        float p[4][3];
        for (int k = 0; k < 4; ++k) {
            for (int a = 0; a < 3; ++a) {
                p[k][a] = n[a] + uv[k][0] * u[a] + uv[k][1] * t[a];
            }
        }
        const int idx[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; ++k) {
            v.insert(v.end(), p[idx[k]], p[idx[k]] + 3);
            v.insert(v.end(), n, n + 3);
        }
    }
    return v;
}

void set_cube_uniforms(GLint u_vp, GLint u_view, GLint u_light, GLint u_fog,
                       const Mat4& view_proj, const Mat4& view, const float fog[2]) {
    glUniformMatrix4fv(u_vp, 1, GL_FALSE, view_proj.m);
    glUniformMatrix4fv(u_view, 1, GL_FALSE, view.m);
    Vec3 l = Vec3{0.42f, 0.80f, 0.43f}.normalized();
    glUniform3f(u_light, l.x, l.y, l.z);
    if (u_fog >= 0) glUniform2f(u_fog, fog[0], fog[1]);
}
}  // namespace

// ---------------------------------------------------------------- GpuTimer

bool GpuTimer::init() {
    glGenQueries(SLOTS, q_);
    return q_[0] != 0;
}

void GpuTimer::begin() {
    for (int i = 0; i < SLOTS; ++i) {
        if (issued_[i]) {
            GLuint available = 0;
            glGetQueryObjectuiv(q_[i], GL_QUERY_RESULT_AVAILABLE, &available);
            if (available) {
                GLuint ns = 0;
                glGetQueryObjectuiv(q_[i], GL_QUERY_RESULT, &ns);
                issued_[i] = false;
                if (ns > 0) last_ms_ = static_cast<float>(ns) / 1e6f;
            }
        }
    }
    active_ = -1;
    for (int k = 0; k < SLOTS; ++k) {
        int i = next_;
        next_ = (next_ + 1) % SLOTS;
        if (!issued_[i]) {
            issued_[i] = true;
            active_ = i;
            glBeginQuery(GL_TIME_ELAPSED, q_[i]);
            return;
        }
    }
}

void GpuTimer::end() {
    if (active_ >= 0) {
        glEndQuery(GL_TIME_ELAPSED);
        active_ = -1;
    }
}

// ------------------------------------------------------------ GpuStampTimer

bool GpuStampTimer::init() {
    glGenQueries(SLOTS * 2, &q_[0][0]);
    return q_[0][0] != 0;
}

void GpuStampTimer::begin() {
    for (int i = 0; i < SLOTS; ++i) {
        if (!issued_[i]) continue;
        GLuint a = 0, b = 0;
        glGetQueryObjectuiv(q_[i][0], GL_QUERY_RESULT_AVAILABLE, &a);
        glGetQueryObjectuiv(q_[i][1], GL_QUERY_RESULT_AVAILABLE, &b);
        if (a && b) {
            GLuint64 t0 = 0, t1 = 0;
            glGetQueryObjectui64v(q_[i][0], GL_QUERY_RESULT, &t0);
            glGetQueryObjectui64v(q_[i][1], GL_QUERY_RESULT, &t1);
            issued_[i] = false;
            if (t1 > t0) last_ms_ = static_cast<float>(t1 - t0) / 1e6f;
        }
    }
    active_ = -1;
    for (int k = 0; k < SLOTS; ++k) {
        const int i = next_;
        next_ = (next_ + 1) % SLOTS;
        if (!issued_[i]) {
            glQueryCounter(q_[i][0], GL_TIMESTAMP);
            active_ = i;
            return;
        }
    }
}

void GpuStampTimer::end() {
    if (active_ >= 0) {
        glQueryCounter(q_[active_][1], GL_TIMESTAMP);
        issued_[active_] = true;
        active_ = -1;
    }
}

// ---------------------------------------------------------------- Renderer

bool Renderer::init(std::vector<Instance> instances) {
    prog_cpu_ = make_program(CUBE_VS_CPU, CUBE_FS, "cube-cpu");
    prog_gpu_ = make_program(CUBE_VS_GPU, CUBE_FS, "cube-gpu");
    prog_ghost_ = make_program(GHOST_VS, GHOST_FS, "ghost");
    prog_line_ = make_program(LINE_VS, LINE_FS, "line");
    prog_cull_ = make_compute_program(CULL_CS);
    prog_gs_ = make_geometry_program(GS_PASS_VS, GS_CULL, GS_PASS_FS, "gs-cull");

    u_cpu_vp_ = glGetUniformLocation(prog_cpu_, "uViewProj");
    u_cpu_view_ = glGetUniformLocation(prog_cpu_, "uView");
    u_cpu_light_ = glGetUniformLocation(prog_cpu_, "uLightDir");
    u_cpu_fog_ = glGetUniformLocation(prog_cpu_, "uFog");

    u_gpu_vp_ = glGetUniformLocation(prog_gpu_, "uViewProj");
    u_gpu_view_ = glGetUniformLocation(prog_gpu_, "uView");
    u_gpu_light_ = glGetUniformLocation(prog_gpu_, "uLightDir");
    u_gpu_fog_ = glGetUniformLocation(prog_gpu_, "uFog");

    u_ghost_vp_ = glGetUniformLocation(prog_ghost_, "uViewProj");
    u_ghost_view_ = glGetUniformLocation(prog_ghost_, "uView");
    u_ghost_light_ = glGetUniformLocation(prog_ghost_, "uLightDir");
    u_ghost_fog_ = glGetUniformLocation(prog_ghost_, "uFog");
    u_ghost_alpha_ = glGetUniformLocation(prog_ghost_, "uAlpha");

    u_planes_ = glGetUniformLocation(prog_cull_, "uPlanes");
    u_total_ = glGetUniformLocation(prog_cull_, "uTotal");
    u_base_ = glGetUniformLocation(prog_cull_, "uBase");
    {
        GLint max_groups = 0;
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, 0, &max_groups);
        if (max_groups > 0) max_cull_groups_ = static_cast<GLuint>(max_groups);
        std::printf("cull chunk  : %u groups per dispatch (%u cubes)\n", max_cull_groups_,
                    max_cull_groups_ * 64u);
    }
    u_line_vp_ = glGetUniformLocation(prog_line_, "uViewProj");
    u_line_color_ = glGetUniformLocation(prog_line_, "uColor");
    u_line_offset_ = glGetUniformLocation(prog_line_, "uOffset");
    u_gs_vp_ = glGetUniformLocation(prog_gs_, "uViewProj");
    u_gs_planes_ = glGetUniformLocation(prog_gs_, "uPlanes");
    u_gs_frame_ = glGetUniformLocation(prog_gs_, "uFrame");

    // ---- cube geometry ----
    std::vector<float> cube = cube_vertices();
    glGenBuffers(1, &cube_vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, cube_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(cube.size() * sizeof(float)),
                 cube.data(), GL_STATIC_DRAW);

    // ---- instance buffers with slack for the +/- hotkeys ----
    glGenBuffers(1, &inst_vbo_);
    glGenBuffers(1, &cpu_vis_vbo_);
    glGenBuffers(1, &vis_idx_);
    glGenBuffers(1, &flag_buf_);
    glGenBuffers(1, &indirect_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 16, nullptr, GL_DYNAMIC_DRAW);
    glGenBuffers(1, &gs_stamp_);  // filled in allocate()

    // ---- VAO: CPU path (cube + per-instance attributes) ----
    glGenVertexArrays(1, &vao_cpu_);
    glBindVertexArray(vao_cpu_);
    glBindBuffer(GL_ARRAY_BUFFER, cube_vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(12));

    // ---- VAO: GPU path (cube only) ----
    glGenVertexArrays(1, &vao_gpu_);
    glBindVertexArray(vao_gpu_);
    glBindBuffer(GL_ARRAY_BUFFER, cube_vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(12));

    // ---- VAO: frustum lines ----
    glGenBuffers(1, &line_vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    glBufferData(GL_ARRAY_BUFFER, 1024, nullptr, GL_DYNAMIC_DRAW);
    glGenVertexArrays(1, &vao_line_);
    glBindVertexArray(vao_line_);
    glBindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, reinterpret_cast<void*>(0));

    // ---- ground plane: two huge triangles ----
    {
        const float g = 3000.0f, y = -0.02f;
        const float ground[18] = {-g, y, -g, g, y, -g, g, y, g,
                                  -g, y, -g, g, y, g,  -g, y, g};
        glGenBuffers(1, &ground_vbo_);
        glBindBuffer(GL_ARRAY_BUFFER, ground_vbo_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(ground), ground, GL_STATIC_DRAW);
        glGenVertexArrays(1, &vao_ground_);
        glBindVertexArray(vao_ground_);
        glBindBuffer(GL_ARRAY_BUFFER, ground_vbo_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, reinterpret_cast<void*>(0));
    }
    glBindVertexArray(0);

    // ---- readback ring for the GPU visible count ----
    glGenBuffers(4, rb_bufs_);
    for (int i = 0; i < 4; ++i) {
        glBindBuffer(GL_COPY_WRITE_BUFFER, rb_bufs_[i]);
        glBufferData(GL_COPY_WRITE_BUFFER, 16, nullptr, GL_STREAM_READ);
        rb_fences_[i] = nullptr;
    }
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    timer_.init();
    cull_timer_.init();
    set_instances(std::move(instances));
    return true;
}

void Renderer::shutdown() {
    glDeleteBuffers(1, &cube_vbo_);
    glDeleteBuffers(1, &inst_vbo_);
    glDeleteBuffers(1, &cpu_vis_vbo_);
    glDeleteBuffers(1, &vis_idx_);
    glDeleteBuffers(1, &flag_buf_);
    glDeleteBuffers(1, &indirect_);
    glDeleteBuffers(1, &line_vbo_);
    glDeleteBuffers(1, &ground_vbo_);
    glDeleteBuffers(1, &gs_stamp_);
    glDeleteBuffers(4, rb_bufs_);
    glDeleteVertexArrays(1, &vao_cpu_);
    glDeleteVertexArrays(1, &vao_gpu_);
    glDeleteVertexArrays(1, &vao_line_);
    glDeleteVertexArrays(1, &vao_ground_);
    glDeleteProgram(prog_cpu_);
    glDeleteProgram(prog_gpu_);
    glDeleteProgram(prog_cull_);
    glDeleteProgram(prog_ghost_);
    glDeleteProgram(prog_line_);
    glDeleteProgram(prog_gs_);
}

void Renderer::bind_fixed_ssbo() {
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, indirect_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, vis_idx_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, inst_vbo_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, flag_buf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, gs_stamp_);
}

void Renderer::allocate(size_t cap) {
    glBindBuffer(GL_ARRAY_BUFFER, inst_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(cap * sizeof(Instance)), nullptr,
                 GL_DYNAMIC_DRAW);
    // The compacted copy starts small and grows on demand: duplicating the whole
    // instance buffer up front would cost another 48 B per cube for nothing, which
    // at twenty million cubes is a gigabyte.
    const size_t vis_cap = 4096;
    glBindBuffer(GL_ARRAY_BUFFER, cpu_vis_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vis_cap * sizeof(Instance)), nullptr,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, vis_idx_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(cap * 4), nullptr,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, flag_buf_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(cap * 4), nullptr,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    // GS-only buffers (claim stamps, downloaded index list) are created on the
    // first GS frame; the other two modes never allocate or touch them.
    gs_buffers_ready_ = false;
    gs_indices_.clear();
    gs_frame_ = 0;

    inst_capacity_ = cap;
    vis_capacity_ = vis_cap;
    flags_.assign(cap, 0u);
    bind_fixed_ssbo();
}

void Renderer::ensure_gs_buffers(size_t n) {
    if (gs_buffers_ready_ && gs_indices_.size() >= n) return;
    const size_t cap = n + n / 8 + 1024;
    std::vector<uint32_t> zeros(cap, 0u);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, gs_stamp_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(cap * 4), zeros.data(),
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    gs_indices_.assign(cap, 0u);
    gs_frame_ = 0;  // stamps are zeroed, so the frame counter restarts with them
    gs_buffers_ready_ = true;
    bind_fixed_ssbo();
}

void Renderer::set_instances(std::vector<Instance> instances) {
    instances_ = std::move(instances);
    // slack for the +/- hotkeys, but not a full duplicate: at twenty million
    // cubes doubling the instance buffer would waste a gigabyte
    size_t cap = instances_.size() + 65536;
    if (cap < 4096) cap = 4096;
    if (cap > 22000000) cap = 22000000;
    allocate(cap);

    glBindBuffer(GL_ARRAY_BUFFER, inst_vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(instances_.size() * sizeof(Instance)),
                    instances_.data());

    // instance attributes live in the CPU VAO and point at the visible buffer
    glBindVertexArray(vao_cpu_);
    glBindBuffer(GL_ARRAY_BUFFER, cpu_vis_vbo_);
    for (GLuint loc = 2; loc <= 4; ++loc) {
        glEnableVertexAttribArray(loc);
        glVertexAttribPointer(loc, 4, GL_FLOAT, GL_FALSE, sizeof(Instance),
                              reinterpret_cast<void*>((loc - 2) * 16));
        glVertexAttribDivisor(loc, 1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    visible_.clear();
}

void Renderer::append_instances(const std::vector<Instance>& extra) {
    if (extra.empty()) return;
    size_t start = instances_.size();
    if (start + extra.size() > inst_capacity_) {
        std::vector<Instance> all = instances_;
        all.insert(all.end(), extra.begin(), extra.end());
        set_instances(std::move(all));
        return;
    }
    glBindBuffer(GL_ARRAY_BUFFER, inst_vbo_);
    glBufferSubData(GL_ARRAY_BUFFER,
                    static_cast<GLintptr>(start * sizeof(Instance)),
                    static_cast<GLsizeiptr>(extra.size() * sizeof(Instance)), extra.data());
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    instances_.insert(instances_.end(), extra.begin(), extra.end());
}

void Renderer::truncate_instances(size_t n) {
    if (n < instances_.size()) {
        instances_.resize(n);
        visible_.clear();
    }
}

FrameStats Renderer::draw(CullMode mode, const Mat4& view_proj, const Mat4& view,
                          const Vec4 planes[6], const float fog[2], bool ghosts,
                          float ghost_alpha) {
    FrameStats stats;
    switch (mode) {
        case CullMode::Cpu:
            stats = draw_cpu(view_proj, view, planes, fog, ghosts);
            break;
        case CullMode::Gpu:
            stats = draw_gpu(view_proj, view, planes, fog);
            break;
        case CullMode::Gs:
            stats = draw_gs(view_proj, view, planes, fog);
            break;
    }
    if (ghosts) draw_ghosts(view_proj, view, fog, ghost_alpha);
    stats.total = static_cast<uint32_t>(instances_.size());
    stats.ghosts = stats.total - stats.visible;
    return stats;
}

FrameStats Renderer::draw_cpu(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                              const float fog[2], bool need_flags) {
    FrameStats st;
    double t0 = now_ms();

    visible_.clear();
    const size_t n = instances_.size();
    if (need_flags && flags_.size() < n) flags_.resize(n, 0u);
    if (need_flags) {
        for (size_t i = 0; i < n; ++i) {
            const Instance& inst = instances_[i];
            Vec3 c{inst.pos_radius[0], inst.pos_radius[1], inst.pos_radius[2]};
            bool vis = sphere_inside(planes, c, inst.pos_radius[3]);
            flags_[i] = vis ? 1u : 0u;
            if (vis) visible_.push_back(inst);
        }
    } else {
        for (size_t i = 0; i < n; ++i) {
            const Instance& inst = instances_[i];
            Vec3 c{inst.pos_radius[0], inst.pos_radius[1], inst.pos_radius[2]};
            if (sphere_inside(planes, c, inst.pos_radius[3])) visible_.push_back(inst);
        }
    }
    const size_t vis = visible_.size();
    st.cull_ms = static_cast<float>(now_ms() - t0);
    t0 = now_ms();

    if (need_flags) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, flag_buf_);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, static_cast<GLsizeiptr>(n * 4),
                        flags_.data());
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }

    draw_visible(view_proj, view, fog);

    st.upload_ms = static_cast<float>(now_ms() - t0);
    st.visible = static_cast<uint32_t>(vis);
    st.total = static_cast<uint32_t>(n);
    st.gpu_count_is_exact = true;
    return st;
}

// Uploads the compacted list already sitting in `visible_` and issues the plain
// instanced draw. The CPU path fills that list itself; the GS path fills it from
// the indices it downloaded back from the GPU.
void Renderer::draw_visible(const Mat4& view_proj, const Mat4& view, const float fog[2]) {
    const size_t vis = visible_.size();

    glBindBuffer(GL_ARRAY_BUFFER, cpu_vis_vbo_);
    if (vis > vis_capacity_) {
        size_t cap = 1024;
        while (cap < vis) cap *= 2;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(cap * sizeof(Instance)), nullptr,
                     GL_DYNAMIC_DRAW);
        vis_capacity_ = cap;
    }
    if (vis > 0) {
        glBufferSubData(GL_ARRAY_BUFFER, 0,
                        static_cast<GLsizeiptr>(vis * sizeof(Instance)), visible_.data());
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glUseProgram(prog_cpu_);
    set_cube_uniforms(u_cpu_vp_, u_cpu_view_, u_cpu_light_, u_cpu_fog_, view_proj, view, fog);
    glBindVertexArray(vao_cpu_);
    if (vis > 0) glDrawArraysInstanced(GL_TRIANGLES, 0, CUBE_VERTS, static_cast<GLsizei>(vis));
    glBindVertexArray(0);
}

// Research path: the visibility test runs in a geometry shader (one invocation
// per triangle, i.e. 12 per cube, because a GS cannot see the whole cube), the
// surviving indices land in an SSBO, then they are downloaded to the CPU and
// drawn through the ordinary CPU path. Everything the GPU saved on culling is
// paid back as a pipeline flush plus a download.
FrameStats Renderer::draw_gs(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                             const float fog[2]) {
    FrameStats st;
    const uint32_t total = static_cast<uint32_t>(instances_.size());
    st.total = total;
    if (total == 0) {
        visible_.clear();
        return st;
    }
    ensure_gs_buffers(total);

    float plane_data[24];
    for (int i = 0; i < 6; ++i) {
        plane_data[i * 4 + 0] = planes[i].x;
        plane_data[i * 4 + 1] = planes[i].y;
        plane_data[i * 4 + 2] = planes[i].z;
        plane_data[i * 4 + 3] = planes[i].w;
    }

    double t0 = now_ms();
    const uint32_t args[4] = {static_cast<uint32_t>(CUBE_VERTS), 0u, 0u, 0u};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, args);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    bind_fixed_ssbo();

    glUseProgram(prog_gs_);
    glUniformMatrix4fv(u_gs_vp_, 1, GL_FALSE, view_proj.m);
    glUniform4fv(u_gs_planes_, 6, plane_data);
    glUniform1ui(u_gs_frame_, ++gs_frame_);

    // Rasterization is off: the GS emits nothing, it only fills buffers.
    glEnable(GL_RASTERIZER_DISCARD);
    glBindVertexArray(vao_gpu_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, CUBE_VERTS, static_cast<GLsizei>(total));
    glBindVertexArray(0);
    glDisable(GL_RASTERIZER_DISCARD);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
    st.cull_ms = static_cast<float>(now_ms() - t0);

    // Blocking download of the compacted list. This is the cost the CPU path
    // does not have: waiting for the GPU to finish, then copying the list back.
    t0 = now_ms();
    uint32_t out_args[4] = {};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, out_args);
    uint32_t vis = out_args[1];
    if (vis > total) vis = total;
    if (vis > gs_indices_.size()) gs_indices_.resize(vis);
    if (vis > 0) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, vis_idx_);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, static_cast<GLsizeiptr>(vis) * 4,
                           gs_indices_.data());
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    st.readback_ms = static_cast<float>(now_ms() - t0);

    // Gather the instances by index and draw them the standard way.
    t0 = now_ms();
    visible_.clear();
    visible_.reserve(vis);
    for (uint32_t k = 0; k < vis; ++k) visible_.push_back(instances_[gs_indices_[k]]);
    draw_visible(view_proj, view, fog);
    st.upload_ms = static_cast<float>(now_ms() - t0);

    st.visible = vis;
    st.gpu_count_is_exact = true;
    return st;
}

FrameStats Renderer::draw_gpu(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                              const float fog[2]) {
    poll_readback();
    FrameStats st;
    const uint32_t total = static_cast<uint32_t>(instances_.size());

    float plane_data[24];
    for (int i = 0; i < 6; ++i) {
        plane_data[i * 4 + 0] = planes[i].x;
        plane_data[i * 4 + 1] = planes[i].y;
        plane_data[i * 4 + 2] = planes[i].z;
        plane_data[i * 4 + 3] = planes[i].w;
    }

    // reset indirect args: 36 verts, 0 instances, no offsets
    const uint32_t args[4] = {static_cast<uint32_t>(CUBE_VERTS), 0u, 0u, 0u};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, args);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    bind_fixed_ssbo();

    glUseProgram(prog_cull_);
    glUniform4fv(u_planes_, 6, plane_data);
    glUniform1ui(u_total_, total);

    // One dispatch may not exceed GL_MAX_COMPUTE_WORK_GROUP_COUNT per dimension
    // (65535 on most drivers, i.e. ~4.19M cubes at 64 threads per group), so big
    // clouds are dispatched in chunks with a base offset. Without this the
    // dispatch is rejected with GL_INVALID_OPERATION and nothing is culled.
    const uint32_t per_dispatch = max_cull_groups_ * 64u;
    cull_timer_.begin();
    for (uint32_t base = 0; base < total; base += per_dispatch) {
        const uint32_t left = total - base;
        const uint32_t n = (left < per_dispatch) ? left : per_dispatch;
        glUniform1ui(u_base_, base);
        glDispatchCompute((n + 63u) / 64u, 1, 1);
    }
    cull_timer_.end();
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_COMMAND_BARRIER_BIT |
                    GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    glUseProgram(prog_gpu_);
    set_cube_uniforms(u_gpu_vp_, u_gpu_view_, u_gpu_light_, u_gpu_fog_, view_proj, view, fog);
    glBindVertexArray(vao_gpu_);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirect_);
    glDrawArraysIndirect(GL_TRIANGLES, nullptr);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindVertexArray(0);

    // deferred, non-stalling readback of the resulting instance count
    for (int i = 0; i < 4; ++i) {
        if (rb_fences_[i] == nullptr) {
            glBindBuffer(GL_COPY_READ_BUFFER, indirect_);
            glBindBuffer(GL_COPY_WRITE_BUFFER, rb_bufs_[i]);
            glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 16);
            glBindBuffer(GL_COPY_READ_BUFFER, 0);
            glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
            rb_fences_[i] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            break;
        }
    }

    st.visible = last_visible_gpu_;
    st.total = total;
    st.gpu_count_is_exact = false;
    st.gpu_cull_ms = cull_timer_.last_ms();
    return st;
}

void Renderer::poll_readback() {
    for (int i = 0; i < 4; ++i) {
        if (rb_fences_[i] == nullptr) continue;
        GLenum status = glClientWaitSync(rb_fences_[i], 0, 0);
        if (status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED) {
            uint32_t args[4] = {};
            glBindBuffer(GL_COPY_READ_BUFFER, rb_bufs_[i]);
            glGetBufferSubData(GL_COPY_READ_BUFFER, 0, 16, args);
            glBindBuffer(GL_COPY_READ_BUFFER, 0);
            last_visible_gpu_ = args[1];
            glDeleteSync(rb_fences_[i]);
            rb_fences_[i] = nullptr;
        }
    }
}

void Renderer::draw_ghosts(const Mat4& view_proj, const Mat4& view, const float fog[2],
                           float alpha) {
    const size_t total = instances_.size();
    if (total == 0) return;

    glUseProgram(prog_ghost_);
    glUniformMatrix4fv(u_ghost_vp_, 1, GL_FALSE, view_proj.m);
    glUniformMatrix4fv(u_ghost_view_, 1, GL_FALSE, view.m);
    Vec3 l = Vec3{0.42f, 0.80f, 0.43f}.normalized();
    glUniform3f(u_ghost_light_, l.x, l.y, l.z);
    glUniform2f(u_ghost_fog_, fog[0], fog[1]);
    glUniform1f(u_ghost_alpha_, alpha);

    glBindVertexArray(vao_gpu_);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDrawArraysInstanced(GL_TRIANGLES, 0, CUBE_VERTS, static_cast<GLsizei>(total));
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

void Renderer::draw_ground(const Mat4& view_proj, const float color[4]) {
    glUseProgram(prog_line_);
    glUniformMatrix4fv(u_line_vp_, 1, GL_FALSE, view_proj.m);
    glUniform4f(u_line_color_, color[0], color[1], color[2], color[3]);
    glDisable(GL_CULL_FACE);  // single full-screen plane: draw both sides
    glBindVertexArray(vao_ground_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    glEnable(GL_CULL_FACE);
}

void Renderer::draw_frustum(const Mat4& view_proj, const Vec3 corners[8],
                            const float color[4], int fb_width, int fb_height) {
    static const int edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                     {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    float verts[12 * 6 + 4 * 6 + 3 * 6];
    int o = 0;
    for (auto& e : edges) {
        verts[o++] = corners[e[0]].x; verts[o++] = corners[e[0]].y; verts[o++] = corners[e[0]].z;
        verts[o++] = corners[e[1]].x; verts[o++] = corners[e[1]].y; verts[o++] = corners[e[1]].z;
    }
    const int body = o / 3;
    static const int near_edges[4][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}};
    for (auto& e : near_edges) {
        verts[o++] = corners[e[0]].x; verts[o++] = corners[e[0]].y; verts[o++] = corners[e[0]].z;
        verts[o++] = corners[e[1]].x; verts[o++] = corners[e[1]].y; verts[o++] = corners[e[1]].z;
    }
    const int near_count = o / 3 - body;
    // apex cross at the centre of the near plane
    Vec3 apex{(corners[0].x + corners[1].x + corners[2].x + corners[3].x) * 0.25f,
              (corners[0].y + corners[1].y + corners[2].y + corners[3].y) * 0.25f,
              (corners[0].z + corners[1].z + corners[2].z + corners[3].z) * 0.25f};
    const float M = 4.0f;
    for (int axis = 0; axis < 3; ++axis) {
        for (int s = 0; s < 2; ++s) {
            Vec3 p = apex;
            float d = (s == 0) ? -M : M;
            if (axis == 0) p.x += d;
            if (axis == 1) p.y += d;
            if (axis == 2) p.z += d;
            verts[o++] = p.x; verts[o++] = p.y; verts[o++] = p.z;
        }
    }

    glBindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(o * sizeof(float)), verts);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glUseProgram(prog_line_);
    glUniformMatrix4fv(u_line_vp_, 1, GL_FALSE, view_proj.m);
    glBindVertexArray(vao_line_);
    glDisable(GL_DEPTH_TEST);

    // Fat lines: draw the whole set several times with a 1px NDC nudge. Core
    // profile only guarantees line width 1, and Intel ignores glLineWidth.
    const float px = 1.2f;
    const float dx = px * 2.0f / static_cast<float>(fb_width > 0 ? fb_width : 1);
    const float dy = px * 2.0f / static_cast<float>(fb_height > 0 ? fb_height : 1);
    const float taps[9][2] = {{0, 0},        {-dx, 0},       {dx, 0},
                              {0, -dy},      {0, dy},        {-dx, -dy},
                              {dx, -dy},     {-dx, dy},      {dx, dy}};
    for (auto& t : taps) {
        glUniform2f(u_line_offset_, t[0], t[1]);
        glUniform4f(u_line_color_, color[0], color[1], color[2], color[3]);
        glDrawArrays(GL_LINES, 0, body);
        glUniform4f(u_line_color_, 1.0f, 0.92f, 0.35f, 1.0f);
        glDrawArrays(GL_LINES, body, near_count);
        glDrawArrays(GL_LINES, body + near_count, 6);
    }

    glUniform2f(u_line_offset_, 0.0f, 0.0f);
    glEnable(GL_DEPTH_TEST);
    glBindVertexArray(0);
}

// ---------------------------------------------------------- cull-only harness
// Measures the visibility test on its own: no drawing, no scene, nothing but the
// six-plane test and the collection of indices.
//
// Two data sources: a stored 16-byte sphere per cube in an SSBO, or the sphere
// hashed from the cube index in the shader (no per-cube memory at all, which is
// what makes 500M cubes possible).
// Two feeds: one geometry-shader invocation per cube (a point) or twelve (a
// 36-vertex cube, which is what the real pipeline pays).

bool Renderer::cull_bench_init(size_t n, bool procedural, bool points_feed, const Vec3& half) {
    bench_n_ = n;
    bench_procedural_ = procedural;
    bench_points_ = points_feed;
    bench_half_ = half;
    bench_frame_ = 0;

    // About 23 % of the cloud survives the frustum, so a quarter plus slack is
    // plenty and keeps 500M cubes' worth of indices under the 1 GB block limit.
    bench_cap_ = n / 4 + (1u << 20);
    bench_indices_.assign(bench_cap_, 0u);

    if (bench_arr_tri_.prog == 0) {
        bench_arr_tri_.prog =
            make_geometry_program(CULLONLY_VS, CULLONLY_GS, GS_PASS_FS, "cull-arr-tri");
        bench_arr_tri_.planes = glGetUniformLocation(bench_arr_tri_.prog, "uPlanes");
        bench_arr_tri_.frame = glGetUniformLocation(bench_arr_tri_.prog, "uFrame");
    }
    if (bench_proc_pts_.prog == 0) {
        bench_proc_pts_.prog =
            make_geometry_program(PROC_POINTS_VS, PROC_POINTS_GS, GS_PASS_FS, "cull-proc-pts");
        bench_proc_pts_.planes = glGetUniformLocation(bench_proc_pts_.prog, "uPlanes");
        bench_proc_pts_.half = glGetUniformLocation(bench_proc_pts_.prog, "uHalfExtent");
    }
    if (bench_proc_tri_.prog == 0) {
        bench_proc_tri_.prog =
            make_geometry_program(PROC_TRI_VS, PROC_TRI_GS, GS_PASS_FS, "cull-proc-tri");
        bench_proc_tri_.planes = glGetUniformLocation(bench_proc_tri_.prog, "uPlanes");
        bench_proc_tri_.half = glGetUniformLocation(bench_proc_tri_.prog, "uHalfExtent");
        bench_proc_tri_.frame = glGetUniformLocation(bench_proc_tri_.prog, "uFrame");
    }
    if (bench_query_ == 0) glGenQueries(1, &bench_query_);

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, vis_idx_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(bench_cap_ * 4), nullptr,
                 GL_DYNAMIC_DRAW);

    if (!procedural) {
        if (bench_spheres_ == 0) glGenBuffers(1, &bench_spheres_);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, bench_spheres_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(n * sizeof(Vec4)),
                     nullptr, GL_DYNAMIC_DRAW);
    }
    if (!points_feed) {
        std::vector<uint32_t> zeros(n, 0u);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, gs_stamp_);
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(n * 4), zeros.data(),
                     GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, indirect_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, vis_idx_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, bench_spheres_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, gs_stamp_);
    return true;
}

void Renderer::cull_bench_upload(const Vec4* spheres, size_t n, size_t first) {
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, bench_spheres_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, static_cast<GLintptr>(first * sizeof(Vec4)),
                    static_cast<GLsizeiptr>(n * sizeof(Vec4)), spheres);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

uint32_t Renderer::cull_bench_cpu(const Vec4* spheres, const Vec4 planes[6], float& ms) {
    const double t0 = now_ms();
    uint32_t cnt = 0;
    if (bench_procedural_) {
        for (size_t i = 0; i < bench_n_; ++i) {
            const Vec4 s = procedural_sphere(i, bench_half_.x, bench_half_.y, bench_half_.z);
            if (sphere_inside(planes, Vec3{s.x, s.y, s.z}, s.w)) {
                if (cnt < bench_cap_) bench_indices_[cnt] = static_cast<uint32_t>(i);
                ++cnt;
            }
        }
    } else {
        for (size_t i = 0; i < bench_n_; ++i) {
            const Vec4& s = spheres[i];
            if (sphere_inside(planes, Vec3{s.x, s.y, s.z}, s.w)) {
                if (cnt < bench_cap_) bench_indices_[cnt] = static_cast<uint32_t>(i);
                ++cnt;
            }
        }
    }
    ms = static_cast<float>(now_ms() - t0);
    return cnt;
}

uint32_t Renderer::cull_bench_gs(const Vec4 planes[6], float& submit_ms, float& gpu_ms,
                                 float& readback_ms) {
    float plane_data[24];
    for (int i = 0; i < 6; ++i) {
        plane_data[i * 4 + 0] = planes[i].x;
        plane_data[i * 4 + 1] = planes[i].y;
        plane_data[i * 4 + 2] = planes[i].z;
        plane_data[i * 4 + 3] = planes[i].w;
    }

    const BenchProg* bp = bench_procedural_
                              ? (bench_points_ ? &bench_proc_pts_ : &bench_proc_tri_)
                              : &bench_arr_tri_;

    const uint32_t args[4] = {static_cast<uint32_t>(CUBE_VERTS), 0u, 0u, 0u};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, args);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    const double t0 = now_ms();
    glUseProgram(bp->prog);
    glUniform4fv(bp->planes, 6, plane_data);
    if (bp->half >= 0) glUniform3f(bp->half, bench_half_.x, bench_half_.y, bench_half_.z);
    if (bp->frame >= 0) glUniform1ui(bp->frame, ++bench_frame_);

    glBeginQuery(GL_TIME_ELAPSED, bench_query_);
    glEnable(GL_RASTERIZER_DISCARD);
    glBindVertexArray(vao_gpu_);
    if (bench_points_) {
        glDrawArraysInstanced(GL_POINTS, 0, 1, static_cast<GLsizei>(bench_n_));
    } else {
        glDrawArraysInstanced(GL_TRIANGLES, 0, CUBE_VERTS, static_cast<GLsizei>(bench_n_));
    }
    glBindVertexArray(0);
    glDisable(GL_RASTERIZER_DISCARD);
    glEndQuery(GL_TIME_ELAPSED);
    submit_ms = static_cast<float>(now_ms() - t0);

    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);

    // Blocking on purpose: this is exactly the stall the real GS path pays, and
    // reading the counter first keeps the copy time out of the GPU figure.
    GLuint64 ns = 0;
    glGetQueryObjectui64v(bench_query_, GL_QUERY_RESULT, &ns);
    gpu_ms = static_cast<float>(ns) / 1e6f;

    const double t1 = now_ms();
    uint32_t out[4] = {};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, out);
    uint32_t vis = out[1];
    if (vis > bench_cap_) vis = static_cast<uint32_t>(bench_cap_);
    if (vis > 0) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, vis_idx_);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, static_cast<GLsizeiptr>(vis) * 4,
                           bench_indices_.data());
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    readback_ms = static_cast<float>(now_ms() - t1);
    return vis;
}
