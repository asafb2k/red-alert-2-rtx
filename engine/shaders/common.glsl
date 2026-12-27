#ifndef RA2R_COMMON_GLSL
#define RA2R_COMMON_GLSL

const float PI      = 3.14159265359;
const float INV_PI  = 0.31830988618;
const float TWO_PI  = 6.28318530718;

const uint INST_FLAG_TERRAIN      = 1u << 0;
const uint INST_FLAG_WATER        = 1u << 1;
const uint INST_FLAG_ALPHA_MASK   = 1u << 2;
const uint INST_FLAG_DOUBLE_SIDED = 1u << 3;
const uint INST_FLAG_CAST_SHADOW  = 1u << 4;
const uint INST_FLAG_GLASS        = 1u << 5;
const uint INST_FLAG_SELECTED     = 1u << 6;
const uint INST_FLAG_LOW_POWER    = 1u << 7;

const uint MAT_FLAG_HAS_ALB   = 1u << 0;
const uint MAT_FLAG_HAS_NRM   = 1u << 1;
const uint MAT_FLAG_HAS_ORM   = 1u << 2;
const uint MAT_FLAG_HAS_EMS   = 1u << 3;
const uint MAT_FLAG_HAS_HCM   = 1u << 4;
const uint MAT_FLAG_TERRAIN   = 1u << 5;
const uint MAT_FLAG_GLASS     = 1u << 6;
const uint MAT_FLAG_ALPHA_CUT = 1u << 7;

struct GpuInstance {
    uint64_t vertexAddr;
    uint64_t indexAddr;
    uint materialIdx;
    uint flags;
    uint objectId;
    float clipWorldY;
    vec4 teamColor;
    mat4 model;
    mat4 prevModel;
};

struct GpuMaterial {
    vec4 baseColorFactor;
    vec4 emissiveFactor;
    vec4 pbrParams;   // x=roughness, y=metallic, z=aoStrength, w=clearcoat
    uvec4 tex0;       // x=alb, y=nrm, z=orm, w=ems
    uvec4 tex1;       // x=hcm, y=flags, z=uvScaleBits, w=alphaCutoffBits
    vec4 extra;       // x=ior, y=glassF0, z=teamBoost, w=pad
};

struct GpuLight {
    vec4 posRadius;
    vec4 colorIntensity;
    vec4 params;      // x=sourceRadius, y=castShadow, z=type, w=pad
};

layout(set = 0, binding = 0, std140) uniform FrameUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 invView;
    mat4 invProj;
    mat4 invViewProj;
    mat4 prevViewProj;
    vec4 cameraPosTime;      // xyz=camPos, w=time
    vec4 sunDirAngle;        // xyz=sunDir, w=sunAngularRadius
    vec4 sunColorIntensity;  // rgb=color, w=intensity
    vec4 skyZenithExposure;  // rgb=zenith, w=exposure
    vec4 skyHorizonFog;      // rgb=horizon, w=fogDensity
    vec4 groundAmbient;      // rgb=groundTint, w=ambientIntensity
    vec4 rtParams;           // x=rtxEnabled, y=splitEnabled, z=splitX, w=frameIdxFloat
    vec4 rtQuality;          // x=shadowRays, y=aoRays, z=aoRadius, w=giStrength
    vec4 waterParams;        // x=waterLevel, y=waveStrength, z=mirrorStrength, w=clarity
    vec4 resolutionParams;   // x=width, y=height, z=1/w, w=1/h
    vec4 lookParams;         // x=contrast, y=saturation, z=sharpen, w=bloomIntensity
    uvec4 counts;            // x=numLights, y=numInstances, z=frameIdx, w=todPreset
    uvec4 terrainTexIds;     // x=splatDecalTex
    vec4  terrainBounds;     // x=minX, y=minZ, z=invSizeX, w=invSizeZ
    uvec4 terrainLayers[7];  // 0=grass, 1=dirt, 2=pebbles, 3=cliff, 4=asphalt, 5=concrete, 6=ore_gold (xyz=alb,nrm,orm)
} ubo;

