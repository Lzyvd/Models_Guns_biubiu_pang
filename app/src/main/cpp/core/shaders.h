// GLSL ES 3.00 sources for the gun simulator renderer.
#pragma once

static const char* kCommon = R"GLSL(
const float PI = 3.14159265359;
float saturate(float x) { return clamp(x, 0.0, 1.0); }
float ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
float hash13(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float vnoise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash13(i), b = hash13(i + vec3(1, 0, 0)), c = hash13(i + vec3(0, 1, 0)), d = hash13(i + vec3(1, 1, 0));
    float e = hash13(i + vec3(0, 0, 1)), g = hash13(i + vec3(1, 0, 1)), h = hash13(i + vec3(0, 1, 1)), k = hash13(i + vec3(1, 1, 1));
    return mix(mix(mix(a, b, f.x), mix(c, d, f.x), f.y), mix(mix(e, g, f.x), mix(h, k, f.x), f.y), f.z);
}
)GLSL";

// ---------------------------------------------------------------------------
static const char* kMeshVS = R"GLSL(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uModel;
uniform mat4 uViewProj;
uniform mat4 uNormalMat;
uniform mat4 uLightVP;
out vec3 vWorldPos;
out vec3 vNormal;
out vec3 vObjPos;
out vec3 vObjNormal;
out vec4 vShadowPos;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = mat3(uNormalMat) * aNormal;
    vObjPos = aPos;
    vObjNormal = aNormal;
    vShadowPos = uLightVP * wp;
    gl_Position = uViewProj * wp;
}
)GLSL";

static const char* kDepthFS = R"GLSL(#version 300 es
precision highp float;
void main() {}
)GLSL";

// ---------------------------------------------------------------------------
// Procedural photo-studio environment (z is up, towards the camera).
static const char* kEnvFn = R"GLSL(
vec3 envRadiance(vec3 d) {
    vec3 col = vec3(0.030, 0.033, 0.040);
    float z = d.z;
    if (z > 0.001) {
        vec2 p = d.xy / z * 600.0;
        float m = smoothstep(520.0, 180.0, abs(p.x)) * smoothstep(420.0, 150.0, abs(p.y));
        float g = saturate(0.5 + 0.5 * (-p.x * 0.0020 + p.y * 0.0026));
        col += vec3(1.0, 0.97, 0.92) * (0.22 + 1.25 * g * g) * m;
        col += vec3(0.045, 0.05, 0.06) * smoothstep(0.0, 0.4, z);
    } else {
        col = mix(col, vec3(0.40, 0.245, 0.12) * 0.62, smoothstep(0.02, -0.22, z));
    }
    if (d.x > 0.001) {   // cool fill panel on the right wall
        vec2 q = d.yz / d.x * 900.0;
        float m = smoothstep(520.0, 240.0, abs(q.x - 80.0)) * smoothstep(380.0, 150.0, abs(q.y - 330.0));
        col += vec3(0.72, 0.85, 1.0) * 2.4 * m;
    }
    if (d.y > 0.001) {   // warm strip light on the far wall
        vec2 q = d.xz / d.y * 900.0;
        float m = smoothstep(760.0, 420.0, abs(q.x)) * smoothstep(130.0, 45.0, abs(q.y - 240.0));
        col += vec3(1.0, 0.88, 0.70) * 3.2 * m;
    }
    if (d.x < -0.001) {  // dim left wall
        vec2 q = d.yz / -d.x * 900.0;
        float m = smoothstep(600.0, 250.0, abs(q.x)) * smoothstep(300.0, 100.0, abs(q.y - 200.0));
        col += vec3(1.0, 0.93, 0.85) * 0.9 * m;
    }
    return col;
}
)GLSL";

static const char* kFullVS = R"GLSL(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUv;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPos.xy, 0.0, 1.0);
}
)GLSL";

