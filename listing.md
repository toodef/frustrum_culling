CMakeLists.txt:
cmake_minimum_required(VERSION 3.20)
project(frustrum_culling_cpp CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/W3)
else()
  add_compile_options(-Wall -Wextra -O2 -Wno-cast-function-type)
endif()

add_executable(frustrum_culling_cpp
  src/main.cpp
  src/app.cpp
  src/renderer.cpp
  src/scene.cpp
  src/text.cpp
  src/png.cpp
  src/gl_loader.cpp
  src/shaders.cpp
  src/selftest.cpp
)

# opengl32 gives wglGetProcAddress + the GL 1.1 entry points; everything newer
# is resolved at runtime by our own loader.
target_link_libraries(frustrum_culling_cpp opengl32 gdi32 user32)

build.bat:
@echo off
setlocal
cd /d "%~dp0"
if not exist build (
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
)
cmake --build build || exit /b 1
echo.
echo built: build\frustrum_culling_cpp.exe

src/main.cpp:
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <windows.h>

#include "app.hpp"
#include "gl_loader.hpp"

int run_selftest();

#define WGL_DRAW_TO_WINDOW_ARB 0x2001
#define WGL_SUPPORT_OPENGL_ARB 0x2010
#define WGL_DOUBLE_BUFFER_ARB 0x2011
#define WGL_ACCELERATION_ARB 0x2003
#define WGL_FULL_ACCELERATION_ARB 0x2027
#define WGL_COLOR_BITS_ARB 0x2014
#define WGL_DEPTH_BITS_ARB 0x2022
#define WGL_SAMPLE_BUFFERS_ARB 0x2041
#define WGL_SAMPLES_ARB 0x2042
#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

namespace {

App* g_app = nullptr;
bool g_looking = false;
bool g_quit = false;

typedef BOOL(APIENTRY* PFN_wglSwapIntervalEXT)(int);
typedef HGLRC(APIENTRY* PFN_wglCreateContextAttribsARB)(HDC, HGLRC, const int*);  
typedef BOOL(APIENTRY* PFN_wglChoosePixelFormatARB)(HDC, const int*, const FLOAT*, UINT, int*,
                                                    UINT*);

PFN_wglSwapIntervalEXT g_swap_interval = nullptr;

double now_seconds() { 
    using clock = std::chrono::steady_clock; static const clock::time_point t0 = clock::now();
    return std::chrono::duration<double>(clock::now() - t0).count();
}

void print_usage() {
    std::printf(
        "frustrum_culling_cpp - OpenGL frustum culling demo (CPU vs GPU), C++ port\n"
        "\n"
        "USAGE:\n"
        "    frustrum_culling_cpp [OPTIONS]\n"
        "\n"
        "OPTIONS:\n"
        "    --count N          number of cubes (default 500000; the cloud grows with it)\n"
        "    --mode cpu|gpu|mask start path: CPU loop, compute shader, GPU mask + readback\n"
        "    --vsync            enable vsync (default off, so the FPS counter is uncapped)\n"
        "    --size WxH         window size (default 1280x720)\n"
        "    --frames N         render N frames and exit (benchmark mode)\n"
        "    --shot PATH        write a PNG screenshot in the middle of the run\n"
        "    --frustum          start already in frustum-edit mode (camera frozen)\n"
        "    --no-ghosts        start with the ghost pass disabled\n"
        "    --msaa N           MSAA sample count: 0 (default), 2, 4, 8\n"
        "    --cull-offset D,X  debug: frustum yawed D degrees and pushed X units\n"
        "    --selftest         run the CPU-side frustum/scene checks and exit\n"
        "    --cull-only        measure the mask alone (no drawing, one bit per cube) and\n"
        "                       print a MASKBENCH line; --proc removes the upload\n"
        "    -h, --help         show this help\n"
        "\n"
        "KEYS:\n"
        "    WASD / SPACE / CTRL   fly (SHIFT = boost)\n"
        "    LMB drag              look around\n"
        "    M                     switch culling: CPU -> compute shader -> GPU mask\n"
        "    F                     freeze camera, fly the drawn frustum; again = step in\n"
        "    G                     ghost pass (culled cubes at alpha 0.2)\n"
        "    V                     vsync on/off\n"
        "    + / -                 cube count +/- 1000, auto-repeats while held\n"
        "    [ / ]                 halve / double the cube count\n"
        "    ESC                   quit\n");
}

void parse_args(int argc, char** argv, Args& args) {
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help") {
            print_usage();
            std::exit(0);
        } else if (a == "--count" && i + 1 < argc) {
              args.count = static_cast<size_t>(std::atoll(argv[++i]));
        } else if (a == "--mode" && i + 1 < argc) {
            const char* m = argv[++i];
            if (std::strcmp(m, "gpu") == 0) {
                args.mode = CullMode::Gpu;
            } else if (std::strcmp(m, "mask") == 0) {
                 args.mode = CullMode::Mask;
            } else {
                args.mode = CullMode::Cpu;
            }
        } else if (a == "--vsync") {
            args.vsync = true;
        } else if (a == "--frames" && i + 1 < argc) {
            args.frames = std::atol(argv[++i]);
        } else if (a == "--shot" && i + 1 < argc) {
            args.shot = argv[++i];
        } else if (a == "--frustum") {
              args.frustum_edit = true;
        } else if (a == "--no-ghosts") {
            args.ghosts = false;
        } else if (a == "--msaa" && i + 1 < argc) {
          args.msaa = std::atoi(argv[++i]);
            if (args.msaa > 8) args.msaa = 8;
        } else if (a == "--selftest") {
            args.selftest = true;
        } else if (a == "--cull-only") {
            args.cull_only = true;
        } else if (a == "--proc") {
             args.proc = true;
        } else if (a == "--cull-offset" && i + 1 < argc) {
            float deg = 0.0f, dist = 0.0f;
            if (std::sscanf(argv[++i], "%f,%f", &deg, &dist) == 2) {
                args.have_cull_offset = true;
                args.cull_offset_deg = deg;
                args.cull_offset_dist = dist;
                 args.frustum_edit = true;
            }
        } else if (a == "--size" && i + 1 < argc) {
            int w = 0, h = 0;
            if (std::sscanf(argv[++i], "%dx%d", &w, &h) == 2) {
                args.width=w;
                args.height=h;
             }
        } else {
            std::fprintf(stderr, "ignoring unknown argument: %s\n", a.c_str());
         }
    }
      if (args.count < 1000) args.count = 1000;
    
    
    const size_t max_count = args.cull_only ? 500000000 : 20000000;
    if (args.count > max_count) args.count = max_count;
    if (!args.shot.empty() && args.frames < 0) args.frames = 160;
}

int vk_to_key_index(WPARAM vk) {
    switch (vk) {
        case 'W': return 0;
        case 'A': return 1;
        case 'S': return 2;
        case 'D': return 3;
        case VK_SPACE: return 4;
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return 5;
          case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return 6;
        case 'M': return 7;
        case 'F': return 8;
        case 'G': return 9;
        case 'V': return 10;
        case VK_OEM_PLUS: case VK_ADD: return 11;
        case VK_OEM_MINUS: case VK_SUBTRACT: return 12;
          case VK_OEM_4: return 13;  
        case VK_OEM_6: return 14;  
        case VK_ESCAPE: return 15;
        default: return -1;
    }
}

void set_looking(HWND hwnd, bool on) {  
    if (g_looking == on) return;
   g_looking = on;
    if (on) {
        ShowCursor(FALSE);
        RECT r;
        GetClientRect(hwnd, &r);
        POINT tl{r.left, r.top}, br{r.right, r.bottom};
         ClientToScreen(hwnd, &tl);
        ClientToScreen(hwnd, &br);
      RECT clip{tl.x, tl.y, br.x, br.y}; ClipCursor(&clip);
    } else {
        ClipCursor(nullptr); ShowCursor(TRUE);
    }
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CLOSE:
            g_quit=true;
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            if (g_app && wparam != SIZE_MINIMIZED) {
                g_app->resize(LOWORD(lparam), HIWORD(lparam));
            }
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
          const int idx = vk_to_key_index(wparam);
            if (idx == 15)
            {
                g_quit = true; 
            } else if (idx >= 0 && g_app) {
                g_app->key_down(static_cast<Key>(idx));
            }
           return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP: {
            const int idx = vk_to_key_index(wparam);
            if (idx >= 0 && idx != 15 && g_app) g_app->key_up(static_cast<Key>(idx));
            return 0;
        }
        case WM_LBUTTONDOWN:
            set_looking(hwnd, true);
          SetCapture(hwnd);
            return 0;
        case WM_LBUTTONUP:
            set_looking(hwnd, false);
            ReleaseCapture();
            return 0;
        case WM_INPUT: {
              UINT size = 0; 
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam),RID_INPUT, nullptr, &size,
                            sizeof(RAWINPUTHEADER));
              if (size == 0 || size > sizeof(RAWINPUT)) return 0;
            RAWINPUT raw;
            UINT got = sizeof(raw);
           if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &raw, &got,
                                sizeof(RAWINPUTHEADER)) == sizeof(raw)) {
                if (raw.header.dwType == RIM_TYPEMOUSE && g_looking && g_app) {
                    g_app->mouse_look(static_cast<float>(raw.data.mouse.lLastX),
                                      static_cast<float>(raw.data.mouse.lLastY));
                  }
            }
          return 0;
        }
       case WM_KILLFOCUS: 
           set_looking(hwnd, false);
            return 0;
        default:
            return DefWindowProc(hwnd, msg, wparam, lparam);
    }
}

struct Probe {
    HWND hwnd=nullptr;
    HDC dc = nullptr;
    HGLRC rc = nullptr;
    PFN_wglCreateContextAttribsARB create_ctx = nullptr;
  PFN_wglChoosePixelFormatARB choose_format = nullptr;
};