uint pcgHash(uint v) {
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float rand01(inout uint seed) {
    seed = pcgHash(seed);
    return float(seed & 0x00FFFFFFu) / 16777216.0;
}

vec3 reconstructWorldPos(vec2 uv, float depth) {
    vec4 clip = vec4(uv * 2.0 - 1.0, depth, 1.0);
    vec4 world = ubo.invViewProj * clip;
    return world.xyz / max(world.w, 1e-6);
}

void buildONB(vec3 n, out vec3 b1, out vec3 b2) {
    float s = (n.z >= 0.0) ? 1.0 : -1.0;
    float a = -1.0 / (s + n.z);
    float b = n.x * n.y * a;
    b1 = vec3(1.0 + s * n.x * n.x * a, s * b, -s * n.x);
    b2 = vec3(b, s + n.y * n.y * a, -n.y);
}

vec3 sampleCosineHemisphere(vec2 u, vec3 n) {
    float r = sqrt(max(u.x, 0.0));
    float phi = TWO_PI * u.y;
    vec3 localDir = vec3(r * cos(phi), r * sin(phi), sqrt(max(0.0, 1.0 - u.x)));
    vec3 b1, b2;
    buildONB(n, b1, b2);
    return normalize(b1 * localDir.x + b2 * localDir.y + n * localDir.z);
}

vec3 sampleGGXHalfVector(vec2 u, vec3 n, float roughness) {
    float a = max(roughness * roughness, 0.002);
    float a2 = a * a;
    float phi = TWO_PI * u.x;
    float cosTheta = sqrt((1.0 - u.y) / (1.0 + (a2 - 1.0) * u.y));
    float sinTheta = sqrt(max(0.0, 1.0 - cosTheta * cosTheta));
    vec3 hLocal = vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
    vec3 b1, b2;
    buildONB(n, b1, b2);
    return normalize(b1 * hLocal.x + b2 * hLocal.y + n * hLocal.z);
}

float D_GGX(float NdotH, float alpha) {
    float a2 = alpha * alpha;
    float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-6);
}

float G_SmithGGX(float NdotV, float NdotL, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    float gv = NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
    float gl = NdotL / max(NdotL * (1.0 - k) + k, 1e-5);
    return gv * gl;
}

vec3 F_Schlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 evalDirectBRDF(vec3 N, vec3 V, vec3 L, vec3 albedo, float roughness, float metallic, float clearcoat) {
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 1e-4);
    if (NdotL <= 0.0) return vec3(0.0);

    vec3 H = normalize(V + L);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    float dielectricF0 = mix(0.04, 0.10, smoothstep(0.30, 0.10, roughness));
    vec3 F0 = mix(vec3(dielectricF0), albedo, metallic);

    float alpha = max(roughness * roughness, 0.002);
    float D = D_GGX(NdotH, alpha);
    float G = G_SmithGGX(NdotV, NdotL, roughness);
    vec3  F = F_Schlick(VdotH, F0);

    vec3 spec = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    spec = spec / (1.0 + max(max(spec.r, spec.g), spec.b) * 0.25);

    vec3 kD = (1.0 - F) * (1.0 - metallic);
    vec3 diff = kD * albedo * INV_PI;

    if (clearcoat > 0.01) {
        float coatR = 0.22;
        float Dc = D_GGX(NdotH, coatR * coatR);
        float Gc = G_SmithGGX(NdotV, NdotL, coatR);
        float Fc = 0.04 + 0.96 * pow(1.0 - VdotH, 5.0);
        spec += vec3(clearcoat * 0.45 * (Dc * Gc * Fc) / max(4.0 * NdotV * NdotL, 1e-4));
    }

    return (diff + spec) * NdotL;
}

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm2D(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        v += a * noise2D(p);
        p = rot * p * 2.03 + vec2(17.1, 31.7);
        a *= 0.5;
    }
    return v;
}

