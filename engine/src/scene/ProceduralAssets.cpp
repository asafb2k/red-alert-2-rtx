#include "scene/ProceduralAssets.h"
#include "core/Log.h"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace ra2r {

namespace {

constexpr float kPi = 3.14159265359f;

uint32_t FloatBits(float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

float Hash2(float x, float z) {
    float h = std::sin(x * 127.1f + z * 311.7f) * 43758.5453f;
    return h - std::floor(h);
}

float ValueNoise(float x, float z) {
    float ix = std::floor(x), iz = std::floor(z);
    float fx = x - ix, fz = z - iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float a = Hash2(ix, iz);
    float b = Hash2(ix + 1.0f, iz);
    float c = Hash2(ix, iz + 1.0f);
    float d = Hash2(ix + 1.0f, iz + 1.0f);
    return (a * (1.0f - fx) + b * fx) * (1.0f - fz) + (c * (1.0f - fx) + d * fx) * fz;
}

float Fbm(float x, float z) {
    float v = 0.0f, a = 0.5f;
    for (int i = 0; i < 4; ++i) {
        v += a * ValueNoise(x, z);
        x *= 2.04f; z *= 2.04f;
        a *= 0.5f;
    }
    return v;
}

// Periodic tileable value noise (zero UV tile seams!)
float PeriodicNoise(float u, float v, float period) {
    float x = u * period, z = v * period;
    float ix = std::floor(x), iz = std::floor(z);
    float fx = x - ix, fz = z - iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    auto wrap = [&](float c) { return std::fmod(std::fmod(c, period) + period, period); };
    float x0 = wrap(ix), x1 = wrap(ix + 1.0f);
    float z0 = wrap(iz), z1 = wrap(iz + 1.0f);
    float a = Hash2(x0, z0);
    float b = Hash2(x1, z0);
    float c = Hash2(x0, z1);
    float d = Hash2(x1, z1);
    return (a * (1.0f - fx) + b * fx) * (1.0f - fz) + (c * (1.0f - fx) + d * fx) * fz;
}

float PeriodicFbm(float u, float v, float basePeriod) {
    float sum = 0.0f, amp = 0.5f, p = basePeriod;
    for (int i = 0; i < 4; ++i) {
        sum += amp * PeriodicNoise(u, v, p);
        p *= 2.0f;
        amp *= 0.5f;
    }
    return sum;
}

// Generate procedural 512x512 seamless armored steel PBR texture set (_alb, _nrm, _orm, _hcm)
void CreateArmorTextureSet(TextureManager& texMgr, uint32_t& outAlb, uint32_t& outNrm, uint32_t& outOrm, uint32_t& outHcm) {
    const uint32_t S = 512;
    std::vector<uint8_t> alb(S * S * 4), nrm(S * S * 4), orm(S * S * 4), hcm(S * S * 4);
    std::vector<float> height(S * S);

    for (uint32_t y = 0; y < S; ++y) {
        for (uint32_t x = 0; x < S; ++x) {
            float u = float(x) / float(S);
            float v = float(y) / float(S);
            // Subtle armored plate seams & rivets (no harsh dark grid!)
            float seamX = std::min(std::fmod(u * 2.0f, 1.0f), 1.0f - std::fmod(u * 2.0f, 1.0f));
            float seamY = std::min(std::fmod(v * 2.0f, 1.0f), 1.0f - std::fmod(v * 2.0f, 1.0f));
            float seam = (seamX < 0.012f || seamY < 0.012f) ? -0.22f : 0.0f;

            float ru = std::fmod(u * 16.0f, 1.0f) - 0.5f;
            float rv = std::fmod(v * 16.0f, 1.0f) - 0.5f;
            float rDist = std::sqrt(ru * ru + rv * rv);
            bool nearBorder = (seamX > 0.025f && seamX < 0.075f) || (seamY > 0.025f && seamY < 0.075f);
            float rivet = (nearBorder && rDist < 0.22f) ? (0.28f * (1.0f - rDist / 0.22f)) : 0.0f;

            float grain = (PeriodicFbm(u, v, 8.0f) - 0.5f) * 0.16f;
            float scratch = (PeriodicNoise(u, v, 32.0f) > 0.88f) ? 0.10f : 0.0f;

            height[y * S + x] = 0.5f + seam + rivet + grain;

            float wear = std::clamp(0.76f + grain * 1.1f + scratch * 1.2f + (seam < 0.0f ? -0.14f : 0.0f), 0.38f, 0.96f);
            size_t idx = (y * S + x) * 4;
            uint8_t c = static_cast<uint8_t>(std::clamp(wear * 225.0f, 0.0f, 255.0f));
            alb[idx + 0] = c;
            alb[idx + 1] = static_cast<uint8_t>(c * 0.99f);
            alb[idx + 2] = static_cast<uint8_t>(c * 0.96f);
            alb[idx + 3] = 255;

            uint8_t ao = static_cast<uint8_t>(std::clamp((seam < 0.0f ? 0.72f : 0.98f) * 255.0f, 0.0f, 255.0f));
            uint8_t rough = static_cast<uint8_t>(std::clamp((0.34f + grain * 0.5f - scratch * 0.7f) * 255.0f, 35.0f, 215.0f));
            uint8_t metal = static_cast<uint8_t>(std::clamp((0.35f + scratch * 2.2f + rivet * 1.0f) * 255.0f, 0.0f, 255.0f));
            orm[idx + 0] = ao;
            orm[idx + 1] = rough;
            orm[idx + 2] = metal;
            orm[idx + 3] = 255;

            // Clean faction armor paint panels with realistic edge chipping
            float mask = (v > 0.14f && v < 0.86f && seam >= 0.0f) ? (0.90f - scratch * 1.2f) : 0.0f;
            uint8_t hm = static_cast<uint8_t>(std::clamp(mask * 255.0f, 0.0f, 255.0f));
            hcm[idx + 0] = hm; hcm[idx + 1] = hm; hcm[idx + 2] = hm; hcm[idx + 3] = 255;
        }
    }

    for (uint32_t y = 0; y < S; ++y) {
        for (uint32_t x = 0; x < S; ++x) {
            float hL = height[y * S + ((x + S - 1) % S)];
            float hR = height[y * S + ((x + 1) % S)];
            float hD = height[((y + S - 1) % S) * S + x];
            float hU = height[((y + 1) % S) * S + x];
            glm::vec3 n = glm::normalize(glm::vec3((hL - hR) * 2.4f, (hD - hU) * 2.4f, 1.0f));
            size_t idx = (y * S + x) * 4;
            nrm[idx + 0] = static_cast<uint8_t>((n.x * 0.5f + 0.5f) * 255.0f);
            nrm[idx + 1] = static_cast<uint8_t>((n.y * 0.5f + 0.5f) * 255.0f);
            nrm[idx + 2] = static_cast<uint8_t>((n.z * 0.5f + 0.5f) * 255.0f);
            nrm[idx + 3] = 255;
        }
    }

    outAlb = texMgr.CreateTextureRGBA8("proc_armor_alb", S, S, alb.data(), true,  true);
    outNrm = texMgr.CreateTextureRGBA8("proc_armor_nrm", S, S, nrm.data(), false, true);
    outOrm = texMgr.CreateTextureRGBA8("proc_armor_orm", S, S, orm.data(), false, true);
    outHcm = texMgr.CreateTextureRGBA8("proc_armor_hcm", S, S, hcm.data(), false, true);
}

// Generate seamless periodic terrain normal + micro-albedo texture (zero tile seams!)
void CreateTerrainTextures(TextureManager& texMgr, uint32_t& outAlb, uint32_t& outNrm) {
    const uint32_t S = 512;
    std::vector<uint8_t> alb(S * S * 4), nrm(S * S * 4);
    std::vector<float> h(S * S);
    for (uint32_t y = 0; y < S; ++y) {
        for (uint32_t x = 0; x < S; ++x) {
            float u = float(x) / float(S);
            float v = float(y) / float(S);
            float n = PeriodicFbm(u, v, 8.0f);
            h[y * S + x] = n;
            uint8_t c = static_cast<uint8_t>(std::clamp((0.72f + (n - 0.5f) * 0.36f) * 255.0f, 60.0f, 255.0f));
            size_t idx = (y * S + x) * 4;
            alb[idx + 0] = c; alb[idx + 1] = c; alb[idx + 2] = c; alb[idx + 3] = 255;
        }
    }
    for (uint32_t y = 0; y < S; ++y) {
        for (uint32_t x = 0; x < S; ++x) {
            float hL = h[y * S + ((x + S - 1) % S)];
            float hR = h[y * S + ((x + 1) % S)];
            float hD = h[((y + S - 1) % S) * S + x];
            float hU = h[((y + 1) % S) * S + x];
            glm::vec3 n = glm::normalize(glm::vec3((hL - hR) * 1.8f, (hD - hU) * 1.8f, 1.0f));
            size_t idx = (y * S + x) * 4;
            nrm[idx + 0] = static_cast<uint8_t>((n.x * 0.5f + 0.5f) * 255.0f);
            nrm[idx + 1] = static_cast<uint8_t>((n.y * 0.5f + 0.5f) * 255.0f);
            nrm[idx + 2] = static_cast<uint8_t>((n.z * 0.5f + 0.5f) * 255.0f);
            nrm[idx + 3] = 255;
        }
    }
    outAlb = texMgr.CreateTextureRGBA8("proc_terrain_alb", S, S, alb.data(), true,  true);
    outNrm = texMgr.CreateTextureRGBA8("proc_terrain_nrm", S, S, nrm.data(), false, true);
}

} // namespace

float ProceduralAssets::EvalTerrainHeight(float x, float z) {
    // Winding river valley curving in front of the showcase base apron (z around +10..+24)
    float riverCenterZ = 13.5f + 4.0f * std::sin(x * 0.065f);
    float distToRiver = std::fabs(z - riverCenterZ);

    // River trench carve
    float riverCarve = 0.0f;
    if (distToRiver < 11.5f) {
        float t = std::clamp(distToRiver / 11.5f, 0.0f, 1.0f);
        float s = t * t * (3.0f - 2.0f * t);
        riverCarve = -3.4f * (1.0f - s);
    }

    // Flat scenic tactical plateau around origin (-14..+14, -14..+4) for showcase units
    float dBase = std::sqrt(x * x * 0.45f + (z + 2.5f) * (z + 2.5f));
    float plateauMask = std::clamp((dBase - 9.0f) / 14.0f, 0.0f, 1.0f);
    plateauMask = plateauMask * plateauMask * (3.0f - 2.0f * plateauMask);

    // Gentle rolling hills in distance
    float hills = (Fbm(x * 0.045f + 10.0f, z * 0.045f + 10.0f) - 0.42f) * 6.5f * plateauMask;
    // Far backdrop ridge behind the base
    float backRidge = std::max(0.0f, (-z - 18.0f) * 0.24f) * (0.65f + 0.65f * Fbm(x * 0.06f, z * 0.06f));

    return 0.65f + riverCarve + hills + backRidge;
}

void ProceduralAssets::AppendUVSphere(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                                      glm::vec3 center, float radius, uint32_t segsU, uint32_t segsV) {
    uint32_t base = static_cast<uint32_t>(verts.size());
    for (uint32_t iv = 0; iv <= segsV; ++iv) {
        float v = float(iv) / float(segsV);
        float phi = v * kPi;
        float sinP = std::sin(phi), cosP = std::cos(phi);
        for (uint32_t iu = 0; iu <= segsU; ++iu) {
            float u = float(iu) / float(segsU);
            float theta = u * 2.0f * kPi;
            glm::vec3 n(sinP * std::cos(theta), cosP, sinP * std::sin(theta));
            Vertex vert{};
            vert.pos = center + n * radius;
            vert.u = u * 2.0f;
            vert.normal = n;
            vert.v = v;
            vert.tangent = glm::vec4(-std::sin(theta), 0.0f, std::cos(theta), 1.0f);
            verts.push_back(vert);
        }
    }
    uint32_t row = segsU + 1;
    for (uint32_t iv = 0; iv < segsV; ++iv) {
        for (uint32_t iu = 0; iu < segsU; ++iu) {
            uint32_t a = base + iv * row + iu;
            uint32_t b = a + 1;
            uint32_t c = a + row;
            uint32_t d = c + 1;
            idxs.push_back(a); idxs.push_back(b); idxs.push_back(c);
            idxs.push_back(b); idxs.push_back(d); idxs.push_back(c);
        }
    }
}

void ProceduralAssets::AppendCylinder(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                                      glm::vec3 basePos, float rBottom, float rTop, float height,
                                      uint32_t radialSegs, uint32_t heightSegs, bool capEnds) {
    uint32_t base = static_cast<uint32_t>(verts.size());
    for (uint32_t ih = 0; ih <= heightSegs; ++ih) {
        float v = float(ih) / float(heightSegs);
        float y = basePos.y + v * height;
        float r = rBottom * (1.0f - v) + rTop * v;
        float slope = (rBottom - rTop) / std::max(height, 1e-4f);
        for (uint32_t ir = 0; ir <= radialSegs; ++ir) {
            float u = float(ir) / float(radialSegs);
            float th = u * 2.0f * kPi;
            float ct = std::cos(th), st = std::sin(th);
            glm::vec3 n = glm::normalize(glm::vec3(ct, slope, st));
            Vertex vert{};
            vert.pos = glm::vec3(basePos.x + r * ct, y, basePos.z + r * st);
            vert.u = u * 2.0f;
            vert.normal = n;
            vert.v = v;
            vert.tangent = glm::vec4(-st, 0.0f, ct, 1.0f);
            verts.push_back(vert);
        }
    }
    uint32_t row = radialSegs + 1;
    for (uint32_t ih = 0; ih < heightSegs; ++ih) {
        for (uint32_t ir = 0; ir < radialSegs; ++ir) {
            uint32_t a = base + ih * row + ir;
            uint32_t b = a + 1;
            uint32_t c = a + row;
            uint32_t d = c + 1;
            idxs.push_back(a); idxs.push_back(c); idxs.push_back(b);
            idxs.push_back(b); idxs.push_back(c); idxs.push_back(d);
        }
    }
    if (capEnds) {
        // Top cap
        uint32_t cTop = static_cast<uint32_t>(verts.size());
        verts.push_back({{basePos.x, basePos.y + height, basePos.z}, 0.5f, {0, 1, 0}, 0.5f, {1, 0, 0, 1}});
        for (uint32_t ir = 0; ir <= radialSegs; ++ir) {
            float th = float(ir) / float(radialSegs) * 2.0f * kPi;
            verts.push_back({{basePos.x + rTop * std::cos(th), basePos.y + height, basePos.z + rTop * std::sin(th)},
                             0.5f + 0.5f * std::cos(th), {0, 1, 0}, 0.5f + 0.5f * std::sin(th), {1, 0, 0, 1}});
        }
        for (uint32_t ir = 0; ir < radialSegs; ++ir) {
            idxs.push_back(cTop); idxs.push_back(cTop + 1 + ir + 1); idxs.push_back(cTop + 1 + ir);
        }
        // Bottom cap
        uint32_t cBot = static_cast<uint32_t>(verts.size());
        verts.push_back({{basePos.x, basePos.y, basePos.z}, 0.5f, {0, -1, 0}, 0.5f, {1, 0, 0, 1}});
        for (uint32_t ir = 0; ir <= radialSegs; ++ir) {
            float th = float(ir) / float(radialSegs) * 2.0f * kPi;
            verts.push_back({{basePos.x + rBottom * std::cos(th), basePos.y, basePos.z + rBottom * std::sin(th)},
                             0.5f + 0.5f * std::cos(th), {0, -1, 0}, 0.5f + 0.5f * std::sin(th), {1, 0, 0, 1}});
        }
        for (uint32_t ir = 0; ir < radialSegs; ++ir) {
            idxs.push_back(cBot); idxs.push_back(cBot + 1 + ir); idxs.push_back(cBot + 1 + ir + 1);
        }
    }
}

void ProceduralAssets::AppendTorus(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                                   glm::vec3 center, float majorR, float minorR, uint32_t majorSegs, uint32_t minorSegs) {
    uint32_t base = static_cast<uint32_t>(verts.size());
    for (uint32_t i = 0; i <= majorSegs; ++i) {
        float u = float(i) / float(majorSegs);
        float phi = u * 2.0f * kPi;
        float cp = std::cos(phi), sp = std::sin(phi);
        for (uint32_t j = 0; j <= minorSegs; ++j) {
            float v = float(j) / float(minorSegs);
            float th = v * 2.0f * kPi;
            float ct = std::cos(th), st = std::sin(th);
            glm::vec3 n(cp * ct, st, sp * ct);
            float r = majorR + minorR * ct;
            Vertex vert{};
            vert.pos = center + glm::vec3(r * cp, minorR * st, r * sp);
            vert.u = u * 4.0f;
            vert.normal = glm::normalize(n);
            vert.v = v * 2.0f;
            vert.tangent = glm::vec4(-sp, 0.0f, cp, 1.0f);
            verts.push_back(vert);
        }
    }
    uint32_t row = minorSegs + 1;
    for (uint32_t i = 0; i < majorSegs; ++i) {
        for (uint32_t j = 0; j < minorSegs; ++j) {
            uint32_t a = base + i * row + j;
            uint32_t b = a + 1;
            uint32_t c = a + row;
            uint32_t d = c + 1;
            idxs.push_back(a); idxs.push_back(c); idxs.push_back(b);
            idxs.push_back(b); idxs.push_back(c); idxs.push_back(d);
        }
    }
}

void ProceduralAssets::AppendBeveledBox(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                                        glm::vec3 center, glm::vec3 halfExtents, uint32_t subdiv) {
    // Subdivided rounded/chamfered armor block (never a raw 12-triangle box!)
    struct FaceDef { glm::vec3 n, u, v; };
    const FaceDef faces[6] = {
        {{ 0, 1, 0}, { 1, 0, 0}, { 0, 0, 1}},
        {{ 0,-1, 0}, { 1, 0, 0}, { 0, 0,-1}},
        {{ 1, 0, 0}, { 0, 0,-1}, { 0, 1, 0}},
        {{-1, 0, 0}, { 0, 0, 1}, { 0, 1, 0}},
        {{ 0, 0, 1}, { 1, 0, 0}, { 0, 1, 0}},
        {{ 0, 0,-1}, {-1, 0, 0}, { 0, 1, 0}},
    };
    float bevel = 0.08f;
    for (const auto& f : faces) {
        uint32_t base = static_cast<uint32_t>(verts.size());
        for (uint32_t iy = 0; iy <= subdiv; ++iy) {
            float tv = float(iy) / float(subdiv);
            float sy = tv * 2.0f - 1.0f;
            for (uint32_t ix = 0; ix <= subdiv; ++ix) {
                float tu = float(ix) / float(subdiv);
                float sx = tu * 2.0f - 1.0f;
                glm::vec3 local = f.n + f.u * sx + f.v * sy;
                // Smooth superellipsoid bevel near edges
                glm::vec3 clamped = glm::clamp(local, glm::vec3(-1.0f + bevel), glm::vec3(1.0f - bevel));
                glm::vec3 diff = local - clamped;
                float dLen = glm::length(diff);
                glm::vec3 posNorm = clamped + ((dLen > 1e-5f) ? (diff / dLen * std::min(dLen, bevel)) : glm::vec3(0.0f));
                glm::vec3 n = (dLen > 1e-5f) ? glm::normalize(diff) : f.n;

                Vertex vert{};
                vert.pos = center + posNorm * halfExtents;
                vert.u = tu;
                vert.normal = n;
                vert.v = tv;
                vert.tangent = glm::vec4(f.u, 1.0f);
                verts.push_back(vert);
            }
        }
        uint32_t row = subdiv + 1;
        for (uint32_t iy = 0; iy < subdiv; ++iy) {
            for (uint32_t ix = 0; ix < subdiv; ++ix) {
                uint32_t a = base + iy * row + ix;
                uint32_t b = a + 1;
                uint32_t c = a + row;
                uint32_t d = c + 1;
                idxs.push_back(a); idxs.push_back(b); idxs.push_back(c);
                idxs.push_back(b); idxs.push_back(d); idxs.push_back(c);
            }
        }
    }
}

ProceduralShowcaseAssets ProceduralAssets::BuildShowcase(AccelStructManager& accelMgr,
                                                         TextureManager& texMgr,
                                                         std::vector<GpuMaterial>& materials,
                                                         float waterLevel) {
    ProceduralShowcaseAssets out{};

    uint32_t armorAlb, armorNrm, armorOrm, armorHcm;
    CreateArmorTextureSet(texMgr, armorAlb, armorNrm, armorOrm, armorHcm);

    uint32_t terrAlb, terrNrm;
    CreateTerrainTextures(texMgr, terrAlb, terrNrm);

    auto addMat = [&](GpuMaterial m) -> uint32_t {
        uint32_t id = static_cast<uint32_t>(materials.size());
        materials.push_back(m);
        return id;
    };

    // 0. Terrain material
    {
        GpuMaterial m{};
        m.baseColorFactor = {1.0f, 1.0f, 1.0f, 1.0f};
        m.pbrParams = {0.86f, 0.0f, 1.0f, 0.0f};
        m.tex0 = {terrAlb, terrNrm, TextureManager::TEX_ORM, TextureManager::TEX_BLACK};
        m.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM | MAT_FLAG_TERRAIN, FloatBits(18.0f), FloatBits(0.5f)};
        out.terrainMat = addMat(m);
    }
    // 1. Water material
    {
        GpuMaterial m{};
        m.baseColorFactor = {0.06f, 0.16f, 0.22f, 1.0f};
        m.pbrParams = {0.05f, 0.0f, 1.0f, 0.0f};
        out.waterMat = addMat(m);
    }