Probe make_probe(HINSTANCE inst) { 
    Probe p;
    WNDCLASSA wc{};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = inst;
    wc.lpszClassName = "fc_probe";
      RegisterClassA(&wc);
    p.hwnd = CreateWindowA("fc_probe", "probe", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr,
                           nullptr, inst, nullptr);
    if (!p.hwnd) return p;
    p.dc = GetDC(p.hwnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits=32;
    pfd.cDepthBits = 24;
    const int fmt = ChoosePixelFormat(p.dc, &pfd);
    if (fmt == 0) return p;
    if (!SetPixelFormat(p.dc, fmt, &pfd)) return p;
    p.rc = wglCreateContext(p.dc);
      if (!p.rc) return p;
    if (!wglMakeCurrent(p.dc, p.rc)) return p;

    p.create_ctx = reinterpret_cast<PFN_wglCreateContextAttribsARB>(
        wglGetProcAddress("wglCreateContextAttribsARB"));
    p.choose_format = reinterpret_cast<PFN_wglChoosePixelFormatARB>(
        wglGetProcAddress("wglChoosePixelFormatARB"));
    g_swap_interval = reinterpret_cast<PFN_wglSwapIntervalEXT>( 
        wglGetProcAddress("wglSwapIntervalEXT"));
    return p;
}

void free_probe(Probe& p) {
    if (p.rc) {
        wglMakeCurrent(nullptr, nullptr);
       wglDeleteContext(p.rc);
    }
    if (p.dc) ReleaseDC(p.hwnd, p.dc);
    if (p.hwnd) DestroyWindow(p.hwnd);
}

}  

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  
    Args args;
    parse_args(argc, argv, args);
    if (args.selftest) return run_selftest();

    HINSTANCE inst = GetModuleHandleA(nullptr);

    
    Probe probe = make_probe(inst);
    if (!probe.rc || !probe.create_ctx) {
        std::fprintf(stderr, "failed to create a probe GL context\n");
        return 1;
   }
  int pixel_format = 0;
    if (probe.choose_format != nullptr) {
        int attribs[32];
        int n = 0;
        attribs[n++] = WGL_DRAW_TO_WINDOW_ARB, attribs[n++] = GL_TRUE; 
        attribs[n++] = WGL_SUPPORT_OPENGL_ARB, attribs[n++] = GL_TRUE;
        attribs[n++] = WGL_DOUBLE_BUFFER_ARB,attribs[n++] = GL_TRUE;
        attribs[n++] = WGL_ACCELERATION_ARB, attribs[n++] = WGL_FULL_ACCELERATION_ARB;
        attribs[n++] = WGL_COLOR_BITS_ARB, attribs[n++] = 32;
        attribs[n++] = WGL_DEPTH_BITS_ARB, attribs[n++] = 24;
        if (args.msaa > 0) {
          attribs[n++] = WGL_SAMPLE_BUFFERS_ARB, attribs[n++] = 1;
            attribs[n++] = WGL_SAMPLES_ARB, attribs[n++] = args.msaa; 
        }
        attribs[n++] = 0;
        UINT formats = 0;
        if (!probe.choose_format(probe.dc, attribs, nullptr, 1, &pixel_format, &formats) ||
            formats == 0) {
            pixel_format = 0;
       }
      }
    PFN_wglCreateContextAttribsARB create_ctx = probe.create_ctx;
   free_probe(probe);

    
    WNDCLASSA wc{}; wc.style = CS_OWNDC;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "frustrum_culling";
    RegisterClassA(&wc);

    RECT rect{0, 0, args.width, args.height};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowA("frustrum_culling", "C++ / OpenGL | Frustum culling: CPU vs GPU",
                              WS_OVERLAPPEDWINDOW,CW_USEDEFAULT, CW_USEDEFAULT,
                              rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                              inst,nullptr);
    if (!hwnd) {
        std::fprintf(stderr, "failed to create window\n");
        return 1;
    }

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
      rid.usUsage = 0x02; 
    rid.dwFlags = 0;
    rid.hwndTarget = hwnd;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));

    HDC dc = GetDC(hwnd);
    if (pixel_format == 0) {
       PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
      pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
         pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;  
        pixel_format = ChoosePixelFormat(dc, &pfd);
    }
    PIXELFORMATDESCRIPTOR chosen{};
    DescribePixelFormat(dc, pixel_format, sizeof(chosen), &chosen);
    if (!SetPixelFormat(dc, pixel_format, &chosen)) {
        std::fprintf(stderr, "SetPixelFormat failed\n");
        return 1;
    }

     
    HGLRC glrc = nullptr;  
    const int versions[3][2] = {{4,6}, {4, 5}, {4, 3}};
    for (auto& v : versions) {
        const int ctx_attribs[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, v[0],
                                   WGL_CONTEXT_MINOR_VERSION_ARB, v[1],
                                   WGL_CONTEXT_PROFILE_MASK_ARB,
                                   WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
        glrc = create_ctx(dc, nullptr, ctx_attribs);
        if (glrc) break;
        std::fprintf(stderr, "OpenGL %d.%d core unavailable, trying lower\n", v[0], v[1]);
    }
    if (!glrc) {
        std::fprintf(stderr, "no OpenGL 4.3+ core context available\n");
        return 1;
    }
    if (!wglMakeCurrent(dc,glrc)) {
        std::fprintf(stderr, "wglMakeCurrent failed\n");
        return 1;
    }
     
    if (!gl_load_functions()) {
        std::fprintf(stderr, "GL entry points not available\n");
        return 1;
    }
  if (g_swap_interval) {
        g_swap_interval(args.vsync ? 1 : 0);
      g_set_vsync = [](bool on) { g_swap_interval(on ? 1 : 0); };
    }

    std::printf("GL_VERSION  : %s\n", glGetString(GL_VERSION));
    std::printf("GL_RENDERER : %s\n", glGetString(GL_RENDERER));
    std::printf("GLSL        : %s\n", glGetString(GL_SHADING_LANGUAGE_VERSION));
    std::printf("msaa        : %d\n", args.msaa);
    {
          GLint ssbo_max = 0, wg_count = 0, wg_size = 0;
        glGetIntegerv(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &ssbo_max);
        glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, 0, &wg_count);
      glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE, 0, &wg_size);
        std::printf("ssbo max    : %.1f MB   compute groups: %d   local size: %d\n",
                    static_cast<double>(ssbo_max) / (1024.0 * 1024.0), wg_count, wg_size);
    }
    std::fflush(stdout);

    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
   glFrontFace(GL_CCW);
    if (args.msaa > 0) glEnable(GL_MULTISAMPLE);
    glClearColor(0.035f, 0.045f, 0.070f, 1.0f);

    App app(args); g_app = &app;
      if (args.cull_only) {
        if (!app.init_cull_bench()) {
            std::fprintf(stderr, "cull bench init failed\n");
            return 1;
        } 
        app.run_cull_bench(args.frames > 0 ? static_cast<int>(args.frames) : 30);
        app.shutdown();
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(glrc);
        ReleaseDC(hwnd,dc);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!app.init(args.width, args.height)) {
        std::fprintf(stderr, "app init failed\n");
        return 1;
    }
    {
        const GLenum err = glGetError();
        if (err != 0) std::fprintf(stderr, "[gl] error after init: %s\n", gl_error_string(err));
      }

    ShowWindow(hwnd, SW_SHOW); UpdateWindow(hwnd);

    const long shot_frame = args.frames > 0 ? args.frames / 2 : 120;
    bool shot_done = false; double last = now_seconds();

    while (!g_quit && !app.should_exit()) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) g_quit = true; 
            TranslateMessage(&msg);
           DispatchMessage(&msg); 
        }
        if (g_quit) break;

        const double now = now_seconds();
        const double dt = now - last;
        last = now; 

        app.frame(dt);
        if (!args.shot.empty() && !shot_done && app.frame_index() >= shot_frame) {
            app.save_screenshot(args.shot.c_str());
              shot_done = true;
        }
        SwapBuffers(dc);

        if (args.frames > 0 && app.frame_index() % 60 == 0) {
            std::printf("frame %5ld  fps %6.1f  mode %s  visible %u / %u\n", app.frame_index(),
                         static_cast<double>(app.fps()),cull_mode_label(app.mode()),
                        app.stats().visible, app.stats().total); std::fflush(stdout);
        }
        if (args.frames > 0 && app.frame_index() >= args.frames) break;
    }

    if (args.frames > 0) {
        const long n = app.bench_frames();
        if (n > 0)
        {
            std::printf(
                "BENCH culling=%s cubes=%zu frames=%ld avg_fps=%.1f avg_ms=%.2f "
                "cpu_cull=%.3f gpu_cull=%.3f upload=%.3f readback=%.3f visible=%u\n",
                cull_mode_label(app.mode()), app.cube_count(), n,
                 static_cast<double>(n) / app.bench_time(),
                1000.0 * app.bench_time() / static_cast<double>(n), app.avg_cpu_cull(),
                app.avg_gpu_cull(), app.avg_upload(), app.avg_readback(), app.stats().visible);  
        }
    }

    g_app = nullptr; 
    g_looking = false;
    ClipCursor(nullptr);
    ShowCursor(TRUE);
    app.shutdown();
    wglMakeCurrent(nullptr,nullptr);
    wglDeleteContext(glrc);
    ReleaseDC(hwnd, dc);
    DestroyWindow(hwnd);
    return 0;
}

src/app.hpp:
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
    long frames = -1;           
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
    bool cull_only = false;    
  bool proc = false;       
};

extern void (*g_set_vsync)(bool enabled);

class App {
   public:
    explicit App(const Args& args);

    bool init(int fb_width, int fb_height);
    
    bool init_cull_bench();
    void run_cull_bench(int frames); void shutdown();
     void resize(int fb_width, int fb_height);

    void key_down(Key k);
  void key_up(Key k);
    void mouse_look(float dx,float dy); 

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
    float ghost_alpha_ = 0.2f; float move_speed_ = 24.0f;

    uint32_t held_ = 0;    
    int fb_width_ = 1280;
    int fb_height_ = 720;

  long frame_index_ = 0;
    double fps_accum_ = 0.0;
    int fps_frames_ = 0;
    float fps_value_=0.0f;
    float fps_ms_ = 0.0f;
    float cpu_frame_ms_ = 0.0f;

    double bench_time_ = 0.0;
   long bench_frames_ = 0;
    double bench_cull_sum_ = 0.0;
    double bench_gpu_cull_sum_ = 0.0;
    double bench_upload_sum_ = 0.0; 
    double bench_readback_sum_ = 0.0;

    double count_repeat_at_ = 0.0;  
    bool count_repeating_ = false;

   size_t cloud_count_ = 0;
    float half_width_ = 1.0f, half_height_ = 1.0f, half_depth_ = 1.0f;
    bool have_cloud_ = false;

    FrameStats stats_; };

src/app.cpp:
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

double now_seconds()
{
      using clock = std::chrono::steady_clock;
    static const clock::time_point t0 = clock::now();
   return std::chrono::duration<double>(clock::now() - t0).count();
}

void hud_line(TextBatch& b, const char* text, float x, float y, float scale,
              const float color[4]) {
    const float shadow[4] = {0.0f, 0.0f, 0.0f, 0.55f};
    b.add(text,x + 1.5f, y + 1.5f, scale, shadow);
    b.add(text, x, y, scale, color); 
}

uint32_t bit(Key k) { return 1u << static_cast<uint32_t>(k); }
}  

