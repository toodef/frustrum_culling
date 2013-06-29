#include "shaders.hpp"

// The GLSL sources are translated to text at build time by the compiler only as
// plain string literals; nothing here is preprocessed by GLSL.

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

// Ghost pass: everything the cull pass rejected, at 20% alpha. Instances that
// were visible are collapsed because the opaque pass already drew them.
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
uniform uint  uBase;    // first cube handled by this dispatch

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

// ---- geometry-shader culling variant (research mode) --------------------
// The vertex stage is deliberately trivial: it must run for EVERY cube,
// because a geometry shader sits downstream of it. That missing saving is one
// of the points this mode is meant to demonstrate.
const char* const CULLONLY_VS = R"GLSL(#version 430 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

// gl_InstanceID is not available in the geometry shader on this driver, so the
// vertex stage forwards it. This stage runs for every vertex of every cube: the
// harness keeps that cost because the real GS path pays it too.
flat out uint vInst;

void main() {
    vInst = uint(gl_InstanceID);
    gl_Position = vec4(aPos, 1.0);
}
)GLSL";

const char* const CULLONLY_GS = R"GLSL(#version 430 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;

layout(std430, binding = 0) buffer DrawArgs {
    uint uVertexCount;
    uint uInstanceCount;
    uint uFirstVertex;
    uint uBaseInstance;
};
layout(std430, binding = 1) writeonly buffer VisibleIdx { uint uVisible[]; };
layout(std430, binding = 2) readonly  buffer Spheres    { vec4 uSphere[]; };
layout(std430, binding = 4) buffer Claim                { uint uClaim[]; };

flat in uint vInst[];

uniform vec4 uPlanes[6];
uniform uint uFrame;

void main() {
    uint i = vInst[0];
    vec4 s = uSphere[i];
    float r = s.w;

    bool visible = true;
    for (int p = 0; p < 6; ++p) {
        if (dot(uPlanes[p].xyz, s.xyz) + uPlanes[p].w < -r) {
            visible = false;
            break;
        }
    }

    // A cube arrives as 12 primitives; exactly one of them may append the index.
    uint prev = atomicMax(uClaim[i], uFrame);
    if (visible && prev != uFrame) {
        uint slot = atomicAdd(uInstanceCount, 1u);
        uVisible[slot] = i;
    }
}
)GLSL";

const char* const PROC_POINTS_VS = R"GLSL(#version 430 core
// One vertex per cube: the cheapest possible feed for a per-cube cull, so the
// geometry shader runs once per cube instead of once per triangle.
flat out uint vInst;

void main() {
    vInst = uint(gl_InstanceID);
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
}
)GLSL";

const char* const PROC_POINTS_GS = R"GLSL(#version 430 core
layout(points) in;
layout(points, max_vertices = 0) out;

layout(std430, binding = 0) buffer DrawArgs {
    uint uVertexCount;
    uint uInstanceCount;
    uint uFirstVertex;
    uint uBaseInstance;
};
layout(std430, binding = 1) writeonly buffer VisibleIdx { uint uVisible[]; };

flat in uint vInst[];

uniform vec4  uPlanes[6];
uniform vec3  uHalfExtent;

// lowbias32 — identical in the C++ harness, so both sides test the same clouds
uint lo_bias(uint x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
float u01(uint h) { return float(h >> 8) * (1.0 / 16777216.0); }

vec4 proc_sphere(uint i) {
    uint h = lo_bias(i + 0x9e3779b9u);
    vec3 c = vec3(u01(lo_bias(h ^ 0x68bc21ebu)),
                  u01(lo_bias(h ^ 0x02e5be93u)),
                  u01(lo_bias(h ^ 0x967a889bu))) * 2.0 - 1.0;
    float r = mix(1.0, 5.0, u01(lo_bias(h ^ 0x368cc8b7u)));
    return vec4(c * uHalfExtent, r);
}

void main() {
    uint i = vInst[0];
    vec4 s = proc_sphere(i);
    bool visible = true;
    for (int p = 0; p < 6; ++p) {
        if (dot(uPlanes[p].xyz, s.xyz) + uPlanes[p].w < -s.w) { visible = false; break; }
    }
    if (visible) {
        uint slot = atomicAdd(uInstanceCount, 1u);
        uVisible[slot] = i;
    }
}
)GLSL";

