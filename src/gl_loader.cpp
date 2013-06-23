#include "gl_loader.hpp"

#include <cstdio>
#include <cstring>

#define GL_DEFINE(ret, name, args) PFN_gl##name gl##name = nullptr;
GL_FN_LIST(GL_DEFINE)
#undef GL_DEFINE

PFN_wglCreateContextAttribsARB wglCreateContextAttribsARB_ptr = nullptr;

namespace {
HMODULE g_opengl32 = nullptr;

void* resolve(const char* name) {
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    // wglGetProcAddress only returns 2.0+ functions; the 1.1 ones live in the DLL
    if (p == nullptr || p == reinterpret_cast<void*>(1) ||
        p == reinterpret_cast<void*>(2) || p == reinterpret_cast<void*>(3) ||
        p == reinterpret_cast<void*>(-1)) {
        if (g_opengl32 == nullptr) {
            g_opengl32 = GetModuleHandleA("opengl32.dll");
        }
        p = g_opengl32 ? reinterpret_cast<void*>(
                             GetProcAddress(g_opengl32, name))
                       : nullptr;
    }
    return p;
}
}  // namespace

bool gl_load_functions() {
    int missing = 0;
#define GL_LOAD(ret, name, args)                                             \
    gl##name = reinterpret_cast<PFN_gl##name>(resolve("gl" #name));           \
    if (gl##name == nullptr) {                                                \
        std::fprintf(stderr, "[gl] missing entry point: gl%s\n", #name);      \
        ++missing;                                                            \
    }
    GL_FN_LIST(GL_LOAD)
#undef GL_LOAD

    wglCreateContextAttribsARB_ptr = reinterpret_cast<PFN_wglCreateContextAttribsARB>(
        resolve("wglCreateContextAttribsARB"));
    if (wglCreateContextAttribsARB_ptr == nullptr) {
        std::fprintf(stderr, "[gl] missing wglCreateContextAttribsARB\n");
        ++missing;
    }
    return missing == 0;
}

const char* gl_error_string(GLenum err) {
    switch (err) {
        case 0x0500: return "GL_INVALID_ENUM";
        case 0x0501: return "GL_INVALID_VALUE";
        case 0x0502: return "GL_INVALID_OPERATION";
        case 0x0505: return "GL_OUT_OF_MEMORY";
        case 0x0506: return "GL_INVALID_FRAMEBUFFER_OPERATION";
        default: return "GL_NO_ERROR";
    }
}
