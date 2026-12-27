#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_nonuniform_qualifier : require

#include "common.glsl"

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inWorldNormal;
layout(location = 2) in vec4 inWorldTangent;
layout(location = 3) in vec2 inUV;
layout(location = 4) in vec4 inCurClip;
layout(location = 5) in vec4 inPrevClip;
layout(location = 6) flat in uint inInstanceIndex;

layout(set = 0, binding = 2, std430) readonly buffer InstanceBuffer {
    GpuInstance instances[];
};
layout(set = 0, binding = 3, std430) readonly buffer MaterialBuffer {
    GpuMaterial materials[];
};
layout(set = 0, binding = 5) uniform sampler linearWrapSampler;
layout(set = 0, binding = 6) uniform sampler linearClampSampler;
layout(set = 0, binding = 7) uniform texture2D bindlessTextures[];

layout(location = 0) out vec4 outAlbedo;   // rgb=albedo, a=clearcoat
layout(location = 1) out vec4 outNormal;   // xyz=worldNormal, w=surfaceType (0=model, 1=terrain, 3=glass)
layout(location = 2) out vec4 outORM;      // r=ao, g=roughness, b=metallic, a=modelMask
layout(location = 3) out vec4 outEmissive; // rgb=HDR emissive, a=1
layout(location = 4) out vec2 outMotion;   // xy=screen-space motion vector (prevUV - curUV)

void sampleTerrainLayer(uint layerIdx, vec2 uv, out vec3 alb, out vec3 nrm, out vec3 orm) {
    uvec4 ids = ubo.terrainLayers[layerIdx];
    alb = texture(sampler2D(bindlessTextures[nonuniformEXT(ids.x)], linearWrapSampler), uv).rgb;
    nrm = texture(sampler2D(bindlessTextures[nonuniformEXT(ids.y)], linearWrapSampler), uv).xyz * 2.0 - 1.0;
    orm = texture(sampler2D(bindlessTextures[nonuniformEXT(ids.z)], linearWrapSampler), uv).rgb;
}

