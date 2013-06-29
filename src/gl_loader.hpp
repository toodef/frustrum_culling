// Minimal OpenGL 4.3+ loader for Win32/WGL: no GLFW, no GLEW, no glad.
// Every entry point (even the 1.1 ones) is resolved at runtime, so the code
// below never includes <GL/gl.h> and cannot clash with it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <windows.h>

// ---------------------------------------------------------------- types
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

// ---------------------------------------------------------------- constants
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
    GL_TRIANGLE_STRIP = 0x0005,

    GL_TEXTURE_2D = 0x0DE1,
    GL_TEXTURE0 = 0x84C0,
    GL_TEXTURE_MAG_FILTER = 0x2800,
    GL_TEXTURE_MIN_FILTER = 0x2801,
    GL_TEXTURE_WRAP_S = 0x2802,
    GL_TEXTURE_WRAP_T = 0x2803,
    GL_NEAREST = 0x2600,
    GL_CLAMP_TO_EDGE = 0x812F,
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
    GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT = 0x00000020,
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
    GL_QUERY_RESULT = 0x8866,
    GL_QUERY_RESULT_AVAILABLE = 0x8867,

    GL_MULTISAMPLE = 0x809D,
    GL_MAX_SHADER_STORAGE_BLOCK_SIZE = 0x90DE,
    GL_MAX_COMPUTE_WORK_GROUP_COUNT = 0x91BE,
    GL_MAX_COMPUTE_WORK_GROUP_SIZE = 0x91BF,
    GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS = 0x90EB,
    GL_VERSION = 0x1F02,
    GL_RENDERER = 0x1F01,
    GL_SHADING_LANGUAGE_VERSION = 0x8B8C,
};

// ---------------------------------------------------------------- entry points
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
    X(void, PixelStorei, (GLenum, GLint))                                       \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) \
    X(void, GenBuffers, (GLsizei, GLuint*))                                     \
    X(void, DeleteBuffers, (GLsizei, const GLuint*))                            \
    X(void, BindBuffer, (GLenum, GLuint))                                       \
    X(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum))              \
    X(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*))         \
    X(void, CopyBufferSubData, (GLenum, GLenum, GLintptr, GLintptr, GLsizeiptr)) \
    X(void, GetBufferSubData, (GLenum, GLintptr, GLsizeiptr, void*))            \
    X(void, BindBufferBase, (GLenum, GLuint, GLuint))                           \
    X(void, GenVertexArrays, (GLsizei, GLuint*))                                \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint*))                       \
    X(void, BindVertexArray, (GLuint))                                          \
    X(void, EnableVertexAttribArray, (GLuint))                                  \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void, VertexAttribDivisor, (GLuint, GLuint))                              \
    X(GLuint, CreateShader, (GLenum))                                           \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
    X(void, CompileShader, (GLuint))                                            \
    X(void, GetShaderiv, (GLuint, GLenum, GLint*))                              \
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
    X(GLint, GetUniformLocation, (GLuint, const GLchar*))                       \
    X(void, Uniform1i, (GLint, GLint))                                          \
    X(void, Uniform1f, (GLint, GLfloat))                                        \
    X(void, Uniform1ui, (GLint, GLuint))                                        \
    X(void, Uniform2f, (GLint, GLfloat, GLfloat))                               \
    X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat))                      \
    X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))             \
    X(void, Uniform4fv, (GLint, GLsizei, const GLfloat*))                       \
    X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*))      \
    X(void, GenTextures, (GLsizei, GLuint*))                                    \
    X(void, DeleteTextures, (GLsizei, const GLuint*))                           \
    X(void, BindTexture, (GLenum, GLuint))                                      \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint))                             \
    X(void, ActiveTexture, (GLenum))                                            \
    X(void, DrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei))             \
    X(void, DrawArraysIndirect, (GLenum, const void*))                          \
    X(void, DispatchCompute, (GLuint, GLuint, GLuint))                          \
    X(void, MemoryBarrier, (GLbitfield))                                        \
    X(GLsync, FenceSync, (GLenum, GLbitfield))                                  \
    X(GLenum, ClientWaitSync, (GLsync, GLbitfield, GLuint64))                   \
    X(void, DeleteSync, (GLsync))                                               \
    X(void, GenQueries, (GLsizei, GLuint*))                                     \
    X(void, DeleteQueries, (GLsizei, const GLuint*))                            \
    X(void, BeginQuery, (GLenum, GLuint))                                       \
    X(void, EndQuery, (GLenum))                                                 \
    X(void, GetQueryObjectuiv, (GLuint, GLenum, GLuint*))                      \
    X(void, QueryCounter, (GLuint, GLenum))                                    \
    X(void, GetQueryObjectui64v, (GLuint, GLenum, GLuint64*))

#define GL_DECLARE(ret, name, args)                                            \
    typedef ret(APIENTRY* PFN_gl##name) args;                                  \
    extern PFN_gl##name gl##name;
GL_FN_LIST(GL_DECLARE)
#undef GL_DECLARE

// wglCreateContextAttribsARB is a WGL extension, not core GL.
typedef HGLRC(APIENTRY* PFN_wglCreateContextAttribsARB)(HDC, HGLRC, const int*);
extern PFN_wglCreateContextAttribsARB wglCreateContextAttribsARB_ptr;

// Fills every pointer above; returns false (and prints what is missing) when the
// driver does not expose something the demo needs.
bool gl_load_functions();

// Reads back the driver's error queue; used by the self-test.
const char* gl_error_string(GLenum err);