App::App(const Args& args) : args_(args),mode_(args.mode), ghosts_(args.ghosts), vsync_(args.vsync) {}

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
    cull_camera_.aspect = camera_.aspect; place_camera(half_width_, half_height_, half_depth_);

    if (args_.frustum_edit) {
        frustum_edit_ = true;
        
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

void App::run_cull_bench(int frames) {
    const size_t n = args_.count;
    if (frames < 2) frames = 2;  

    float hw = 1.0f, hh = 1.0f, hd = 1.0f;
    scene_extent(n,hw, hh, hd);
    const bool procedural = args_.proc;

    const double gen0 = now_seconds();
    if (!renderer_.mask_bench_init(n,procedural, Vec3{hw, hh, hd})) {
        std::fprintf(stderr, "mask bench init failed\n");
        return; 
    }
    const double gen_ms = (now_seconds() - gen0) * 1000.0;

    Vec4 planes[6];
    camera_.frustum_planes(planes);

    
   
    MaskBenchStats ref = renderer_.mask_bench_cpu(planes);

      MaskBenchStats acc; 
    for (int f = 0; f < frames; ++f)
    {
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
    if (mode_ == CullMode::Cpu)
    {
        std::printf(
            "MASKBENCH mode=CPU cubes=%zu data=%s frames=%d mask_ms=%.3f visible=%u "
            "bytes=%zu gen_ms=%.0f\n",
            n, procedural ? "proc" : "array", frames - 1, ref.cpu_ms, ref.visible,
            (n + 7) / 8, gen_ms);
    } else {
      const double up = acc.upload_ms / k,sub = acc.submit_ms / k, gpu = acc.gpu_ms / k;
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

void App::place_camera(float half_width,float half_height, float half_depth) {
    const float dist = half_depth * 1.5f + half_width * 0.25f;
    const float eye_y = half_height * 0.5f;
    camera_.pos = Vec3{0.0f, eye_y, dist};
    camera_.yaw = 0.0f;
    camera_.pitch = -std::atan(eye_y / dist);
    camera_.z_near = 0.5f;
    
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
    Scene scene = scene_generate(count); const double ms = (now_seconds() - t0) * 1000.0;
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
        cull_camera_ = camera_; frustum_edit_ = true;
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
        args_.count=static_cast<size_t>(target);
        rebuild_scene(args_.count);
        return;
    }

    if (static_cast<size_t>(target) > args_.count) {
        std::vector<Instance> extra;
        extra.reserve(static_cast<size_t>(target) - args_.count);
        for (size_t i = args_.count; i < static_cast<size_t>(target); ++i) { 
            extra.push_back(scene_cube_at(i,half_width_, half_height_, half_depth_));
        }
        renderer_.append_instances(extra);
    } else {
        renderer_.truncate_instances(static_cast<size_t>(target));
    }
    args_.count=static_cast<size_t>(target);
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
    if (!first) return;   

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
            bump_count(-1000,true);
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
            args_.count=n;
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
    
    
    const double dt = (dt_in > 0.1) ? 0.1 : dt_in;
    const double frame_start = now_seconds();

    fps_accum_ += dt_in;
   ++fps_frames_;
    if (frame_index_ > 30) {
        bench_time_ += dt_in; ++bench_frames_;
    }
  if (fps_accum_ >= 0.2 || fps_frames_ >= 30) {
        fps_value_ = static_cast<float>(fps_frames_ / fps_accum_);
        fps_ms_ = static_cast<float>(1000.0 * fps_accum_ / fps_frames_);
        fps_accum_ = 0.0;
        fps_frames_ = 0;
    }

   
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
        cull_camera_.fly(f,r, u, static_cast<float>(dt), speed);
    } else {
        camera_.fly(f, r, u, static_cast<float>(dt), speed);
        cull_camera_ = camera_;
    }

    camera_.aspect = static_cast<float>(fb_width_) / static_cast<float>(fb_height_);
   cull_camera_.aspect = camera_.aspect;

    Vec4 planes[6];
    cull_camera_.frustum_planes(planes);
    const Mat4 view_proj = camera_.view_proj(); const Mat4 view = camera_.view();
    const float fog[2] = {camera_.z_far * 0.30f, camera_.z_far * 0.95f}; 

    glViewport(0, 0, fb_width_, fb_height_);
    glClearColor(0.035f, 0.045f, 0.070f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    renderer_.begin_gpu_timer();
      const float ground[4] = {0.055f, 0.065f, 0.095f, 1.0f}; renderer_.draw_ground(view_proj, ground);
    stats_ = renderer_.draw(mode_, view_proj, view, planes, fog, ghosts_, ghost_alpha_);
    if (frame_index_ > 30) {
        bench_cull_sum_ += stats_.cull_ms;
        bench_gpu_cull_sum_ += (mode_ == CullMode::Gpu) ? stats_.gpu_cull_ms : 0.0f;
        bench_upload_sum_ += stats_.upload_ms;
        bench_readback_sum_ += stats_.readback_ms;
    }

    if (frustum_edit_) {
        Vec3 corners[8]; cull_camera_.frustum_corners(corners);
        const float magenta[4]={1.0f, 0.35f, 0.90f, 1.0f};
        renderer_.draw_frustum(view_proj, corners, magenta, fb_width_, fb_height_); 
    }

    draw_hud(); text_.draw(hud_, static_cast<float>(fb_width_), static_cast<float>(fb_height_));
    renderer_.end_gpu_timer();

    
   
    const float cpu_ms=static_cast<float>((now_seconds()-frame_start) * 1000.0);
     cpu_frame_ms_ = (cpu_frame_ms_ <= 0.0f) ? cpu_ms : cpu_frame_ms_ * 0.9f + cpu_ms * 0.1f;
}

void App::draw_hud() {
    const float white[4] = {0.93f, 0.96f, 1.0f, 1.0f};
    const float dim[4] = {0.55f, 0.60f, 0.70f, 1.0f}; float mode_color[4] = {1.0f, 0.72f, 0.30f, 1.0f};
    if (mode_ == CullMode::Gpu) {
      mode_color[0] = 0.40f; mode_color[1] = 1.0f; mode_color[2] = 0.62f;
    } else if (mode_ == CullMode::Mask) {
        mode_color[0] = 1.0f; mode_color[1] = 0.45f; mode_color[2] = 0.45f;
    }

    const float s = 2.0f;
    const float line_h = 20.0f;
    float y=14.0f;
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
                 s,magenta);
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
     glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0, fb_width_, fb_height_, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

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

src/renderer.hpp:
#pragma once

#include <cstdint>
#include <vector>

#include "camera.hpp"
#include "gl_loader.hpp"
#include "scene.hpp"

enum class CullMode { Cpu,Gpu, Mask };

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
    float cull_ms = 0.0f;      
  float upload_ms = 0.0f;    
    float readback_ms = 0.0f;  
    float gpu_cull_ms=0.0f;  
    uint32_t visible = 0;
    uint32_t ghosts = 0;
    uint32_t total = 0;
    bool gpu_count_is_exact = true;
};

struct MaskBenchStats {
    uint32_t visible = 0;
    double cpu_ms = 0.0;       
      double submit_ms = 0.0;    
    double gpu_ms = 0.0;       
    double readback_ms = 0.0;  
    double expand_ms = 0.0;    
    double upload_ms = 0.0;    
    uint32_t mask_diff = 0;    
};

class GpuTimer {
   public:
  static constexpr int SLOTS = 8;
    bool init();
    void begin();
   void end();
    float last_ms() const { return last_ms_; }

   private:
    GLuint q_[SLOTS] = {};
    bool issued_[SLOTS] = {}; int next_ = 0;
    int active_ = -1;
    float last_ms_ = 0.0f;
};

class GpuStampTimer {
   public:
    static constexpr int SLOTS = 8;
    bool init();
    void begin();
    void end();
    float last_ms() const { return last_ms_; }

   private:
    GLuint q_[SLOTS][2] = {};
    bool issued_[SLOTS]={};
    int next_ = 0;
    int active_ = -1;
    float last_ms_ = 0.0f;
};

class Renderer {
   public:
    bool init(std::vector<Instance> instances);
    void shutdown();

    
      void set_instances(std::vector<Instance> instances);
    
    void append_instances(const std::vector<Instance>& extra);
    
    void truncate_instances(size_t n);

   FrameStats draw(CullMode mode, const Mat4& view_proj, const Mat4& view,
                    const Vec4 planes[6], const float fog[2], bool ghosts,
                    float ghost_alpha);

    void draw_ground(const Mat4& view_proj,const float color[4]);
      void draw_frustum(const Mat4& view_proj, const Vec3 corners[8], const float color[4],
                      int fb_width, int fb_height);

  
    
    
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
      
    void draw_visible(const Mat4& view_proj, const Mat4& view, const float fog[2]);
    void draw_ghosts(const Mat4& view_proj, const Mat4& view, const float fog[2], float alpha);
    void poll_readback();
    void bind_fixed_ssbo();
    void allocate(size_t count);
  void ensure_bench_buffers(size_t n);

    
    void dispatch_mask(const Vec4 planes[6], size_t n, uint32_t base_offset, bool procedural);
    
    uint32_t expand_mask(const uint32_t* words, size_t n, std::vector<uint32_t>& out) const;

  GLuint prog_cpu_ = 0,prog_gpu_ = 0, prog_cull_ = 0, prog_ghost_ = 0, prog_line_ = 0,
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

    
    GLint u_cpu_vp_ = -1, u_cpu_view_ = -1, u_cpu_light_ = -1, u_cpu_fog_ = -1;
    GLint u_gpu_vp_ = -1,u_gpu_view_ = -1, u_gpu_light_ = -1, u_gpu_fog_ = -1;
    GLint u_ghost_vp_ = -1, u_ghost_view_ = -1, u_ghost_light_ = -1, u_ghost_fog_ = -1,
          u_ghost_alpha_ = -1;
    GLint u_planes_ = -1, u_total_ = -1, u_line_vp_ = -1, u_line_color_ = -1,
         u_line_offset_ = -1;
    GLint u_base_ = -1;
    GLint u_mask_planes_ = -1,u_mask_total_ = -1, u_mask_base_ = -1, u_mask_proc_ = -1,
          u_mask_half_ = -1;
    GLuint max_cull_groups_ = 65535u;  

  
    size_t mask_words_ = 0;
    std::vector<uint32_t> mask_cpu_;    
    std::vector<uint32_t> mask_gpu_;    
    std::vector<uint32_t> idx_buffer_;  
    GLuint bench_query_ = 0;
    GLuint bench_boxes_ = 0;   
  std::vector<Instance> bench_instances_;
    bool bench_procedural_ = false;
    size_t bench_n_ = 0;
    Vec3 bench_half_{1.0f, 1.0f, 1.0f};

    uint32_t last_visible_gpu_ = 0; GpuTimer timer_;
    GpuStampTimer cull_timer_;
};  

src/renderer.cpp:
#include "renderer.hpp"

#include <algorithm>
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
    GLint ok = 0; glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);  
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1), '\0');
       glGetShaderInfoLog(sh,len, nullptr, log.data());
        std::fprintf(stderr, "shader compile failed (%s):\n%s\n", name, log.data());
        std::exit(1);
    }
  return sh;
}

GLuint make_program(const char* vs, const char* fs, const char* name) {
  GLuint v=compile_shader(GL_VERTEX_SHADER, vs, name);
    GLuint f = compile_shader(GL_FRAGMENT_SHADER,fs, name);
     GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
     glGetProgramiv(p,GL_LINK_STATUS, &ok);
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
        GLint len=0; glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(len > 1 ? len : 1), '\0');
        glGetProgramInfoLog(p, len, nullptr, log.data());
        std::fprintf(stderr, "compute link failed:\n%s\n", log.data());
        std::exit(1);
    }
     glDetachShader(p, c);
    glDeleteShader(c);
    return p;
}

std::vector<float> cube_vertices() {
    
    const float faces[6][3][3] = {
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},   {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
      {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},  {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
       {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},  {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
    };
    const float uv[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  std::vector<float> v; 
    v.reserve(36 * 6);
    for (int f = 0; f < 6; ++f) {
        const float* n = faces[f][0]; const float* u = faces[f][1];
        const float* t = faces[f][2];
        float p[4][3];
        for (int k = 0; k < 4; ++k) {
            for (int a=0; a < 3; ++a) {
                p[k][a] = n[a] + uv[k][0] * u[a] + uv[k][1] * t[a];
            }
        }
        const int idx[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; ++k) {
            v.insert(v.end(), p[idx[k]], p[idx[k]] + 3); 
              v.insert(v.end(), n, n+3);
        }
     }
    return v;
}

void set_cube_uniforms(GLint u_vp, GLint u_view, GLint u_light, GLint u_fog,
                       const Mat4& view_proj, const Mat4& view, const float fog[2])
                       {
     glUniformMatrix4fv(u_vp,1, GL_FALSE, view_proj.m);
    glUniformMatrix4fv(u_view, 1, GL_FALSE, view.m);
   Vec3 l = Vec3{0.42f, 0.80f, 0.43f}.normalized();
   glUniform3f(u_light, l.x, l.y, l.z);
  if (u_fog >= 0) glUniform2f(u_fog, fog[0], fog[1]);
}
}  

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

bool GpuStampTimer::init() {
    glGenQueries(SLOTS * 2, &q_[0][0]);
    return q_[0][0] != 0;
}

void GpuStampTimer::begin() {
    for (int i = 0; i < SLOTS; ++i) {
        if (!issued_[i]) continue;
        GLuint a = 0, b = 0;
       glGetQueryObjectuiv(q_[i][0], GL_QUERY_RESULT_AVAILABLE, &a);
        glGetQueryObjectuiv(q_[i][1],GL_QUERY_RESULT_AVAILABLE, &b);
        if (a && b)
        {
            GLuint64 t0 = 0, t1 = 0;
            glGetQueryObjectui64v(q_[i][0], GL_QUERY_RESULT, &t0);
            glGetQueryObjectui64v(q_[i][1], GL_QUERY_RESULT, &t1);
            issued_[i] = false;
            if (t1 > t0) last_ms_ = static_cast<float>(t1 - t0) / 1e6f;
        }
    }
    active_=-1;
      for (int k = 0; k < SLOTS; ++k) {
        const int i=next_;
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

bool Renderer::init(std::vector<Instance> instances) {
    prog_cpu_ = make_program(CUBE_VS_CPU, CUBE_FS, "cube-cpu");
    prog_gpu_ = make_program(CUBE_VS_GPU, CUBE_FS, "cube-gpu");
    prog_ghost_ = make_program(GHOST_VS, GHOST_FS, "ghost");
    prog_line_ = make_program(LINE_VS, LINE_FS, "line");
    prog_cull_ = make_compute_program(CULL_CS);
    prog_mask_ = make_compute_program(MASK_CS);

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
        if (max_groups > 0) max_cull_groups_=static_cast<GLuint>(max_groups);
        std::printf("cull chunk  : %u groups per dispatch (%u cubes)\n", max_cull_groups_,
                    max_cull_groups_ * 64u);
    }
    u_line_vp_ = glGetUniformLocation(prog_line_, "uViewProj");
    u_line_color_ = glGetUniformLocation(prog_line_, "uColor");
    u_line_offset_ = glGetUniformLocation(prog_line_, "uOffset");
    u_mask_planes_ = glGetUniformLocation(prog_mask_, "uPlanes");
    u_mask_total_ = glGetUniformLocation(prog_mask_, "uTotal");
    u_mask_base_ = glGetUniformLocation(prog_mask_, "uBase");
    u_mask_proc_ = glGetUniformLocation(prog_mask_, "uProcedural");
    u_mask_half_ = glGetUniformLocation(prog_mask_, "uHalfExtent");
     
   std::vector<float> cube = cube_vertices();
    glGenBuffers(1, &cube_vbo_);
   glBindBuffer(GL_ARRAY_BUFFER, cube_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(cube.size() * sizeof(float)),
                 cube.data(), GL_STATIC_DRAW);

    
    glGenBuffers(1, &inst_vbo_);
    glGenBuffers(1,&cpu_vis_vbo_);
    glGenBuffers(1, &vis_idx_);
    glGenBuffers(1,&flag_buf_);
    glGenBuffers(1, &indirect_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 16, nullptr, GL_DYNAMIC_DRAW);
    
    
    glGenBuffers(1,&mask_buf_);

    
    glGenVertexArrays(1, &vao_cpu_); 
    glBindVertexArray(vao_cpu_);
     glBindBuffer(GL_ARRAY_BUFFER, cube_vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(12));

    
    glGenVertexArrays(1, &vao_gpu_);
    glBindVertexArray(vao_gpu_);
    glBindBuffer(GL_ARRAY_BUFFER, cube_vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, reinterpret_cast<void*>(12));

    
    glGenBuffers(1, &line_vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    glBufferData(GL_ARRAY_BUFFER, 1024, nullptr, GL_DYNAMIC_DRAW); glGenVertexArrays(1, &vao_line_);
    glBindVertexArray(vao_line_);
    glBindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, reinterpret_cast<void*>(0));

    
    {
        const float g = 3000.0f, y = -0.02f;
         const float ground[18] = {-g, y, -g, g, y, -g, g, y, g,
                                  -g, y, -g, g, y, g,  -g, y, g};
        glGenBuffers(1, &ground_vbo_);
        glBindBuffer(GL_ARRAY_BUFFER, ground_vbo_);
      glBufferData(GL_ARRAY_BUFFER, sizeof(ground), ground, GL_STATIC_DRAW);
        glGenVertexArrays(1,&vao_ground_);
        glBindVertexArray(vao_ground_); glBindBuffer(GL_ARRAY_BUFFER, ground_vbo_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, reinterpret_cast<void*>(0));
   }
    glBindVertexArray(0);

    
    glGenBuffers(4,rb_bufs_);
      for (int i = 0; i < 4; ++i) {
        glBindBuffer(GL_COPY_WRITE_BUFFER,rb_bufs_[i]);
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
    glDeleteBuffers(1, &vis_idx_);  glDeleteBuffers(1, &flag_buf_);
    glDeleteBuffers(1, &indirect_);
    glDeleteBuffers(1, &line_vbo_);
    glDeleteBuffers(1, &ground_vbo_);
    glDeleteBuffers(1, &mask_buf_);
    glDeleteBuffers(4, rb_bufs_);
    glDeleteVertexArrays(1, &vao_cpu_);
     glDeleteVertexArrays(1,&vao_gpu_);
    glDeleteVertexArrays(1, &vao_line_);
    glDeleteVertexArrays(1,&vao_ground_);
    glDeleteProgram(prog_cpu_);
    glDeleteProgram(prog_gpu_);
    glDeleteProgram(prog_cull_);  
    glDeleteProgram(prog_ghost_);
    glDeleteProgram(prog_line_); glDeleteProgram(prog_mask_);
}

void Renderer::bind_fixed_ssbo() {
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, indirect_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, vis_idx_);
      glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, inst_vbo_);
      glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, flag_buf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, mask_buf_);
}

void Renderer::allocate(size_t cap) {
    glBindBuffer(GL_ARRAY_BUFFER, inst_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(cap * sizeof(Instance)), nullptr,
                 GL_DYNAMIC_DRAW);
    
    
    
     const size_t vis_cap=4096; 
    glBindBuffer(GL_ARRAY_BUFFER, cpu_vis_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vis_cap * sizeof(Instance)), nullptr,
                 GL_DYNAMIC_DRAW); glBindBuffer(GL_ARRAY_BUFFER, 0);

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, vis_idx_);
   glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(cap * 4), nullptr,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, flag_buf_);
   glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(cap * 4), nullptr,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

     
    
    const size_t words = (cap + 63) / 64 * 2 + 2;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,mask_buf_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(words * 4), nullptr,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    mask_words_ = words;
   mask_cpu_.assign(words, 0u);
    mask_gpu_.assign(words, 0u);

    inst_capacity_ = cap; vis_capacity_ = vis_cap;
    flags_.assign(cap, 0u);
    bind_fixed_ssbo();
}