void main() {
    GpuInstance inst = instances[inInstanceIndex];
    GpuMaterial mat  = materials[inst.materialIdx];

    // Bottom-up Construction Clip-Plane Reveal (for buildings with buildProgress < 1.0)
    bool inConstructionBand = false;
    if (inst.clipWorldY > -900.0) {
        if (inWorldPos.y > inst.clipWorldY) {
            discard;
        }
        if (inst.clipWorldY - inWorldPos.y < 0.38) {
            inConstructionBand = true;
        }
    }

    float uvScale = uintBitsToFloat(mat.tex1.z);
    float alphaCutoff = uintBitsToFloat(mat.tex1.w);
    vec2 uv = inUV * max(uvScale, 1e-4);

    vec4 albSample = texture(sampler2D(bindlessTextures[nonuniformEXT(mat.tex0.x)], linearWrapSampler), uv);
    if ((mat.tex1.y & MAT_FLAG_ALPHA_CUT) != 0u && albSample.a < alphaCutoff) {
        discard;
    }

    vec3 albedo = albSample.rgb * mat.baseColorFactor.rgb;

    vec3 N = normalize(inWorldNormal);
    if (!gl_FrontFacing && (inst.flags & INST_FLAG_DOUBLE_SIDED) != 0u) {
        N = -N;
    }

    vec3 ormSample = texture(sampler2D(bindlessTextures[nonuniformEXT(mat.tex0.z)], linearWrapSampler), uv).rgb;
    float ao        = mix(1.0, ormSample.r, mat.pbrParams.z);
    float roughness = clamp(ormSample.g * mat.pbrParams.x, 0.04, 0.98);
    float metallic  = clamp(ormSample.b * mat.pbrParams.y, 0.0, 1.0);
    float clearcoat = mat.pbrParams.w;

    // Tangent-space normal map perturbation on 3D units/buildings/props
    if ((mat.tex1.y & MAT_FLAG_HAS_NRM) != 0u && (inst.flags & INST_FLAG_TERRAIN) == 0u) {
        vec3 nMap = texture(sampler2D(bindlessTextures[nonuniformEXT(mat.tex0.y)], linearWrapSampler), uv).xyz * 2.0 - 1.0;
        vec3 T = inWorldTangent.xyz;
        float tLen = length(T);
        if (tLen > 1e-4) {
            T = normalize(T - N * dot(N, T));
            vec3 B = cross(N, T) * (inWorldTangent.w >= 0.0 ? 1.0 : -1.0);
            N = normalize(T * nMap.x + B * nMap.y + N * max(nMap.z, 0.05));
        }
    }

    // Spec-compliant glTF emissive: MULTIPLY emissiveTexture * emissiveFactor (never add raw white!)
    vec3 emissive = vec3(0.0);
    if ((mat.tex1.y & MAT_FLAG_HAS_EMS) != 0u) {
        vec3 emsTex = texture(sampler2D(bindlessTextures[nonuniformEXT(mat.tex0.w)], linearWrapSampler), uv).rgb;
        float todBoost = (ubo.counts.w == 4u) ? 2.4 : 1.0;
        vec3 eFactor = (max(max(mat.emissiveFactor.r, mat.emissiveFactor.g), mat.emissiveFactor.b) > 0.01)
            ? mat.emissiveFactor.rgb : vec3(1.0);
        emissive = emsTex * eFactor * max(mat.emissiveFactor.a, 1.4) * todBoost;
    } else {
        emissive = mat.emissiveFactor.rgb * mat.emissiveFactor.a;
    }

    // -------------------------------------------------------------------------
    // AAA 4K 7-LAYER PBR TERRAIN SPLATTING + TRIPLANAR CLIFFS + DECALS
    // Layers: 0=grass, 1=dirt_mud, 2=shore_wet_pebbles, 3=cliff_rock,
    //         4=road_asphalt, 5=base_concrete, 6=ore_gold_field
    // -------------------------------------------------------------------------
    float surfaceType = 0.0;
    float modelMask = 1.0;
    if ((inst.flags & INST_FLAG_TERRAIN) != 0u) {
        surfaceType = 1.0;
        modelMask = 0.0; // quiet ground: zero CAS noise on terrain

        vec2 splatUV = clamp((inWorldPos.xz - ubo.terrainBounds.xy) * ubo.terrainBounds.zw, vec2(0.0), vec2(1.0));
        vec4 splat = texture(sampler2D(bindlessTextures[nonuniformEXT(ubo.terrainTexIds.x)], linearClampSampler), splatUV);
        // splat.r: 0.25..0.55 = weathered light-mid base concrete slab, 0.70..1.00 = urban asphalt highway
        // splat.g: 0.10..0.55 = golden ore field, 0.65..1.00 = rocky mineral gem soil (3D crystal clusters sit above!)
        // splat.b: persistent tank track ruts
        // splat.a: persistent blast scorch craters

        float h = inWorldPos.y;
        float wLevel = ubo.waterParams.x;
        float slope = 1.0 - clamp(N.y, 0.0, 1.0);
        vec2 uvTerrain = inWorldPos.xz * 0.11;

        vec3 gAlb, gNrm, gOrm;
        vec3 dAlb, dNrm, dOrm;
        sampleTerrainLayer(0u, uvTerrain, gAlb, gNrm, gOrm);
        sampleTerrainLayer(1u, uvTerrain * 1.15, dAlb, dNrm, dOrm);

        float nMacro = fbm2D(inWorldPos.xz * 0.048);
        float dirtBlend = smoothstep(0.48, 0.76, nMacro);
        vec3 terrainCol  = mix(gAlb * 1.18, dAlb * 1.12, dirtBlend);
        vec3 terrainNrm  = mix(gNrm, dNrm, dirtBlend);
        float terrainAO  = mix(gOrm.r, dOrm.r, dirtBlend);
        float terrainRough = clamp(mix(gOrm.g, dOrm.g, dirtBlend), 0.35, 0.94);
        float terrainMetal = 0.0;

        // Layer 2: Shoreline Wet Pebbles (low roughness 0.08 near water for crisp RT specular!)
        float shoreZone = 1.0 - smoothstep(wLevel - 0.35, wLevel + 1.55, h);
        if (shoreZone > 0.01) {
            vec3 pAlb, pNrm, pOrm;
            sampleTerrainLayer(2u, inWorldPos.xz * 0.18, pAlb, pNrm, pOrm);
            terrainCol   = mix(terrainCol, pAlb * 1.10, shoreZone);
            terrainNrm   = mix(terrainNrm, pNrm, shoreZone);
            terrainAO    = mix(terrainAO, pOrm.r, shoreZone);
            terrainRough = mix(terrainRough, pOrm.g, shoreZone);

            float wetBand = 1.0 - smoothstep(wLevel - 0.15, wLevel + 0.62, h);
            terrainCol  *= mix(1.0, 0.56, wetBand);
            terrainRough = mix(terrainRough, 0.08, wetBand);
        }

        // Layer 3: Triplanar Cliff Rock (zero UV stretching on steep riverbanks/hills!)
        float cliffMask = smoothstep(0.15, 0.34, slope);
        if (cliffMask > 0.01) {
            uvec4 cIds = ubo.terrainLayers[3u];
            vec3 triW = pow(abs(N), vec3(4.0));
            triW /= max(triW.x + triW.y + triW.z, 1e-4);
            vec3 rX = texture(sampler2D(bindlessTextures[nonuniformEXT(cIds.x)], linearWrapSampler), inWorldPos.zy * 0.11).rgb;
            vec3 rY = texture(sampler2D(bindlessTextures[nonuniformEXT(cIds.x)], linearWrapSampler), inWorldPos.xz * 0.11).rgb;
            vec3 rZ = texture(sampler2D(bindlessTextures[nonuniformEXT(cIds.x)], linearWrapSampler), inWorldPos.xy * 0.11).rgb;
            vec3 rockAlb = (rX * triW.x + rY * triW.y + rZ * triW.z) * 1.45;
            vec3 rNrmX = texture(sampler2D(bindlessTextures[nonuniformEXT(cIds.y)], linearWrapSampler), inWorldPos.zy * 0.11).xyz * 2.0 - 1.0;
            vec3 rNrmZ = texture(sampler2D(bindlessTextures[nonuniformEXT(cIds.y)], linearWrapSampler), inWorldPos.xy * 0.11).xyz * 2.0 - 1.0;
            vec3 rOrm  = texture(sampler2D(bindlessTextures[nonuniformEXT(cIds.z)], linearWrapSampler), inWorldPos.xz * 0.11).rgb;

            terrainCol   = mix(terrainCol, rockAlb, cliffMask);
            terrainNrm   = mix(terrainNrm, rNrmX * triW.x + rNrmZ * triW.z, cliffMask);
            terrainAO    = mix(terrainAO, rOrm.r, cliffMask);
            terrainRough = mix(terrainRough, max(rOrm.g, 0.72), cliffMask);
        }

        // Layer 5 (Base Concrete Pads: weathered ~0.38-0.46 linear grey w/ expansion joints!)
        // Layer 4 (Urban Asphalt Highway: weathered ~0.18-0.24 tarmac w/ dashed centerline!)
        if (splat.r > 0.04) {
            if (splat.r < 0.62) {
                // Base Concrete Slab
                float padM = smoothstep(0.08, 0.36, splat.r);
                vec3 cAlb, cNrm, cOrm;
                sampleTerrainLayer(5u, inWorldPos.xz * 0.16, cAlb, cNrm, cOrm);
                // Lift base concrete into clean weathered light-mid concrete (~0.40 linear grey)
                vec3 concCol = clamp(cAlb * 2.35 + vec3(0.18), vec3(0.32), vec3(0.50));
                // Crisp 4m concrete slab expansion joints
                vec2 jDist = abs(fract(inWorldPos.xz * 0.25) - 0.5);
                float joint = smoothstep(0.475, 0.495, max(jDist.x, jDist.y));
                concCol *= mix(1.0, 0.70, joint);

                terrainCol   = mix(terrainCol, concCol, padM);
                terrainNrm   = mix(terrainNrm, cNrm, padM);
                terrainAO    = mix(terrainAO, mix(cOrm.r, 0.72, joint), padM);
                terrainRough = mix(terrainRough, clamp(cOrm.g * 0.85, 0.62, 0.88), padM);
            } else {
                // Urban Asphalt Highway
                float roadM = smoothstep(0.64, 0.82, splat.r);
                vec3 aAlb, aNrm, aOrm;
                sampleTerrainLayer(4u, inWorldPos.xz * 0.15, aAlb, aNrm, aOrm);
                // Weathered tarmac (~0.18-0.24 linear) so shadows & tanks pop cleanly
                vec3 roadCol = clamp(aAlb * 1.45 + vec3(0.08), vec3(0.16), vec3(0.28));
                // Dashed yellow tactical centerline & faded white edge stripes (River z=0 | Harbor z=+/-24 | Arctic z=+/-18)
                float roadZ = (ubo.terrainTexIds.y == 1u) ? (abs(inWorldPos.z) - 24.0)
                            : ((ubo.terrainTexIds.y == 2u) ? (abs(inWorldPos.z) - 18.0) : inWorldPos.z);
                float centerDash = smoothstep(0.24, 0.07, abs(roadZ)) * step(0.42, fract(inWorldPos.x * 0.22));
                float edgeLine = smoothstep(0.22, 0.06, abs(abs(roadZ) - 3.95));
                roadCol = mix(roadCol, vec3(0.76, 0.58, 0.14), centerDash * 0.72);
                roadCol = mix(roadCol, vec3(0.55, 0.56, 0.54), edgeLine * 0.45);

                terrainCol   = mix(terrainCol, roadCol, roadM);
                terrainNrm   = mix(terrainNrm, aNrm, roadM);
                terrainAO    = mix(terrainAO, aOrm.r, roadM);
                terrainRough = mix(terrainRough, clamp(aOrm.g, 0.48, 0.78), roadM);
            }
        }

        // Layer 6: Natural Golden Ore Field & Mineral-Stained Rocky Gem Bed (NEVER flat neon purple!)
        if (splat.g > 0.04) {
            vec3 oAlb, oNrm, oOrm;
            sampleTerrainLayer(6u, inWorldPos.xz * 0.18, oAlb, oNrm, oOrm);
            float patchN = fbm2D(inWorldPos.xz * 0.52);
            if (splat.g > 0.60) {
                // Dark mineral-rich slate soil beneath 3D instanced violet gem crystal clusters
                float gemBedM = smoothstep(0.60, 0.88, splat.g) * smoothstep(0.25, 0.70, patchN + 0.20);
                vec3 mineralSoil = mix(vec3(0.11, 0.10, 0.13), vec3(0.18, 0.13, 0.24), oOrm.b);
                terrainCol   = mix(terrainCol, mineralSoil, gemBedM * 0.82);
                terrainNrm   = mix(terrainNrm, oNrm, gemBedM);
                terrainRough = mix(terrainRough, 0.42, gemBedM);
                terrainMetal = mix(terrainMetal, 0.25, gemBedM);
            } else {
                // Shimmering Golden Ore gravel bed beneath 3D ore crystal clusters
                float oreM = smoothstep(0.06, 0.45, splat.g) * smoothstep(0.22, 0.68, patchN + 0.22);
                terrainCol   = mix(terrainCol, oAlb * 1.15, oreM * 0.88);
                terrainNrm   = mix(terrainNrm, oNrm, oreM);
                terrainAO    = mix(terrainAO, oOrm.r, oreM);
                terrainRough = mix(terrainRough, clamp(oOrm.g * 0.75, 0.22, 0.72), oreM);
                terrainMetal = mix(terrainMetal, oOrm.b * 0.85, oreM);
            }
        }

        // Persistent Tank Track Ruts (splat.b)
        if (splat.b > 0.02) {
            float rutM = smoothstep(0.05, 0.75, splat.b);
            terrainCol   = mix(terrainCol, dAlb * 0.55, rutM * 0.70);
            terrainRough = mix(terrainRough, 0.30, rutM * 0.70);
            terrainAO   *= mix(1.0, 0.62, rutM);
        }

        // Persistent Blast Scorch Craters (splat.a)
        if (splat.a > 0.02) {
            float blastM = smoothstep(0.05, 0.70, splat.a);
            terrainCol   = mix(terrainCol, vec3(0.03, 0.028, 0.026), blastM * 0.88);
            terrainRough = mix(terrainRough, 0.92, blastM);
            terrainMetal *= (1.0 - blastM);
            terrainAO   *= mix(1.0, 0.48, blastM);
            float ember = smoothstep(0.68, 0.96, splat.a) * pow(noise2D(inWorldPos.xz * 3.2), 3.0);
            emissive += vec3(1.8, 0.42, 0.06) * ember;
        }

        // Dynamic Weather Storm Wet-Pavement Specular Boost (gleaming Hardware-RT reflections during rain/storms!)
        float stormWet = clamp(uintBitsToFloat(ubo.terrainTexIds.z), 0.0, 1.0);
        if (stormWet > 0.01) {
            float puddleNoise = smoothstep(0.32, 0.72, fbm2D(inWorldPos.xz * 0.14 + vec2(3.1, 7.4)));
            float pavedMask = smoothstep(0.05, 0.25, splat.r);
            float wetStr = stormWet * mix(0.45 * puddleNoise, 0.90, pavedMask);
            terrainCol   *= mix(1.0, 0.72, wetStr * 0.68);
            terrainRough  = mix(terrainRough, 0.09, wetStr * 0.86);
        }

        // Perturb terrain normal subtly with distance-calmed micro-bump
        float camDist = length(ubo.cameraPosTime.xyz - inWorldPos);
        float microFade = clamp(1.0 - (camDist - 22.0) / 80.0, 0.25, 1.0);
        N = normalize(vec3(N.x + terrainNrm.x * 0.42 * microFade, max(N.y, 0.28), N.z + terrainNrm.y * 0.42 * microFade));

        albedo    = terrainCol;
        roughness = terrainRough;
        metallic  = terrainMetal;
        ao        = terrainAO;
    } else {
        // 3D Units / Buildings: crisp sunlit steel/titanium pop (+luma clarity above terrain)
        if ((mat.tex1.y & MAT_FLAG_HAS_HCM) != 0u && inst.teamColor.a > 0.01) {
            float hcm = texture(sampler2D(bindlessTextures[nonuniformEXT(mat.tex1.x)], linearWrapSampler), uv).r;
            albedo = applyTeamColor(albedo, inst.teamColor.rgb, hcm * inst.teamColor.a, mat.extra.z);
        }
        // Subtle armor clearcoat specular pop for readable silhouettes at RTS camera distance
        clearcoat = max(clearcoat, mix(0.28, 0.0, smoothstep(0.55, 0.85, roughness)));
    }

    // Construction clip-plane concrete/primer cut band + holographic assembly scanline
    if (inConstructionBand) {
        float edge = clamp((inst.clipWorldY - inWorldPos.y) / 0.38, 0.0, 1.0);
        albedo = mix(vec3(0.48, 0.47, 0.45), albedo, edge);
        roughness = mix(0.86, roughness, edge);
        metallic = mix(0.0, metallic, edge);
        emissive += mix(inst.teamColor.rgb * 3.5 + vec3(0.3, 0.9, 1.0) * 2.0, vec3(0.0), smoothstep(0.0, 0.25, edge));
    }

    if ((inst.flags & INST_FLAG_LOW_POWER) != 0u) {
        emissive *= 0.12;
    }

    if ((inst.flags & INST_FLAG_SELECTED) != 0u) {
        vec3 V = normalize(ubo.cameraPosTime.xyz - inWorldPos);
        float rim = pow(1.0 - max(dot(N, V), 0.0), 6.0);
        emissive += vec3(0.24, 0.90, 0.48) * rim * 0.22;
    }

    // Specular anti-aliasing from normal derivatives
    vec3 dndu = dFdx(N);
    vec3 dndv = dFdy(N);
    float variance = dot(dndu, dndu) + dot(dndv, dndv);
    roughness = clamp(sqrt(roughness * roughness + min(variance * 0.25, 0.12)), 0.04, 0.98);

    if ((inst.flags & INST_FLAG_GLASS) != 0u || (mat.tex1.y & MAT_FLAG_GLASS) != 0u) {
        surfaceType = 3.0;
    }

    vec2 curNDC  = inCurClip.xy / max(inCurClip.w, 1e-6);
    vec2 prevNDC = inPrevClip.xy / max(inPrevClip.w, 1e-6);
    vec2 curUV   = curNDC * 0.5 + 0.5;
    vec2 prevUV  = prevNDC * 0.5 + 0.5;

    outAlbedo   = vec4(albedo, clearcoat);
    outNormal   = vec4(N, surfaceType);
    outORM      = vec4(ao, roughness, metallic, modelMask);
    outEmissive = vec4(emissive, 1.0);
    outMotion   = prevUV - curUV;
}