// Physical Rayleigh/Mie Sky Dome + Volumetric Cumulus Cloud Layers + Sun Disk
vec3 evalSky(vec3 dir, bool includeSunDisk) {
    dir = normalize(dir);
    vec3 sunDir = normalize(ubo.sunDirAngle.xyz);
    vec3 zenith = ubo.skyZenithExposure.rgb;
    vec3 horizon = ubo.skyHorizonFog.rgb;
    vec3 groundTint = ubo.groundAmbient.rgb;

    float up = dir.y;
    vec3 sky;
    if (up >= 0.0) {
        // Rayleigh vertical gradient
        float h = pow(1.0 - clamp(up, 0.0, 1.0), 2.8);
        sky = mix(zenith, horizon, h);

        // Mie forward scattering + solar aureole
        float cosS = max(dot(dir, sunDir), 0.0);
        float mie = pow(cosS, 8.0) * 0.35 + pow(cosS, 64.0) * 0.75 + pow(cosS, 320.0) * 1.4;
        sky += ubo.sunColorIntensity.rgb * mie * clamp(ubo.sunColorIntensity.w * 0.22, 0.08, 2.2);

        // Multi-layer volumetric cumulus clouds with silver-lining self-shadowing
        if (up > 0.025) {
            vec2 wind = vec2(ubo.cameraPosTime.w * 0.015, ubo.cameraPosTime.w * 0.008);
            vec2 cloudUV = dir.xz / (up + 0.16) * 0.95 + wind;
            float baseC = fbm2D(cloudUV);
            float billow = fbm2D(cloudUV * 2.4 + vec2(3.7, -2.1));
            float density = smoothstep(0.44, 0.80, baseC * 0.68 + billow * 0.32) * smoothstep(0.025, 0.18, up);

            // Sample slightly toward sun for volumetric cloud depth shading
            vec2 sunStep = sunDir.xz / max(abs(sunDir.y) + 0.25, 0.25) * 0.14;
            float shadowSample = fbm2D(cloudUV + sunStep);
            float selfShadow = clamp(1.0 - (shadowSample - baseC) * 2.6, 0.35, 1.15);

            float silverLining = pow(cosS, 5.0) * 0.65;
            vec3 cloudDark = mix(zenith * 0.75, horizon * 0.78, 0.6);
            vec3 cloudBright = vec3(1.0, 0.98, 0.95) * (0.45 + 0.32 * ubo.sunColorIntensity.w);
            vec3 cloudCol = mix(cloudDark, cloudBright, clamp(selfShadow * 0.75 + silverLining, 0.0, 1.0));
            if (ubo.counts.w == 4u) {
                cloudCol *= 0.26;
            }
            sky = mix(sky, cloudCol, density * 0.68);
        }

        if (includeSunDisk) {
            float sunCos = dot(dir, sunDir);
            float disk = smoothstep(0.99935, 0.99988, sunCos);
            sky += ubo.sunColorIntensity.rgb * ubo.sunColorIntensity.w * disk * 7.5;
        }
    } else {
        float down = clamp(-up, 0.0, 1.0);
        sky = mix(horizon * 0.68, groundTint * 0.35, pow(down, 0.6));
    }
    return sky;
}

