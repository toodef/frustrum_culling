#pragma once

#include <vector>

#include "gl_loader.hpp"

// Batched bitmap text: 8x8 glyphs in a 128x128 R8 atlas, one quad per character,
// one draw call per colour run.
struct TextBatch {
    struct Seg {
        int first = 0;
        int count = 0;
        float color[4] = {1, 1, 1, 1};
    };
    std::vector<float> verts;  // x, y, u, v
    std::vector<Seg> segs;

    void clear();
    // returns the pen x after the string
    float add(const char* text, float x, float y, float scale, const float color[4]);
    static float width(const char* text, float scale);
};

class TextRenderer {
   public:
    bool init();
    void draw(const TextBatch& batch, float width, float height);

   private:
    GLuint prog_ = 0, vao_ = 0, vbo_ = 0, tex_ = 0;
    GLint u_proj_ = -1, u_tex_ = -1, u_color_ = -1;
    size_t capacity_floats_ = 0;
};