void Renderer::ensure_bench_buffers(size_t n) {
    const size_t words = (n + 63) / 64 * 2 + 2;
    if (mask_words_ >= words) return;
    std::vector<uint32_t> zeros(words, 0u); 
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, mask_buf_);
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(words * 4), zeros.data(),
                 GL_DYNAMIC_DRAW);
     glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
    mask_words_=words;
    mask_cpu_.assign(words, 0u);
    mask_gpu_.assign(words, 0u);
    bind_fixed_ssbo();
}

void Renderer::set_instances(std::vector<Instance> instances) {
    instances_ = std::move(instances);
  
    
    size_t cap = instances_.size() + 65536;
    if (cap < 4096) cap = 4096;
    if (cap > 22000000) cap = 22000000;
      allocate(cap);

    glBindBuffer(GL_ARRAY_BUFFER,inst_vbo_);
   glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(instances_.size() * sizeof(Instance)),
                      instances_.data());

    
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
    glBindBuffer(GL_ARRAY_BUFFER,0);
    instances_.insert(instances_.end(), extra.begin(), extra.end());
}

void Renderer::truncate_instances(size_t n) {
    if (n < instances_.size()) {
        instances_.resize(n); visible_.clear();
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
        case CullMode::Mask:
            stats = draw_mask(view_proj, view, planes, fog);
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
    if (need_flags && flags_.size() < n) flags_.resize(n,0u);
    if (need_flags) {
        for (size_t i = 0; i < n; ++i)
        {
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
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
    }

    draw_visible(view_proj, view, fog);

    st.upload_ms = static_cast<float>(now_ms() - t0); st.visible = static_cast<uint32_t>(vis);
    st.total = static_cast<uint32_t>(n);
    st.gpu_count_is_exact = true;
    return st;
}

void Renderer::draw_visible(const Mat4& view_proj,const Mat4& view, const float fog[2]) {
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

FrameStats Renderer::draw_mask(const Mat4& view_proj, const Mat4& view, const Vec4 planes[6],
                              const float fog[2]) {
    FrameStats st;
    const uint32_t total = static_cast<uint32_t>(instances_.size());
    st.total = total; 
   if (total == 0) {
        visible_.clear();
        return st;
    }
    ensure_bench_buffers(total);

    double t0 = now_ms();
    dispatch_mask(planes, total, 0u, false);
     st.cull_ms = static_cast<float>(now_ms() - t0);

    
    
    t0 = now_ms();
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,mask_buf_);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                       static_cast<GLsizeiptr>(mask_words_ * 4),mask_gpu_.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER,0);
    st.readback_ms = static_cast<float>(now_ms() - t0);

    t0=now_ms();
  const uint32_t vis = expand_mask(mask_gpu_.data(),total, idx_buffer_);
    visible_.clear();
     visible_.reserve(vis);
    for (uint32_t k=0; k < vis; ++k) visible_.push_back(instances_[idx_buffer_[k]]);
    draw_visible(view_proj, view, fog);
    st.upload_ms = static_cast<float>(now_ms() - t0);

    st.visible = vis; st.gpu_count_is_exact = true;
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
        plane_data[i * 4+1]=planes[i].y;
      plane_data[i * 4 + 2] = planes[i].z;
        plane_data[i * 4 + 3] = planes[i].w;
      }

    
    const uint32_t args[4] = {static_cast<uint32_t>(CUBE_VERTS), 0u, 0u, 0u};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, indirect_);
  glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, args);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    bind_fixed_ssbo();

    glUseProgram(prog_cull_);
    glUniform4fv(u_planes_, 6, plane_data);
    glUniform1ui(u_total_, total);

    
    
    
    
    const uint32_t per_dispatch = max_cull_groups_ * 64u;
    cull_timer_.begin();
    for (uint32_t base = 0; base < total; base += per_dispatch) {
        const uint32_t left = total - base;
        const uint32_t n=(left < per_dispatch) ? left : per_dispatch;
       glUniform1ui(u_base_, base);
        glDispatchCompute((n + 63u) / 64u, 1, 1);
    }
    cull_timer_.end();
      glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_COMMAND_BARRIER_BIT |
                    GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    glUseProgram(prog_gpu_);
    set_cube_uniforms(u_gpu_vp_, u_gpu_view_, u_gpu_light_, u_gpu_fog_, view_proj, view, fog);
    glBindVertexArray(vao_gpu_);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER,indirect_);
    glDrawArraysIndirect(GL_TRIANGLES, nullptr);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glBindVertexArray(0);

    
    for (int i = 0; i < 4; ++i) {
        if (rb_fences_[i] == nullptr) {
          glBindBuffer(GL_COPY_READ_BUFFER, indirect_);
            glBindBuffer(GL_COPY_WRITE_BUFFER, rb_bufs_[i]);
            glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 16);
            glBindBuffer(GL_COPY_READ_BUFFER,0);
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

void Renderer::draw_ground(const Mat4& view_proj,const float color[4]) {
    glUseProgram(prog_line_);
    glUniformMatrix4fv(u_line_vp_, 1, GL_FALSE, view_proj.m);
    glUniform4f(u_line_color_,color[0], color[1], color[2], color[3]);
    glDisable(GL_CULL_FACE);  
    glBindVertexArray(vao_ground_); glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0); glEnable(GL_CULL_FACE);
}

void Renderer::draw_frustum(const Mat4& view_proj,const Vec3 corners[8],
                            const float color[4], int fb_width, int fb_height) {
    static const int edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                   {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
   float verts[12 * 6 + 4 * 6 + 3 * 6];
    int o=0;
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
    
    Vec3 apex{(corners[0].x + corners[1].x + corners[2].x + corners[3].x) * 0.25f,
              (corners[0].y + corners[1].y + corners[2].y + corners[3].y) * 0.25f,
              (corners[0].z + corners[1].z + corners[2].z + corners[3].z) * 0.25f};
    const float M = 4.0f;
    for (int axis = 0; axis < 3; ++axis) {
        for (int s=0; s < 2; ++s) {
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
    glUniformMatrix4fv(u_line_vp_,1, GL_FALSE, view_proj.m);
    glBindVertexArray(vao_line_);
    glDisable(GL_DEPTH_TEST);

    
     
    const float px = 1.2f;
    const float dx=px * 2.0f / static_cast<float>(fb_width > 0 ? fb_width : 1);
    const float dy = px * 2.0f / static_cast<float>(fb_height > 0 ? fb_height : 1);
    const float taps[9][2] = {{0, 0},        {-dx, 0},       {dx, 0},
                              {0, -dy},      {0, dy},        {-dx, -dy},
                              {dx, -dy},     {-dx, dy},      {dx, dy}};
    for (auto& t : taps) {
        glUniform2f(u_line_offset_,t[0], t[1]);
        glUniform4f(u_line_color_,color[0], color[1], color[2], color[3]);
        glDrawArrays(GL_LINES, 0, body);
        glUniform4f(u_line_color_, 1.0f, 0.92f, 0.35f, 1.0f);
        glDrawArrays(GL_LINES, body, near_count);
        glDrawArrays(GL_LINES,body + near_count, 6);
    } 

    glUniform2f(u_line_offset_, 0.0f, 0.0f);
    glEnable(GL_DEPTH_TEST);
    glBindVertexArray(0);
}

void Renderer::dispatch_mask(const Vec4 planes[6], size_t n, uint32_t base_offset,
                           bool procedural) {
    float plane_data[24];
    for (int i = 0; i < 6; ++i) {
        plane_data[i * 4 + 0] = planes[i].x;
        plane_data[i * 4 + 1] = planes[i].y;
        plane_data[i * 4 + 2] = planes[i].z;
       plane_data[i * 4 + 3] = planes[i].w;
      }

    glUseProgram(prog_mask_);
    glUniform4fv(u_mask_planes_, 6, plane_data);
    glUniform1ui(u_mask_total_, static_cast<GLuint>(n));
    glUniform1ui(u_mask_proc_, procedural ? 1u : 0u);
      glUniform3f(u_mask_half_, bench_half_.x, bench_half_.y, bench_half_.z);

    
      
    const uint64_t groups = (n + 63) / 64;
     for (uint64_t done=0; done < groups;) {
        uint64_t g = groups - done;
        if (g > max_cull_groups_) g = max_cull_groups_;
        glUniform1ui(u_mask_base_, base_offset + static_cast<GLuint>(done * 64));
        glDispatchCompute(static_cast<GLuint>(g), 1, 1);
        done += g;
    }
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT);
}

uint32_t Renderer::expand_mask(const uint32_t* words,size_t n,
                               std::vector<uint32_t>& out) const {
    out.clear();
    out.reserve(n / 4 + 4096);
    const size_t word_count = (n + 31) / 32;
    for (size_t w = 0; w < word_count; ++w) {
        uint32_t bits = words[w]; const size_t base = w * 32;
          if (base + 32 > n) {  
            const size_t live = n - base; bits &= live >= 32 ? 0xffffffffu : ((1u << live) - 1u);
        }
        while (bits)
        {
            out.push_back(static_cast<uint32_t>(base + static_cast<size_t>(__builtin_ctz(bits))));
            bits &= bits - 1u;
        }
    }
   return static_cast<uint32_t>(out.size());
}

bool Renderer::mask_bench_init(size_t n, bool procedural, const Vec3& half) {
    bench_n_ = n; bench_procedural_ = procedural;
    bench_half_=half;

    ensure_bench_buffers(n); idx_buffer_.assign(n / 4 + (1u << 20), 0u);
    mask_cpu_.assign(mask_words_, 0u);
    mask_gpu_.assign(mask_words_, 0u);
    if (bench_query_ == 0) glGenQueries(1, &bench_query_);

    if (!procedural) {
        
        bench_instances_.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const Vec4 s = procedural_sphere(i, half.x, half.y, half.z);
            Instance& in = bench_instances_[i];
            in.pos_radius[0] = s.x;
            in.pos_radius[1] = s.y;
            in.pos_radius[2] = s.z;
            in.pos_radius[3] = s.w;
            in.half_ext[0] = 1.0f;
            in.half_ext[1] = 1.0f;
            in.half_ext[2] = 1.0f;
            in.half_ext[3] = 0.0f;
              in.color[0] = in.color[1] = in.color[2] = in.color[3] = 0.5f;
        }
        if (bench_boxes_ == 0) glGenBuffers(1, &bench_boxes_);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER,bench_boxes_);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
                     static_cast<GLsizeiptr>(n * sizeof(Instance)), nullptr, GL_DYNAMIC_DRAW);
    }
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, mask_buf_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, procedural ? inst_vbo_ : bench_boxes_);
    return true;
}

