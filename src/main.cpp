#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <windows.h>

#include "app.hpp"
#include "gl_loader.hpp"

int run_selftest();

// WGL extension constants (mingw's wingdi.h does not define them)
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
    using clock = std::chrono::steady_clock;
    static const clock::time_point t0 = clock::now();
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
                args.width = w;
                args.height = h;
            }
        } else {
            std::fprintf(stderr, "ignoring unknown argument: %s\n", a.c_str());
        }
    }
    if (args.count < 1000) args.count = 1000;
    // the harness keeps only a 16-byte sphere per cube, so it goes further than
    // the full pipeline, which is capped by the 1 GB SSBO limit (~22M instances)
    const size_t max_count = args.cull_only ? 500000000 : 20000000;
    if (args.count > max_count) args.count = max_count;
    if (!args.shot.empty() && args.frames < 0) args.frames = 160;
}

// Index into the Key enum; -1 = not mapped, 15 = ESC (handled as quit).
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
        case VK_OEM_4: return 13;  // [
        case VK_OEM_6: return 14;  // ]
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
        RECT clip{tl.x, tl.y, br.x, br.y};
        ClipCursor(&clip);
    } else {
        ClipCursor(nullptr);
        ShowCursor(TRUE);
    }
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CLOSE:
            g_quit = true;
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
            if (idx == 15) {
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
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, nullptr, &size,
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
    HWND hwnd = nullptr;
    HDC dc = nullptr;
    HGLRC rc = nullptr;
    PFN_wglCreateContextAttribsARB create_ctx = nullptr;
    PFN_wglChoosePixelFormatARB choose_format = nullptr;
};

// Dummy window + legacy context purely to resolve the WGL extensions.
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
    pfd.cColorBits = 32;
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

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // keep the log ordered when redirected
    Args args;
    parse_args(argc, argv, args);
    if (args.selftest) return run_selftest();

    HINSTANCE inst = GetModuleHandleA(nullptr);

    // ---- probe: extension pointers + MSAA-capable pixel format ----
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
        attribs[n++] = WGL_DOUBLE_BUFFER_ARB, attribs[n++] = GL_TRUE;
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

    // ---- real window ----
    WNDCLASSA wc{};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "frustrum_culling";
    RegisterClassA(&wc);

    RECT rect{0, 0, args.width, args.height};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowA("frustrum_culling", "C++ / OpenGL | Frustum culling: CPU vs GPU",
                              WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                              rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                              inst, nullptr);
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

    // ---- core context, newest available first ----
    HGLRC glrc = nullptr;
    const int versions[3][2] = {{4, 6}, {4, 5}, {4, 3}};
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
    if (!wglMakeCurrent(dc, glrc)) {
        std::fprintf(stderr, "wglMakeCurrent failed\n");
        return 1;
    }
    // only now, with a core context current, can wglGetProcAddress resolve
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

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    if (args.msaa > 0) glEnable(GL_MULTISAMPLE);
    glClearColor(0.035f, 0.045f, 0.070f, 1.0f);

    App app(args);
    g_app = &app;
    if (args.cull_only) {
        if (!app.init_cull_bench()) {
            std::fprintf(stderr, "cull bench init failed\n");
            return 1;
        }
        app.run_cull_bench(args.frames > 0 ? static_cast<int>(args.frames) : 30);
        app.shutdown();
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(glrc);
        ReleaseDC(hwnd, dc);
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

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    const long shot_frame = args.frames > 0 ? args.frames / 2 : 120;
    bool shot_done = false;
    double last = now_seconds();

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
                        static_cast<double>(app.fps()), cull_mode_label(app.mode()),
                        app.stats().visible, app.stats().total);
            std::fflush(stdout);
        }
        if (args.frames > 0 && app.frame_index() >= args.frames) break;
    }

    if (args.frames > 0) {
        const long n = app.bench_frames();
        if (n > 0) {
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
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(glrc);
    ReleaseDC(hwnd, dc);
    DestroyWindow(hwnd);
    return 0;
}
