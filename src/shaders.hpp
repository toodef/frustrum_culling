#pragma once

// GLSL sources used by the demo. Definitions live in shaders.cpp: keeping
// them out of the header means no translation unit contains an unused
// static, so no compiler-specific "unused" attribute is needed here.

extern const char* const CUBE_VS_CPU;
extern const char* const CUBE_VS_GPU;
extern const char* const CUBE_FS;
extern const char* const GHOST_VS;
extern const char* const GHOST_FS;
extern const char* const CULL_CS;
// cull-only harness (6 sphere planes per cube, no per-cube colour/geometry)
extern const char* const CULLONLY_VS;
extern const char* const CULLONLY_GS;
// procedural variants: no per-cube storage at all, the sphere is hashed from the
// instance index; one GS invocation per cube (points feed) instead of twelve
extern const char* const PROC_POINTS_VS;
extern const char* const PROC_POINTS_GS;
extern const char* const PROC_TRI_VS;
extern const char* const PROC_TRI_GS;
extern const char* const GS_PASS_VS;
extern const char* const GS_CULL;
extern const char* const GS_PASS_FS;
extern const char* const LINE_VS;
extern const char* const LINE_FS;
extern const char* const TEXT_VS;
extern const char* const TEXT_FS;