static const char* kEnvFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform int uFace;
uniform float uRoughness;
uniform float uSourceLod;
uniform int uIrradiance;
uniform samplerCube uSource;
)GLSL"
R"GLSL(
void main() {
    vec2 uv = vUv * 2.0 - 1.0;
    vec3 d;
    if (uFace == 0) d = vec3(1.0, -uv.y, -uv.x);
    else if (uFace == 1) d = vec3(-1.0, -uv.y, uv.x);
    else if (uFace == 2) d = vec3(uv.x, 1.0, uv.y);
    else if (uFace == 3) d = vec3(uv.x, -1.0, -uv.y);
    else if (uFace == 4) d = vec3(uv.x, -uv.y, 1.0);
    else d = vec3(-uv.x, -uv.y, -1.0);
    d = normalize(d);
    vec3 N = d;
    vec3 up = abs(N.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 T = normalize(cross(up, N));
    vec3 B = cross(N, T);
    vec3 acc = vec3(0.0);
    float wsum = 0.0;
    if (uIrradiance == 1) {
        const int NS = 96;
        for (int i = 0; i < NS; ++i) {
            float u = (float(i) + 0.5) / float(NS);
            float ph = float(i) * 2.39996323;
            float r = sqrt(u);
            vec3 l = vec3(r * cos(ph), r * sin(ph), sqrt(1.0 - u));
            vec3 dir = normalize(T * l.x + B * l.y + N * l.z);
            acc += textureLod(uSource, dir, uSourceLod).rgb;
        }
        oColor = vec4(acc / float(NS), 1.0);
        return;
    }
    if (uRoughness < 0.01) {
        oColor = vec4(envRadiance(N), 1.0);
        return;
    }
    float a = uRoughness * uRoughness;
    const int NS = 64;
    for (int i = 0; i < NS; ++i) {
        float u = (float(i) + 0.5) / float(NS);
        float ph = float(i) * 2.39996323;
        float ct = sqrt((1.0 - u) / (1.0 + (a * a - 1.0) * u));
        float st = sqrt(1.0 - ct * ct);
        vec3 h = vec3(st * cos(ph), st * sin(ph), ct);
        vec3 l = normalize(T * h.x + B * h.y + N * h.z);
        float nl = dot(N, l);
        if (nl > 0.0) {
            acc += envRadiance(l) * nl;
            wsum += nl;
        }
    }
    oColor = vec4(acc / max(wsum, 1e-4), 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
static const char* kMainFS = R"GLSL(#version 300 es
precision highp float;
precision highp sampler2DShadow;
in vec3 vWorldPos;
in vec3 vNormal;
in vec3 vObjPos;
in vec3 vObjNormal;
in vec4 vShadowPos;
layout(location = 0) out vec4 oColor;

uniform vec3 uCamPos;
uniform mat4 uNormalMat;
uniform mat4 uLightVP;
uniform vec3 uBaseColor;
uniform float uRoughness;
uniform float uMetallic;
uniform float uReflectance;
uniform vec3 uEmissive;
uniform int uDetail;            // 0 plain, 1 machined metal, 2 table, 3 grip
uniform float uTexOn;
uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform vec3 uTexOrigin;
uniform vec3 uTexU;
uniform vec3 uTexV;
uniform vec4 uTexXform;         // scale.xy, offset.zw
uniform float uNormalScale;
uniform float uGrain;           // micro bump strength (mm)
uniform float uWear;
uniform vec3 uWearColor;
uniform float uDecalOn;
uniform vec4 uDecalRect[4];     // x0, z0, x1, z1 (mm)
uniform vec4 uDecalTile[4];     // atlas u0, v0, uw, vh
uniform float uDecalSide[4];    // 0 off, -1 right side, +1 left side
uniform sampler2D uDecalTex;
uniform sampler2DShadow uShadowMap;
uniform sampler2D uShadowRaw;
uniform vec4 uShadowParams;     // texel uv, bias, penumbra scale, normal offset (mm)
uniform float uShadowOn;
uniform vec3 uKeyDir;
uniform vec3 uKeyColor;
uniform vec3 uFillDir;
uniform vec3 uFillColor;
uniform vec4 uFlashPos;         // xyz, radius
uniform vec3 uFlashColor;
uniform samplerCube uEnvMap;
uniform samplerCube uIrrMap;
uniform float uEnvMaxLod;
uniform float uReflection;
uniform sampler2D uAoTex;
uniform vec2 uInvRes;
uniform float uAoOn;
uniform float uClearcoat;
uniform int uDebug;
uniform vec4 uIdColor;
)GLSL"
R"GLSL(
float D_GGX(float NoH, float a) {
    float a2 = a * a;
    float d = (NoH * a2 - NoH) * NoH + 1.0;
    return a2 / (PI * d * d);
}
float V_SmithGGX(float NoV, float NoL, float a) {
    float a2 = a * a;
    float gv = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
    float gl = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-5);
}
vec3 F_Schlick(vec3 F0, float VoH) {
    float f = pow(1.0 - VoH, 5.0);
    return F0 + (1.0 - F0) * f;
}
vec3 envBRDF(vec3 F0, float rough, float NoV) {
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r = rough * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
    vec2 AB = vec2(-1.04, 1.04) * a004 + r.zw;
    return F0 * AB.x + AB.y;
}
vec2 vogel(int i, int n, float phi) {
    float r = sqrt((float(i) + 0.5) / float(n));
    float th = float(i) * 2.39996323 + phi;
    return r * vec2(cos(th), sin(th));
}
float shadowPCSS(vec3 wp, vec3 N, float NoL) {
    vec3 wo = wp + N * (uShadowParams.w * (1.0 - 0.6 * NoL));
    vec4 sp4 = uLightVP * vec4(wo, 1.0);
    vec3 sp = sp4.xyz / sp4.w * 0.5 + 0.5;
    if (sp.x < 0.0 || sp.x > 1.0 || sp.y < 0.0 || sp.y > 1.0 || sp.z > 1.0) return 1.0;
    float texel = uShadowParams.x;
    float phi = ign(gl_FragCoord.xy) * 6.2831853;
    float zr = sp.z - uShadowParams.y;
    float searchR = 0.016;
    float bsum = 0.0, bn = 0.0;
    for (int i = 0; i < 10; ++i) {
        vec2 o = vogel(i, 10, phi) * searchR;
        float d = texture(uShadowRaw, sp.xy + o).r;
        if (d < zr) { bsum += d; bn += 1.0; }
    }
    if (bn < 0.5) return 1.0;
    float pen = clamp((zr - bsum / bn) * uShadowParams.z, texel * 1.2, searchR);
    float s = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 o = vogel(i, 16, phi + 1.3) * pen;
        s += texture(uShadowMap, vec3(sp.xy + o, zr));
    }
    return s / 16.0;
}
vec3 bumpNormal(vec3 P, vec3 N, float h) {
    vec3 sx = dFdx(P), sy = dFdy(P);
    vec3 r1 = cross(sy, N), r2 = cross(N, sx);
    float det = dot(sx, r1);
    vec3 g = sign(det) * (dFdx(h) * r1 + dFdy(h) * r2);
    return normalize(abs(det) * N - g);
}
vec3 shadeLight(vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 diff, vec3 F0, float rough, float NoV) {
    float NoL = saturate(dot(N, L));
    if (NoL <= 0.0) return vec3(0.0);
    vec3 H = normalize(V + L);
    float NoH = saturate(dot(N, H));
    float VoH = saturate(dot(V, H));
    float a = max(rough * rough, 0.002);
    vec3 spec = D_GGX(NoH, a) * V_SmithGGX(NoV, NoL, a) * F_Schlick(F0, VoH);
    return (diff / PI + spec) * radiance * NoL;
}
void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorldPos);
    if (uDebug == 1) { oColor = vec4(normalize(vNormal) * 0.5 + 0.5, 1.0); return; }
    if (uDebug == 2) { oColor = vec4(fract(vWorldPos / 100.0), 1.0); return; }
    if (uDebug == 3) { oColor = vec4(vec3(1.0, 0.0, 0.0), 1.0); return; }
    if (uDebug == 5) { oColor = uIdColor; return; }
    if (uDebug == 6) { oColor = vec4(vec3(gl_FragCoord.z), 1.0); return; }
    vec3 base = uBaseColor;
    float rough = uRoughness;
    float metal = uMetallic;
    float ao = 1.0;
    float refl = uReflection;
    float coat = 0.0;

    if (uTexOn > 0.5) {
        vec3 rel = vObjPos - uTexOrigin;
        vec2 uv = vec2(dot(rel, uTexU), dot(rel, uTexV)) * uTexXform.xy + uTexXform.zw;
        vec4 at = texture(uAlbedoTex, uv);
        vec4 nt = texture(uNormalTex, uv);
        vec3 face = abs(vObjNormal);
        float facing = 1.0;
        if (uDetail == 3) {
            facing = smoothstep(0.25, 0.6, face.y);
            base = mix(base, at.rgb, facing);
        } else {
            base = at.rgb;
        }
        rough *= mix(1.0, nt.b * 2.0, facing);
        ao *= mix(1.0, nt.a, facing);
        vec2 nxy = (nt.rg * 2.0 - 1.0) * uNormalScale * facing;
        vec3 T = normalize(mat3(uNormalMat) * uTexU);
        vec3 B = normalize(mat3(uNormalMat) * uTexV);
        N = normalize(N + T * nxy.x + B * nxy.y);
    }

    if (uDetail == 1) {
        // machined metal: micro grain, roughness breakup, worn edges
        float n1 = vnoise(vObjPos * 1.7);
        float n2 = vnoise(vObjPos * 7.3 + 11.0);
        float n3 = vnoise(vObjPos * 0.37 + 5.0);
        rough = clamp(rough + (n1 - 0.5) * 0.10 + (n2 - 0.5) * 0.05 + (n3 - 0.5) * 0.08, 0.03, 1.0);
        if (uGrain > 0.0) N = bumpNormal(vWorldPos, N, (n2 * 0.65 + n1 * 0.35) * uGrain);
        if (uWear > 0.0) {
            vec3 dnx = dFdx(vNormal), dny = dFdy(vNormal);
            vec3 dpx = dFdx(vWorldPos), dpy = dFdy(vWorldPos);
            float curv = (dot(dnx, dpx) + dot(dny, dpy)) / max(dot(dpx, dpx) + dot(dpy, dpy), 1e-7);
            float w = smoothstep(0.35, 1.6, curv) * smoothstep(0.25, 0.75, n1 * 0.6 + n2 * 0.4 + (uWear - 0.5) * 0.6);
            w = clamp(w * uWear * 1.6, 0.0, 1.0);
            base = mix(base, uWearColor, w);
            metal = mix(metal, 1.0, w);
            rough = mix(rough, 0.30, w * 0.8);
        }
        if (uDecalOn > 0.5 && abs(vObjNormal.y) > 0.9) {
            float sy = vObjNormal.y > 0.0 ? 1.0 : -1.0;      // +1 left side, -1 right side
            vec3 T = normalize(mat3(uNormalMat) * vec3(1.0, 0.0, 0.0));
            vec3 B = normalize(mat3(uNormalMat) * vec3(0.0, 0.0, 1.0));
            for (int i = 0; i < 4; ++i) {
                float side = uDecalSide[i];
                if (side == 0.0 || side != sy) continue;
                vec2 duv = (vec2(vObjPos.x, vObjPos.z) - uDecalRect[i].xy) / (uDecalRect[i].zw - uDecalRect[i].xy);
                if (duv.x <= 0.0 || duv.x >= 1.0 || duv.y <= 0.0 || duv.y >= 1.0) continue;
                float u = sy > 0.0 ? 1.0 - duv.x : duv.x;
                vec4 dc = texture(uDecalTex, uDecalTile[i].xy + vec2(u, 1.0 - duv.y) * uDecalTile[i].zw);
                vec2 dn = dc.rg * 2.0 - 1.0;
                N = normalize(N + (T * (-sy) * dn.x + B * dn.y) * 0.9);
                ao *= mix(1.0, dc.b, 0.85);
                rough = clamp(rough + (1.0 - dc.b) * 0.15, 0.03, 1.0);
            }
        }
    } else if (uDetail == 2) {
        coat = uClearcoat;
    }

    float NoV = max(dot(N, V), 1e-3);
    vec3 F0 = mix(vec3(0.04 * uReflectance), base, metal);
    vec3 diff = base * (1.0 - metal);

    // geometric specular anti-aliasing
    vec3 Ng = normalize(vNormal);
    float kern = min(2.0 * length(fwidth(N)), 0.18);
    rough = sqrt(clamp(rough * rough + kern * kern, 0.0, 1.0));

    float sh = 1.0;
    float NoLkey = saturate(dot(Ng, uKeyDir));
    if (uShadowOn > 0.5) sh = shadowPCSS(vWorldPos, Ng, NoLkey);
    // also fade the key light on faces that are geometrically back-facing
    sh *= smoothstep(0.0, 0.08, dot(Ng, uKeyDir));

    vec3 col = vec3(0.0);
    col += shadeLight(N, V, uKeyDir, uKeyColor * sh, diff, F0, rough, NoV);
    col += shadeLight(N, V, uFillDir, uFillColor, diff, F0, rough, NoV);
    if (uFlashColor.r + uFlashColor.g + uFlashColor.b > 0.0) {
        vec3 lv = uFlashPos.xyz - vWorldPos;
        float d2 = dot(lv, lv);
        float att = 1.0 / (1.0 + d2 / (uFlashPos.w * uFlashPos.w));
        col += shadeLight(N, V, normalize(lv), uFlashColor * att, diff, F0, rough, NoV);
    }

    // image based lighting
    float ssao = 1.0;
    if (uAoOn > 0.5) ssao = texture(uAoTex, gl_FragCoord.xy * uInvRes).r;
    float aoc = ao * ssao;
    vec3 irr = texture(uIrrMap, N).rgb;
    vec3 R = reflect(-V, N);
    vec3 pre = textureLod(uEnvMap, R, rough * uEnvMaxLod).rgb;
    float so = saturate(pow(NoV + aoc, exp2(-16.0 * rough - 1.0)) - 1.0 + aoc);
    vec3 spec = pre * envBRDF(F0, rough, NoV) * refl;
    col += (diff * irr + spec * so) * aoc;
    if (coat > 0.0) {
        float Fc = 0.04 + 0.96 * pow(1.0 - NoV, 5.0);
        col += textureLod(uEnvMap, R, 0.05 * uEnvMaxLod).rgb * Fc * coat * refl * aoc;
    }
    col += uEmissive;
    oColor = vec4(col, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
static const char* kSaoFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uDepthTex;
uniform mat4 uInvProj;
uniform vec2 uPx;            // 1 / ao resolution
uniform float uRadius;       // world radius (mm)
uniform float uProjScale;    // pixels per unit at z = 1
uniform float uIntensity;
uniform int uSamples;
)GLSL"
R"GLSL(
vec3 viewPos(vec2 uv) {
    float d = texture(uDepthTex, uv).r;
    vec4 c = uInvProj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
    return c.xyz / c.w;
}
void main() {
    float d = texture(uDepthTex, vUv).r;
    if (d >= 0.99999) { oColor = vec4(1.0, 1.0, 0.0, 1.0); return; }
    vec3 P = viewPos(vUv);
    vec3 Pr = viewPos(vUv + vec2(uPx.x, 0.0)), Pl = viewPos(vUv - vec2(uPx.x, 0.0));
    vec3 Pu = viewPos(vUv + vec2(0.0, uPx.y)), Pd = viewPos(vUv - vec2(0.0, uPx.y));
    vec3 dx = abs(Pr.z - P.z) < abs(P.z - Pl.z) ? Pr - P : P - Pl;
    vec3 dy = abs(Pu.z - P.z) < abs(P.z - Pd.z) ? Pu - P : P - Pd;
    vec3 N = normalize(cross(dx, dy));
    float ssR = uRadius * uProjScale / max(-P.z, 1e-3);
    float phi = ign(gl_FragCoord.xy) * 6.2831853;
    float r2 = uRadius * uRadius;
    float sum = 0.0;
    int ns = uSamples;
    for (int i = 0; i < 24; ++i) {
        if (i >= ns) break;
        float a = (float(i) + 0.5) / float(ns);
        float th = a * 6.2831853 * 2.61 + phi;
        vec2 uv = vUv + vec2(cos(th), sin(th)) * (a * ssR) * uPx;
        vec3 Q = viewPos(uv);
        vec3 v = Q - P;
        float vv = dot(v, v);
        float vn = dot(v, N);
        float f = max(r2 - vv, 0.0);
        sum += f * f * f * max((vn - 0.25) / (vv + 0.02), 0.0);
    }
    float A = max(0.0, 1.0 - sum * uIntensity * 5.0 / (r2 * r2 * r2 * float(ns)));
    oColor = vec4(A, -P.z / 2000.0, 0.0, 1.0);
}
)GLSL";

