#include "scene/AssetRegistry.h"
#include "sim/Pathfinding.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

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

float PeriodicNoise(float u, float v, float period) {
    float x = u * period, z = v * period;
    float ix = std::floor(x), iz = std::floor(z);
    float fx = x - ix, fz = z - iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    auto wrap = [&](float c) { return std::fmod(std::fmod(c, period) + period, period); };
    float x0 = wrap(ix), x1 = wrap(ix + 1.0f);
    float z0 = wrap(iz), z1 = wrap(iz + 1.0f);
    float a = Hash2(x0, z0), b = Hash2(x1, z0), c = Hash2(x0, z1), d = Hash2(x1, z1);
    return (a * (1.0f - fx) + b * fx) * (1.0f - fz) + (c * (1.0f - fx) + d * fx) * fz;
}

float PeriodicFbm(float u, float v, float p0) {
    float s = 0.0f, a = 0.5f, p = p0;
    for (int i = 0; i < 4; ++i) {
        s += a * PeriodicNoise(u, v, p);
        p *= 2.0f; a *= 0.5f;
    }
    return s;
}

void AppendBox(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
               glm::vec3 center, glm::vec3 halfExt, uint32_t subdiv = 4) {
    struct Face { glm::vec3 n, u, v; };
    const Face faces[6] = {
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
            float tv = float(iy) / float(subdiv), sy = tv * 2.0f - 1.0f;
            for (uint32_t ix = 0; ix <= subdiv; ++ix) {
                float tu = float(ix) / float(subdiv), sx = tu * 2.0f - 1.0f;
                glm::vec3 local = f.n + f.u * sx + f.v * sy;
                glm::vec3 clamped = glm::clamp(local, glm::vec3(-1.0f + bevel), glm::vec3(1.0f - bevel));
                glm::vec3 diff = local - clamped;
                float dl = glm::length(diff);
                glm::vec3 pn = clamped + (dl > 1e-5f ? diff / dl * std::min(dl, bevel) : glm::vec3(0.0f));
                glm::vec3 n  = (dl > 1e-5f) ? glm::normalize(diff) : f.n;
                verts.push_back({center + pn * halfExt, tu, n, tv, glm::vec4(f.u, 1.0f)});
            }
        }
        uint32_t row = subdiv + 1;
        for (uint32_t iy = 0; iy < subdiv; ++iy) {
            for (uint32_t ix = 0; ix < subdiv; ++ix) {
                uint32_t a = base + iy * row + ix;
                idxs.push_back(a); idxs.push_back(a + 1); idxs.push_back(a + row);
                idxs.push_back(a + 1); idxs.push_back(a + row + 1); idxs.push_back(a + row);
            }
        }
    }
}

void AppendCyl(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
               glm::vec3 basePos, float rB, float rT, float h, uint32_t rSegs = 24, uint32_t hSegs = 4) {
    uint32_t base = static_cast<uint32_t>(verts.size());
    for (uint32_t ih = 0; ih <= hSegs; ++ih) {
        float v = float(ih) / float(hSegs);
        float y = basePos.y + v * h;
        float r = rB * (1.0f - v) + rT * v;
        float slope = (rB - rT) / std::max(h, 1e-4f);
        for (uint32_t ir = 0; ir <= rSegs; ++ir) {
            float u = float(ir) / float(rSegs);
            float th = u * 2.0f * kPi;
            float ct = std::cos(th), st = std::sin(th);
            glm::vec3 n = glm::normalize(glm::vec3(ct, slope, st));
            verts.push_back({{basePos.x + r * ct, y, basePos.z + r * st}, u * 2.0f, n, v, {-st, 0, ct, 1}});
        }
    }
    uint32_t row = rSegs + 1;
    for (uint32_t ih = 0; ih < hSegs; ++ih) {
        for (uint32_t ir = 0; ir < rSegs; ++ir) {
            uint32_t a = base + ih * row + ir;
            idxs.push_back(a); idxs.push_back(a + row); idxs.push_back(a + 1);
            idxs.push_back(a + 1); idxs.push_back(a + row); idxs.push_back(a + row + 1);
        }
    }
    // Top cap
    uint32_t ct = static_cast<uint32_t>(verts.size());
    verts.push_back({{basePos.x, basePos.y + h, basePos.z}, 0.5f, {0, 1, 0}, 0.5f, {1, 0, 0, 1}});
    for (uint32_t ir = 0; ir <= rSegs; ++ir) {
        float th = float(ir) / float(rSegs) * 2.0f * kPi;
        verts.push_back({{basePos.x + rT * std::cos(th), basePos.y + h, basePos.z + rT * std::sin(th)},
                         0.5f + 0.5f * std::cos(th), {0, 1, 0}, 0.5f + 0.5f * std::sin(th), {1, 0, 0, 1}});
    }
    for (uint32_t ir = 0; ir < rSegs; ++ir) {
        idxs.push_back(ct); idxs.push_back(ct + 1 + ir + 1); idxs.push_back(ct + 1 + ir);
    }
}

void AppendSphere(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                  glm::vec3 center, glm::vec3 scaleR, uint32_t segU = 28, uint32_t segV = 16) {
    uint32_t base = static_cast<uint32_t>(verts.size());
    for (uint32_t iv = 0; iv <= segV; ++iv) {
        float v = float(iv) / float(segV), phi = v * kPi;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (uint32_t iu = 0; iu <= segU; ++iu) {
            float u = float(iu) / float(segU), th = u * 2.0f * kPi;
            glm::vec3 unit(sp * std::cos(th), cp, sp * std::sin(th));
            glm::vec3 n = glm::normalize(unit / glm::max(scaleR, glm::vec3(0.01f)));
            verts.push_back({center + unit * scaleR, u * 2.0f, n, v, {-std::sin(th), 0, std::cos(th), 1}});
        }
    }
    uint32_t row = segU + 1;
    for (uint32_t iv = 0; iv < segV; ++iv) {
        for (uint32_t iu = 0; iu < segU; ++iu) {
            uint32_t a = base + iv * row + iu;
            idxs.push_back(a); idxs.push_back(a + 1); idxs.push_back(a + row);
            idxs.push_back(a + 1); idxs.push_back(a + row + 1); idxs.push_back(a + row);
        }
    }
}

void AppendTorus(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                 glm::vec3 center, float majR, float minR, uint32_t majS = 36, uint32_t minS = 14) {
    uint32_t base = static_cast<uint32_t>(verts.size());
    for (uint32_t i = 0; i <= majS; ++i) {
        float u = float(i) / float(majS), phi = u * 2.0f * kPi;
        float cp = std::cos(phi), sp = std::sin(phi);
        for (uint32_t j = 0; j <= minS; ++j) {
            float v = float(j) / float(minS), th = v * 2.0f * kPi;
            float ct = std::cos(th), st = std::sin(th);
            glm::vec3 n = glm::normalize(glm::vec3(cp * ct, st, sp * ct));
            float r = majR + minR * ct;
            verts.push_back({center + glm::vec3(r * cp, minR * st, r * sp), u * 4.0f, n, v * 2.0f, {-sp, 0, cp, 1}});
        }
    }
    uint32_t row = minS + 1;
    for (uint32_t i = 0; i < majS; ++i) {
        for (uint32_t j = 0; j < minS; ++j) {
            uint32_t a = base + i * row + j;
            idxs.push_back(a); idxs.push_back(a + row); idxs.push_back(a + 1);
            idxs.push_back(a + 1); idxs.push_back(a + row); idxs.push_back(a + row + 1);
        }
    }
}

void MakeSeamlessTexture(TextureManager& texMgr, const std::string& name, uint32_t S,
                         float freq, glm::vec3 colA, glm::vec3 colB, float nrmStrength,
                         uint32_t& outAlb, uint32_t& outNrm) {
    std::vector<uint8_t> alb(S * S * 4), nrm(S * S * 4);
    std::vector<float> h(S * S);
    for (uint32_t y = 0; y < S; ++y) {
        for (uint32_t x = 0; x < S; ++x) {
            float u = float(x) / float(S), v = float(y) / float(S);
            float n = PeriodicFbm(u, v, freq);
            float micro = PeriodicNoise(u, v, freq * 8.0f);
            float val = std::clamp(n * 0.78f + micro * 0.22f, 0.0f, 1.0f);
            h[y * S + x] = val;
            glm::vec3 c = glm::mix(colA, colB, val);
            size_t i = (y * S + x) * 4;
            alb[i + 0] = static_cast<uint8_t>(std::clamp(c.r * 255.0f, 0.0f, 255.0f));
            alb[i + 1] = static_cast<uint8_t>(std::clamp(c.g * 255.0f, 0.0f, 255.0f));
            alb[i + 2] = static_cast<uint8_t>(std::clamp(c.b * 255.0f, 0.0f, 255.0f));
            alb[i + 3] = 255;
        }
    }
    for (uint32_t y = 0; y < S; ++y) {
        for (uint32_t x = 0; x < S; ++x) {
            float hL = h[y * S + ((x + S - 1) % S)];
            float hR = h[y * S + ((x + 1) % S)];
            float hD = h[((y + S - 1) % S) * S + x];
            float hU = h[((y + 1) % S) * S + x];
            glm::vec3 n = glm::normalize(glm::vec3((hL - hR) * nrmStrength, (hD - hU) * nrmStrength, 1.0f));
            size_t i = (y * S + x) * 4;
            nrm[i + 0] = static_cast<uint8_t>((n.x * 0.5f + 0.5f) * 255.0f);
            nrm[i + 1] = static_cast<uint8_t>((n.y * 0.5f + 0.5f) * 255.0f);
            nrm[i + 2] = static_cast<uint8_t>((n.z * 0.5f + 0.5f) * 255.0f);
            nrm[i + 3] = 255;
        }
    }
    outAlb = texMgr.CreateTextureRGBA8(name + "_alb", S, S, alb.data(), true,  true);
    outNrm = texMgr.CreateTextureRGBA8(name + "_nrm", S, S, nrm.data(), false, true);
}

std::string FindFirstExisting(const std::vector<std::string>& paths) {
    for (const auto& p : paths) {
        if (!p.empty() && std::filesystem::exists(p)) return p;
    }
    return "";
}

} // namespace

