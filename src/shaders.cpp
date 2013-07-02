#include "shaders.hpp"

// GLSL sources. Every block here is compiled at run time; the C++ side only
// carries the text.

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

const char* const MASK_CS = R"GLSL(#version 430 core
// Writes a one-bit-per-cube visibility mask. The test is an axis-aligned box
// against the six frustum planes: the plane's support radius is the projected
// extent of the box, |nx|*hx + |ny|*hy + |nz|*hz.
//
// 64 threads per group -> 64 bits = two 32-bit words, assembled in shared memory
// so the mask is written without a single global atomic.
layout(local_size_x = 64) in;

layout(std430, binding = 5) writeonly buffer Mask      { uint uMask[]; };
layout(std430, binding = 2) readonly  buffer Instances { vec4 uInst[]; };

uniform vec4  uPlanes[6];
uniform uint  uTotal;
uniform uint  uBase;        // first cube handled by this dispatch
uniform uint  uProcedural;  // 0: read the instance buffer, 1: hash from the index
uniform vec3  uHalfExtent;  // cloud half extents, procedural path only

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
            h = vec3(1.0);  // unit cubes, matching the CPU side byte for byte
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