MaskBenchStats Renderer::mask_bench_cpu(const Vec4 planes[6]) {
    MaskBenchStats st;
    const size_t words = (bench_n_ + 31) / 32;
    std::fill(mask_cpu_.begin(), mask_cpu_.end(), 0u);

    const double t0=now_ms();
    if (bench_procedural_) {
        for (size_t i = 0; i < bench_n_; ++i) {
            const Vec4 s = procedural_sphere(i, bench_half_.x, bench_half_.y, bench_half_.z);
            if (!box_inside(planes, Vec3{s.x, s.y, s.z}, 1.0f, 1.0f, 1.0f)) continue;
            mask_cpu_[i >> 5] |= 1u << (i & 31u);
            ++st.visible;
       }
    } else {
        for (size_t i = 0; i < bench_n_; ++i) {
              const Instance& in = bench_instances_[i];
            if (!box_inside(planes, Vec3{in.pos_radius[0], in.pos_radius[1], in.pos_radius[2]},
                            in.half_ext[0], in.half_ext[1], in.half_ext[2])) {
                continue;
            }
            mask_cpu_[i >> 5] |= 1u << (i & 31u);
            ++st.visible;
        }
     }
    st.cpu_ms = now_ms() - t0;

    
    (void)words;
    return st;
}

MaskBenchStats Renderer::mask_bench_gpu(const Vec4 planes[6]) {
    MaskBenchStats st;
    double t0 = now_ms();

    if (!bench_procedural_) {
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, bench_boxes_);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                        static_cast<GLsizeiptr>(bench_n_ * sizeof(Instance)),
                        bench_instances_.data());
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    }
    st.upload_ms = now_ms() - t0;

    t0 = now_ms();
    glBeginQuery(GL_TIME_ELAPSED, bench_query_);
    dispatch_mask(planes, bench_n_, 0u, bench_procedural_);
    glEndQuery(GL_TIME_ELAPSED);
    st.submit_ms = now_ms() - t0;

    GLuint64 ns = 0;
    glGetQueryObjectui64v(bench_query_, GL_QUERY_RESULT, &ns);
    st.gpu_ms = static_cast<double>(ns) / 1e6;

    t0 = now_ms();
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, mask_buf_);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                       static_cast<GLsizeiptr>(mask_words_ * 4), mask_gpu_.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    st.readback_ms = now_ms() - t0;

    t0 = now_ms();
    st.visible = expand_mask(mask_gpu_.data(), bench_n_, idx_buffer_);
    st.expand_ms = now_ms() - t0;

    
    uint32_t diff = 0;
    const size_t words = (bench_n_ + 31) / 32;
   for (size_t w = 0; w < words; ++w) {
        const uint32_t a = mask_cpu_[w];
        const uint32_t b = mask_gpu_[w];
        uint32_t x = a ^ b;
        while (x) {
            ++diff;
            x &= x - 1u;
        }
    }
   st.mask_diff = diff;
   return st;
}

src/shaders.hpp:
#pragma once

extern const char* const CUBE_VS_CPU;
extern const char* const CUBE_VS_GPU;
extern const char* const CUBE_FS;
extern const char* const GHOST_VS;
extern const char* const GHOST_FS;
extern const char* const CULL_CS;
extern const char* const LINE_VS;
extern const char* const LINE_FS;
extern const char* const TEXT_VS;
extern const char* const TEXT_FS;
extern const char* const MASK_CS;

src/shaders.cpp:
#include "shaders.hpp"

const char* const CUBE_VS_CPU = R"GLSL(#version 430 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 iPosRadius;
layout(location = 3) in vec4 iHalfExt;
layout(location = 4) in vec4 iColor;

uniform mat4 uViewProj;
uniform mat4 uView;

out vec3 vNormal;
out vec3 vColor;
out float vViewDist;

void main() {
    vec3 world   = iPosRadius.xyz + aPos * iHalfExt.xyz;
    vec3 nrm     = normalize(aNormal / iHalfExt.xyz);
    vec4 viewPos = uView * vec4(world, 1.0);

    vNormal   = nrm;
    vColor    = iColor.rgb;
    vViewDist = -viewPos.z;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)GLSL";

const char* const CUBE_VS_GPU = R"GLSL(#version 430 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

layout(std430, binding = 1) readonly buffer VisibleIdx { uint uVisible[]; };
layout(std430, binding = 2) readonly buffer Instances  { vec4 uInst[]; };

uniform mat4 uViewProj;
uniform mat4 uView;

out vec3 vNormal;
out vec3 vColor;
out float vViewDist;

void main() {
    uint base = uVisible[gl_InstanceID] * 3u;
    vec4 posRadius = uInst[base + 0u];
    vec4 halfExt   = uInst[base + 1u];
    vec4 color     = uInst[base + 2u];

    vec3 world   = posRadius.xyz + aPos * halfExt.xyz;
    vec3 nrm     = normalize(aNormal / halfExt.xyz);
    vec4 viewPos = uView * vec4(world, 1.0);

    vNormal   = nrm;
    vColor    = color.rgb;
    vViewDist = -viewPos.z;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)GLSL";

const char* const CUBE_FS = R"GLSL(#version 430 core
in vec3 vNormal;
in vec3 vColor;
in float vViewDist;

uniform vec3 uLightDir;
uniform vec2 uFog;
out vec4 outColor;

void main() {
    vec3 n = normalize(vNormal);
    float diff = max(dot(n, normalize(uLightDir)), 0.0);
    vec3 c = vColor * (0.32 + 0.85 * diff);
    float fog = clamp((vViewDist - uFog.x) / max(uFog.y - uFog.x, 1.0), 0.0, 0.92);
    c = mix(c, vec3(0.035, 0.045, 0.070), fog);
    outColor = vec4(c, 1.0);
}
)GLSL";

const char* const GHOST_VS = R"GLSL(#version 430 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

layout(std430, binding = 2) readonly buffer Instances { vec4 uInst[]; };
layout(std430, binding = 3) readonly buffer Flags     { uint uFlags[]; };

uniform mat4 uViewProj;
uniform mat4 uView;

out vec3 vNormal;
out vec3 vColor;
out float vViewDist;

void main() {
    if (uFlags[gl_InstanceID] != 0u) {
        vNormal = vec3(0.0, 0.0, 1.0);
        vColor = vec3(0.0);
        vViewDist = 0.0;
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    uint base = uint(gl_InstanceID) * 3u;
    vec4 posRadius = uInst[base + 0u];
    vec4 halfExt   = uInst[base + 1u];
    vec4 color     = uInst[base + 2u];

    vec3 world   = posRadius.xyz + aPos * halfExt.xyz;
    vec3 nrm     = normalize(aNormal / halfExt.xyz);
    vec4 viewPos = uView * vec4(world, 1.0);

    vNormal   = nrm;
    vColor    = color.rgb;
    vViewDist = -viewPos.z;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)GLSL";

const char* const GHOST_FS = R"GLSL(#version 430 core
in vec3 vNormal;
in vec3 vColor;
in float vViewDist;

uniform vec3  uLightDir;
uniform vec2  uFog;
uniform float uAlpha;
out vec4 outColor;

void main() {
    vec3 n = normalize(vNormal);
    float diff = max(dot(n, normalize(uLightDir)), 0.0);
    vec3 c = vColor * (1.15 + 0.95 * diff);
    float fog = clamp((vViewDist - uFog.x) / max(uFog.y - uFog.x, 1.0), 0.0, 1.0);
    c = mix(c, vec3(0.42, 0.62, 1.0), fog * 0.35);
    outColor = vec4(c, uAlpha * (1.0 - 0.15 * fog));
}
)GLSL";

const char* const CULL_CS = R"GLSL(#version 430 core
layout(local_size_x = 64) in;

layout(std430, binding = 0) buffer DrawArgs {
    uint uVertexCount;
    uint uInstanceCount;
    uint uFirstVertex;
    uint uBaseInstance;
};

layout(std430, binding = 1) writeonly buffer VisibleIdx { uint uVisible[]; };
layout(std430, binding = 2) readonly  buffer Instances  { vec4 uInst[]; };
layout(std430, binding = 3) writeonly buffer Flags      { uint uFlags[]; };

uniform vec4  uPlanes[6];
uniform uint  uTotal;
uniform uint  uBase;

void main() {
    uint i = uBase + gl_GlobalInvocationID.x;
    if (i >= uTotal) return;

    vec4 posRadius = uInst[i * 3u + 0u];
    float r = posRadius.w;
    bool visible = true;
    for (int p = 0; p < 6; ++p) {
        if (dot(uPlanes[p].xyz, posRadius.xyz) + uPlanes[p].w < -r) {
            visible = false;
            break;
        }
    }
    uFlags[i] = visible ? 1u : 0u;
    if (visible) {
        uint slot = atomicAdd(uInstanceCount, 1u);
        uVisible[slot] = i;
    }
}
)GLSL";

const char* const LINE_VS = R"GLSL(#version 430 core
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
uniform vec2 uOffset;
void main() {
    vec4 p = uViewProj * vec4(aPos, 1.0);
    p.xy += uOffset * p.w;
    gl_Position = p;
}
)GLSL";

const char* const LINE_FS = R"GLSL(#version 430 core
uniform vec4 uColor;
out vec4 outColor;
void main() { outColor = uColor; }
)GLSL";

const char* const TEXT_VS = R"GLSL(#version 430 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform mat4 uProj;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = uProj * vec4(aPos, 0.0, 1.0);
}
)GLSL";

const char* const TEXT_FS = R"GLSL(#version 430 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec4 uColor;
out vec4 outColor;
void main() {
    float a = texture(uTex, vUV).r;
    outColor = vec4(uColor.rgb, uColor.a * a);
}
)GLSL";

const char* const MASK_CS = R"GLSL(#version 430 core
layout(local_size_x = 64) in;

layout(std430, binding = 5) writeonly buffer Mask      { uint uMask[]; };
layout(std430, binding = 2) readonly  buffer Instances { vec4 uInst[]; };

uniform vec4  uPlanes[6];
uniform uint  uTotal;
uniform uint  uBase;
uniform uint  uProcedural;
uniform vec3  uHalfExtent;

shared uint sWords[2];