static const char* kSaoBlurFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec2 uDir;
)GLSL"
R"GLSL(
void main() {
    vec2 c = texture(uTex, vUv).rg;
    float sum = c.r * 0.2270, w = 0.2270;
    float zc = c.g;
    for (int i = 1; i <= 4; ++i) {
        float g = i == 1 ? 0.1945 : (i == 2 ? 0.1216 : (i == 3 ? 0.0540 : 0.0162));
        for (int s = -1; s <= 1; s += 2) {
            vec2 t = texture(uTex, vUv + uDir * float(i * s)).rg;
            float wz = g * max(0.0, 1.0 - abs(t.g - zc) * 2500.0 / max(zc * 2000.0, 1.0) * 3.0);
            sum += t.r * wz;
            w += wz;
        }
    }
    oColor = vec4(sum / w, zc, 0.0, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
static const char* kSpriteVS = R"GLSL(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUv;
uniform mat4 uViewProj;
uniform vec3 uCenter;
uniform vec3 uAxisU;
uniform vec3 uAxisV;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uViewProj * vec4(uCenter + uAxisU * aPos.x + uAxisV * aPos.y, 1.0);
}
)GLSL";

static const char* kSpriteFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec4 uColor;
uniform float uSoft;     // soft particle fade against scene depth
uniform sampler2D uDepthTex;
uniform vec2 uInvRes;
uniform float uNear;
uniform float uFar;
uniform int uMode;       // 0 alpha blend, 1 additive, 2 laser beam
)GLSL"
R"GLSL(
void main() {
    vec4 t = texture(uTex, vUv);
    float a = t.a * uColor.a;
    if (uSoft > 0.0) {
        float d = texture(uDepthTex, gl_FragCoord.xy * uInvRes).r;
        float zs = uNear * uFar / (uFar - d * (uFar - uNear));
        float zp = gl_FragCoord.z;
        float zl = uNear * uFar / (uFar - zp * (uFar - uNear));
        a *= saturate((zs - zl) / uSoft);
    }
    if (uMode == 1) {
        oColor = vec4(t.rgb * uColor.rgb * a, 0.0);
    } else if (uMode == 2) {
        float c = 1.0 - abs(vUv.y * 2.0 - 1.0);
        float core = smoothstep(0.55, 1.0, c);
        float glow = c * c * c;
        float ends = smoothstep(0.0, 0.03, vUv.x) * smoothstep(1.0, 0.9, vUv.x);
        oColor = vec4(uColor.rgb * (core * 2.5 + glow * 0.6) * uColor.a * ends, 0.0);
    } else {
        oColor = vec4(uColor.rgb * t.rgb, a);
    }
}
)GLSL";