void AssetRegistry::BuildBattlefieldGeometry(AccelStructManager& accelMgr,
                                             TextureManager& texMgr,
                                             std::vector<GpuMaterial>& materials,
                                             const std::string& assetsRoot) {
    // Load all 7 seamless 4K PBR terrain texture sets from env_temperate_river_tile/export/terrain/
    // (falls back to seamless procedural layers if any texture hasn't been baked yet)
    std::string terrDir = assetsRoot + "/env_temperate_river_tile/export/terrain/";
    const char* layerNames[7] = {
        "grass_temperate", "dirt_mud", "shore_wet_pebbles", "cliff_rock",
        "road_asphalt", "base_concrete", "ore_gold_field"
    };
    const glm::vec3 fallbackA[7] = {
        {0.11f, 0.19f, 0.06f}, {0.16f, 0.12f, 0.08f}, {0.22f, 0.19f, 0.15f}, {0.16f, 0.16f, 0.17f},
        {0.18f, 0.19f, 0.20f}, {0.36f, 0.37f, 0.36f}, {0.42f, 0.30f, 0.08f}
    };
    const glm::vec3 fallbackB[7] = {
        {0.19f, 0.26f, 0.09f}, {0.24f, 0.18f, 0.12f}, {0.34f, 0.29f, 0.23f}, {0.34f, 0.32f, 0.30f},
        {0.26f, 0.27f, 0.29f}, {0.48f, 0.49f, 0.47f}, {0.82f, 0.64f, 0.18f}
    };

    int realLayersLoaded = 0;
    for (int i = 0; i < 7; ++i) {
        std::string nm = layerNames[i];
        std::string pAlb = FindFirstExisting({terrDir + nm + "_alb.ktx2", terrDir + nm + "_alb.png", terrDir + "2k/" + nm + "_alb.png"});
        std::string pNrm = FindFirstExisting({terrDir + nm + "_nrm.ktx2", terrDir + nm + "_nrm.png", terrDir + "2k/" + nm + "_nrm.png"});
        std::string pOrm = FindFirstExisting({terrDir + nm + "_orm.ktx2", terrDir + nm + "_orm.png", terrDir + "2k/" + nm + "_orm.png"});

        uint32_t albId = TextureManager::TEX_WHITE;
        uint32_t nrmId = TextureManager::TEX_NORMAL;
        uint32_t ormId = TextureManager::TEX_ORM;

        if (!pAlb.empty()) {
            albId = texMgr.LoadTexture(pAlb, true);
            nrmId = pNrm.empty() ? TextureManager::TEX_NORMAL : texMgr.LoadTexture(pNrm, false);
            ormId = pOrm.empty() ? TextureManager::TEX_ORM    : texMgr.LoadTexture(pOrm, false);
            realLayersLoaded++;
        } else {
            MakeSeamlessTexture(texMgr, std::string("bf_") + nm, 512, 8.0f, fallbackA[i], fallbackB[i], 2.5f, albId, nrmId);
        }
        bf_.terrainLayers[i] = {albId, nrmId, ormId, 0u};
    }
    RA2R_INFO("AssetRegistry: loaded %d/7 real 4K PBR terrain texture sets from %s", realLayersLoaded, terrDir.c_str());

    // Load Multi-Biome 4K CC0 Ground PBR Sets (0=Temperate, 1=ArcticSnow, 2=DesertBasin, 3=UrbanTwilight)
    bf_.biomeGroundLayers[0][0] = bf_.terrainLayers[0]; // Temperate grass
    bf_.biomeGroundLayers[0][1] = bf_.terrainLayers[1]; // Temperate dirt
    const char* biomeSub[3] = {"snow", "desert", "urban"};
    const glm::vec3 biomeFbA[3] = {{0.82f, 0.87f, 0.92f}, {0.72f, 0.58f, 0.36f}, {0.30f, 0.32f, 0.35f}};
    const glm::vec3 biomeFbB[3] = {{0.68f, 0.75f, 0.82f}, {0.58f, 0.44f, 0.25f}, {0.22f, 0.24f, 0.27f}};
    std::string cc0Root = assetsRoot + "/all_chrono_miner/_tmp/biomes_cc0/";
    int realBiomesLoaded = 1; // Temperate already loaded
    for (int bi = 0; bi < 3; ++bi) {
        std::string bd = cc0Root + biomeSub[bi] + "/";
        std::string pAlb = FindFirstExisting({bd + "albedo.png"});
        std::string pNrm = FindFirstExisting({bd + "normal.png"});
        std::string pOrm = FindFirstExisting({bd + "orm.png"});
        uint32_t albId = TextureManager::TEX_WHITE, nrmId = TextureManager::TEX_NORMAL, ormId = TextureManager::TEX_ORM;
        if (!pAlb.empty()) {
            albId = texMgr.LoadTexture(pAlb, true);
            nrmId = pNrm.empty() ? TextureManager::TEX_NORMAL : texMgr.LoadTexture(pNrm, false);
            ormId = pOrm.empty() ? TextureManager::TEX_ORM    : texMgr.LoadTexture(pOrm, false);
            realBiomesLoaded++;
        } else {
            MakeSeamlessTexture(texMgr, std::string("bf_biome_") + biomeSub[bi], 512, 8.0f, biomeFbA[bi], biomeFbB[bi], 2.0f, albId, nrmId);
        }
        bf_.biomeGroundLayers[bi + 1][0] = {albId, nrmId, ormId, 0u};
        bf_.biomeGroundLayers[bi + 1][1] = (bi == 2) ? bf_.terrainLayers[4] : glm::uvec4{albId, nrmId, ormId, 0u};
    }
    RA2R_INFO("AssetRegistry: loaded %d/4 real 4K CC0 multi-biome ground PBR sets (Temperate/Snow/Desert/Urban)", realBiomesLoaded);

    // Live 512x512 Terrain Splat + Persistent Decal RGBA8 texture (updated dynamically by Simulation!)
    std::vector<uint8_t> initSplat(BattlefieldMap::SPLAT_RES * BattlefieldMap::SPLAT_RES * 4, 0);
    bf_.splatDecalTex = texMgr.CreateTextureRGBA8("bf_splat_decal", BattlefieldMap::SPLAT_RES, BattlefieldMap::SPLAT_RES,
                                                  initSplat.data(), false, false);

    auto addMat = [&](GpuMaterial m) {
        uint32_t id = static_cast<uint32_t>(materials.size());
        materials.push_back(m);
        return id;
    };

    // Terrain material
    {
        GpuMaterial m{};
        m.baseColorFactor = {1, 1, 1, 1};
        m.pbrParams = {0.84f, 0.0f, 1.0f, 0.0f};
        m.tex0 = {bf_.terrainLayers[0].x, bf_.terrainLayers[0].y, bf_.terrainLayers[0].z, TextureManager::TEX_BLACK};
        m.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM | MAT_FLAG_TERRAIN, FloatBits(1.0f), FloatBits(0.5f)};
        bf_.terrainMat = addMat(m);
    }
    // Water material
    {
        GpuMaterial m{};
        m.baseColorFactor = {0.05f, 0.15f, 0.22f, 1.0f};
        m.pbrParams = {0.04f, 0.0f, 1.0f, 0.0f};
        bf_.waterMat = addMat(m);
    }
    // Reinforced Concrete Bridge Deck & Piers (weathered light-mid concrete)
    {
        GpuMaterial m{};
        m.baseColorFactor = {0.72f, 0.73f, 0.70f, 1.0f};
        m.pbrParams = {0.68f, 0.04f, 1.0f, 0.0f};
        m.tex0 = {bf_.terrainLayers[5].x, bf_.terrainLayers[5].y, bf_.terrainLayers[5].z, TextureManager::TEX_BLACK};
        m.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM, FloatBits(3.0f), FloatBits(0.5f)};
        bf_.bridgeMat = addMat(m);
    }
    // Bridge Steel Guardrails & Trusses
    {
        GpuMaterial m{};
        m.baseColorFactor = {0.46f, 0.49f, 0.52f, 1.0f};
        m.pbrParams = {0.28f, 0.85f, 1.0f, 0.15f};
        bf_.bridgeRailMat = addMat(m);
    }
    // Beveled 3D Battlefield Bonus Crate Materials (weathered timber planks + forged steel corner bands)
    {
        uint32_t woodAlb, woodNrm;
        MakeSeamlessTexture(texMgr, "bf_crate_wood", 256, 6.0f, {0.42f, 0.27f, 0.13f}, {0.62f, 0.42f, 0.22f}, 2.2f, woodAlb, woodNrm);
        GpuMaterial mw{};
        mw.baseColorFactor = {0.72f, 0.50f, 0.26f, 1.0f};
        mw.pbrParams = {0.62f, 0.04f, 1.0f, 0.0f};
        mw.tex0 = {woodAlb, woodNrm, TextureManager::TEX_ORM, TextureManager::TEX_BLACK};
        mw.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM, FloatBits(1.0f), FloatBits(0.5f)};
        bf_.crateWoodMat = addMat(mw);

        GpuMaterial mb{};
        mb.baseColorFactor = {0.34f, 0.37f, 0.41f, 1.0f};
        mb.pbrParams = {0.26f, 0.92f, 1.0f, 0.10f};
        bf_.crateBandMat = addMat(mb);

        // 0c. Capturable Neutral Tech Oil Pad / Derrick BLASes (auto-upgrades when tech_oil_derrick.glb lands!)
        std::vector<Vertex> tpBaseV, tpTowV, tpBcnV;
        std::vector<uint32_t> tpBaseI, tpTowI, tpBcnI;
        // Concrete foundation pad (5.2x5.2m) + cylindrical crude oil storage tank
        AppendBox(tpBaseV, tpBaseI, {0.0f, 0.22f, 0.0f}, {2.65f, 0.22f, 2.65f}, 4);
        AppendBox(tpBaseV, tpBaseI, {0.0f, 0.50f, 0.0f}, {2.25f, 0.08f, 2.25f}, 3);
        AppendCyl(tpBaseV, tpBaseI, {-1.45f, 0.56f, -1.35f}, 0.72f, 0.72f, 1.55f, 16, 2);
        // Tapered industrial 4-leg steel derrick tower + crossbeams + pumpjack horsehead beam
        for (float sx : {-0.95f, 0.95f}) {
            for (float sz : {-0.95f, 0.95f}) {
                AppendBox(tpTowV, tpTowI, {sx * 0.78f, 2.35f, sz * 0.78f}, {0.13f, 1.85f, 0.13f}, 3);
            }
        }
        AppendBox(tpTowV, tpTowI, {0.0f, 1.45f, 0.0f}, {1.65f, 0.12f, 1.65f}, 2);
        AppendBox(tpTowV, tpTowI, {0.0f, 2.85f, 0.0f}, {1.25f, 0.12f, 1.25f}, 2);
        AppendBox(tpTowV, tpTowI, {0.0f, 4.15f, 0.0f}, {0.95f, 0.14f, 0.95f}, 2);
        AppendCyl(tpTowV, tpTowI, {0.0f, 0.56f, 0.0f}, 0.26f, 0.22f, 3.65f, 14, 2); // central drill pipe
        AppendBox(tpTowV, tpTowI, {1.25f, 1.95f, 0.0f}, {0.95f, 0.22f, 0.28f}, 3);  // walking beam arm
        AppendBox(tpTowV, tpTowI, {2.05f, 1.65f, 0.0f}, {0.20f, 0.55f, 0.34f}, 2);  // pumpjack horsehead
        // Team-colored beacon pylon crystal + glowing halo ring on derrick crown (uses teamColor HCM tint!)
        AppendCyl(tpBcnV, tpBcnI, {0.0f, 4.30f, 0.0f}, 0.42f, 0.10f, 1.15f, 8, 2);
        AppendSphere(tpBcnV, tpBcnI, {0.0f, 5.55f, 0.0f}, {0.36f, 0.48f, 0.36f}, 14, 10);
        AssetLoader::ComputeNormalsAndTangents(tpBaseV, tpBaseI, false, true);
        AssetLoader::ComputeNormalsAndTangents(tpTowV,  tpTowI,  false, true);
        AssetLoader::ComputeNormalsAndTangents(tpBcnV,  tpBcnI,  false, true);
        bf_.techPadBaseMesh   = accelMgr.CreateMesh("bf_tech_pad_base",   tpBaseV, tpBaseI, true);
        bf_.techPadTowerMesh  = accelMgr.CreateMesh("bf_tech_pad_tower",  tpTowV,  tpTowI,  true);
        bf_.techPadBeaconMesh = accelMgr.CreateMesh("bf_tech_pad_beacon", tpBcnV,  tpBcnI,  true);

        GpuMaterial mTpBase{};
        mTpBase.baseColorFactor = {0.62f, 0.63f, 0.60f, 1.0f};
        mTpBase.pbrParams = {0.72f, 0.08f, 1.0f, 0.0f};
        mTpBase.tex0 = {bf_.terrainLayers[5].x, bf_.terrainLayers[5].y, bf_.terrainLayers[5].z, TextureManager::TEX_BLACK};
        mTpBase.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM, FloatBits(1.5f), FloatBits(0.5f)};
        bf_.techPadBaseMat = addMat(mTpBase);

        GpuMaterial mTpTow{};
        mTpTow.baseColorFactor = {0.38f, 0.40f, 0.43f, 1.0f};
        mTpTow.pbrParams = {0.32f, 0.84f, 1.0f, 0.12f};
        bf_.techPadTowerMat = addMat(mTpTow);

        GpuMaterial mTpBcn{};
        mTpBcn.baseColorFactor = {0.95f, 0.95f, 0.95f, 1.0f};
        mTpBcn.emissiveFactor  = {0.85f, 0.85f, 0.85f, 2.2f};
        mTpBcn.pbrParams = {0.14f, 0.15f, 1.0f, 0.85f};
        mTpBcn.tex0 = {TextureManager::TEX_WHITE, TextureManager::TEX_NORMAL, TextureManager::TEX_ORM, TextureManager::TEX_WHITE};
        mTpBcn.tex1 = {TextureManager::TEX_WHITE, MAT_FLAG_HAS_HCM, FloatBits(1.0f), FloatBits(0.5f)};
        bf_.techPadBeaconMat = addMat(mTpBcn);
    }

    // 1. Displaced 256x256 Battlefield Terrain Heightfields for ALL 3 Maps (RiverCrossing, CoastalHarbor, ArcticFjord!)
    {
        const uint32_t G = 256;
        const float half = BattlefieldMap::HALF_SIZE;
        std::vector<uint32_t> idxs;
        idxs.reserve(G * G * 6);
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
        const MapId mapIds[4] = {MapId::RiverCrossing, MapId::CoastalHarbor, MapId::ArcticFjord, MapId::DesertOasis};
        const char* mapNames[4] = {"bf_terrain_river_256", "bf_terrain_harbor_256", "bf_terrain_arctic_256", "bf_terrain_desert_256"};
        for (int mi = 0; mi < 4; ++mi) {
            std::vector<Vertex> verts((G + 1) * (G + 1));
            for (uint32_t iz = 0; iz <= G; ++iz) {
                float vz = float(iz) / float(G);
                float z = -half + vz * (2.0f * half);
                for (uint32_t ix = 0; ix <= G; ++ix) {
                    float ux = float(ix) / float(G);
                    float x = -half + ux * (2.0f * half);
                    float y = BattlefieldMap::TerrainHeightAtFor(mapIds[mi], x, z);
                    verts[iz * (G + 1) + ix] = {{x, y, z}, ux, {0, 1, 0}, vz, {1, 0, 0, 1}};
                }
            }
            AssetLoader::ComputeNormalsAndTangents(verts, idxs, true, true);
            bf_.terrainMesh[mi] = accelMgr.CreateMesh(mapNames[mi], verts, idxs, true);
        }
    }

    // 2. High-Res 128x128 Animated River Water Surface (32,768 triangles!)
    {
        const uint32_t G = 128;
        const float half = BattlefieldMap::HALF_SIZE;
        std::vector<Vertex> verts((G + 1) * (G + 1));
        std::vector<uint32_t> idxs;
        idxs.reserve(G * G * 6);
        for (uint32_t iz = 0; iz <= G; ++iz) {
            float vz = float(iz) / float(G);
            float z = -half + vz * (2.0f * half);
            for (uint32_t ix = 0; ix <= G; ++ix) {
                float ux = float(ix) / float(G);
                float x = -half + ux * (2.0f * half);
                verts[iz * (G + 1) + ix] = {{x, BattlefieldMap::WATER_LEVEL, z}, ux, {0, 1, 0}, vz, {1, 0, 0, 1}};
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
        bf_.waterMesh = accelMgr.CreateMesh("bf_water_128", verts, idxs, false);
    }

    // 3. Central Reinforced Concrete Tactical Highway Bridge + River Piers + Steel Guardrails
    {
        std::vector<Vertex> deckV; std::vector<uint32_t> deckI;
        // Main bridge deck spanning x in [-13.5, +13.5], z in [-4.8, +4.8] at y = 1.25
        AppendBox(deckV, deckI, {0.0f, 1.05f, 0.0f}, {13.8f, 0.24f, 4.8f}, 8);
        // 4 massive submerged concrete piers dipping into the riverbed (mirrored in RT water!)
        for (float px : {-9.0f, -3.2f, 3.2f, 9.0f}) {
            AppendBox(deckV, deckI, {px, -1.2f, -3.4f}, {0.9f, 2.2f, 0.9f}, 4);
            AppendBox(deckV, deckI, {px, -1.2f,  3.4f}, {0.9f, 2.2f, 0.9f}, 4);
        }
        bf_.bridgeMesh = accelMgr.CreateMesh("bf_bridge_deck", deckV, deckI, true);

        std::vector<Vertex> railV; std::vector<uint32_t> railI;
        // Steel parapet side barriers + light bollards
        AppendBox(railV, railI, {0.0f, 1.65f, -4.65f}, {13.6f, 0.38f, 0.22f}, 6);
        AppendBox(railV, railI, {0.0f, 1.65f,  4.65f}, {13.6f, 0.38f, 0.22f}, 6);
        for (float px : {-11.0f, -5.5f, 0.0f, 5.5f, 11.0f}) {
            AppendCyl(railV, railI, {px, 1.25f, -4.65f}, 0.14f, 0.10f, 2.6f, 16, 4);
            AppendCyl(railV, railI, {px, 1.25f,  4.65f}, 0.14f, 0.10f, 2.6f, 16, 4);
        }
        bf_.bridgeRailMesh = accelMgr.CreateMesh("bf_bridge_rails", railV, railI, true);

        // Submerged concrete caisson piers for Coastal Harbor Basin dual causeway bridges (z = +/-24m)
        // Plunge deep into harbor sea floor -> real RT reflections + subtle depth-based pier foam rings!
        std::vector<Vertex> pierV; std::vector<uint32_t> pierI;
        for (float bz : {-24.0f, 24.0f}) {
            for (float px : {-17.5f, -9.2f, 0.0f, 9.2f, 17.5f}) {
                AppendBox(pierV, pierI, {px, -1.45f, bz - 3.3f}, {1.05f, 2.55f, 1.05f}, 4);
                AppendBox(pierV, pierI, {px, -1.45f, bz + 3.3f}, {1.05f, 2.55f, 1.05f}, 4);
            }
        }
        bf_.harborBridgePierMesh = accelMgr.CreateMesh("bf_harbor_piers", pierV, pierI, true);

        // Submerged glacial concrete piers for Arctic Snow Fjord dual bridges (z = +/-18m)
        std::vector<Vertex> fpV; std::vector<uint32_t> fpI;
        for (float bz : {-18.0f, 18.0f}) {
            for (float px : {-14.0f, -7.0f, 0.0f, 7.0f, 14.0f}) {
                AppendBox(fpV, fpI, {px, -1.55f, bz - 3.3f}, {1.05f, 2.65f, 1.05f}, 4);
                AppendBox(fpV, fpI, {px, -1.55f, bz + 3.3f}, {1.05f, 2.65f, 1.05f}, 4);
            }
        }
        bf_.fjordBridgePierMesh = accelMgr.CreateMesh("bf_fjord_piers", fpV, fpI, true);

        // Beveled 3D Wood & Steel Battlefield Bonus Crate (1.65 x 1.35 x 1.65m, grounded at exact minY = 0.0!)
        std::vector<Vertex> cwV, cbV; std::vector<uint32_t> cwI, cbI;
        AppendBox(cwV, cwI, {0.0f, 0.675f, 0.0f}, {0.78f, 0.65f, 0.78f}, 4);
        // Steel perimeter corner bands + cross lid straps + latched handles
        AppendBox(cbV, cbI, {0.0f, 0.14f, 0.0f}, {0.83f, 0.11f, 0.83f}, 3);
        AppendBox(cbV, cbI, {0.0f, 1.24f, 0.0f}, {0.83f, 0.11f, 0.83f}, 3);
        for (float sx : {-0.76f, 0.76f}) {
            for (float sz : {-0.76f, 0.76f}) {
                AppendBox(cbV, cbI, {sx, 0.68f, sz}, {0.10f, 0.66f, 0.10f}, 2);
            }
        }
        AppendBox(cbV, cbI, {0.0f, 1.33f, 0.0f}, {0.80f, 0.04f, 0.14f}, 2);
        AppendBox(cbV, cbI, {0.0f, 1.33f, 0.0f}, {0.14f, 0.04f, 0.80f}, 2);
        bf_.crateWoodMesh = accelMgr.CreateMesh("bf_crate_wood", cwV, cwI, true);
        bf_.crateBandMesh = accelMgr.CreateMesh("bf_crate_band", cbV, cbI, true);
    }
}

int AssetRegistry::BuildProceduralFallback(const UnitDef& def,
                                           AccelStructManager& accelMgr,
                                           uint32_t matArmor, uint32_t matGunmetal, uint32_t matCopper,
                                           uint32_t matTeslaGlow, uint32_t matChrome, uint32_t matPrism,
                                           uint32_t matConcrete, uint32_t matGlass, uint32_t matRedGlow) {
    LoadedModel m{};
    m.name = def.id + "_proxy";
    const std::string& id = def.id;

    auto mkMesh = [&](const std::string& suffix, const std::vector<Vertex>& v, const std::vector<uint32_t>& i) {
        m.totalTriangles += i.size() / 3;
        return accelMgr.CreateMesh(id + "_" + suffix, v, i, true);
    };

    if (id == "sov_tesla_coil") {
        std::vector<Vertex> bV, cV, oV; std::vector<uint32_t> bI, cI, oI;
        AppendCyl(bV, bI, {0, 0, 0}, 2.3f, 2.0f, 1.1f, 32, 4);
        AppendCyl(bV, bI, {0, 1.1f, 0}, 1.3f, 0.55f, 5.8f, 32, 8);
        AppendTorus(cV, cI, {0, 3.1f, 0}, 1.7f, 0.22f, 40, 14);
        AppendTorus(cV, cI, {0, 4.5f, 0}, 1.4f, 0.20f, 40, 14);
        AppendTorus(cV, cI, {0, 5.8f, 0}, 1.1f, 0.18f, 40, 14);
        AppendSphere(oV, oI, {0, 7.5f, 0}, {0.82f, 0.82f, 0.82f}, 32, 18);
        LoadedNode n; n.name = "COIL";
        n.primitives = {{mkMesh("base", bV, bI), matArmor, INST_FLAG_CAST_SHADOW},
                        {mkMesh("copper", cV, cI), matCopper, INST_FLAG_CAST_SHADOW},
                        {mkMesh("orb", oV, oI), matTeslaGlow, INST_FLAG_CAST_SHADOW}};
        m.nodes = {n};
    } else if (id == "all_prism_tower") {
        std::vector<Vertex> tV, crV; std::vector<uint32_t> tI, crI;
        AppendCyl(tV, tI, {0, 0, 0}, 2.1f, 1.8f, 1.1f, 32, 4);
        AppendCyl(tV, tI, {0, 1.1f, 0}, 0.92f, 0.62f, 5.4f, 32, 8);
        AppendTorus(tV, tI, {0, 6.4f, 0}, 1.05f, 0.15f, 36, 14);
        AppendCyl(crV, crI, {0, 6.5f, 0}, 0.18f, 0.90f, 1.0f, 8, 2);
        AppendCyl(crV, crI, {0, 7.5f, 0}, 0.90f, 0.02f, 1.5f, 8, 2);
        LoadedNode n; n.name = "CRYSTAL";
        n.primitives = {{mkMesh("tower", tV, tI), matChrome, INST_FLAG_CAST_SHADOW},
                        {mkMesh("crystal", crV, crI), matPrism, INST_FLAG_CAST_SHADOW | INST_FLAG_GLASS}};
        m.nodes = {n};
    } else if (id == "sov_kirov") {
        // Iconic Massive Rigid Soviet Zeppelin Airship!
        std::vector<Vertex> envV, gonV, propV; std::vector<uint32_t> envI, gonI, propI;
        AppendSphere(envV, envI, {0, 2.2f, 0}, {2.55f, 2.25f, 6.2f}, 44, 24);
        // Tail stabilizing fins
        AppendBox(envV, envI, {0, 3.6f, -5.0f}, {0.14f, 1.45f, 1.35f}, 4);
        AppendBox(envV, envI, {0, 2.2f, -5.0f}, {2.4f, 0.14f, 1.25f}, 4);
        // Armored gondola + bombs bay underneath
        AppendBox(gonV, gonI, {0, -0.35f, 0.6f}, {0.95f, 0.68f, 2.85f}, 5);
        AppendBox(propV, propI, {0, 0, 0}, {0.95f, 0.12f, 0.12f}, 2);
        AppendBox(propV, propI, {0, 0, 0}, {0.12f, 0.95f, 0.12f}, 2);
        uint32_t pm = mkMesh("prop", propV, propI);
        LoadedNode nHull; nHull.name = "HULL";
        nHull.primitives = {{mkMesh("env", envV, envI), matArmor, INST_FLAG_CAST_SHADOW},
                            {mkMesh("gondola", gonV, gonI), matGunmetal, INST_FLAG_CAST_SHADOW}};
        LoadedNode nPL; nPL.name = "ROTOR_L"; nPL.parentIndex = 0; nPL.translation = {-1.85f, -0.1f, -1.6f}; nPL.primitives = {{pm, matChrome, INST_FLAG_CAST_SHADOW}};
        LoadedNode nPR; nPR.name = "ROTOR_R"; nPR.parentIndex = 0; nPR.translation = { 1.85f, -0.1f, -1.6f}; nPR.primitives = {{pm, matChrome, INST_FLAG_CAST_SHADOW}};
        m.nodes = {nHull, nPL, nPR};
    } else if (id == "all_harrier") {
        std::vector<Vertex> fV, cV; std::vector<uint32_t> fI, cI;
        AppendBox(fV, fI, {0, 0.4f, 0}, {0.55f, 0.36f, 2.65f}, 4);
        AppendBox(fV, fI, {0, 0.35f, -0.25f}, {2.65f, 0.10f, 0.95f}, 4); // swept wings
        AppendBox(fV, fI, {0, 0.95f, -2.1f}, {0.10f, 0.72f, 0.65f}, 3);  // vertical tail
        AppendSphere(cV, cI, {0, 0.72f, 1.15f}, {0.34f, 0.24f, 0.75f}, 18, 12);
        LoadedNode n; n.name = "HULL";
        n.primitives = {{mkMesh("airframe", fV, fI), matArmor, INST_FLAG_CAST_SHADOW},
                        {mkMesh("canopy", cV, cI), matGlass, INST_FLAG_CAST_SHADOW | INST_FLAG_GLASS}};
        m.nodes = {n};
    } else if (def.category == UnitCategory::Infantry) {
        std::vector<Vertex> iV; std::vector<uint32_t> iI;
        AppendCyl(iV, iI, {0, 0.0f, 0}, 0.36f, 0.32f, 1.15f, 16, 4);
        AppendSphere(iV, iI, {0, 1.38f, 0}, {0.26f, 0.28f, 0.26f}, 16, 12);
        AppendBox(iV, iI, {0.26f, 0.95f, 0.42f}, {0.07f, 0.08f, 0.45f}, 2);
        LoadedNode n; n.name = "HULL";
        n.primitives = {{mkMesh("soldier", iV, iI), matArmor, INST_FLAG_CAST_SHADOW}};
        m.nodes = {n};
    } else if (def.category == UnitCategory::Vehicle) {
        // Articulated Armored Vehicles (Rhino, Apocalypse, Grizzly, Prism Tank, Mirage, V3, Harvesters!)
        bool isApoc  = (id == "sov_apocalypse");
        bool isPrism = (id == "all_prism_tank");
        bool isV3    = (id == "sov_v3");
        bool isHarv  = def.isHarvester;
        float sc = isApoc ? 1.28f : 1.0f;

        std::vector<Vertex> hV, trV; std::vector<uint32_t> hI, trI;
        AppendBox(hV, hI, {0, 0.78f * sc, 0}, {1.25f * sc, 0.44f * sc, 2.15f * sc}, 6);
        AppendBox(trV, trI, {-1.42f * sc, 0.50f * sc, 0}, {0.34f * sc, 0.44f * sc, 2.28f * sc}, 5);
        AppendBox(trV, trI, { 1.42f * sc, 0.50f * sc, 0}, {0.34f * sc, 0.44f * sc, 2.28f * sc}, 5);
        if (isHarv) {
            AppendBox(hV, hI, {0, 1.35f, -0.45f}, {1.15f, 0.55f, 1.35f}, 4);
            AppendBox(trV, trI, {0, 0.55f, 2.45f}, {1.45f, 0.35f, 0.55f}, 4); // front ore scoop
        }

        LoadedNode nHull; nHull.name = "HULL";
        nHull.primitives = {{mkMesh("hull", hV, hI), matArmor, INST_FLAG_CAST_SHADOW},
                            {mkMesh("tracks", trV, trI), matGunmetal, INST_FLAG_CAST_SHADOW}};

        // Articulated TURRET + BARREL
        std::vector<Vertex> tV, bV; std::vector<uint32_t> tI, bI;
        if (isPrism) {
            AppendBox(tV, tI, {0, 0.35f, 0}, {0.95f, 0.32f, 1.05f}, 5);
            AppendCyl(bV, bI, {0, 0.65f, 0}, 0.25f, 0.65f, 0.95f, 8, 2);
            AppendCyl(bV, bI, {0, 1.60f, 0}, 0.65f, 0.05f, 0.95f, 8, 2);
            LoadedNode nTur; nTur.name = "TURRET"; nTur.parentIndex = 0; nTur.translation = {0, 1.25f, 0};
            nTur.primitives = {{mkMesh("turret", tV, tI), matChrome, INST_FLAG_CAST_SHADOW},
                               {mkMesh("emitter", bV, bI), matPrism, INST_FLAG_CAST_SHADOW | INST_FLAG_GLASS}};
            m.nodes = {nHull, nTur};
        } else if (isV3) {
            AppendCyl(bV, bI, {0, 0.0f, 0}, 0.42f, 0.14f, 4.2f, 20, 6);
            for (auto& v : bV) {
                glm::vec3 p = v.pos;
                v.pos = {p.x, p.y * 0.65f + 0.35f, p.y * 0.76f - 1.2f};
            }
            LoadedNode nMis; nMis.name = "BARREL"; nMis.parentIndex = 0; nMis.translation = {0, 1.25f, 0};
            nMis.primitives = {{mkMesh("v3rocket", bV, bI), matArmor, INST_FLAG_CAST_SHADOW}};
            m.nodes = {nHull, nMis};
        } else {
            AppendBox(tV, tI, {0, 0.36f * sc, -0.1f}, {0.98f * sc, 0.38f * sc, 1.18f * sc}, 6);
            if (isApoc) {
                // Twin 120mm barrels + dual AA missile pods
                AppendCyl(bV, bI, {-0.38f, 0.0f, 0.0f}, 0.16f, 0.12f, 3.2f, 20, 4);
                AppendCyl(bV, bI, { 0.38f, 0.0f, 0.0f}, 0.16f, 0.12f, 3.2f, 20, 4);
                AppendBox(tV, tI, {-1.25f, 0.65f, -0.45f}, {0.32f, 0.28f, 0.55f}, 3);
                AppendBox(tV, tI, { 1.25f, 0.65f, -0.45f}, {0.32f, 0.28f, 0.55f}, 3);
            } else {
                AppendCyl(bV, bI, {0.0f, 0.0f, 0.0f}, 0.14f, 0.10f, 2.9f, 20, 4);
            }
            for (auto& v : bV) {
                v.pos = {v.pos.x, -v.pos.z, v.pos.y};
                v.normal = {v.normal.x, -v.normal.z, v.normal.y};
            }
            LoadedNode nTur; nTur.name = "TURRET"; nTur.parentIndex = 0; nTur.translation = {0, 1.22f * sc, 0.05f};
            nTur.primitives = {{mkMesh("turret", tV, tI), matArmor, INST_FLAG_CAST_SHADOW}};
            LoadedNode nBar; nBar.name = "BARREL"; nBar.parentIndex = 1; nBar.translation = {0, 0.36f * sc, 1.05f * sc};
            nBar.primitives = {{mkMesh("barrel", bV, bI), matGunmetal, INST_FLAG_CAST_SHADOW}};
            m.nodes = {nHull, nTur, nBar};
        }
    } else {
        // Industrial Buildings, Defenses & Superweapons (ConYard, Power, Refinery, Barracks, War Factory, Weather/Nuke)
        std::vector<Vertex> baseV, armorV, glowV; std::vector<uint32_t> baseI, armorI, glowI;
        float r = def.radius * 0.85f;
        float h = def.height;

        AppendBox(baseV, baseI, {0, 0.45f, 0}, {r, 0.45f, r}, 5); // concrete foundation plinth

        if (id == "all_weather_control" || id == "sov_nuke_silo") {
            AppendCyl(armorV, armorI, {0, 0.9f, 0}, r * 0.72f, r * 0.58f, h * 0.45f, 32, 6);
            if (id == "all_weather_control") {
                AppendCyl(armorV, armorI, {0, h * 0.5f, 0}, 0.55f, 0.35f, h * 0.45f, 24, 4);
                AppendTorus(glowV, glowI, {0, h * 0.88f, 0}, 2.1f, 0.24f, 40, 14);
            } else {
                AppendCyl(glowV, glowI, {0, h * 0.52f, 0}, 0.75f, 0.08f, h * 0.44f, 24, 6); // ICBM warhead nose!
            }
        } else if (id == "all_power_plant" || id == "sov_tesla_reactor") {
            AppendBox(armorV, armorI, {-0.6f, 2.0f, 0}, {r * 0.55f, 1.25f, r * 0.72f}, 5);
            AppendCyl(baseV, baseI, {1.25f, 0.9f, 0.0f}, 1.35f, 0.95f, h * 0.78f, 28, 8); // cooling tower / reactor dome
            AppendTorus(glowV, glowI, {1.25f, h * 0.72f, 0.0f}, 1.15f, 0.16f, 32, 12);
        } else if (id == "all_conyard" || id == "sov_conyard") {
            AppendBox(armorV, armorI, {-0.8f, 2.1f, 0.0f}, {r * 0.55f, 1.45f, r * 0.78f}, 6);
            AppendBox(baseV, baseI, {1.6f, 1.15f, -0.5f}, {r * 0.38f, 0.65f, r * 0.65f}, 4);
            // Overhead yellow/steel gantry crane boom
            AppendBox(glowV, glowI, {0.2f, 4.6f, 0.0f}, {r * 0.85f, 0.24f, 0.38f}, 4);
        } else if (id == "all_war_factory" || id == "sov_war_factory") {
            AppendBox(armorV, armorI, {0, 2.4f, 0}, {r * 0.85f, 1.85f, r * 0.76f}, 6);
            AppendBox(baseV, baseI, {0, 1.45f, r * 0.65f}, {r * 0.48f, 1.10f, 0.35f}, 4); // vehicle exit bay
            AppendBox(glowV, glowI, {0, 3.85f, r * 0.76f}, {r * 0.42f, 0.18f, 0.14f}, 2);
        } else if (id == "all_refinery" || id == "sov_refinery") {
            AppendBox(armorV, armorI, {-0.6f, 2.0f, 0}, {r * 0.58f, 1.35f, r * 0.68f}, 5);
            AppendCyl(baseV, baseI, {1.45f, 0.9f, -1.2f}, 0.95f, 0.95f, 3.6f, 24, 4);
            AppendCyl(baseV, baseI, {1.45f, 0.9f,  1.2f}, 0.95f, 0.95f, 3.6f, 24, 4);
            AppendBox(glowV, glowI, {-0.6f, 3.45f, 0}, {0.95f, 0.20f, 0.95f}, 2);
        } else {
            // Barracks / Pillbox / Sentry / Flak
            AppendBox(armorV, armorI, {0, h * 0.45f, 0}, {r * 0.75f, h * 0.38f, r * 0.75f}, 5);
            if (def.hasTurret) {
                AppendCyl(baseV, baseI, {0, h * 0.72f, 0}, r * 0.42f, r * 0.36f, h * 0.26f, 20, 4);
            }
            AppendBox(glowV, glowI, {0, h * 0.62f, r * 0.76f}, {r * 0.42f, 0.16f, 0.10f}, 2);
        }

        uint32_t gMat = (def.faction == Faction::Soviet) ? ((id == "sov_tesla_reactor") ? matTeslaGlow : matRedGlow) : matTeslaGlow;
        LoadedNode n; n.name = "HULL";
        if (!baseI.empty())  n.primitives.push_back({mkMesh("concrete", baseV, baseI), matConcrete, INST_FLAG_CAST_SHADOW});
        if (!armorI.empty()) n.primitives.push_back({mkMesh("armor", armorV, armorI), matArmor, INST_FLAG_CAST_SHADOW});
        if (!glowI.empty())  n.primitives.push_back({mkMesh("glow", glowV, glowI), gMat, INST_FLAG_CAST_SHADOW});
        m.nodes = {n};
    }

    int idx = static_cast<int>(models_.size());
    models_.push_back(std::move(m));
    return idx;
}

float AssetRegistry::CanonicalTargetMeters(const UnitDef& def) {
    return RulesLoader::CanonicalTargetMeters(def);
}

bool AssetRegistry::AuditCanonicalScales(const RulesLoader& rules, std::string& outSummary) const {
    int checked = 0, passed = 0;
    for (const auto& def : rules.AllDefs()) {
        const AssetEntry* ae = Find(def.id);
        if (!ae) return false;
        checked++;
        float target = CanonicalTargetMeters(def);
        float actual = (def.category == UnitCategory::Infantry) ? ae->scaledHeightY : ae->scaledMaxXZ;
        // Allow +/-10% tolerance around canonical cell/unit dimension (handles exact 1.0x GLB bounds like 20.3m ConYard / 24.6m WarFactory)
        if (ae->isRealGlb && (actual < target * 0.88f || actual > target * 1.12f)) {
            outSummary = "Scale out of canonical bounds for " + def.id;
            return false;
        }
        passed++;
    }
    char buf[128];
    snprintf(buf, sizeof(buf), "%d/%d canonical 5.0m/cell elements within bounds (Ore=[%.2f,%.2f], Gem=[%.2f,%.2f])",
             passed, checked, bf_.minOreScale, bf_.maxOreScale, bf_.minGemScale, bf_.maxGemScale);
    outSummary = buf;
    return (passed == checked) && (checked >= 43);
}

bool AssetRegistry::Init(AccelStructManager& accelMgr,
                         TextureManager& texMgr,
                         std::vector<GpuMaterial>& materials,
                         const RulesLoader& rules,
                         const std::string& assetsRoot) {
    models_.clear();
    entries_.clear();
    realGlbCount_ = 0;

    BuildBattlefieldGeometry(accelMgr, texMgr, materials, assetsRoot);

    // Build shared PBR fallback materials for proxy units/buildings
    uint32_t armorAlb, armorNrm;
    MakeSeamlessTexture(texMgr, "reg_armor", 512, 8.0f, {0.62f, 0.63f, 0.61f}, {0.84f, 0.85f, 0.82f}, 2.0f, armorAlb, armorNrm);
    std::vector<uint8_t> hcmBuf(256 * 256 * 4, 220);
    for (uint32_t y = 0; y < 256; ++y) {
        for (uint32_t x = 0; x < 256; ++x) {
            bool stripe = (y > 36 && y < 220);
            uint8_t v = stripe ? 235 : 40;
            size_t i = (y * 256 + x) * 4;
            hcmBuf[i] = v; hcmBuf[i + 1] = v; hcmBuf[i + 2] = v; hcmBuf[i + 3] = 255;
        }
    }
    uint32_t armorHcm = texMgr.CreateTextureRGBA8("reg_armor_hcm", 256, 256, hcmBuf.data(), false, true);

    auto addMat = [&](GpuMaterial m) {
        uint32_t id = static_cast<uint32_t>(materials.size());
        materials.push_back(m);
        return id;
    };

    GpuMaterial mArmor{};
    mArmor.baseColorFactor = {0.66f, 0.67f, 0.65f, 1.0f};
    mArmor.pbrParams = {0.38f, 0.34f, 1.0f, 0.50f};
    mArmor.tex0 = {armorAlb, armorNrm, TextureManager::TEX_ORM, TextureManager::TEX_BLACK};
    mArmor.tex1 = {armorHcm, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM | MAT_FLAG_HAS_HCM, FloatBits(1.5f), FloatBits(0.5f)};
    uint32_t matArmor = addMat(mArmor);

    GpuMaterial mGun{};
    mGun.baseColorFactor = {0.26f, 0.28f, 0.30f, 1.0f};
    mGun.pbrParams = {0.30f, 0.80f, 1.0f, 0.15f};
    mGun.tex0 = {armorAlb, armorNrm, TextureManager::TEX_ORM, TextureManager::TEX_BLACK};
    mGun.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM, FloatBits(2.0f), FloatBits(0.5f)};
    uint32_t matGunmetal = addMat(mGun);

    GpuMaterial mCopper{};
    mCopper.baseColorFactor = {0.92f, 0.50f, 0.30f, 1.0f};
    mCopper.pbrParams = {0.16f, 0.96f, 1.0f, 0.25f};
    uint32_t matCopper = addMat(mCopper);

    GpuMaterial mTesla{};
    mTesla.baseColorFactor = {0.35f, 0.85f, 1.0f, 1.0f};
    mTesla.emissiveFactor  = {0.25f, 0.78f, 1.0f, 7.5f};
    mTesla.pbrParams = {0.08f, 0.2f, 1.0f, 0.8f};
    uint32_t matTeslaGlow = addMat(mTesla);

    GpuMaterial mChrome{};
    mChrome.baseColorFactor = {0.90f, 0.92f, 0.96f, 1.0f};
    mChrome.pbrParams = {0.10f, 0.96f, 1.0f, 0.0f};
    uint32_t matChrome = addMat(mChrome);

    GpuMaterial mPrism{};
    mPrism.baseColorFactor = {0.86f, 0.96f, 1.0f, 1.0f};
    mPrism.emissiveFactor  = {1.0f, 0.88f, 0.48f, 5.8f};
    mPrism.pbrParams = {0.05f, 0.12f, 1.0f, 1.0f};
    mPrism.tex1.y = MAT_FLAG_GLASS;
    uint32_t matPrism = addMat(mPrism);

    GpuMaterial mConc{};
    mConc.baseColorFactor = {0.68f, 0.69f, 0.66f, 1.0f};
    mConc.pbrParams = {0.72f, 0.04f, 1.0f, 0.0f};
    mConc.tex0 = {bf_.terrainLayers[5].x, bf_.terrainLayers[5].y, bf_.terrainLayers[5].z, TextureManager::TEX_BLACK};
    mConc.tex1 = {TextureManager::TEX_BLACK, MAT_FLAG_HAS_ALB | MAT_FLAG_HAS_NRM, FloatBits(2.0f), FloatBits(0.5f)};
    uint32_t matConcrete = addMat(mConc);

    GpuMaterial mGlass{};
    mGlass.baseColorFactor = {0.08f, 0.16f, 0.24f, 1.0f};
    mGlass.pbrParams = {0.04f, 0.10f, 1.0f, 1.0f};
    mGlass.tex1.y = MAT_FLAG_GLASS;
    uint32_t matGlass = addMat(mGlass);

    GpuMaterial mRedGlow{};
    mRedGlow.baseColorFactor = {0.95f, 0.22f, 0.12f, 1.0f};
    mRedGlow.emissiveFactor  = {1.0f, 0.30f, 0.10f, 4.5f};
    mRedGlow.pbrParams = {0.20f, 0.20f, 1.0f, 0.4f};
    uint32_t matRedGlow = addMat(mRedGlow);

    // Discover real Blender .glb exports in D:\RA2-Graphics\assets_src\<id>\export\ or create articulated proxy
    for (const auto& def : rules.AllDefs()) {
        AssetEntry entry{};
        entry.id = def.id;

        std::string expDir = assetsRoot + "/" + def.id + "/export/";
        std::string glbIntact = FindFirstExisting({
            expDir + def.id + "_lod0.glb",
            expDir + def.id + "_LOD0.glb",
            expDir + def.id + ".glb",
            expDir + "lod0.glb"
        });
        std::string glbLod1    = FindFirstExisting({expDir + def.id + "_lod1.glb", expDir + def.id + "_LOD1.glb", expDir + "lod1.glb"});
        std::string glbDamaged = FindFirstExisting({expDir + def.id + "_D.glb", expDir + def.id + "_d.glb", expDir + "damaged.glb"});
        std::string glbHulk    = FindFirstExisting({expDir + def.id + "_HULK.glb", expDir + def.id + "_hulk.glb", expDir + "hulk.glb"});

        if (!glbIntact.empty()) {
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(glbIntact, accelMgr, texMgr, materials, lm)) {
                glm::vec3 sz = glm::max(lm.boundsMax - lm.boundsMin, glm::vec3(0.05f));
                float maxXZ = std::max(sz.x, sz.z);
                float target = CanonicalTargetMeters(def);
                float scale = 1.0f;
                if (def.category == UnitCategory::Infantry) {
                    // Canonical ~2.25m RTS-readable soldier height!
                    scale = std::clamp(target / std::max(sz.y, 0.5f), 0.5f, 2.5f);
                } else if (def.category == UnitCategory::Building || def.category == UnitCategory::Defense) {
                    // Keep exact 1.00x native 5.0m/cell GLB dimensions when within +/-6% of canonical cell footprint!
                    if (maxXZ > 0.1f && (maxXZ < target * 0.94f || maxXZ > target * 1.06f)) {
                        scale = std::clamp(target / maxXZ, 0.40f, 2.0f);
                    }
                } else if (maxXZ > 0.1f) {
                    // Vehicles, Naval warships (18.5m Dreadnought) & Aircraft (22.0m Kirov, 10.2m Harrier)
                    scale = std::clamp(target / maxXZ, 0.35f, 2.5f);
                }
                entry.autoScale = scale;
                entry.scaledMaxXZ = maxXZ * scale;
                entry.scaledHeightY = sz.y * scale;
                entry.groundOffsetY = (def.category == UnitCategory::Aircraft) ? 0.0f : -lm.boundsMin.y;
                RA2R_INFO("AssetRegistry: auto-bound '%s' (boundsY=[%.2f,%.2f], xz=%.1fx%.1fm -> %.1fm, scale=%.2f, groundOffY=%.2f)",
                          def.id.c_str(), lm.boundsMin.y, lm.boundsMax.y, sz.x, sz.z, entry.scaledMaxXZ, entry.autoScale, entry.groundOffsetY);
                entry.intactModelIdx = static_cast<int>(models_.size());
                models_.push_back(std::move(lm));
                entry.isRealGlb = true;
                realGlbCount_++;
            }
        }
        if (entry.intactModelIdx < 0) {
            entry.intactModelIdx = BuildProceduralFallback(def, accelMgr, matArmor, matGunmetal, matCopper,
                                                           matTeslaGlow, matChrome, matPrism, matConcrete, matGlass, matRedGlow);
        }

        if (!glbLod1.empty()) {
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(glbLod1, accelMgr, texMgr, materials, lm)) {
                entry.lod1ModelIdx = static_cast<int>(models_.size());
                models_.push_back(std::move(lm));
            }
        }
        if (!glbDamaged.empty()) {
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(glbDamaged, accelMgr, texMgr, materials, lm)) {
                entry.damagedModelIdx = static_cast<int>(models_.size());
                models_.push_back(std::move(lm));
            }
        }
        if (!glbHulk.empty()) {
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(glbHulk, accelMgr, texMgr, materials, lm)) {
                entry.hulkModelIdx = static_cast<int>(models_.size());
                models_.push_back(std::move(lm));
            }
        }

        // Load cameo icon (2026 review/cameo.png if available, else 2000 reference render, else crisp procedural emblem!)
        std::string cameoPath = FindFirstExisting({
            assetsRoot + "/" + def.id + "/review/cameo.png",
            assetsRoot + "/" + def.id + "/review/" + def.id + "_cameo.png",
            "D:/RA2-Graphics/ra2_extracted/ref_renders/" + def.ra2Id + "_2000.png"
        });
        if (!cameoPath.empty()) {
            entry.cameoTexIdx = texMgr.LoadTexture(cameoPath, true);
        } else {
            // Crisp 128x96 procedural tactical cameo so ZERO sidebar cameos or Unit Card thumbnails ever appear blank!
            const uint32_t cw = 128, ch = 96;
            std::vector<uint8_t> px(cw * ch * 4, 255);
            bool isSov = (def.faction == Faction::Soviet);
            bool isEng = (def.id == "all_engineer" || def.id == "sov_engineer");
            bool isSpy = (def.id == "all_spy");
            glm::vec3 bgTop = isSov ? glm::vec3(0.54f, 0.10f, 0.10f) : glm::vec3(0.09f, 0.28f, 0.62f);
            glm::vec3 bgBot = isSov ? glm::vec3(0.16f, 0.04f, 0.05f) : glm::vec3(0.04f, 0.09f, 0.20f);
            glm::vec3 goldC = glm::vec3(0.96f, 0.80f, 0.22f);
            glm::vec3 hatC  = isSov ? glm::vec3(0.95f, 0.72f, 0.16f) : glm::vec3(0.98f, 0.86f, 0.24f);
            glm::vec3 steel = glm::vec3(0.84f, 0.88f, 0.94f);
            for (uint32_t y = 0; y < ch; ++y) {
                float fy = float(y) / float(ch - 1);
                for (uint32_t x = 0; x < cw; ++x) {
                    float fx = float(x) / float(cw - 1);
                    glm::vec3 c = glm::mix(bgTop, bgBot, fy);
                    // Subtle metallic scanlines & radial studio spotlight
                    float dC = std::sqrt((fx - 0.5f) * (fx - 0.5f) + (fy - 0.48f) * (fy - 0.48f));
                    c *= (1.18f - dC * 0.65f);
                    if ((y % 4) == 0) c *= 0.92f;
                    // Beveled metallic border
                    if (x < 3 || x >= cw - 3 || y < 3 || y >= ch - 3) {
                        c = glm::mix(steel, goldC, 0.35f) * 0.65f;
                    }
                    if (isEng) {
                        // Crisp Safety Hard-Hat Dome + Brim (upper-left/center)
                        float hx = (fx - 0.42f) * 1.33f;
                        float hy = (fy - 0.46f);
                        float rHat = std::sqrt(hx * hx + hy * hy);
                        if (rHat < 0.24f && hy <= 0.04f) {
                            float shade = 0.72f + 0.38f * std::clamp(1.0f - std::fabs(hx + 0.06f) * 3.0f, 0.0f, 1.0f);
                            c = hatC * shade;
                            if (std::fabs(hx) < 0.035f && hy < 0.02f) c = hatC * 1.15f; // center helmet ridge
                        }
                        if (std::fabs(hx) < 0.30f && hy > 0.01f && hy < 0.085f) {
                            c = hatC * 0.82f; // hard-hat brim
                        }
                        // Bold Diagonal Steel Wrench (lower-right)
                        float wx = (fx - 0.64f) * 1.33f;
                        float wy = (fy - 0.62f);
                        float u = (wx + wy) * 0.7071f;
                        float v = (-wx + wy) * 0.7071f;
                        bool shaft = (std::fabs(v) < 0.042f && std::fabs(u) < 0.22f);
                        float dJaw1 = std::sqrt((u - 0.20f) * (u - 0.20f) + v * v);
                        float dJaw2 = std::sqrt((u + 0.20f) * (u + 0.20f) + v * v);
                        bool jaw1 = (dJaw1 < 0.105f) && !(u > 0.22f && std::fabs(v) < 0.045f);
                        bool jaw2 = (dJaw2 < 0.095f) && !(u < -0.22f && std::fabs(v) < 0.040f);
                        if (shaft || jaw1 || jaw2) {
                            c = steel * (0.85f + 0.20f * (0.5f - v * 4.0f));
                        }
                    } else if (isSpy) {
                        // Crisp Tuxedo Silhouette + Fedora Hat + White Shirt V + Golden Bowtie!
                        float sx = (fx - 0.50f) * 1.33f;
                        float sy = (fy - 0.50f);
                        // Charcoal tuxedo shoulders
                        if (sy > 0.08f && std::fabs(sx) < 0.34f + (sy - 0.08f) * 0.45f) {
                            c = glm::vec3(0.11f, 0.12f, 0.15f);
                        }
                        // Crisp white dress shirt V-lapel
                        if (sy > 0.08f && sy < 0.38f && std::fabs(sx) < (0.38f - sy) * 0.42f) {
                            c = glm::vec3(0.92f, 0.94f, 0.98f);
                        }
                        // Golden Spy bowtie
                        if (std::fabs(sy - 0.14f) < 0.035f && std::fabs(sx) < 0.075f) {
                            c = goldC;
                        }
                        // Fedora crown + wide brim + gold hatband
                        if (sy > -0.32f && sy < -0.10f && std::fabs(sx) < 0.20f) {
                            c = (sy > -0.15f) ? goldC : glm::vec3(0.14f, 0.16f, 0.20f);
                        }
                        if (sy >= -0.11f && sy < -0.05f && std::fabs(sx) < 0.33f) {
                            c = glm::vec3(0.16f, 0.18f, 0.24f);
                        }
                    } else {
                        // Stylized Faction Star Emblem fallback
                        float sx = (fx - 0.5f) * 1.33f;
                        float sy = (fy - 0.5f);
                        float r = std::sqrt(sx * sx + sy * sy);
                        float a = std::atan2(sy, sx);
                        float starR = 0.22f + 0.10f * std::cos(a * 5.0f);
                        if (r < starR) c = goldC;
                    }
                    size_t idx = (y * cw + x) * 4;
                    px[idx + 0] = static_cast<uint8_t>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f);
                    px[idx + 1] = static_cast<uint8_t>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f);
                    px[idx + 2] = static_cast<uint8_t>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f);
                    px[idx + 3] = 255;
                }
            }
            entry.cameoTexIdx = texMgr.CreateTextureRGBA8("cameo_" + def.id, cw, ch, px.data(), true, true);
        }

        entries_[def.id] = entry;
    }

    PopulateEnvironmentProps(accelMgr, texMgr, materials, assetsRoot);

    // Optional real tech_oil_derrick.glb auto-binding when Wave 4 Tech Oil Derrick locks Gold!
    {
        std::string derrickGlb = FindFirstExisting({
            assetsRoot + "/tech_oil_derrick/export/tech_oil_derrick_lod0.glb",
            assetsRoot + "/tech_oil_derrick/export/tech_oil_derrick.glb"
        });
        if (!derrickGlb.empty()) {
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(derrickGlb, accelMgr, texMgr, materials, lm)) {
                bf_.techOilDerrickModelIdx = static_cast<int>(models_.size());
                models_.push_back(std::move(lm));
                RA2R_INFO("AssetRegistry: auto-bound real GLB Tech Oil Derrick (%s)", derrickGlb.c_str());
            }
        }
    }

    RA2R_INFO("AssetRegistry: registered %zu RA2 elements (%u real GLB exports loaded, %zu river / %zu harbor / %zu arctic / %zu desert env props)",
              entries_.size(), realGlbCount_, bf_.envProps[0].size(), bf_.envProps[1].size(), bf_.envProps[2].size(), bf_.envProps[3].size());
    return true;
}