uint lo_bias(uint x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
float u01(uint h) { return float(h >> 8) * (1.0 / 16777216.0); }

bool aabb_visible(vec3 c, vec3 h) {
    for (int p = 0; p < 6; ++p) {
        vec4 pl = uPlanes[p];
        float d = dot(pl.xyz, c) + pl.w;
        float r = abs(pl.x) * h.x + abs(pl.y) * h.y + abs(pl.z) * h.z;
        if (d < -r) return false;
    }
    return true;
}

void main() {
    uint lane = gl_LocalInvocationID.x;
    if (lane < 2u) sWords[lane] = 0u;
    barrier();

    uint i = uBase + gl_GlobalInvocationID.x;
    if (i < uTotal) {
        vec3 c, h;
        if (uProcedural != 0u) {
            uint g = lo_bias(i + 0x9e3779b9u);
            c = vec3(u01(lo_bias(g ^ 0x68bc21ebu)),
                     u01(lo_bias(g ^ 0x02e5be93u)),
                     u01(lo_bias(g ^ 0x967a889bu))) * 2.0 - 1.0;
            c *= uHalfExtent;
            h = vec3(1.0);
        } else {
            uint b = i * 3u;
            c = uInst[b + 0u].xyz;
            h = uInst[b + 1u].xyz;
        }
        if (aabb_visible(c, h)) atomicOr(sWords[lane >> 5], 1u << (lane & 31u));
    }
    barrier();

    if (lane == 0u) {
        uint w = (uBase + gl_WorkGroupID.x * 64u) >> 5;
        uMask[w + 0u] = sWords[0];
        uMask[w + 1u] = sWords[1];
    }
}
)GLSL";

src/scene.hpp:
#pragma once

#include <cstdint>
#include <vector>

#include "math.hpp"

struct Instance {
    float pos_radius[4];  
  float half_ext[4];     float color[4];
};
static_assert(sizeof(Instance) == 48, "instance layout must match the shaders");

struct Scene {
    std::vector<Instance> instances;
    float half_width = 1.0f;
     float half_height = 1.0f;  
    float half_depth = 1.0f;
};

void scene_extent(size_t count, float& half_width, float& half_height, float& half_depth);

Instance scene_cube_at(size_t i, float half_width, float half_height, float half_depth);

Scene scene_generate(size_t count);

namespace detail {

inline uint32_t lo_bias(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
   x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

inline float u01(uint32_t h) { return static_cast<float>(h >> 8) * 5.9604644775390625e-8f; }
}  

inline Vec4 procedural_sphere(size_t i, float half_width, float half_height,
                              float half_depth) {
    const uint32_t h = detail::lo_bias(static_cast<uint32_t>(i) + 0x9e3779b9u);
    const float x = detail::u01(detail::lo_bias(h ^ 0x68bc21ebu)) * 2.0f - 1.0f;
    const float y = detail::u01(detail::lo_bias(h ^ 0x02e5be93u)) * 2.0f - 1.0f;
    const float z = detail::u01(detail::lo_bias(h ^ 0x967a889bu)) * 2.0f - 1.0f;
    const float r = 1.0f + 4.0f * detail::u01(detail::lo_bias(h ^ 0x368cc8b7u));
    return Vec4{x * half_width,y * half_height, z * half_depth, r};
}

src/scene.cpp:
#include "scene.hpp"

#include <cmath>

namespace {

struct Rng {
     uint64_t s;
    explicit Rng(uint64_t seed) : s(seed | 1u) {}
    uint32_t next_u32() {
        uint64_t x = s;
        x ^= x >> 12;
        x ^= x << 25; x ^= x >> 27;
        s = x;
        return static_cast<uint32_t>((x * 0x2545F4914F6CDD1DULL) >> 32);
    }
    float f32() { return static_cast<float>(next_u32()) / 4294967295.0f; }
    float range(float a,float b) { return a + (b - a) * f32(); }
};

uint64_t mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

constexpr uint64_t SCENE_SEED = 0x5EED0BADC0FFEE11ULL;

void hsv_to_rgb(float h, float s, float v, float out[3]) {
  h = (h - std::floor(h)) * 6.0f; int i = static_cast<int>(std::floor(h));
    float f = h - static_cast<float>(i);
    float p = v * (1.0f - s); 
    float q = v * (1.0f - s * f);
    float t = v * (1.0f - s * (1.0f - f)); 
    switch (((i % 6) + 6) % 6) {
        case 0: out[0] = v; out[1] = t; out[2] = p; break;
        case 1: out[0] = q; out[1] = v; out[2] = p; break;
        case 2: out[0] = p; out[1] = v; out[2] = t; break;
       case 3: out[0] = p; out[1] = q; out[2] = v; break;
          case 4: out[0] = t; out[1] = p; out[2] = v; break;
        default: out[0] = v; out[1] = p; out[2] = q; break;
      }
}

constexpr float AVG_EDGE = 3.4f;
constexpr float SPACING = 4.2f;

}  

void scene_extent(size_t count, float& half_width, float& half_height, float& half_depth) {
    const float volume_per_cube = (AVG_EDGE * SPACING) * (AVG_EDGE * SPACING) * (AVG_EDGE * SPACING);
    float e = std::cbrt(static_cast<float>(count) * volume_per_cube);
    half_width = e * 0.5f;
    half_height = e * 0.22f;
    half_depth = e * 0.5f;
} 

Instance scene_cube_at(size_t i, float half_width, float half_height, float half_depth)
{
    Rng rng(mix64(static_cast<uint64_t>(i) ^ SCENE_SEED));

   
    float edge = (rng.f32() < 0.02f) ? AVG_EDGE * rng.range(3.0f, 7.0f)
                                     : AVG_EDGE * rng.range(0.35f, 1.7f);
    float half = edge * 0.5f;
    float hx=half * rng.range(0.8f, 1.2f);  
    float hy = half * rng.range(0.8f, 1.2f);
    float hz = half * rng.range(0.8f, 1.2f);

    float x=rng.range(-half_width, half_width); float y = rng.range(-half_height, half_height);
     float z = rng.range(-half_depth, half_depth);

    float radius = std::sqrt(hx * hx + hy * hy + hz * hz);
    float hue = rng.f32();
  float sat = rng.range(0.45f, 0.9f); float val = rng.range(0.55f, 1.0f);
    float rgb[3];
     hsv_to_rgb(hue, sat, val, rgb);

    Instance inst{};
    inst.pos_radius[0] = x;
    inst.pos_radius[1]=y;
    inst.pos_radius[2] = z;
    inst.pos_radius[3] = radius;
    inst.half_ext[0] = hx;
    inst.half_ext[1] = hy;
    inst.half_ext[2] = hz;
    inst.half_ext[3] = 0.0f;
    inst.color[0] = rgb[0];
    inst.color[1] = rgb[1];
    inst.color[2] = rgb[2]; 
     inst.color[3] = 1.0f;
    return inst;
}

Scene scene_generate(size_t count) {
    Scene s;
    scene_extent(count, s.half_width, s.half_height, s.half_depth);
    s.instances.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        s.instances[i] = scene_cube_at(i, s.half_width, s.half_height, s.half_depth);
    }
    return s;
}

src/camera.hpp:
#pragma once

#include "math.hpp"
#include "scene.hpp"

struct Camera {
    Vec3 pos{0.0f, 9.0f, 70.0f};
    float yaw=0.0f;    
     float pitch = 0.0f;   float fov_y = 60.0f * 3.14159265358979f / 180.0f;
    float aspect = 16.0f / 9.0f;
    float z_near = 0.5f;
    float z_far = 600.0f;

    Vec3 forward() const {
          float sy = std::sin(yaw),cy = std::cos(yaw);
        float sp = std::sin(pitch), cp = std::cos(pitch);
        return Vec3{cp * sy, sp, -cp * cy}.normalized();
    }  
    Vec3 right() const { return forward().cross({0.0f, 1.0f, 0.0f}).normalized(); }

    Mat4 view() const { return mat4_look_to(pos, forward(), {0.0f, 1.0f, 0.0f}); }
    Mat4 proj() const { return mat4_perspective(fov_y, aspect, z_near, z_far); }
    Mat4 view_proj() const { return proj() * view(); }

    void apply_look(float dyaw, float dpitch) {
        yaw += dyaw;
        pitch += dpitch;
          if (pitch > 1.55f) pitch = 1.55f;
        if (pitch < -1.55f) pitch = -1.55f;
    }

    void frustum_planes(Vec4 out[6]) const {
        Mat4 m = view_proj();  
        Vec4 r0 = m.row(0), r1 = m.row(1), r2 = m.row(2), r3 = m.row(3);
        Vec4 p[6] = {
            {r3.x + r0.x, r3.y + r0.y, r3.z + r0.z, r3.w + r0.w},  
            {r3.x - r0.x,r3.y - r0.y, r3.z - r0.z, r3.w - r0.w},  
            {r3.x + r1.x, r3.y + r1.y, r3.z + r1.z, r3.w + r1.w},  
             {r3.x - r1.x, r3.y - r1.y, r3.z - r1.z, r3.w - r1.w},  
            {r3.x + r2.x, r3.y + r2.y, r3.z + r2.z, r3.w + r2.w},  
            {r3.x - r2.x, r3.y - r2.y, r3.z - r2.z, r3.w - r2.w},  
      };
        for (int i = 0; i < 6; ++i) {
            float len = std::sqrt(p[i].x * p[i].x + p[i].y * p[i].y + p[i].z * p[i].z);
            out[i] = len > 1e-8f ? p[i] * (1.0f / len) : p[i];
          }
    }

     
    void frustum_corners(Vec3 out[8]) const {
        Mat4 inv = mat4_inverse(view_proj());
        const float ndc[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                 {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
        for (int i = 0; i < 8; ++i) {
            Vec4 p = inv * Vec4{ndc[i][0], ndc[i][1], ndc[i][2], 1.0f};
            float w = std::fabs(p.w) > 1e-8f ? p.w : 1.0f;
            out[i] = {p.x / w, p.y / w, p.z / w};
        }
    }

    void fly(float fwd,float strafe, float up, float dt, float speed) {
        Vec3 dir = forward() * fwd + right() * strafe + Vec3{0, 1, 0} * up;
        if (dir.dot(dir) > 1e-6f) pos += dir.normalized() * (speed * dt);
    }
};

inline bool sphere_inside(const Vec4 planes[6], const Vec3& c, float radius) {
    for (int i=0; i < 6; ++i) {
        if (planes[i].x * c.x + planes[i].y * c.y + planes[i].z * c.z + planes[i].w <
            -radius)
            {
           return false;
        }
    }  
    return true;
}

inline bool box_inside(const Vec4 planes[6], const Vec3& c, float hx, float hy, float hz) {
    for (int i = 0; i < 6; ++i) {
        const Vec4& p = planes[i];
        const float d = p.x * c.x + p.y * c.y + p.z * c.z + p.w;
        const float r = (p.x < 0.0f ? -p.x : p.x) * hx + (p.y < 0.0f ? -p.y : p.y) * hy +
                        (p.z < 0.0f ? -p.z : p.z) * hz;
        if (d < -r) return false;
    }
    return true;
}

src/math.hpp:


#pragma once

#include <cmath>

struct Vec3 {
    float x = 0,y = 0, z = 0;
    Vec3()=default;
    Vec3(float X, float Y, float Z) : x(X), y(Y), z(Z) {} 
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; } 
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const { 
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    float length() const { return std::sqrt(dot(*this)); } 
    Vec3 normalized() const {
        float l = length();
          return l > 1e-8f ? Vec3{x / l, y / l, z / l} : Vec3{0, 0, 0};
    }
};

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
     Vec4() = default;
    Vec4(float X,float Y, float Z, float W) : x(X), y(Y), z(Z), w(W) {}
    Vec3 xyz() const { return {x, y, z}; }
    Vec4 operator+(const Vec4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    Vec4 operator-(const Vec4& o) const { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    Vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
};

struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    float& at(int col, int row) { return m[col * 4 + row]; }
    float at(int col, int row) const { return m[col * 4 + row]; }
    
    Vec4 row(int r) const { return {at(0, r), at(1, r), at(2, r), at(3, r)}; }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < 4; ++i) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.at(k,i) * b.at(c, k);
            r.at(c, i) = s;
        }
    } 
    return r; 
}

inline Vec4 operator*(const Mat4& a, const Vec4& v) {
    return {a.at(0, 0) * v.x + a.at(1, 0) * v.y + a.at(2, 0) * v.z + a.at(3, 0) * v.w,
            a.at(0, 1) * v.x + a.at(1, 1) * v.y + a.at(2, 1) * v.z + a.at(3, 1) * v.w,
          a.at(0, 2) * v.x + a.at(1, 2) * v.y + a.at(2, 2) * v.z + a.at(3, 2) * v.w,
            a.at(0, 3) * v.x + a.at(1, 3) * v.y + a.at(2, 3) * v.z + a.at(3, 3) * v.w};
}

