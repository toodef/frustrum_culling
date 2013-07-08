#pragma once

#include <vector>

#include "gl_loader.hpp"

struct TextBatch {
    struct Seg {
        int first=0;
      int count = 0;
        float color[4] = {1, 1, 1, 1};
    };
    std::vector<float> verts;  
    std::vector<Seg> segs;

    void clear();
    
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