void AssetRegistry::PopulateEnvironmentProps(AccelStructManager& accelMgr,
                                             TextureManager& texMgr,
                                             std::vector<GpuMaterial>& materials,
                                             const std::string& assetsRoot) {
    bf_.envProps[0].clear();
    bf_.envProps[1].clear();
    bf_.envProps[2].clear();
    bf_.envProps[3].clear();
    bf_.hasRealBridgeProp = false;
    std::string envDir = assetsRoot + "/env_temperate_river_tile/export/";

    // 1. Central Steel Truss Bridge (RiverCrossing) & Dual Flanking Causeway Bridges (CoastalHarbor)
    {
        std::string bridgeGlb = FindFirstExisting({
            envDir + "prop_steel_truss_bridge_lod0.glb",
            envDir + "prop_steel_truss_bridge_LOD0.glb",
            envDir + "prop_steel_truss_bridge.glb"
        });
        if (!bridgeGlb.empty()) {
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(bridgeGlb, accelMgr, texMgr, materials, lm)) {
                glm::vec3 sz = glm::max(lm.boundsMax - lm.boundsMin, glm::vec3(0.1f));
                float deckY = 0.55f;
                for (const auto& nd : lm.nodes) {
                    if (nd.name == "DECK_SURFACE" || nd.name == "deck_surface") {
                        deckY = nd.translation.y;
                        break;
                    }
                }
                float scaleX = 27.6f / sz.x;
                float scaleY = 1.0f;
                float scaleZ = std::max(1.0f, 10.6f / sz.z);
                glm::vec3 center = (lm.boundsMin + lm.boundsMax) * 0.5f;
                // Align bridge road deck surface flush with BattlefieldMap::HeightAt (y = 1.25f) so tanks drive ON TOP!
                float bridgeY = 1.25f - deckY * scaleY;
                glm::mat4 m = glm::translate(glm::mat4(1.0f), {0.0f, bridgeY, 0.0f});
                m = glm::scale(m, {scaleX, scaleY, scaleZ});
                m = glm::translate(m, {-center.x, 0.0f, -center.z});
                RA2R_INFO("AssetRegistry: placed steel truss bridge (boundsY=[%.2f, %.2f], deckY=%.2f, bridgeY=%.2f, scale=[%.2f,%.2f,%.2f])",
                          lm.boundsMin.y, lm.boundsMax.y, deckY, bridgeY, scaleX, scaleY, scaleZ);
                int idx = static_cast<int>(models_.size());
                models_.push_back(std::move(lm));
                bf_.envProps[0].push_back({idx, m, glm::vec4(0.0f), 0u, true});

                // Coastal Harbor Basin: Dual Flanking Twin-Span Steel Truss Causeway Bridges at z = -24m & z = +24m!
                // Overlap spans cleanly over the x=0 central concrete pier so there is ZERO deck gap!
                float hScaleX = 25.8f / sz.x;
                float hScaleZ = std::max(1.0f, 10.2f / sz.z);
                for (float bz : {-24.0f, 24.0f}) {
                    for (float bx : {-11.6f, 11.6f}) {
                        glm::mat4 hm = glm::translate(glm::mat4(1.0f), {bx, bridgeY, bz});
                        hm = glm::scale(hm, {hScaleX, scaleY, hScaleZ});
                        hm = glm::translate(hm, {-center.x, 0.0f, -center.z});
                        bf_.envProps[1].push_back({idx, hm, glm::vec4(0.0f), 0u, true});
                    }
                }
                // Arctic Snow Fjord: Dual Flanking Twin-Span Glacial Fjord Bridges at z = -18m & z = +18m!
                float aScaleX = 22.8f / sz.x;
                for (float bz : {-18.0f, 18.0f}) {
                    for (float bx : {-10.0f, 10.0f}) {
                        glm::mat4 am = glm::translate(glm::mat4(1.0f), {bx, bridgeY, bz});
                        am = glm::scale(am, {aScaleX, scaleY, hScaleZ});
                        am = glm::translate(am, {-center.x, 0.0f, -center.z});
                        bf_.envProps[2].push_back({idx, am, glm::vec4(0.0f), 0u, true});
                    }
                }
                bf_.hasRealBridgeProp = true;
                realGlbCount_++;
            }
        }
    }

    // 2. Real 3D Pine & Oak Tree GLBs (ban fallback cone/ball trees across Showcase & Skirmish!)
    auto loadRealProp = [&](const std::string& baseName) -> int {
        std::string p = FindFirstExisting({
            envDir + baseName + "_lod0.glb",
            envDir + baseName + "_LOD0.glb",
            envDir + baseName + ".glb"
        });
        if (!p.empty()) {
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(p, accelMgr, texMgr, materials, lm)) {
                int idx = static_cast<int>(models_.size());
                models_.push_back(std::move(lm));
                realGlbCount_++;
                return idx;
            }
        }
        RA2R_WARN("AssetRegistry: real prop GLB missing for '%s' in %s (skipping rather than spawning proxy)",
                  baseName.c_str(), envDir.c_str());
        return -1;
    };

    int pineModel = loadRealProp("prop_pine_tree");
    bf_.pineTreeModelIdx = pineModel;
    int oakModel  = loadRealProp("prop_oak_tree");
    int oreModel  = loadRealProp("prop_ore_crystal_cluster");
    int gemModel  = loadRealProp("prop_gem_crystal_cluster");
    bf_.oreModelIdx = oreModel;
    bf_.gemModelIdx = gemModel;
    bf_.minOreScale = 99.0f; bf_.maxOreScale = 0.0f;
    bf_.minGemScale = 99.0f; bf_.maxGemScale = 0.0f;

    // Scatter instanced real Pine & Oak trees on ALL 4 maps (canonical ~7-11m height, respecting water/roads/harbor/fjord/oasis!)
    const MapId mapIds[4] = {MapId::RiverCrossing, MapId::CoastalHarbor, MapId::ArcticFjord, MapId::DesertOasis};
    for (int mi = 0; mi < 4; ++mi) {
        MapId mid = mapIds[mi];
        uint32_t seed = (mi == 0) ? 4201u : ((mi == 1) ? 8843u : ((mi == 2) ? 13907u : 19457u));
        auto nextR = [&]() {
            seed = seed * 1664525u + 1013904223u;
            return float(seed & 0x00FFFFFFu) / 16777216.0f;
        };

        int treesPlaced = 0;
        if (pineModel >= 0 || oakModel >= 0) {
            if (mid == MapId::DesertOasis) {
                // Lush desert oasis tree ring hugging the central glistening Oasis Pool shoreline!
                for (int k = 0; k < 22; ++k) {
                    float a = (float(k) / 22.0f) * 2.0f * kPi + (nextR() - 0.5f) * 0.16f;
                    float r = 12.8f + nextR() * 5.2f;
                    float x = std::cos(a) * r;
                    float z = std::sin(a) * r;
                    float y = BattlefieldMap::TerrainHeightAtFor(mid, x, z);
                    if (y < BattlefieldMap::WATER_LEVEL + 0.35f) continue;
                    int mdlIdx = (oakModel >= 0 && nextR() < 0.72f) ? oakModel : (pineModel >= 0 ? pineModel : oakModel);
                    float sc = 0.62f + nextR() * 0.28f;
                    float minY = models_[mdlIdx].boundsMin.y;
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), {x, y - minY * sc - 0.10f, z});
                    m = glm::rotate(m, nextR() * 2.0f * kPi, {0, 1, 0});
                    m = glm::scale(m, {sc, sc, sc});
                    bf_.envProps[mi].push_back({mdlIdx, m, glm::vec4(0.0f), 0u});
                    treesPlaced++;
                }
            }
            int maxTrees = (mid == MapId::DesertOasis) ? 40 : 68;
            for (int attempt = 0; attempt < 420 && treesPlaced < maxTrees; ++attempt) {
                float x = -66.0f + nextR() * 132.0f;
                float z = -66.0f + nextR() * 132.0f;
                if (BattlefieldMap::IsInRiverFor(mid, x, z) ||
                    BattlefieldMap::IsOnBridgeFor(mid, x, z) ||
                    BattlefieldMap::IsRoadOrPadFor(mid, x, z)) continue;
                if (mid == MapId::RiverCrossing && std::fabs(z) < 11.5f && std::fabs(x) < 28.0f) continue;
                if (mid == MapId::CoastalHarbor && std::fabs(x) < 24.0f && std::fabs(z) < 24.0f) continue;
                if (mid == MapId::ArcticFjord && std::fabs(x) < 24.0f && std::fabs(z) < 22.0f) continue;
                if (mid == MapId::DesertOasis && (x * x + z * z) < 26.0f * 26.0f) continue;
                float y = BattlefieldMap::TerrainHeightAtFor(mid, x, z);
                if (y < BattlefieldMap::WATER_LEVEL + 0.55f) continue;

                bool isPine = (mid == MapId::ArcticFjord) ? (nextR() < 0.88f) : ((y > 2.2f) || (nextR() < 0.58f));
                int mdlIdx = (isPine && pineModel >= 0) ? pineModel : (oakModel >= 0 ? oakModel : pineModel);
                float sc = isPine ? (0.62f + nextR() * 0.30f) : (0.68f + nextR() * 0.34f);
                float yaw = nextR() * 2.0f * kPi;
                float minY = models_[mdlIdx].boundsMin.y;
                glm::mat4 m = glm::translate(glm::mat4(1.0f), {x, y - minY * sc - 0.12f, z});
                m = glm::rotate(m, yaw, {0, 1, 0});
                m = glm::scale(m, {sc, sc, sc});
                bf_.envProps[mi].push_back({mdlIdx, m, glm::vec4(0.0f), 0u});
                treesPlaced++;
            }
        }

        // Place realistic waist/hull-height 3D Golden Ore crystal clusters (0.36..0.56 scale -> ~0.6-0.9m tall!)
        if (oreModel >= 0) {
            float minY = models_[oreModel].boundsMin.y;
            const glm::vec2 riverOre[4]  = {{-34.0f, -39.0f}, {-32.0f, 39.0f}, {34.0f, -39.0f}, {32.0f, 39.0f}};
            const glm::vec2 harborOre[4] = {{-44.0f, -44.0f}, {-44.0f, 44.0f}, {44.0f, -44.0f}, {44.0f, 44.0f}};
            const glm::vec2 arcticOre[4] = {{-40.0f, -45.0f}, {-40.0f, 45.0f}, {40.0f, -45.0f}, {40.0f, 45.0f}};
            const glm::vec2 desertOre[4] = {{-38.0f, -40.0f}, {-38.0f, 40.0f}, {38.0f, -40.0f}, {38.0f, 40.0f}};
            const glm::vec2* orePtr = (mid == MapId::CoastalHarbor) ? harborOre
                                    : ((mid == MapId::ArcticFjord) ? arcticOre
                                       : ((mid == MapId::DesertOasis) ? desertOre : riverOre));
            for (int oi = 0; oi < 4; ++oi) {
                const auto& oc = orePtr[oi];
                for (int k = 0; k < 10; ++k) {
                    float a = nextR() * 2.0f * kPi;
                    float r = 1.0f + nextR() * 6.5f;
                    float x = oc.x + std::cos(a) * r;
                    float z = oc.y + std::sin(a) * r;
                    float y = BattlefieldMap::TerrainHeightAtFor(mid, x, z);
                    if (y < BattlefieldMap::WATER_LEVEL + 0.25f) continue;
                    float sc = kOreMinScale + nextR() * (kOreMaxScale - kOreMinScale);
                    bf_.minOreScale = std::min(bf_.minOreScale, sc);
                    bf_.maxOreScale = std::max(bf_.maxOreScale, sc);
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), {x, y - minY * sc - 0.04f, z});
                    m = glm::rotate(m, nextR() * 2.0f * kPi, {0, 1, 0});
                    m = glm::scale(m, {sc, sc, sc});
                    bf_.envProps[mi].push_back({oreModel, m, glm::vec4(0.0f), 0u});
                }
            }
        }

        // Place realistic waist/hull-height 3D Violet Gem crystal clusters across all 4 maps!
        if (gemModel >= 0) {
            float minY = models_[gemModel].boundsMin.y;
            if (mid == MapId::CoastalHarbor) {
                for (int k = 0; k < 24; ++k) {
                    float a = (float(k) / 24.0f) * 2.0f * kPi + nextR() * 0.30f;
                    float r = (k == 0) ? 0.0f : (1.2f + nextR() * 5.2f);
                    float x = std::cos(a) * r;
                    float z = std::sin(a) * r;
                    float y = BattlefieldMap::TerrainHeightAtFor(mid, x, z);
                    if (y < BattlefieldMap::WATER_LEVEL + 0.35f) continue;
                    float sc = kGemMinScale + nextR() * (kGemMaxScale - kGemMinScale);
                    bf_.minGemScale = std::min(bf_.minGemScale, sc);
                    bf_.maxGemScale = std::max(bf_.maxGemScale, sc);
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), {x, y - minY * sc - 0.04f, z});
                    m = glm::rotate(m, nextR() * 2.0f * kPi, {0, 1, 0});
                    m = glm::scale(m, {sc, sc, sc});
                    bf_.envProps[mi].push_back({gemModel, m, glm::vec4(0.0f), INST_FLAG_GLASS});
                }
            } else if (mid == MapId::DesertOasis) {
                // Rich Central Desert Gem Basin ringing the shimmering Oasis Pool!
                for (int k = 0; k < 22; ++k) {
                    float a = (float(k) / 22.0f) * 2.0f * kPi + nextR() * 0.18f;
                    float r = 13.5f + nextR() * 3.8f;
                    float x = std::cos(a) * r;
                    float z = std::sin(a) * r;
                    float y = BattlefieldMap::TerrainHeightAtFor(mid, x, z);
                    if (y < BattlefieldMap::WATER_LEVEL + 0.30f) continue;
                    float sc = kGemMinScale + nextR() * (kGemMaxScale - kGemMinScale);
                    bf_.minGemScale = std::min(bf_.minGemScale, sc);
                    bf_.maxGemScale = std::max(bf_.maxGemScale, sc);
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), {x, y - minY * sc - 0.04f, z});
                    m = glm::rotate(m, nextR() * 2.0f * kPi, {0, 1, 0});
                    m = glm::scale(m, {sc, sc, sc});
                    bf_.envProps[mi].push_back({gemModel, m, glm::vec4(0.0f), INST_FLAG_GLASS});
                }
            } else {
                const glm::vec2 riverGems[2]  = {{-16.0f, -26.0f}, {16.0f, 26.0f}};
                const glm::vec2 arcticGems[2] = {{-25.5f,   0.0f}, {25.5f,  0.0f}};
                const glm::vec2* gPtr = (mid == MapId::ArcticFjord) ? arcticGems : riverGems;
                for (int gi = 0; gi < 2; ++gi) {
                    const auto& gc = gPtr[gi];
                    for (int k = 0; k < 12; ++k) {
                        float a = nextR() * 2.0f * kPi;
                        float r = (k == 0) ? 0.0f : (0.9f + nextR() * 4.2f);
                        float x = gc.x + std::cos(a) * r;
                        float z = gc.y + std::sin(a) * r;
                        float y = BattlefieldMap::TerrainHeightAtFor(mid, x, z);
                        if (y < BattlefieldMap::WATER_LEVEL + 0.25f) continue;
                        float sc = kGemMinScale + nextR() * (kGemMaxScale - kGemMinScale);
                        bf_.minGemScale = std::min(bf_.minGemScale, sc);
                        bf_.maxGemScale = std::max(bf_.maxGemScale, sc);
                        glm::mat4 m = glm::translate(glm::mat4(1.0f), {x, y - minY * sc - 0.04f, z});
                        m = glm::rotate(m, nextR() * 2.0f * kPi, {0, 1, 0});
                        m = glm::scale(m, {sc, sc, sc});
                        bf_.envProps[mi].push_back({gemModel, m, glm::vec4(0.0f), INST_FLAG_GLASS});
                    }
                }
            }
        }
    }
}

const AssetEntry* AssetRegistry::Find(const std::string& id) const {
    auto it = entries_.find(id);
    return (it != entries_.end()) ? &it->second : nullptr;
}

} // namespace ra2r