// ---------------------------------------------------------------------------
static const char* kBloomPrefilterFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec2 uPx;
uniform float uThreshold;
)GLSL"
R"GLSL(
vec3 pre(vec3 c) {
    float br = max(c.r, max(c.g, c.b));
    float knee = uThreshold * 0.6;
    float soft = clamp(br - uThreshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 1e-4);
    return c * max(soft, br - uThreshold) / max(br, 1e-4);
}
void main() {
    vec3 c = pre(texture(uTex, vUv + uPx * vec2(-1.0, -1.0)).rgb) + pre(texture(uTex, vUv + uPx * vec2(1.0, -1.0)).rgb)
           + pre(texture(uTex, vUv + uPx * vec2(-1.0, 1.0)).rgb) + pre(texture(uTex, vUv + uPx * vec2(1.0, 1.0)).rgb);
    oColor = vec4(min(c * 0.25, vec3(40.0)), 1.0);
}
)GLSL";

static const char* kBloomDownFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec2 uPx;
)GLSL"
R"GLSL(
void main() {
    vec3 a = texture(uTex, vUv + uPx * vec2(-2.0, -2.0)).rgb, b = texture(uTex, vUv + uPx * vec2(0.0, -2.0)).rgb, c = texture(uTex, vUv + uPx * vec2(2.0, -2.0)).rgb;
    vec3 d = texture(uTex, vUv + uPx * vec2(-2.0, 0.0)).rgb, e = texture(uTex, vUv).rgb, f = texture(uTex, vUv + uPx * vec2(2.0, 0.0)).rgb;
    vec3 g = texture(uTex, vUv + uPx * vec2(-2.0, 2.0)).rgb, h = texture(uTex, vUv + uPx * vec2(0.0, 2.0)).rgb, i = texture(uTex, vUv + uPx * vec2(2.0, 2.0)).rgb;
    vec3 j = texture(uTex, vUv + uPx * vec2(-1.0, -1.0)).rgb, k = texture(uTex, vUv + uPx * vec2(1.0, -1.0)).rgb;
    vec3 l = texture(uTex, vUv + uPx * vec2(-1.0, 1.0)).rgb, m = texture(uTex, vUv + uPx * vec2(1.0, 1.0)).rgb;
    vec3 o = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
    oColor = vec4(o, 1.0);
}
)GLSL";