// Smooth multi-octave liquid water normal: macro swells + dual-octave animated capillary ripples
// (distance-attenuated so reflections ripple crisply with zero far-field aliasing or specular fireflies!)
vec3 evalWaterNormalLOD(vec2 xz, float t, float strength, float viewDist) {
    vec2 dX = vec2(0.0);
    float s = strength * 0.21;

    // Macro harbor/river swell trains
    float p1 = dot(xz, vec2(0.52, 0.34)) + t * 1.05;
    dX += vec2(0.52, 0.34) * cos(p1) * 0.32;

    float p2 = dot(xz, vec2(-0.42, 0.74)) + t * 1.32;
    dX += vec2(-0.42, 0.74) * cos(p2) * 0.26;

    float p3 = dot(xz, vec2(1.04, -0.64)) - t * 1.68;
    dX += vec2(1.04, -0.64) * cos(p3) * 0.16;

    float p4 = dot(xz, vec2(-1.46, -0.92)) + t * 2.08;
    dX += vec2(-1.46, -0.92) * cos(p4) * 0.11;

    float p5 = dot(xz, vec2(2.38, 1.62)) - t * 2.55;
    dX += vec2(2.38, 1.62) * cos(p5) * 0.068;

    // Capillary Octave 1: animated cross-wind wavelets (ripples live Kirov/Prism/Tesla/sky reflections!)
    float capFade1 = 1.0 / (1.0 + max(viewDist - 12.0, 0.0) * 0.022);
    vec2 drift1 = xz + vec2(t * 0.42, -t * 0.28);
    float c1a = dot(drift1, vec2(4.65, -2.90)) + t * 3.25;
    float c1b = dot(drift1, vec2(-3.20, 5.15)) - t * 3.70;
    float c1c = dot(drift1, vec2(5.90,  3.85)) + t * 4.10;
    dX += (vec2(4.65, -2.90) * cos(c1a) * 0.024
         + vec2(-3.20, 5.15) * cos(c1b) * 0.021
         + vec2(5.90,  3.85) * cos(c1c) * 0.015) * capFade1;

    // Capillary Octave 2: fine micro-ripples (foreground/midground liquid shimmer, cleanly filtered at distance!)
    float capFade2 = 1.0 / (1.0 + max(viewDist - 8.0, 0.0) * 0.055);
    vec2 drift2 = xz + vec2(-t * 0.34, t * 0.46);
    float c2a = dot(drift2, vec2(9.60,  6.10)) - t * 5.20;
    float c2b = dot(drift2, vec2(-7.80, 10.40)) + t * 5.85;
    float c2c = dot(drift2, vec2(12.20, -8.30)) + t * 6.40;
    dX += (vec2(9.60,  6.10) * cos(c2a) * 0.0085
         + vec2(-7.80, 10.40) * cos(c2b) * 0.0072
         + vec2(12.20, -8.30) * cos(c2c) * 0.0052) * capFade2;

    return normalize(vec3(-dX.x * s, 1.0, -dX.y * s));
}

vec3 evalWaterNormal(vec2 xz, float t, float strength) {
    return evalWaterNormalLOD(xz, t, strength, 24.0);
}

// Bold, hue-safe integrated team color (Allied Cobalt #1D63D8 / Soviet Crimson #C81E1E)
// Preserves paint wear, surface value modulation, and full metallic/clearcoat specular pop!
vec3 applyTeamColor(vec3 baseAlb, vec3 teamRgb, float hcmMask, float teamBoost) {
    if (hcmMask <= 0.12) return baseAlb;
    float m = smoothstep(0.12, 0.35, hcmMask);
    float baseLum = dot(baseAlb, vec3(0.2126, 0.7152, 0.0722));
    // Keep neutral wear/grime structure while keeping bold readable faction paint
    float wear = clamp(baseLum / 0.58, 0.42, 1.25);
    vec3 painted = teamRgb * wear * max(teamBoost, 1.15);
    float pLum = dot(painted, vec3(0.2126, 0.7152, 0.0722));
    if (pLum > 0.56) {
        painted *= (0.56 + 0.16 * tanh((pLum - 0.56) * 2.4)) / max(pLum, 1e-4);
    }
    return mix(baseAlb, painted, clamp(m, 0.0, 1.0));
}

bool isPixelRtxEnabled(vec2 uv) {
    if (ubo.rtParams.y > 0.5) {
        return uv.x >= ubo.rtParams.z;
    }
    return ubo.rtParams.x > 0.5;
}

#endif // RA2R_COMMON_GLSL