const char* const PROC_TRI_VS = R"GLSL(#version 430 core
// Thirty-six vertices per cube, as a real mesh would be fed: the price of
// running the vertex stage for geometry that may be culled away.
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

flat out uint vInst;

void main() {
    vInst = uint(gl_InstanceID);
    gl_Position = vec4(aPos, 1.0);
}
)GLSL";

const char* const PROC_TRI_GS = R"GLSL(#version 430 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;

layout(std430, binding = 0) buffer DrawArgs {
    uint uVertexCount;
    uint uInstanceCount;
    uint uFirstVertex;
    uint uBaseInstance;
};
layout(std430, binding = 1) writeonly buffer VisibleIdx { uint uVisible[]; };
layout(std430, binding = 4) buffer Claim                { uint uClaim[]; };

flat in uint vInst[];

uniform vec4  uPlanes[6];
uniform vec3  uHalfExtent;
uniform uint  uFrame;

uint lo_bias(uint x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
float u01(uint h) { return float(h >> 8) * (1.0 / 16777216.0); }

vec4 proc_sphere(uint i) {
    uint h = lo_bias(i + 0x9e3779b9u);
    vec3 c = vec3(u01(lo_bias(h ^ 0x68bc21ebu)),
                  u01(lo_bias(h ^ 0x02e5be93u)),
                  u01(lo_bias(h ^ 0x967a889bu))) * 2.0 - 1.0;
    float r = mix(1.0, 5.0, u01(lo_bias(h ^ 0x368cc8b7u)));
    return vec4(c * uHalfExtent, r);
}

void main() {
    uint i = vInst[0];
    vec4 s = proc_sphere(i);
    bool visible = true;
    for (int p = 0; p < 6; ++p) {
        if (dot(uPlanes[p].xyz, s.xyz) + uPlanes[p].w < -s.w) { visible = false; break; }
    }
    // twelve invocations per cube: exactly one of them may append
    uint prev = atomicMax(uClaim[i], uFrame);
    if (visible && prev != uFrame) {
        uint slot = atomicAdd(uInstanceCount, 1u);
        uVisible[slot] = i;
    }
}
)GLSL";

const char* const GS_PASS_VS = R"GLSL(#version 430 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uViewProj;

// gl_InstanceID is not exposed in the geometry shader on this driver (the GS
// spec text is murky here), so the vertex stage forwards it as a flat varying.
flat out uint vInst;

void main() {
    vInst = uint(gl_InstanceID);
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* const GS_CULL = R"GLSL(#version 430 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;

layout(std430, binding = 0) buffer DrawArgs {
    uint uVertexCount;
    uint uInstanceCount;
    uint uFirstVertex;
    uint uBaseInstance;
};
layout(std430, binding = 1) writeonly buffer VisibleIdx { uint uVisible[]; };
layout(std430, binding = 2) readonly  buffer Instances  { vec4 uInst[]; };
layout(std430, binding = 3) writeonly buffer Flags      { uint uFlags[]; };
layout(std430, binding = 4) buffer Claim                { uint uClaim[]; };

flat in uint vInst[];

uniform vec4 uPlanes[6];
uniform uint uFrame;

void main() {
    uint i = vInst[0];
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

    // Each cube arrives as 12 independent triangles, so the test above runs
    // 12 times per cube while the index may only be appended once. Whether
    // gl_PrimitiveIDIn restarts per instance on an instanced draw is not
    // guaranteed, so the cube is claimed with an atomic stamp instead: exactly
    // one of the 12 invocations sees prev != uFrame and appends.
    uint prev = atomicMax(uClaim[i], uFrame);
    if (visible && prev != uFrame) {
        uint slot = atomicAdd(uInstanceCount, 1u);
        uVisible[slot] = i;
    }

    // Nothing is emitted on purpose: the pass only fills buffers and is run
    // with GL_RASTERIZER_DISCARD on.
}
)GLSL";

const char* const GS_PASS_FS = R"GLSL(#version 430 core
out vec4 outColor;
void main() { outColor = vec4(1.0); }
)GLSL";

const char* const LINE_VS = R"GLSL(#version 430 core
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
uniform vec2 uOffset;   // NDC nudge; several taps fake a thicker line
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