static const char* kBloomUpFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec2 uPx;
uniform float uWeight;
)GLSL"
R"GLSL(
void main() {
    vec3 o = texture(uTex, vUv).rgb * 4.0;
    o += (texture(uTex, vUv + uPx * vec2(-1.0, 0.0)).rgb + texture(uTex, vUv + uPx * vec2(1.0, 0.0)).rgb
        + texture(uTex, vUv + uPx * vec2(0.0, -1.0)).rgb + texture(uTex, vUv + uPx * vec2(0.0, 1.0)).rgb) * 2.0;
    o += texture(uTex, vUv + uPx * vec2(-1.0, -1.0)).rgb + texture(uTex, vUv + uPx * vec2(1.0, -1.0)).rgb
       + texture(uTex, vUv + uPx * vec2(-1.0, 1.0)).rgb + texture(uTex, vUv + uPx * vec2(1.0, 1.0)).rgb;
    oColor = vec4(o / 16.0 * uWeight, 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
static const char* kCompositeFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uHdr;
uniform sampler2D uBloomTex;
uniform float uBloomStrength;
uniform float uExposure;
uniform float uWhite;
uniform float uVignette;
uniform float uGrainAmt;
uniform float uTime;
uniform int uBgMode;       // 0 scene, 1 studio backdrop
uniform int uRaw;          // debug: output linear HDR without tone mapping
uniform float uAspect;
uniform float uFade;       // overall fade to black (used when switching)
)GLSL"
R"GLSL(
vec3 RRTAndODTFit(vec3 v) {
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return a / b;
}
vec3 aces(vec3 c) {
    const mat3 inM = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    const mat3 outM = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    return clamp(outM * RRTAndODTFit(inM * c), 0.0, 1.0);
}
vec3 toSrgb(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}
void main() {
    vec4 h = texture(uHdr, vUv);
    vec3 c = h.rgb;
    if (uBgMode == 1) {
        vec2 p = (vUv - vec2(0.5, 0.46)) * vec2(uAspect, 1.0);
        float r = length(p);
        vec3 bg = mix(vec3(0.105, 0.115, 0.13), vec3(0.012, 0.014, 0.018), smoothstep(0.0, 0.95, r));
        bg += vec3(0.20, 0.13, 0.05) * 0.10 * smoothstep(0.75, 0.0, abs(p.y + 0.5)) * smoothstep(1.1, 0.2, abs(p.x));
        c = mix(bg, c, h.a);
    }
    if (uRaw == 1) { oColor = vec4(c, 1.0); return; }
    c += texture(uBloomTex, vUv).rgb * uBloomStrength;
    c *= uExposure;
    vec2 q = vUv - 0.5;
    c *= mix(1.0, smoothstep(0.95, 0.25, length(q * vec2(1.0, 0.9))), uVignette);
    c = aces(c);
    c = toSrgb(c);
    c += (ign(gl_FragCoord.xy + fract(uTime) * 61.0) - 0.5) * uGrainAmt;
    c = mix(c, vec3(1.0), uWhite);
    c *= uFade;
    oColor = vec4(c, dot(c, vec3(0.299, 0.587, 0.114)));
}
)GLSL";