inline Mat4 mat4_look_to(const Vec3& eye, const Vec3& dir, const Vec3& up) {
     Vec3 f = dir.normalized();
    Vec3 s=f.cross(up).normalized();
    Vec3 u = s.cross(f);
    Mat4 r;
    r.at(0, 0) = s.x;  r.at(1, 0) = s.y;  r.at(2, 0) = s.z;  r.at(3, 0) = -s.dot(eye);
    r.at(0, 1) = u.x;  r.at(1, 1) = u.y;  r.at(2, 1) = u.z;  r.at(3, 1) = -u.dot(eye);
    r.at(0, 2) = -f.x; r.at(1, 2) = -f.y; r.at(2, 2) = -f.z; r.at(3, 2) = f.dot(eye);
    r.at(0, 3) = 0; r.at(1, 3) = 0; r.at(2, 3) = 0; r.at(3, 3) = 1;
    return r;
}

inline Mat4 mat4_perspective(float fov_y, float aspect, float z_near, float z_far)
{
    float f = 1.0f / std::tan(fov_y * 0.5f);
    Mat4 r;
    for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
    r.at(0, 0) = f / aspect;
    r.at(1, 1) = f;
    r.at(2, 2) = (z_far + z_near) / (z_near - z_far);
    r.at(2, 3) = -1.0f;
    r.at(3, 2)=(2.0f * z_far * z_near) / (z_near-z_far);
    return r;
}

inline Mat4 mat4_inverse(const Mat4& mat) {
    float m[16];
    for (int i = 0; i < 16; ++i) m[i] = mat.m[i];

    float inv[16];
   inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
             m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10]; 
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
             m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + 
             m[8] * m[7] * m[13]+m[12] * m[5] * m[11]-m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
              m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
           m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
             m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
             m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
              m[8] * m[2] * m[13]+m[12] * m[1] * m[10]-m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
             m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
             m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10]=m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
              m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
            m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
             m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10]+m[8] * m[2] * m[7]-m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
              m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
      Mat4 out;
    if (std::fabs(det) < 1e-12f) return out;
    det = 1.0f / det;
    for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * det;
    return out;
}

src/text.hpp:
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

src/text.cpp:
#include "text.hpp"

#include <cstring>

#include "font8x8.hpp"
#include "shaders.hpp"

namespace {
constexpr int FIRST = 32;
constexpr int LAST = 126;
constexpr int COLS = 16;
constexpr int ATLAS = COLS * 8;  
constexpr float ADVANCE = 8.0f;
}  

void TextBatch::clear() {
    verts.clear(); segs.clear();
}

float TextBatch::width(const char* text, float scale) {
    return static_cast<float>(std::strlen(text)) * (ADVANCE + 1.0f) * scale;
}  

float TextBatch::add(const char* text, float x, float y, float scale, const float color[4]) {
    if (text == nullptr || *text == '\0') return x;
    const int vert_start=static_cast<int>(verts.size() / 4);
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
        pen += (ADVANCE+1.0f) * scale;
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

    
    static unsigned char pixels[ATLAS * ATLAS];
    std::memset(pixels, 0, sizeof(pixels));
    for (int code = FIRST; code <= LAST; ++code) {
        const unsigned char* glyph = FONT8X8[code - FIRST];
        const int gx = ((code - FIRST) % COLS) * 8;
      const int gy = ((code - FIRST) / COLS) * 8;
        for (int row = 0; row < 8; ++row) {
            for (int col=0; col < 8; ++col) {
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
    capacity_floats_=4096;  
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity_floats_ * sizeof(float)),
                 nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
   glVertexAttribPointer(0,2, GL_FLOAT, GL_FALSE, 16, reinterpret_cast<void*>(0));
     glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, reinterpret_cast<void*>(8));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void TextRenderer::draw(const TextBatch& batch, float width, float height) {
    if (batch.segs.empty()) return;

    glUseProgram(prog_);
    glBindVertexArray(vao_); glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    if (batch.verts.size() > capacity_floats_)
    {
        capacity_floats_ = batch.verts.size() * 2;
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity_floats_ * sizeof(float)),
                     nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(batch.verts.size() * sizeof(float)),
                    batch.verts.data());

    
   const float proj[16] = {2.0f / width,0, 0, 0, 0, -2.0f / height, 0, 0,
                            0, 0, -1, 0, -1, 1, 0, 1};
    glUniformMatrix4fv(u_proj_, 1, GL_FALSE, proj);
    glActiveTexture(GL_TEXTURE0);
   glBindTexture(GL_TEXTURE_2D, tex_);
    glUniform1i(u_tex_, 0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);  
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    for (const auto& seg : batch.segs) {
        glUniform4f(u_color_, seg.color[0], seg.color[1], seg.color[2], seg.color[3]);
        glDrawArrays(GL_TRIANGLES, seg.first, seg.count);
    }

    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER,0);
}

src/png.hpp:
#pragma once

#include <cstdint>

bool png_write_rgba(const char* path, int width, int height, const unsigned char* rgba);

src/png.cpp:
#include "png.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {  

uint32_t crc32_of(const unsigned char* data, size_t len, uint32_t crc = 0xFFFFFFFFu) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
          for (uint32_t n = 0; n < 256; ++n) { 
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[n] = c;
        }
        ready = true;
    }
    for (size_t i = 0; i < len; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}

void put_u32(std::vector<unsigned char>& v,uint32_t x) {
  v.push_back(static_cast<unsigned char>((x >> 24) & 0xFF));
    v.push_back(static_cast<unsigned char>((x >> 16) & 0xFF));
  v.push_back(static_cast<unsigned char>((x >> 8) & 0xFF));
    v.push_back(static_cast<unsigned char>(x & 0xFF)); 
}

void write_chunk(FILE* f, const char type[4], const std::vector<unsigned char>& data) {
    std::vector<unsigned char> crc_input;
    crc_input.reserve(4 + data.size());
    crc_input.insert(crc_input.end(), type, type + 4);  
     crc_input.insert(crc_input.end(), data.begin(), data.end());
    const uint32_t crc = crc32_of(crc_input.data(),crc_input.size()) ^ 0xFFFFFFFFu;

    std::vector<unsigned char> len;
    put_u32(len, static_cast<uint32_t>(data.size()));
     std::fwrite(len.data(), 1, len.size(), f);
    std::fwrite(type, 1, 4, f);
    if (!data.empty()) std::fwrite(data.data(), 1, data.size(), f);
    std::vector<unsigned char> crc_bytes; 
    put_u32(crc_bytes, crc);
    std::fwrite(crc_bytes.data(),1, crc_bytes.size(), f);
}

}  

bool png_write_rgba(const char* path, int width, int height, const unsigned char* rgba) {
    if (width <= 0 || height <= 0) return false; 

     
    const size_t stride = static_cast<size_t>(width) * 4;
    std::vector<unsigned char> raw;
    raw.reserve((stride + 1) * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + static_cast<size_t>(y) * stride,
                   rgba + static_cast<size_t>(y + 1) * stride);
    }

    
    uint32_t a = 1, b = 0;
    for (unsigned char c : raw) { 
       a = (a + c) % 65521u;
        b = (b + a) % 65521u;
    }
     const uint32_t adler = (b << 16) | a;

    
    std::vector<unsigned char> z;
    z.push_back(0x78);
    z.push_back(0x01);
      size_t pos = 0;
    while (pos < raw.size()) {
       const size_t chunk = std::min<size_t>(65535, raw.size() - pos);
        const bool last = (pos + chunk) >= raw.size();
      z.push_back(last ? 0x01 : 0x00);
       z.push_back(static_cast<unsigned char>(chunk & 0xFF));
        z.push_back(static_cast<unsigned char>((chunk >> 8) & 0xFF));
        const unsigned short nlen = static_cast<unsigned short>(~chunk & 0xFFFF);
          z.push_back(static_cast<unsigned char>(nlen & 0xFF));
        z.push_back(static_cast<unsigned char>((nlen >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + chunk);
        pos += chunk;
    }
    put_u32(z, adler);

    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
     std::fwrite(sig, 1, 8, f);

    std::vector<unsigned char> ihdr;
    put_u32(ihdr, static_cast<uint32_t>(width));
    put_u32(ihdr, static_cast<uint32_t>(height));
  ihdr.push_back(8);  
    ihdr.push_back(6);  
    ihdr.push_back(0);  
    ihdr.push_back(0);  
    ihdr.push_back(0);  
    write_chunk(f, "IHDR", ihdr);
    write_chunk(f, "IDAT", z);
    write_chunk(f, "IEND", {});

    std::fclose(f);
    return true;
} 

src/gl_loader.hpp:


#pragma once

#include <cstddef>
#include <cstdint>
#include <windows.h>

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef float GLfloat; 
typedef unsigned char GLboolean;
typedef unsigned char GLubyte;
typedef unsigned int GLbitfield;
typedef char GLchar;
typedef std::ptrdiff_t GLintptr;
typedef std::ptrdiff_t GLsizeiptr;
typedef std::int64_t GLint64;
typedef std::uint64_t GLuint64;
typedef void* GLsync;

enum : GLenum {
    GL_FALSE = 0,  
    GL_TRUE = 1,
    GL_LINES = 0x0001,
    GL_POINTS = 0x0000,
    GL_TRIANGLES = 0x0004,
     GL_DEPTH_BUFFER_BIT = 0x0100,
    GL_COLOR_BUFFER_BIT = 0x4000,
    GL_SRC_ALPHA = 0x0302,
    GL_ONE_MINUS_SRC_ALPHA = 0x0303,
    GL_CULL_FACE = 0x0B44,
    GL_DEPTH_TEST = 0x0B71,
      GL_BLEND = 0x0BE2,
    GL_LEQUAL = 0x0203,
    GL_BACK = 0x0405, 
     GL_CCW = 0x0901, 
    GL_FLOAT = 0x1406,
   GL_UNSIGNED_BYTE = 0x1401,
  GL_TRIANGLE_STRIP=0x0005,

    GL_TEXTURE_2D = 0x0DE1,
  GL_TEXTURE0 = 0x84C0,
    GL_TEXTURE_MAG_FILTER = 0x2800,
    GL_TEXTURE_MIN_FILTER = 0x2801,
    GL_TEXTURE_WRAP_S = 0x2802,
    GL_TEXTURE_WRAP_T = 0x2803,
    GL_NEAREST = 0x2600,
    GL_CLAMP_TO_EDGE=0x812F,
    GL_RED = 0x1903,
   GL_RGBA = 0x1908,
    GL_R8 = 0x8229,
    GL_UNPACK_ALIGNMENT = 0x0CF5,
    GL_PACK_ALIGNMENT = 0x0D05,

    GL_ARRAY_BUFFER = 0x8892,
    GL_SHADER_STORAGE_BUFFER = 0x90D2,
    GL_DRAW_INDIRECT_BUFFER = 0x8F3F,  
    GL_COPY_READ_BUFFER = 0x8F36,
    GL_COPY_WRITE_BUFFER = 0x8F37,
      GL_STATIC_DRAW = 0x88E4,
    GL_DYNAMIC_DRAW = 0x88E8,
    GL_STREAM_READ = 0x88E1, 

    GL_VERTEX_SHADER = 0x8B31, 
    GL_FRAGMENT_SHADER = 0x8B30,
    GL_GEOMETRY_SHADER = 0x8DD9,
    GL_COMPUTE_SHADER = 0x91B9,
    GL_COMPILE_STATUS = 0x8B81,
    GL_LINK_STATUS = 0x8B82,
      GL_INFO_LOG_LENGTH = 0x8B84,

    GL_SHADER_STORAGE_BARRIER_BIT = 0x00002000,
    GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT=0x00000020,
     GL_COMMAND_BARRIER_BIT = 0x00000040,
    GL_BUFFER_UPDATE_BARRIER_BIT = 0x00000200,
     GL_RASTERIZER_DISCARD = 0x8C89,

    GL_SYNC_GPU_COMMANDS_COMPLETE = 0x9117,
    GL_SYNC_FLUSH_COMMANDS_BIT = 0x00000001,
    GL_ALREADY_SIGNALED = 0x911A,
    GL_TIMEOUT_EXPIRED = 0x911B,
    GL_CONDITION_SATISFIED = 0x911C,

    GL_TIME_ELAPSED = 0x88BF,
    GL_TIMESTAMP = 0x8E28,
   GL_QUERY_RESULT=0x8866,
    GL_QUERY_RESULT_AVAILABLE = 0x8867,

     GL_MULTISAMPLE = 0x809D, 
    GL_MAX_SHADER_STORAGE_BLOCK_SIZE = 0x90DE,
    GL_MAX_COMPUTE_WORK_GROUP_COUNT = 0x91BE,
  GL_MAX_COMPUTE_WORK_GROUP_SIZE = 0x91BF,
    GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS = 0x90EB,
    GL_VERSION = 0x1F02,
    GL_RENDERER = 0x1F01,
    GL_SHADING_LANGUAGE_VERSION=0x8B8C,
};

#define GL_FN_LIST(X)                                                          \
    X(void, Clear, (GLbitfield))                                               \
    X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat))                   \
  X(void, Viewport, (GLint, GLint, GLsizei, GLsizei))                         \
    X(void, Enable, (GLenum))                                                  \
    X(void, Disable, (GLenum))                                                 \
    X(void, DepthFunc, (GLenum))                                               \
      X(void, DepthMask, (GLboolean))                                            \
    X(void, BlendFunc, (GLenum, GLenum))                                       \
      X(void, CullFace, (GLenum))                                                \
    X(void, FrontFace, (GLenum))                                               \
     X(void, LineWidth, (GLfloat))                                              \
    X(void, DrawArrays, (GLenum, GLint, GLsizei))                               \
    X(const GLubyte*, GetString, (GLenum))                                     \
    X(void, GetIntegerv, (GLenum, GLint*))                                     \
    X(void, GetIntegeri_v, (GLenum, GLuint, GLint*))                           \
    X(GLenum, GetError, (void))                                                \
    X(void,PixelStorei, (GLenum, GLint))                                       \
    X(void,ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) \
     X(void, GenBuffers, (GLsizei, GLuint*))                                     \
    X(void, DeleteBuffers, (GLsizei, const GLuint*))                            \
    X(void, BindBuffer, (GLenum, GLuint))                                       \
    X(void,BufferData, (GLenum, GLsizeiptr, const void*, GLenum))              \
     X(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*))         \
    X(void, CopyBufferSubData, (GLenum, GLenum, GLintptr, GLintptr, GLsizeiptr)) \
    X(void, GetBufferSubData, (GLenum, GLintptr, GLsizeiptr, void*))            \
     X(void, BindBufferBase, (GLenum, GLuint, GLuint))                           \
    X(void,GenVertexArrays, (GLsizei, GLuint*))                                \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint*))                       \
    X(void, BindVertexArray, (GLuint))                                          \
    X(void, EnableVertexAttribArray, (GLuint))                                  \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void,VertexAttribDivisor, (GLuint, GLuint))                              \
    X(GLuint, CreateShader, (GLenum))                                           \
    X(void,ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
     X(void,CompileShader, (GLuint))                                            \
    X(void,GetShaderiv, (GLuint, GLenum, GLint*))                              \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))             \
    X(void, DeleteShader, (GLuint))                                             \
    X(GLuint, CreateProgram, (void))                                            \
    X(void, AttachShader, (GLuint, GLuint))                                     \
    X(void, DetachShader, (GLuint, GLuint))                                     \
    X(void, LinkProgram, (GLuint))                                              \
    X(void, GetProgramiv, (GLuint, GLenum, GLint*))                             \
    X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))            \
    X(void, DeleteProgram, (GLuint))                                            \
    X(void, UseProgram, (GLuint))                                               \
    X(GLint,GetUniformLocation, (GLuint, const GLchar*))                       \
    X(void, Uniform1i, (GLint, GLint))                                          \
    X(void, Uniform1f, (GLint, GLfloat))                                        \
    X(void, Uniform1ui, (GLint, GLuint))                                        \
    X(void, Uniform2f, (GLint, GLfloat, GLfloat))                               \
   X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat))                      \
      X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))             \
    X(void, Uniform4fv, (GLint, GLsizei, const GLfloat*))                       \
   X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*))      \
    X(void, GenTextures, (GLsizei, GLuint*))                                    \
    X(void,DeleteTextures, (GLsizei, const GLuint*))                           \
   X(void, BindTexture, (GLenum, GLuint))                                      \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint))                             \
    X(void, ActiveTexture, (GLenum))                                            \
    X(void, DrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei))             \
    X(void, DrawArraysIndirect, (GLenum, const void*))                          \
    X(void, DispatchCompute, (GLuint, GLuint, GLuint))                          \
    X(void, MemoryBarrier, (GLbitfield))                                        \
    X(GLsync,FenceSync, (GLenum, GLbitfield))                                  \
    X(GLenum, ClientWaitSync, (GLsync, GLbitfield, GLuint64))                   \
    X(void, DeleteSync, (GLsync))                                               \
    X(void,GenQueries, (GLsizei, GLuint*))                                     \
    X(void, DeleteQueries, (GLsizei, const GLuint*))                            \
    X(void, BeginQuery, (GLenum, GLuint))                                       \
    X(void, EndQuery, (GLenum))                                                 \
    X(void, GetQueryObjectuiv, (GLuint, GLenum, GLuint*))                      \
    X(void, QueryCounter, (GLuint, GLenum))                                    \
    X(void,GetQueryObjectui64v, (GLuint, GLenum, GLuint64*))