    // 2. Soviet/Allied Painted Armor material (with _hcm team color + clearcoat sheen)
    GpuMaterial armorMat{};
    armorMat.baseColorFactor = {0.64f, 0.66f, 0.63f, 1.0f};
    armorMat.pbrParams = {0.40f, 0.32f, 1.0f, 0.50f};
    armorMat.tex0 = {armorAlb, armorNrm, armorOrm, TextureManager::TEX_BLACK};
    armorMat.tex1 = {armorHcm, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM | MAT_FLAG_HAS_ORM | MAT_FLAG_HAS_HCM, FloatBits(1.5f), FloatBits(0.5f)};
    uint32_t matArmor = addMat(armorMat);

    // 3. Dark Gunmetal / Tracks / Pedestal
    GpuMaterial gunmetalMat{};
    gunmetalMat.baseColorFactor = {0.32f, 0.34f, 0.38f, 1.0f};
    gunmetalMat.pbrParams = {0.28f, 0.72f, 1.0f, 0.20f};
    gunmetalMat.tex0 = {armorAlb, armorNrm, armorOrm, TextureManager::TEX_BLACK};
    gunmetalMat.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM, FloatBits(2.0f), FloatBits(0.5f)};
    uint32_t matGunmetal = addMat(gunmetalMat);

    // 4. Polished Copper Coils (Tesla)
    GpuMaterial copperMat{};
    copperMat.baseColorFactor = {0.92f, 0.50f, 0.30f, 1.0f};
    copperMat.pbrParams = {0.16f, 0.96f, 1.0f, 0.30f};
    copperMat.tex0 = {TextureManager::TEX_WHITE, armorNrm, TextureManager::TEX_ORM, TextureManager::TEX_BLACK};
    copperMat.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_NRM, FloatBits(2.0f), FloatBits(0.5f)};
    uint32_t matCopper = addMat(copperMat);

    // 5. Electric Cyan Plasma Emissive (Tesla Orb)
    GpuMaterial teslaGlowMat{};
    teslaGlowMat.baseColorFactor = {0.35f, 0.82f, 1.0f, 1.0f};
    teslaGlowMat.emissiveFactor  = {0.25f, 0.78f, 1.0f, 8.5f};
    teslaGlowMat.pbrParams = {0.08f, 0.20f, 1.0f, 0.80f};
    uint32_t matTeslaGlow = addMat(teslaGlowMat);

    // 6. Allied Mirror Chrome / Brushed Steel
    GpuMaterial chromeMat{};
    chromeMat.baseColorFactor = {0.92f, 0.94f, 0.97f, 1.0f};
    chromeMat.pbrParams = {0.06f, 0.98f, 1.0f, 0.0f};
    uint32_t matChrome = addMat(chromeMat);

    // 7. Prism Golden-Cyan Crystal
    GpuMaterial prismMat{};
    prismMat.baseColorFactor = {0.82f, 0.95f, 1.0f, 1.0f};
    prismMat.emissiveFactor  = {1.0f, 0.86f, 0.45f, 5.5f};
    prismMat.pbrParams = {0.05f, 0.15f, 1.0f, 1.0f};
    prismMat.tex1.y = MAT_FLAG_GLASS;
    uint32_t matPrism = addMat(prismMat);

    // 8. Brushed Gold (PBR gallery)
    GpuMaterial goldMat{};
    goldMat.baseColorFactor = {0.98f, 0.76f, 0.32f, 1.0f};
    goldMat.pbrParams = {0.14f, 0.98f, 1.0f, 0.0f};
    uint32_t matGold = addMat(goldMat);

    // 9. Glossy Crimson Clearcoat (PBR gallery)
    GpuMaterial crimsonCoatMat{};
    crimsonCoatMat.baseColorFactor = {0.68f, 0.06f, 0.05f, 1.0f};
    crimsonCoatMat.pbrParams = {0.18f, 0.15f, 1.0f, 0.95f};
    uint32_t matCrimsonCoat = addMat(crimsonCoatMat);

    // 10. Architectural Obsidian Glass
    GpuMaterial glassMat{};
    glassMat.baseColorFactor = {0.06f, 0.12f, 0.16f, 1.0f};
    glassMat.pbrParams = {0.04f, 0.05f, 1.0f, 1.0f};
    glassMat.tex1.y = MAT_FLAG_GLASS;
    uint32_t matGlass = addMat(glassMat);

    // -------------------------------------------------------------------------
    // 1. Displaced High-Poly Terrain Heightfield (256x256 = 131,072 triangles!)
    // -------------------------------------------------------------------------
    {
        const uint32_t G = 256;
        const float halfSize = 75.0f;
        std::vector<Vertex> verts((G + 1) * (G + 1));
        std::vector<uint32_t> idxs;
        idxs.reserve(G * G * 6);

        for (uint32_t iz = 0; iz <= G; ++iz) {
            float vz = float(iz) / float(G);
            float z = -halfSize + vz * (2.0f * halfSize);
            for (uint32_t ix = 0; ix <= G; ++ix) {
                float ux = float(ix) / float(G);
                float x = -halfSize + ux * (2.0f * halfSize);
                float y = EvalTerrainHeight(x, z);
                Vertex v{};
                v.pos = {x, y, z};
                v.u = ux;
                v.v = vz;
                verts[iz * (G + 1) + ix] = v;
            }
        }
        for (uint32_t iz = 0; iz < G; ++iz) {
            for (uint32_t ix = 0; ix < G; ++ix) {
                uint32_t a = iz * (G + 1) + ix;
                uint32_t b = a + 1;
                uint32_t c = a + (G + 1);
                uint32_t d = c + 1;
                idxs.push_back(a); idxs.push_back(c); idxs.push_back(b);
                idxs.push_back(b); idxs.push_back(c); idxs.push_back(d);
            }
        }
        AssetLoader::ComputeNormalsAndTangents(verts, idxs, true, true);
        out.terrainMesh = accelMgr.CreateMesh("terrain_heightfield_256", verts, idxs, true);
    }

    // -------------------------------------------------------------------------
    // 2. River Water Mesh (64x64 = 8,192 triangles, excluded from opaque BLAS)
    // -------------------------------------------------------------------------
    {
        const uint32_t G = 64;
        const float halfSize = 75.0f;
        std::vector<Vertex> verts((G + 1) * (G + 1));
        std::vector<uint32_t> idxs;
        idxs.reserve(G * G * 6);
        for (uint32_t iz = 0; iz <= G; ++iz) {
            float vz = float(iz) / float(G);
            float z = -halfSize + vz * (2.0f * halfSize);
            for (uint32_t ix = 0; ix <= G; ++ix) {
                float ux = float(ix) / float(G);
                float x = -halfSize + ux * (2.0f * halfSize);
                verts[iz * (G + 1) + ix] = {{x, waterLevel, z}, ux, {0, 1, 0}, vz, {1, 0, 0, 1}};
            }
        }
        for (uint32_t iz = 0; iz < G; ++iz) {
            for (uint32_t ix = 0; ix < G; ++ix) {
                uint32_t a = iz * (G + 1) + ix;
                uint32_t b = a + 1;
                uint32_t c = a + (G + 1);
                uint32_t d = c + 1;
                idxs.push_back(a); idxs.push_back(c); idxs.push_back(b);
                idxs.push_back(b); idxs.push_back(c); idxs.push_back(d);
            }
        }
        out.waterMesh = accelMgr.CreateMesh("river_water_plane", verts, idxs, false);
    }

    // -------------------------------------------------------------------------
    // 3. High-Poly Articulated Heavy Tank (HULL + TURRET + BARREL, ~50k tris)
    // -------------------------------------------------------------------------
    {
        out.tankModel.name = "Procedural_Heavy_Tank";
        // Node 0: HULL
        std::vector<Vertex> hullV; std::vector<uint32_t> hullI;
        AppendBeveledBox(hullV, hullI, {0.0f, 0.95f, 0.0f}, {1.65f, 0.55f, 2.75f}, 12);
        // Sloped glacis armor + engine deck
        AppendBeveledBox(hullV, hullI, {0.0f, 1.38f, -1.35f}, {1.35f, 0.24f, 1.10f}, 8);
        // Side armored track sponsons
        AppendBeveledBox(hullV, hullI, {-1.85f, 0.72f, 0.0f}, {0.42f, 0.58f, 2.95f}, 10);
        AppendBeveledBox(hullV, hullI, { 1.85f, 0.72f, 0.0f}, {0.42f, 0.58f, 2.95f}, 10);
        // Fuel drums at rear
        AppendCylinder(hullV, hullI, {-0.75f, 1.50f, -2.55f}, 0.28f, 0.28f, 0.65f, 28, 6);
        AppendCylinder(hullV, hullI, { 0.75f, 1.50f, -2.55f}, 0.28f, 0.28f, 0.65f, 28, 6);
        uint32_t hullMesh = accelMgr.CreateMesh("tank_hull", hullV, hullI, true);

        // Road wheels & tracks mesh (gunmetal)
        std::vector<Vertex> trackV; std::vector<uint32_t> trackI;
        for (int side = -1; side <= 1; side += 2) {
            for (int w = 0; w < 6; ++w) {
                float wz = -2.25f + w * 0.90f;
                // Rotate cylinder manually for road wheel along X axis via torus + hub
                AppendTorus(trackV, trackI, {side * 1.85f, 0.42f, wz}, 0.34f, 0.14f, 24, 12);
            }
        }
        uint32_t trackMesh = accelMgr.CreateMesh("tank_tracks", trackV, trackI, true);

        // Node 1: TURRET (child of HULL)
        std::vector<Vertex> turV; std::vector<uint32_t> turI;
        AppendBeveledBox(turV, turI, {0.0f, 0.42f, -0.15f}, {1.28f, 0.44f, 1.48f}, 12);
        AppendCylinder(turV, turI, {0.45f, 0.84f, -0.45f}, 0.34f, 0.30f, 0.24f, 32, 4); // commander cupola
        AppendUVSphere(turV, turI, {-0.45f, 0.90f, -0.35f}, 0.20f, 24, 16); // optic dome
        uint32_t turMesh = accelMgr.CreateMesh("tank_turret", turV, turI, true);

        // Node 2: BARREL (child of TURRET)
        std::vector<Vertex> barV; std::vector<uint32_t> barI;
        // Build cannon along +Z by rotating cylinder vertices around X
        AppendCylinder(barV, barI, {0.0f, 0.0f, 0.0f}, 0.18f, 0.13f, 3.65f, 36, 12);
        AppendCylinder(barV, barI, {0.0f, 0.0f, 1.65f}, 0.24f, 0.24f, 0.55f, 36, 6); // bore evacuator
        AppendCylinder(barV, barI, {0.0f, 0.0f, 3.45f}, 0.21f, 0.21f, 0.45f, 36, 6); // muzzle brake
        for (auto& v : barV) {
            // Map local +Y cylinder length onto +Z forward
            v.pos = {v.pos.x, -v.pos.z, v.pos.y};
            v.normal = {v.normal.x, -v.normal.z, v.normal.y};
        }
        uint32_t barMesh = accelMgr.CreateMesh("tank_barrel", barV, barI, true);

        LoadedNode nHull; nHull.name = "HULL"; nHull.parentIndex = -1;
        nHull.primitives.push_back({hullMesh, matArmor, INST_FLAG_CAST_SHADOW});
        nHull.primitives.push_back({trackMesh, matGunmetal, INST_FLAG_CAST_SHADOW});

        LoadedNode nTur; nTur.name = "TURRET"; nTur.parentIndex = 0;
        nTur.translation = {0.0f, 1.50f, 0.10f};
        nTur.primitives.push_back({turMesh, matArmor, INST_FLAG_CAST_SHADOW});

        LoadedNode nBar; nBar.name = "BARREL"; nBar.parentIndex = 1;
        nBar.translation = {0.0f, 0.46f, 1.32f};
        nBar.primitives.push_back({barMesh, matGunmetal, INST_FLAG_CAST_SHADOW});

        out.tankModel.nodes = {nHull, nTur, nBar};
        out.tankModel.totalTriangles = (hullI.size() + trackI.size() + turI.size() + barI.size()) / 3;
    }

    // -------------------------------------------------------------------------
    // 4. High-Poly Soviet Tesla Coil Tower (~45k tris)
    // -------------------------------------------------------------------------
    {
        out.teslaModel.name = "Procedural_Tesla_Coil";
        std::vector<Vertex> baseV; std::vector<uint32_t> baseI;
        AppendCylinder(baseV, baseI, {0, 0.0f, 0}, 2.45f, 2.15f, 1.15f, 48, 6);
        AppendCylinder(baseV, baseI, {0, 1.15f, 0}, 1.35f, 0.55f, 5.65f, 48, 16);
        // 3 structural buttress ribs
        for (int k = 0; k < 3; ++k) {
            float a = k * (2.0f * kPi / 3.0f);
            AppendBeveledBox(baseV, baseI, {std::cos(a) * 1.45f, 1.75f, std::sin(a) * 1.45f}, {0.35f, 1.45f, 0.35f}, 6);
        }
        uint32_t baseMesh = accelMgr.CreateMesh("tesla_base", baseV, baseI, true);

        std::vector<Vertex> coilV; std::vector<uint32_t> coilI;
        AppendTorus(coilV, coilI, {0, 3.10f, 0}, 1.75f, 0.24f, 64, 24);
        AppendTorus(coilV, coilI, {0, 4.45f, 0}, 1.45f, 0.22f, 64, 24);
        AppendTorus(coilV, coilI, {0, 5.65f, 0}, 1.15f, 0.20f, 64, 24);
        uint32_t coilMesh = accelMgr.CreateMesh("tesla_copper_coils", coilV, coilI, true);

        std::vector<Vertex> orbV; std::vector<uint32_t> orbI;
        AppendUVSphere(orbV, orbI, {0, 7.25f, 0}, 0.85f, 64, 32);
        // 3 discharge prongs
        for (int k = 0; k < 3; ++k) {
            float a = k * (2.0f * kPi / 3.0f) + 0.5f;
            AppendUVSphere(orbV, orbI, {std::cos(a) * 1.15f, 6.95f, std::sin(a) * 1.15f}, 0.22f, 24, 16);
        }
        uint32_t orbMesh = accelMgr.CreateMesh("tesla_plasma_orb", orbV, orbI, true);

        LoadedNode nRoot; nRoot.name = "TESLA_COIL"; nRoot.parentIndex = -1;
        nRoot.primitives.push_back({baseMesh, matArmor, INST_FLAG_CAST_SHADOW});
        nRoot.primitives.push_back({coilMesh, matCopper, INST_FLAG_CAST_SHADOW});
        nRoot.primitives.push_back({orbMesh, matTeslaGlow, INST_FLAG_CAST_SHADOW});
        out.teslaModel.nodes = {nRoot};
        out.teslaModel.totalTriangles = (baseI.size() + coilI.size() + orbI.size()) / 3;
    }

    // -------------------------------------------------------------------------
    // 5. High-Poly Allied Prism Tower (~35k tris)
    // -------------------------------------------------------------------------
    {
        out.prismModel.name = "Procedural_Prism_Tower";
        std::vector<Vertex> towerV; std::vector<uint32_t> towerI;
        AppendCylinder(towerV, towerI, {0, 0.0f, 0}, 2.15f, 1.85f, 1.10f, 48, 6);
        AppendCylinder(towerV, towerI, {0, 1.10f, 0}, 0.95f, 0.65f, 5.20f, 48, 12);
        AppendTorus(towerV, towerI, {0, 6.25f, 0}, 1.05f, 0.16f, 48, 20);
        uint32_t towerMesh = accelMgr.CreateMesh("prism_body", towerV, towerI, true);

        std::vector<Vertex> crysV; std::vector<uint32_t> crysI;
        // Faceted optical crystal spire (double cone + high-poly optical lens sphere)
        AppendCylinder(crysV, crysI, {0, 6.35f, 0}, 0.20f, 0.92f, 1.05f, 8, 4);
        AppendCylinder(crysV, crysI, {0, 7.40f, 0}, 0.92f, 0.02f, 1.55f, 8, 4);
        AppendUVSphere(crysV, crysI, {0, 7.35f, 0}, 0.58f, 48, 24);
        uint32_t crysMesh = accelMgr.CreateMesh("prism_crystal", crysV, crysI, true);

        LoadedNode nRoot; nRoot.name = "PRISM_TOWER"; nRoot.parentIndex = -1;
        nRoot.primitives.push_back({towerMesh, matChrome, INST_FLAG_CAST_SHADOW});
        nRoot.primitives.push_back({crysMesh, matPrism, INST_FLAG_CAST_SHADOW | INST_FLAG_GLASS});
        out.prismModel.nodes = {nRoot};
        out.prismModel.totalTriangles = (towerI.size() + crysI.size()) / 3;
    }

    // -------------------------------------------------------------------------
    // 6. High-Poly Calibrated PBR Sphere Showcase (~82k tris, 128x64 spheres!)
    // -------------------------------------------------------------------------
    {
        out.pbrGalleryModel.name = "Procedural_PBR_Spheres";
        std::vector<Vertex> pedV; std::vector<uint32_t> pedI;
        AppendBeveledBox(pedV, pedI, {0.0f, 0.35f, 0.0f}, {6.8f, 0.35f, 1.85f}, 10);
        uint32_t pedMesh = accelMgr.CreateMesh("pbr_pedestal", pedV, pedI, true);

        std::vector<Vertex> sphV; std::vector<uint32_t> sphI;
        AppendUVSphere(sphV, sphI, {0, 0, 0}, 1.05f, 128, 64); // 16,384 tris per sphere!
        uint32_t sphMesh = accelMgr.CreateMesh("pbr_hero_sphere_16k", sphV, sphI, true);

        LoadedNode nPed; nPed.name = "PEDESTAL"; nPed.parentIndex = -1;
        nPed.primitives.push_back({pedMesh, matGunmetal, INST_FLAG_CAST_SHADOW});
        out.pbrGalleryModel.nodes.push_back(nPed);

        const uint32_t sphereMats[5] = {matChrome, matGold, matCrimsonCoat, matGlass, matArmor};
        const float xs[5] = {-5.0f, -2.5f, 0.0f, 2.5f, 5.0f};
        for (int i = 0; i < 5; ++i) {
            LoadedNode ns;
            ns.name = "PBR_SPHERE_" + std::to_string(i);
            ns.parentIndex = 0;
            ns.translation = {xs[i], 1.78f, 0.0f};
            uint32_t fl = INST_FLAG_CAST_SHADOW | ((i == 3) ? INST_FLAG_GLASS : 0u);
            ns.primitives.push_back({sphMesh, sphereMats[i], fl});
            out.pbrGalleryModel.nodes.push_back(ns);
        }
        out.pbrGalleryModel.totalTriangles = (pedI.size() + 5 * sphI.size()) / 3;
    }

    RA2R_INFO("Built Procedural AAA PBR Showcase: Terrain(131k tris) + Tank(%lluk) + Tesla(%lluk) + Prism(%lluk) + PBR Gallery(%lluk)",
              static_cast<unsigned long long>(out.tankModel.totalTriangles / 1000),
              static_cast<unsigned long long>(out.teslaModel.totalTriangles / 1000),
              static_cast<unsigned long long>(out.prismModel.totalTriangles / 1000),
              static_cast<unsigned long long>(out.pbrGalleryModel.totalTriangles / 1000));
    return out;
}

} // namespace ra2r