static const char* kFxaaFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uTex;
uniform vec2 uPx;
uniform int uEnable;
)GLSL"
R"GLSL(
void main() {
    vec3 rgbM = texture(uTex, vUv).rgb;
    if (uEnable == 0) { oColor = vec4(rgbM, 1.0); return; }
    vec3 rgbNW = texture(uTex, vUv + vec2(-1.0, -1.0) * uPx).rgb;
    vec3 rgbNE = texture(uTex, vUv + vec2(1.0, -1.0) * uPx).rgb;
    vec3 rgbSW = texture(uTex, vUv + vec2(-1.0, 1.0) * uPx).rgb;
    vec3 rgbSE = texture(uTex, vUv + vec2(1.0, 1.0) * uPx).rgb;
    const vec3 luma = vec3(0.299, 0.587, 0.114);
    float lNW = dot(rgbNW, luma), lNE = dot(rgbNE, luma), lSW = dot(rgbSW, luma), lSE = dot(rgbSE, luma), lM = dot(rgbM, luma);
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), ((lNW + lSW) - (lNE + lSE)));
    float dirReduce = max((lNW + lNE + lSW + lSE) * 0.03125, 0.0078125);
    float rcp = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcp, vec2(-8.0), vec2(8.0)) * uPx;
    vec3 a = 0.5 * (texture(uTex, vUv + dir * (1.0 / 3.0 - 0.5)).rgb + texture(uTex, vUv + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 b = a * 0.5 + 0.25 * (texture(uTex, vUv + dir * -0.5).rgb + texture(uTex, vUv + dir * 0.5).rgb);
    float lB = dot(b, luma);
    oColor = vec4((lB < lMin || lB > lMax) ? a : b, 1.0);
}
)GLSL";

static const char* kBlitFS = R"GLSL(#version 300 es
precision highp float;
in vec2 vUv;
layout(location = 0) out vec4 oColor;
uniform sampler2D uTex;
void main() { oColor = vec4(texture(uTex, vUv).rgb, 1.0); }
)GLSL";