#define GL_DECLARE(ret, name, args)                                            \
    typedef ret(APIENTRY* PFN_gl##name) args;                                  \
    extern PFN_gl##name gl##name;
GL_FN_LIST(GL_DECLARE)  
#undef GL_DECLARE  

typedef HGLRC(APIENTRY* PFN_wglCreateContextAttribsARB)(HDC,HGLRC, const int*);
extern PFN_wglCreateContextAttribsARB wglCreateContextAttribsARB_ptr;

bool gl_load_functions();

const char* gl_error_string(GLenum err);

src/gl_loader.cpp:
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
}  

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

const char* gl_error_string(GLenum err)
{
    switch (err) {
        case 0x0500: return "GL_INVALID_ENUM";
        case 0x0501: return "GL_INVALID_VALUE";
        case 0x0502: return "GL_INVALID_OPERATION";
        case 0x0505: return "GL_OUT_OF_MEMORY";
        case 0x0506: return "GL_INVALID_FRAMEBUFFER_OPERATION";
        default: return "GL_NO_ERROR";
  }
}

src/font8x8.hpp:
#pragma once
static const unsigned char FONT8X8[96][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, 
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, 
   {0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00},
   {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00},
    {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, 
    {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00},
    {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, 
    {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, 
    {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, 
    {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, 
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, 
    {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00}, 
     {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06},
  {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, 
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00},
    {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00},  
    {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00},
    {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00}, 
    {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00},
    {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, 
    {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, 
    {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, 
    {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, 
    {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00}, 
    {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, 
     {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, 
      {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, 
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, 
    {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00},
    {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00},   
    {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, 
    {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, 
    {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, 
   {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, 
  {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, 
    {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00}, 
    {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, 
    {0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00}, 
    {0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00}, 
   {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, 
    {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, 
   {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, 
    {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, 
     {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, 
    {0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00}, 
    {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00}, 
    {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, 
    {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00},
  {0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00}, 
    {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, 
    {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, 
    {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, 
    {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, 
    {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00}, 
   {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00},
    {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00},
    {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, 
    {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00},  
    {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, 
    {0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00},
     {0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}, 
    {0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00}, 
      {0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00}, 
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, 
    {0x0C,0x0C,0x18,0x00,0x00,0x00,0x00,0x00}, 
   {0x00,0x00,0x1E,0x30,0x3E,0x33,0x6E,0x00}, 
    {0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0x00}, 
   {0x00,0x00,0x1E,0x33,0x03,0x33,0x1E,0x00}, 
    {0x38,0x30,0x30,0x3E,0x33,0x33,0x6E,0x00}, 
    {0x00,0x00,0x1E,0x33,0x3F,0x03,0x1E,0x00}, 
   {0x1C,0x36,0x06,0x0F,0x06,0x06,0x0F,0x00}, 
    {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x1F}, 
    {0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0x00}, 
    {0x0C,0x00,0x0E,0x0C,0x0C,0x0C,0x1E,0x00},  
    {0x30,0x00,0x30,0x30,0x30,0x33,0x33,0x1E}, 
   {0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0x00}, 
    {0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00},
    {0x00,0x00,0x33,0x7F,0x7F,0x6B,0x63,0x00},
    {0x00,0x00,0x1F,0x33,0x33,0x33,0x33,0x00}, 
    {0x00,0x00,0x1E,0x33,0x33,0x33,0x1E,0x00}, 
    {0x00,0x00,0x3B,0x66,0x66,0x3E,0x06,0x0F}, 
    {0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x78}, 
    {0x00,0x00,0x3B,0x6E,0x66,0x06,0x0F,0x00}, 
    {0x00,0x00,0x3E,0x03,0x1E,0x30,0x1F,0x00}, 
    {0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0x00}, 
     {0x00,0x00,0x33,0x33,0x33,0x33,0x6E,0x00}, 
    {0x00,0x00,0x33,0x33,0x33,0x1E,0x0C,0x00}, 
    {0x00,0x00,0x63,0x6B,0x7F,0x7F,0x36,0x00}, 
     {0x00,0x00,0x63,0x36,0x1C,0x36,0x63,0x00}, 
  {0x00,0x00,0x33,0x33,0x33,0x3E,0x30,0x1F}, 
    {0x00,0x00,0x3F,0x19,0x0C,0x26,0x3F,0x00}, 
   {0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0x00}, 
    {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00},  
    {0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0x00}, 
    {0x6E,0x3B,0x00,0x00,0x00,0x00,0x00,0x00}, 
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, 
};

src/selftest.cpp:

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

bool point_in_clip_space(const Mat4& vp, const Vec3& p)
{
    Vec4 c = vp * Vec4{p.x,p.y, p.z, 1.0f};
    return c.x >= -c.w && c.x <= c.w && c.y >= -c.w && c.y <= c.w && c.z >= -c.w && c.z <= c.w;
}

Camera test_camera() {
    Camera cam;
   cam.pos = {13.0f, 7.5f, -42.0f};
    cam.yaw = 0.9f;
    cam.pitch = -0.31f;
    cam.fov_y = 55.0f * 3.14159265358979f / 180.0f;
    cam.aspect = 1.777f;
    cam.z_near=0.1f;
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

}

int run_selftest() {
    g_failures = 0;
    std::printf("frustum culling self-test\n");

    
    {
        Camera cam=test_camera();
        Vec4 planes[6];
        Vec3 corners[8];  cam.frustum_planes(planes);
        cam.frustum_corners(corners);
        Mat4 vp = cam.view_proj();

        bool on_cube = true,three_planes = true, inside_all = true;
        for (int i = 0; i < 8; ++i) {
            Vec4 c = vp * Vec4{corners[i].x,corners[i].y, corners[i].z, 1.0f};
            float ndc[3] = {c.x / c.w,c.y / c.w, c.z / c.w};
            for (float v : ndc)
            {
                if (std::fabs(std::fabs(v) - 1.0f) > 1e-3f) on_cube = false; 
            }
            
            const float tol = 1e-4f * (corners[i] - cam.pos).length() + 0.01f;
            int touching = 0;
            for (int p = 0; p < 6; ++p) {  
                float d = planes[p].x * corners[i].x + planes[p].y * corners[i].y +
                          planes[p].z * corners[i].z+planes[p].w;
               if (d < -tol) inside_all = false;
                if (std::fabs(d) <= tol) ++touching;
            }
            if (touching != 3) three_planes = false;
        }
        check(on_cube, "frustum corners project onto the NDC cube");
        check(inside_all, "every corner is accepted by all 6 planes");
        check(three_planes, "every corner touches exactly 3 planes");
    }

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
            bool by_clip = point_in_clip_space(vp,p);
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

    {
        Scene s1 = scene_generate(2000); 
        Scene s2 = scene_generate(2000);
        bool same = s1.instances.size() == s2.instances.size();
        for (size_t i = 0; same && i < s1.instances.size(); ++i) {
            same = std::memcmp(&s1.instances[i],&s2.instances[i], sizeof(Instance)) == 0;
        }
        check(same, "scene generation is deterministic");

        Scene small = scene_generate(1000);
        Scene big = scene_generate(2000);
        bool stable = true;
        for (size_t i = 0; i < small.instances.size(); ++i)
        {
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

    std::printf("%s: %d failure(s)\n", g_failures ? "SELFTEST FAILED" : "SELFTEST PASSED", g_failures);
      return g_failures == 0 ? 0 : 1;
}
