#include "text.hpp"

#include <cstring>

#include "font8x8.hpp"
#include "shaders.hpp"

namespace {
constexpr int FIRST = 32;
constexpr int LAST = 126;
constexpr int COLS = 16;
constexpr int ATLAS = COLS * 8;  // 128
constexpr float ADVANCE = 8.0f;
}  // namespace

void TextBatch::clear() {
    verts.clear();
    segs.clear();
}

float TextBatch::width(const char* text, float scale) {
    return static_cast<float>(std::strlen(text)) * (ADVANCE + 1.0f) * scale;
}

float TextBatch::add(const char* text, float x, float y, float scale, const float color[4]) {
    if (text == nullptr || *text == '\0') return x;
    const int vert_start = static_cast<int>(verts.size() / 4);
    float pen = x;

    for (const char* p = text; *p; ++p) {
        unsigned char code = static_cast<unsigned char>(*p);
        if (code < FIRST || code > LAST) {
            pen += (ADVANCE + 1.0f) * scale;
            continue;
        }
        const int idx = code - FIRST;
        const float col = static_cast<float>(idx % COLS);
        const float row = static_cast<float>(idx / COLS);
        const float du = 8.0f / static_cast<float>(ATLAS);
        const float u0 = col * du, v0 = row * du, u1 = u0 + du, v1 = v0 + du;
        const float w = 8.0f * scale, h = 8.0f * scale;
        const float x0 = pen, y0 = y, x1 = pen + w, y1 = y + h;

        const float quad[6][4] = {
            {x0, y0, u0, v0}, {x1, y0, u1, v0}, {x1, y1, u1, v1},
            {x0, y0, u0, v0}, {x1, y1, u1, v1}, {x0, y1, u0, v1},
        };
        for (auto& v : quad) verts.insert(verts.end(), v, v + 4);
        pen += (ADVANCE + 1.0f) * scale;
    }

    const int count = static_cast<int>(verts.size() / 4) - vert_start;
    if (count > 0) {
        if (!segs.empty() && std::memcmp(segs.back().color, color, 4 * sizeof(float)) == 0) {
            segs.back().count += count;
        } else {
            Seg s;
            s.first = vert_start;
            s.count = count;
            std::memcpy(s.color, color, sizeof(s.color));
            segs.push_back(s);
        }
    }
    return pen;
}

bool TextRenderer::init() {
    prog_ = glCreateProgram();
    {
        GLuint v = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(v, 1, &TEXT_VS, nullptr);
        glCompileShader(v);
        GLuint f = glCreateShader(GL_FRAGMENT_SHADER);
        glShaderSource(f, 1, &TEXT_FS, nullptr);
        glCompileShader(f);
        glAttachShader(prog_, v);
        glAttachShader(prog_, f);
        glLinkProgram(prog_);
        GLint ok = 0;
        glGetProgramiv(prog_, GL_LINK_STATUS, &ok);
        if (!ok) return false;
        glDeleteShader(v);
        glDeleteShader(f);
    }
    u_proj_ = glGetUniformLocation(prog_, "uProj");
    u_tex_ = glGetUniformLocation(prog_, "uTex");
    u_color_ = glGetUniformLocation(prog_, "uColor");

    // ---- glyph atlas ----
    static unsigned char pixels[ATLAS * ATLAS];
    std::memset(pixels, 0, sizeof(pixels));
    for (int code = FIRST; code <= LAST; ++code) {
        const unsigned char* glyph = FONT8X8[code - FIRST];
        const int gx = ((code - FIRST) % COLS) * 8;
        const int gy = ((code - FIRST) / COLS) * 8;
        for (int row = 0; row < 8; ++row) {
            for (int col = 0; col < 8; ++col) {
                if (glyph[row] & (1u << col)) {
                    pixels[(gy + row) * ATLAS + (gx + col)] = 255;
                }
            }
        }
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, ATLAS, ATLAS, 0, GL_RED, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    capacity_floats_ = 4096;
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity_floats_ * sizeof(float)),
                 nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, reinterpret_cast<void*>(8));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void TextRenderer::draw(const TextBatch& batch, float width, float height) {
    if (batch.segs.empty()) return;

    glUseProgram(prog_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    if (batch.verts.size() > capacity_floats_) {
        capacity_floats_ = batch.verts.size() * 2;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity_floats_ * sizeof(float)),
                     nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(batch.verts.size() * sizeof(float)),
                    batch.verts.data());

    // pixel-space ortho: origin top-left, y down
    const float proj[16] = {2.0f / width, 0, 0, 0, 0, -2.0f / height, 0, 0,
                            0, 0, -1, 0, -1, 1, 0, 1};
    glUniformMatrix4fv(u_proj_, 1, GL_FALSE, proj);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glUniform1i(u_tex_, 0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);  // screen-space quads, winding is arbitrary
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    for (const auto& seg : batch.segs) {
        glUniform4f(u_color_, seg.color[0], seg.color[1], seg.color[2], seg.color[3]);
        glDrawArrays(GL_TRIANGLES, seg.first, seg.count);
    }

    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
