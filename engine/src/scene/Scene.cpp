#include "scene/Scene.h"
#include "core/Log.h"

#include <nlohmann/json.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace ra2r {

namespace {

constexpr float kDeg2Rad = 0.017453292519943295f;

float Hash1(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return float(x & 0x00FFFFFFu) / 16777216.0f;
}

void AppendQuad(std::vector<VfxVertex>& out,
                const glm::vec3& p0, const glm::vec3& p1,
                const glm::vec3& p2, const glm::vec3& p3,
                const glm::vec2& uv0, const glm::vec2& uv1,
                const glm::vec2& uv2, const glm::vec2& uv3,
                const glm::vec4& col) {
    out.push_back({p0, uv0, col});
    out.push_back({p1, uv1, col});
    out.push_back({p2, uv2, col});
    out.push_back({p0, uv0, col});
    out.push_back({p2, uv2, col});
    out.push_back({p3, uv3, col});
}

void AppendLightningArc(std::vector<VfxVertex>& out, const glm::vec3& start, const glm::vec3& end,
                        const glm::vec3& color, float intensity, float width,
                        const glm::vec3& camPos, uint32_t seedBase) {
    const float span = glm::length(end - start);
    const int segs = (span > 24.0f) ? 26 : 18;
    const float jitterAmp = std::clamp(span * 0.065f, 1.1f, 2.8f);
    glm::vec3 prevP = start;
    for (int i = 1; i <= segs; ++i) {
        float f = float(i) / float(segs);
        glm::vec3 p = glm::mix(start, end, f);
        if (i < segs) {
            float env = std::sin(f * 3.14159265f);
            float jx = (Hash1(seedBase * 131u + i * 17u + 1u) - 0.5f) * jitterAmp * env;
            float jy = (Hash1(seedBase * 131u + i * 17u + 2u) - 0.5f) * (jitterAmp * 0.65f) * env + 0.35f * env;
            float jz = (Hash1(seedBase * 131u + i * 17u + 3u) - 0.5f) * jitterAmp * env;
            p += glm::vec3(jx, jy, jz);
        }
        glm::vec3 segDir = glm::normalize(p - prevP);
        glm::vec3 mid = (prevP + p) * 0.5f;
        glm::vec3 right = glm::normalize(glm::cross(segDir, glm::normalize(camPos - mid))) * width;
        float v0 = float(i - 1) / float(segs);
        float v1 = float(i) / float(segs);
        glm::vec4 col(color * intensity, 0.72f);
        AppendQuad(out, prevP - right, prevP + right, p + right, p - right,
                   {0, v0}, {1, v0}, {1, v1}, {0, v1}, col);

        // Emit crisp forked secondary lightning branches mid-arc!
        if ((i == segs / 3 || i == (segs * 2) / 3) && width > 0.09f) {
            glm::vec3 branchPrev = p;
            glm::vec3 mainDir = glm::normalize(end - start);
            glm::vec3 side = glm::normalize(glm::cross(mainDir, glm::vec3(0, 1, 0)) + glm::vec3(0.01f, 0.0f, 0.01f));
            float sign = (i == segs / 3) ? 1.0f : -1.0f;
            glm::vec3 bDir = glm::normalize(mainDir * 0.55f + side * (0.80f * sign) + glm::vec3(0.0f, -0.40f, 0.0f));
            float bLen = span * 0.22f;
            for (int bs = 1; bs <= 5; ++bs) {
                float bf = float(bs) / 5.0f;
                glm::vec3 bp = p + bDir * (bLen * bf) + glm::vec3(
                    (Hash1(seedBase * 193u + i * 29u + bs * 7u + 1u) - 0.5f) * 1.05f * bf,
                    (Hash1(seedBase * 193u + i * 29u + bs * 7u + 2u) - 0.5f) * 0.75f * bf,
                    (Hash1(seedBase * 193u + i * 29u + bs * 7u + 3u) - 0.5f) * 1.05f * bf);
                glm::vec3 bSegDir = glm::normalize(bp - branchPrev);
                glm::vec3 bMid = (branchPrev + bp) * 0.5f;
                glm::vec3 bRight = glm::normalize(glm::cross(bSegDir, glm::normalize(camPos - bMid))) * (width * 0.42f * (1.05f - bf * 0.65f));
                glm::vec4 bCol(color * (intensity * 0.68f * (1.0f - bf * 0.35f)), 0.65f);
                AppendQuad(out, branchPrev - bRight, branchPrev + bRight, bp + bRight, bp - bRight,
                           {0, 0}, {1, 0}, {1, 1}, {0, 1}, bCol);
                branchPrev = bp;
            }
        }
        prevP = p;
    }
}

void AppendBeamShaft(std::vector<VfxVertex>& out, const glm::vec3& start, const glm::vec3& end,
                     const glm::vec3& color, float intensity, float width, const glm::vec3& camPos) {
    glm::vec3 d = end - start;
    if (glm::length(d) < 0.05f) return;
    glm::vec3 dir = glm::normalize(d);
    glm::vec3 mid = (start + end) * 0.5f;
    glm::vec3 right = glm::normalize(glm::cross(dir, glm::normalize(camPos - mid))) * width;
    glm::vec4 col(color * intensity, 1.0f);
    AppendQuad(out, start - right, start + right, end + right, end - right,
               {0, 0}, {1, 0}, {1, 1}, {0, 1}, col);
}

void AppendRadialPuff(std::vector<VfxVertex>& out, const glm::vec3& center, float size,
                      const glm::vec3& color, float alpha, const glm::vec3& camPos) {
    glm::vec3 toCam = glm::normalize(camPos - center);
    glm::vec3 right = glm::normalize(glm::cross(glm::vec3(0, 1, 0), toCam)) * size;
    glm::vec3 up    = glm::normalize(glm::cross(toCam, right)) * size;
    AppendQuad(out, center - right - up, center + right - up, center + right + up, center - right + up,
               {0, 0}, {1, 0}, {1, 1}, {0, 1}, glm::vec4(color, -alpha));
}

} // namespace

glm::vec3 CameraState::EyePosition() const {
    float yaw = yawDeg * kDeg2Rad;
    float pitch = std::clamp(pitchDeg, 6.0f, 82.0f) * kDeg2Rad;
    float cp = std::cos(pitch);
    return target + glm::vec3(std::sin(yaw) * cp * distance,
                              std::sin(pitch) * distance,
                              std::cos(yaw) * cp * distance);
}

glm::mat4 CameraState::ViewMatrix() const {
    return glm::lookAt(EyePosition(), target, glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::mat4 CameraState::ProjMatrix(float aspect) const {
    glm::mat4 p = glm::perspective(fovDeg * kDeg2Rad, std::max(aspect, 0.1f), nearZ, farZ);
    p[1][1] *= -1.0f; // Vulkan NDC Y-down
    return p;
}

void CameraState::ScreenToRay(float sx, float sy, uint32_t width, uint32_t height,
                              glm::vec3& outOrig, glm::vec3& outDir) const {
    float aspect = float(width) / float(std::max(height, 1u));
    glm::mat4 invVP = glm::inverse(ProjMatrix(aspect) * ViewMatrix());
    float nx = (sx / float(std::max(width, 1u))) * 2.0f - 1.0f;
    float ny = (sy / float(std::max(height, 1u))) * 2.0f - 1.0f;
    glm::vec4 p0 = invVP * glm::vec4(nx, ny, 0.0f, 1.0f);
    glm::vec4 p1 = invVP * glm::vec4(nx, ny, 1.0f, 1.0f);
    glm::vec3 w0 = glm::vec3(p0) / p0.w;
    glm::vec3 w1 = glm::vec3(p1) / p1.w;
    outOrig = EyePosition();
    outDir = glm::normalize(w1 - w0);
}

bool Scene::InitBattlefield(AccelStructManager& accelMgr,
                            TextureManager& texMgr,
                            const RulesLoader& rules,
                            uint32_t todOverride) {
    battlefieldMode_ = true;
    materials_.clear();
    prevModels_.clear();
    hasPrevFrame_ = false;
    waterLevel_ = BattlefieldMap::WATER_LEVEL;
    defaultTod_ = (todOverride >= 1 && todOverride <= 4) ? todOverride : 1;

    // Dramatic classic 4K RTS camera framing the central river bridge & both frontlines!
    camera_.target   = {0.0f, 1.5f, -1.0f};
    camera_.distance = 44.0f;
    camera_.yawDeg   = -12.0f;
    camera_.pitchDeg = 36.0f;
    camera_.fovDeg   = 40.0f;

    return registry_.Init(accelMgr, texMgr, materials_, rules);
}

bool Scene::LoadAssetLabScene(const std::string& sceneJsonPath,
                              AccelStructManager& accelMgr,
                              TextureManager& texMgr,
                              uint32_t todOverride) {
    battlefieldMode_ = false;
    materials_.clear();
    labModels_.clear();
    labActors_.clear();
    labLights_.clear();
    labVfx_.clear();
    prevModels_.clear();
    hasPrevFrame_ = false;

    bool includeShowcase = true;
    nlohmann::json j;
    bool hasJson = false;

    if (!sceneJsonPath.empty() && std::filesystem::exists(sceneJsonPath)) {
        std::ifstream f(sceneJsonPath);
        if (f.is_open()) {
            try {
                f >> j;
                hasJson = true;
                RA2R_INFO("Loaded Asset Lab scene JSON: %s", sceneJsonPath.c_str());
            } catch (const std::exception& e) {
                RA2R_ERROR("JSON parse error in %s: %s", sceneJsonPath.c_str(), e.what());
            }
        }
    }

    if (hasJson) {
        if (j.contains("include_procedural_showcase"))
            includeShowcase = j["include_procedural_showcase"].get<bool>();
        if (j.contains("terrain")) {
            labHasTerrain_ = j["terrain"].value("enabled", true);
            waterLevel_    = j["terrain"].value("water_level", -0.35f);
        }
        if (j.contains("time_of_day")) defaultTod_ = j["time_of_day"].get<uint32_t>();
        if (j.contains("camera")) {
            const auto& jc = j["camera"];
            if (jc.contains("target") && jc["target"].size() == 3)
                camera_.target = {jc["target"][0], jc["target"][1], jc["target"][2]};
            camera_.distance = jc.value("distance", 24.5f);
            camera_.yawDeg   = jc.value("yaw_deg", 18.0f);
            camera_.pitchDeg = jc.value("pitch_deg", 17.5f);
            camera_.fovDeg   = jc.value("fov_deg", 42.0f);
        }
    }
    if (todOverride >= 1 && todOverride <= 4) defaultTod_ = todOverride;

    ProceduralShowcaseAssets proc = ProceduralAssets::BuildShowcase(accelMgr, texMgr, materials_, waterLevel_);
    labTerrainMesh_ = proc.terrainMesh;
    labTerrainMat_  = proc.terrainMat;
    labWaterMesh_   = proc.waterMesh;
    labWaterMat_    = proc.waterMat;

    if (includeShowcase) {
        int idxTank    = static_cast<int>(labModels_.size()); labModels_.push_back(std::move(proc.tankModel));
        int idxTesla   = static_cast<int>(labModels_.size()); labModels_.push_back(std::move(proc.teslaModel));
        int idxPrism   = static_cast<int>(labModels_.size()); labModels_.push_back(std::move(proc.prismModel));
        int idxGallery = static_cast<int>(labModels_.size()); labModels_.push_back(std::move(proc.pbrGalleryModel));

        labActors_.push_back({"Soviet_Rhino_Hero",   idxTank,    {-4.8f, 0,  3.2f}, {0,  28, 0}, {1,1,1}, {0.82f, 0.08f, 0.07f, 1.0f},  0.55f, true});
        labActors_.push_back({"Allied_Grizzly_Hero", idxTank,    { 5.8f, 0,  3.6f}, {0, -34, 0}, {1,1,1}, {0.08f, 0.34f, 0.88f, 1.0f}, -0.42f, true});
        labActors_.push_back({"Soviet_Tesla_Coil",   idxTesla,   {-8.2f, 0, -4.6f}, {0,   0, 0}, {1,1,1}, {0.85f, 0.09f, 0.08f, 1.0f},  0.0f,  true});
        labActors_.push_back({"Allied_Prism_Tower",  idxPrism,   { 8.4f, 0, -4.4f}, {0,   0, 0}, {1,1,1}, {0.10f, 0.42f, 0.92f, 1.0f},  0.0f,  true});
        labActors_.push_back({"PBR_Gallery",         idxGallery, { 0.0f, 0, -2.5f}, {0,   0, 0}, {1,1,1}, {0.90f, 0.65f, 0.10f, 1.0f},  0.0f,  true});

        float yT = ProceduralAssets::EvalTerrainHeight(-8.2f, -4.6f);
        float yP = ProceduralAssets::EvalTerrainHeight( 8.4f, -4.4f);
        float yK = ProceduralAssets::EvalTerrainHeight(-4.8f,  3.2f);
        labLights_.push_back({{-8.2f, yT + 7.5f, -4.6f}, {0.22f, 0.78f, 1.0f}, 42.0f, 34.0f, 0.85f, 6.0f});
        labLights_.push_back({{ 8.4f, yP + 7.5f, -4.4f}, {1.00f, 0.86f, 0.48f}, 38.0f, 34.0f, 0.75f, 3.0f});
        labLights_.push_back({{-2.2f, yK + 2.8f,  0.2f}, {1.00f, 0.42f, 0.12f}, 24.0f, 22.0f, 0.55f, 8.5f});

        labVfx_.push_back({"tesla_arc",  {-8.2f, yT + 7.35f, -4.6f}, {-4.8f, yK + 2.15f,  3.2f}, {0.25f, 0.80f, 1.0f}, 7.5f, 0.24f});
        labVfx_.push_back({"prism_beam", { 8.4f, yP + 7.35f, -4.4f}, { 0.0f, yK + 2.15f, -2.5f}, {1.00f, 0.88f, 0.46f}, 6.5f, 0.20f});
        labVfx_.push_back({"smoke",      {-2.2f, yK + 1.2f,   0.2f}, {-2.2f, yK + 5.6f,   0.2f}, {1.00f, 0.48f, 0.14f}, 3.5f, 1.35f});
    }

    if (hasJson && j.contains("assets") && j["assets"].is_array()) {
        for (const auto& ja : j["assets"]) {
            std::string glbPath = ja.value("glb", "");
            if (glbPath.empty()) continue;
            LoadedModel lm;
            if (AssetLoader::LoadGLTF(glbPath, accelMgr, texMgr, materials_, lm)) {
                int mIdx = static_cast<int>(labModels_.size());
                labModels_.push_back(std::move(lm));
                SceneActor a;
                a.name = ja.value("name", labModels_[mIdx].name);
                a.modelIndex = mIdx;
                if (ja.contains("position") && ja["position"].size() == 3)
                    a.position = {ja["position"][0], ja["position"][1], ja["position"][2]};
                if (ja.contains("rotation_deg") && ja["rotation_deg"].size() == 3)
                    a.rotationDeg = {ja["rotation_deg"][0], ja["rotation_deg"][1], ja["rotation_deg"][2]};
                if (ja.contains("scale")) {
                    if (ja["scale"].is_array() && ja["scale"].size() == 3)
                        a.scale = {ja["scale"][0], ja["scale"][1], ja["scale"][2]};
                    else if (ja["scale"].is_number()) { float s = ja["scale"].get<float>(); a.scale = {s,s,s}; }
                }
                if (ja.contains("team_color") && ja["team_color"].size() >= 3)
                    a.teamColor = {ja["team_color"][0], ja["team_color"][1], ja["team_color"][2],
                                   ja["team_color"].size() >= 4 ? ja["team_color"][3].get<float>() : 1.0f};
                a.turretSpinSpeed = ja.value("turret_spin", 0.0f);
                a.snapToTerrain   = ja.value("snap_to_terrain", true);
                labActors_.push_back(a);
            }
        }
    }
    return true;
}

void Scene::SaveCameraBookmark(int slot) {
    bookmarks_.Save(slot, camera_.target, camera_.distance, camera_.yawDeg, camera_.pitchDeg);
}

bool Scene::JumpCameraBookmark(int slot) {
    if (!bookmarks_.Recall(slot, camera_.target, camera_.distance, camera_.yawDeg, camera_.pitchDeg)) return false;
    ResetTemporalHistory();
    return true;
}

bool Scene::HasCameraBookmark(int slot) const {
    return bookmarks_.Has(slot);
}

void Scene::PopulateFrameUBO(float timeSec, uint32_t frameIdx, uint32_t width, uint32_t height,
                             bool rtxEnabled, bool splitScreenEnabled, float splitScreenX,
                             uint32_t todPreset, uint32_t activeLightCount, float stormWetness) {
    float aspect = float(width) / float(std::max(height, 1u));
    glm::mat4 view = camera_.ViewMatrix();
    glm::mat4 proj = camera_.ProjMatrix(aspect);
    glm::mat4 vp   = proj * view;
    if (!hasPrevFrame_) prevViewProj_ = vp;

    glm::vec3 sunDir, sunCol, zenithCol, horizonCol, groundTint;
    float sunInt, exposure, fogDensity, ambInt, sunAngleRad;

    switch (todPreset) {
        case 2: // Golden Dusk
            sunDir      = glm::normalize(glm::vec3(-0.72f, 0.30f, 0.62f));
            sunCol      = {1.00f, 0.64f, 0.36f};
            sunInt      = 4.6f;
            zenithCol   = {0.09f, 0.17f, 0.38f};
            horizonCol  = {0.82f, 0.45f, 0.26f};
            groundTint  = {0.26f, 0.18f, 0.12f};
            ambInt      = 0.62f;
            exposure    = 1.15f;
            fogDensity  = 0.0036f;
            sunAngleRad = 0.032f;
            break;
        case 3: // Overcast Storm
            sunDir      = glm::normalize(glm::vec3(0.42f, 0.65f, 0.62f));
            sunCol      = {0.72f, 0.80f, 0.92f};
            sunInt      = 2.6f;
            zenithCol   = {0.14f, 0.18f, 0.24f};
            horizonCol  = {0.34f, 0.39f, 0.46f};
            groundTint  = {0.15f, 0.16f, 0.17f};
            ambInt      = 0.85f;
            exposure    = 1.22f;
            fogDensity  = 0.0052f;
            sunAngleRad = 0.095f;
            break;
        case 4: // Moonlit Night
            sunDir      = glm::normalize(glm::vec3(-0.52f, 0.56f, 0.64f));
            sunCol      = {0.42f, 0.58f, 0.95f};
            sunInt      = 1.05f;
            zenithCol   = {0.012f, 0.024f, 0.068f};
            horizonCol  = {0.045f, 0.075f, 0.155f};
            groundTint  = {0.028f, 0.038f, 0.065f};
            ambInt      = 0.34f;
            exposure    = 1.38f;
            fogDensity  = 0.0038f;
            sunAngleRad = 0.025f;
            break;
        case 1:
        default: // Midday Crisp (Look D2 balanced sunlight)
            sunDir      = glm::normalize(glm::vec3(-0.56f, 0.62f, 0.54f));
            sunCol      = {1.00f, 0.95f, 0.87f};
            sunInt      = 4.6f;
            zenithCol   = {0.10f, 0.28f, 0.68f};
            horizonCol  = {0.58f, 0.74f, 0.92f};
            groundTint  = {0.22f, 0.21f, 0.17f};
            ambInt      = 0.74f;
            exposure    = 1.05f;
            fogDensity  = 0.0022f;
            sunAngleRad = 0.026f;
            break;
    }

    // Apply Multi-Biome Sky / Sun / Bounce Atmosphere Tuning (Arctic Snow, Desert Basin, Urban Twilight!)
    if (battlefieldMode_) {
        if (biome_ == BiomePreset::ArcticSnow) {
            sunCol     = glm::mix(sunCol, glm::vec3(0.86f, 0.94f, 1.00f), 0.65f);
            zenithCol  = glm::mix(zenithCol, glm::vec3(0.08f, 0.22f, 0.56f), 0.60f);
            horizonCol = glm::mix(horizonCol, glm::vec3(0.70f, 0.82f, 0.96f), 0.65f);
            groundTint = {0.42f, 0.48f, 0.56f};
            exposure  *= 0.90f; // prevent bright snowfields from blowing out highlights!
            fogDensity = std::max(fogDensity, 0.0028f);
        } else if (biome_ == BiomePreset::DesertBasin) {
            sunCol     = glm::mix(sunCol, glm::vec3(1.00f, 0.86f, 0.64f), 0.65f);
            sunInt    *= 1.08f;
            zenithCol  = glm::mix(zenithCol, glm::vec3(0.12f, 0.34f, 0.66f), 0.55f);
            horizonCol = glm::mix(horizonCol, glm::vec3(0.88f, 0.72f, 0.50f), 0.65f);
            groundTint = {0.36f, 0.28f, 0.16f};
            fogDensity = std::max(fogDensity, 0.0030f);
        } else if (biome_ == BiomePreset::UrbanTwilight) {
            sunDir     = glm::normalize(glm::vec3(-0.74f, 0.28f, 0.60f));
            sunCol     = glm::mix(sunCol, glm::vec3(0.96f, 0.62f, 0.42f), 0.70f);
            sunInt    *= 0.85f;
            zenithCol  = {0.045f, 0.085f, 0.22f};
            horizonCol = {0.58f, 0.36f, 0.28f};
            groundTint = {0.14f, 0.15f, 0.18f};
            exposure  *= 1.12f;
            fogDensity = std::max(fogDensity, 0.0034f);
        }
    }

    frameUBO_.view         = view;
    frameUBO_.proj         = proj;
    frameUBO_.viewProj     = vp;
    frameUBO_.invView      = glm::inverse(view);
    frameUBO_.invProj      = glm::inverse(proj);
    frameUBO_.invViewProj  = glm::inverse(vp);
    frameUBO_.prevViewProj = prevViewProj_;
    frameUBO_.cameraPosTime     = glm::vec4(camera_.EyePosition(), timeSec);
    frameUBO_.sunDirAngle       = glm::vec4(sunDir, sunAngleRad);
    frameUBO_.sunColorIntensity = glm::vec4(sunCol, sunInt);
    frameUBO_.skyZenithExposure = glm::vec4(zenithCol, exposure);
    frameUBO_.skyHorizonFog     = glm::vec4(horizonCol, fogDensity);
    frameUBO_.groundAmbient     = glm::vec4(groundTint, ambInt);
    frameUBO_.rtParams          = glm::vec4((rtxEnabled && rtSettings_.rtxMaster) ? 1.0f : 0.0f,
                                            splitScreenEnabled ? 1.0f : 0.0f,
                                            splitScreenX,
                                            static_cast<float>(frameIdx));
    float shadowRays = rtSettings_.softShadows ? ((rtSettings_.preset == 0) ? 2.0f : 1.0f) : 0.0f;
    float reflRays   = rtSettings_.specularReflections ? ((rtSettings_.preset == 0) ? 2.0f : 1.0f) : 0.0f;
    float giMult     = rtSettings_.rtgiBounce ? ((rtSettings_.preset == 0) ? 1.05f : 0.75f) : 0.0f;
    frameUBO_.rtQuality         = glm::vec4(shadowRays, reflRays, 10.0f, giMult);
    frameUBO_.waterParams       = glm::vec4(waterLevel_, 1.0f, 0.92f, 1.30f);
    frameUBO_.resolutionParams  = glm::vec4(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
    frameUBO_.lookParams        = glm::vec4(1.06f, 1.08f, 0.28f, rtSettings_.bloom ? 0.24f : 0.0f);
    uint32_t effFrameIdx = forceResetHistory_ ? 0u : frameIdx;
    forceResetHistory_ = false;
    frameUBO_.counts            = glm::uvec4(activeLightCount,
                                             static_cast<uint32_t>(gpuInstances_.size()),
                                             effFrameIdx,
                                             todPreset);

    if (battlefieldMode_) {
        const auto& bf = registry_.Battlefield();
        float effWet = std::clamp(std::max(stormWetness, (todPreset == 3u) ? 0.85f : 0.0f), 0.0f, 1.0f);
        uint32_t wetBits = 0u;
        std::memcpy(&wetBits, &effWet, sizeof(uint32_t));
        frameUBO_.terrainTexIds = {bf.splatDecalTex, static_cast<uint32_t>(activeMap_), wetBits, 0u};
        frameUBO_.terrainBounds = {-BattlefieldMap::HALF_SIZE, -BattlefieldMap::HALF_SIZE,
                                   1.0f / BattlefieldMap::WORLD_SIZE, 1.0f / BattlefieldMap::WORLD_SIZE};
        for (int i = 0; i < 7; ++i) frameUBO_.terrainLayers[i] = bf.terrainLayers[i];
        int bi = std::clamp(static_cast<int>(biome_), 0, 3);
        frameUBO_.terrainLayers[0] = bf.biomeGroundLayers[bi][0];
        frameUBO_.terrainLayers[1] = bf.biomeGroundLayers[bi][1];
    } else {
        frameUBO_.terrainTexIds = {TextureManager::TEX_BLACK, 0u, 0u, 0u};
        frameUBO_.terrainBounds = {-75.0f, -75.0f, 1.0f / 150.0f, 1.0f / 150.0f};
        for (int i = 0; i < 7; ++i) {
            frameUBO_.terrainLayers[i] = {TextureManager::TEX_WHITE, TextureManager::TEX_NORMAL, TextureManager::TEX_ORM, 0u};
        }
    }

    prevViewProj_ = vp;
    hasPrevFrame_ = true;
}

void Scene::BuildVfxGeometry(float timeSec, const glm::vec3& camPos,
                             const std::vector<SceneVfxEmitter>& emitters) {
    vfxVertices_.clear();
    for (size_t ei = 0; ei < emitters.size(); ++ei) {
        const auto& em = emitters[ei];
        if (em.type == "tesla_arc") {
            uint32_t tBucket = static_cast<uint32_t>(timeSec * 16.0f) + static_cast<uint32_t>(ei * 97);
            AppendLightningArc(vfxVertices_, em.start, em.end, em.color, em.intensity, em.width, camPos, tBucket);
        } else if (em.type == "prism_beam") {
            float pulse = 0.85f + 0.25f * std::sin(timeSec * 9.0f);
            AppendBeamShaft(vfxVertices_, em.start, em.end, em.color, em.intensity * pulse, em.width, camPos);
        } else if (em.type == "smoke") {
            for (int i = 0; i < 8; ++i) {
                float phase = std::fmod(timeSec * 0.35f + float(i) / 8.0f, 1.0f);
                glm::vec3 p = glm::mix(em.start, em.end, phase);
                p.x += std::sin(phase * 6.0f + i) * 0.4f * phase;
                p.z += std::cos(phase * 5.0f + i) * 0.4f * phase;
                float sz = em.width * (0.45f + 1.15f * phase);
                glm::vec3 c = (phase < 0.35f)
                    ? glm::mix(em.color * em.intensity, glm::vec3(0.45f, 0.16f, 0.05f), phase / 0.35f)
                    : glm::mix(glm::vec3(0.22f, 0.14f, 0.10f), glm::vec3(0.05f, 0.05f, 0.06f), (phase - 0.35f) / 0.65f);
                AppendRadialPuff(vfxVertices_, p, sz, c, std::sin(phase * 3.14159f) * 0.60f, camPos);
            }
        }
    }
}

void Scene::UpdateAssetLab(float timeSec, uint32_t frameIdx, uint32_t width, uint32_t height,
                           bool rtxEnabled, bool splitScreenEnabled, float splitScreenX,
                           uint32_t todPreset, const AccelStructManager& accelMgr) {
    std::vector<GpuInstance> newInstances;
    tlasInstances_.clear();
    opaqueDraws_.clear();
    waterDraws_.clear();

    auto pushInst = [&](uint32_t meshIdx, uint32_t matIdx, uint32_t flags, uint32_t objId,
                        const glm::vec4& teamCol, const glm::mat4& model, bool isWater) {
        uint32_t idx = static_cast<uint32_t>(newInstances.size());
        const auto& gm = accelMgr.GetMesh(meshIdx);
        GpuInstance gi{};
        gi.vertexAddr  = gm.vertexBuffer.deviceAddress;
        gi.indexAddr   = gm.indexBuffer.deviceAddress;
        gi.materialIdx = matIdx;
        gi.flags       = flags;
        gi.objectId    = objId;
        gi.clipWorldY  = -1000.0f;
        gi.teamColor   = teamCol;
        gi.model       = model;
        gi.prevModel   = (hasPrevFrame_ && idx < prevModels_.size()) ? prevModels_[idx] : model;
        newInstances.push_back(gi);

        if (isWater) {
            waterDraws_.push_back({meshIdx, idx, true});
        } else {
            opaqueDraws_.push_back({meshIdx, idx, false});
            if (gm.blas) tlasInstances_.push_back({meshIdx, idx, model, 0xFF, (flags & INST_FLAG_DOUBLE_SIDED) != 0});
        }
    };

    if (labHasTerrain_) {
        pushInst(labTerrainMesh_, labTerrainMat_, INST_FLAG_TERRAIN | INST_FLAG_CAST_SHADOW, 0, glm::vec4(0), glm::mat4(1), false);
        pushInst(labWaterMesh_, labWaterMat_, INST_FLAG_WATER, 1, glm::vec4(0), glm::mat4(1), true);
    }

    uint32_t objId = 10;
    for (const auto& actor : labActors_) {
        if (actor.modelIndex < 0 || actor.modelIndex >= static_cast<int>(labModels_.size())) continue;
        const auto& model = labModels_[actor.modelIndex];
        glm::vec3 basePos = actor.position;
        if (actor.snapToTerrain && labHasTerrain_) basePos.y += ProceduralAssets::EvalTerrainHeight(basePos.x, basePos.z);

        glm::mat4 rootW = glm::translate(glm::mat4(1.0f), basePos);
        rootW = glm::rotate(rootW, actor.rotationDeg.y * kDeg2Rad, {0,1,0});
        rootW = glm::rotate(rootW, actor.rotationDeg.x * kDeg2Rad, {1,0,0});
        rootW = glm::rotate(rootW, actor.rotationDeg.z * kDeg2Rad, {0,0,1});
        rootW = glm::scale(rootW, actor.scale);

        std::vector<glm::mat4> nodeW(model.nodes.size(), glm::mat4(1));
        std::vector<bool> done(model.nodes.size(), false);
        auto eval = [&](auto&& self, size_t ni) -> glm::mat4 {
            if (done[ni]) return nodeW[ni];
            const auto& n = model.nodes[ni];
            glm::mat4 loc = n.hasMatrix ? n.localMatrix
                : (glm::translate(glm::mat4(1), n.translation) * glm::toMat4(n.rotation) * glm::scale(glm::mat4(1), n.scale));
            if (actor.turretSpinSpeed != 0.0f) {
                std::string u = n.name;
                std::transform(u.begin(), u.end(), u.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                if (u.find("TURRET") != std::string::npos) loc = loc * glm::rotate(glm::mat4(1), std::sin(timeSec * actor.turretSpinSpeed) * 0.45f, {0,1,0});
                else if (u.find("BARREL") != std::string::npos) loc = loc * glm::rotate(glm::mat4(1), -0.08f + 0.06f * std::sin(timeSec * 0.8f), {1,0,0});
            }
            glm::mat4 pM = (n.parentIndex >= 0 && n.parentIndex < static_cast<int>(model.nodes.size()))
                ? self(self, static_cast<size_t>(n.parentIndex)) : rootW;
            nodeW[ni] = pM * loc;
            done[ni] = true;
            return nodeW[ni];
        };

        for (size_t ni = 0; ni < model.nodes.size(); ++ni) {
            glm::mat4 wm = eval(eval, ni);
            for (const auto& pr : model.nodes[ni].primitives) {
                pushInst(pr.meshIndex, pr.materialIndex, pr.flags, objId, actor.teamColor, wm, false);
            }
        }
        objId++;
    }

    gpuInstances_ = std::move(newInstances);
    prevModels_.resize(gpuInstances_.size());
    for (size_t i = 0; i < gpuInstances_.size(); ++i) prevModels_[i] = gpuInstances_[i].model;

    gpuLights_.clear();
    for (const auto& ld : labLights_) {
        float pulse = (ld.pulseSpeed > 0.01f) ? (0.82f + 0.28f * std::sin(timeSec * ld.pulseSpeed)) : 1.0f;
        gpuLights_.push_back({glm::vec4(ld.position, ld.radius), glm::vec4(ld.color, ld.intensity * pulse), glm::vec4(ld.sourceRadius, 1, 0, 0)});
    }
    if (gpuLights_.empty()) gpuLights_.push_back({});

    BuildVfxGeometry(timeSec, camera_.EyePosition(), labVfx_);
    PopulateFrameUBO(timeSec, frameIdx, width, height, rtxEnabled, splitScreenEnabled, splitScreenX,
                     todPreset, static_cast<uint32_t>(labLights_.size()));
}

void Scene::SyncFromSimulation(const Simulation& sim,
                               float timeSec, uint32_t frameIdx, uint32_t width, uint32_t height,
                               bool rtxEnabled, bool splitScreenEnabled, float splitScreenX,
                               uint32_t todPreset,
                               const AccelStructManager& accelMgr,
                               TextureManager& texMgr) {
    // Upload updated 512x512 Terrain Splat & Persistent Decal map (track ruts + scorch craters) when dirty!
    const auto& bf = registry_.Battlefield();
    if (const_cast<BattlefieldMap&>(sim.Map()).ConsumeSplatDirty()) {
        texMgr.UpdateTextureRGBA8(bf.splatDecalTex, BattlefieldMap::SPLAT_RES, BattlefieldMap::SPLAT_RES,
                                  sim.Map().SplatPixels().data());
    }

    std::vector<GpuInstance> newInstances;
    tlasInstances_.clear();
    opaqueDraws_.clear();
    waterDraws_.clear();

    auto pushInst = [&](uint32_t meshIdx, uint32_t matIdx, uint32_t flags, uint32_t objId,
                        float clipWorldY, const glm::vec4& teamCol, const glm::mat4& model, bool isWater) {
        uint32_t idx = static_cast<uint32_t>(newInstances.size());
        const auto& gm = accelMgr.GetMesh(meshIdx);
        GpuInstance gi{};
        gi.vertexAddr  = gm.vertexBuffer.deviceAddress;
        gi.indexAddr   = gm.indexBuffer.deviceAddress;
        gi.materialIdx = matIdx;
        gi.flags       = flags;
        gi.objectId    = objId;
        gi.clipWorldY  = clipWorldY;
        gi.teamColor   = teamCol;
        gi.model       = model;
        gi.prevModel   = (hasPrevFrame_ && idx < prevModels_.size()) ? prevModels_[idx] : model;
        newInstances.push_back(gi);

        if (isWater) {
            waterDraws_.push_back({meshIdx, idx, true});
        } else {
            opaqueDraws_.push_back({meshIdx, idx, false});
            if (gm.blas) tlasInstances_.push_back({meshIdx, idx, model, 0xFF, (flags & INST_FLAG_DOUBLE_SIDED) != 0});
        }
    };

    // 1. Displaced 256x256 Terrain (Active Map: RiverCrossing/CoastalHarbor/ArcticFjord), 128x128 RT Water, Piers & Props!
    MapId curMap = sim.Map().ActiveMap();
    if (curMap != activeMap_) {
        activeMap_ = curMap;
        ResetTemporalHistory();
    }
    int mi = std::clamp(static_cast<int>(curMap), 0, 3);

    pushInst(bf.terrainMesh[mi], bf.terrainMat, INST_FLAG_TERRAIN | INST_FLAG_CAST_SHADOW, 0, -1000.0f, glm::vec4(0), glm::mat4(1), false);
    pushInst(bf.waterMesh,       bf.waterMat,   INST_FLAG_WATER,                           1, -1000.0f, glm::vec4(0), glm::mat4(1), true);
    if (curMap == MapId::CoastalHarbor && bf.harborBridgePierMesh != 0) {
        pushInst(bf.harborBridgePierMesh, bf.bridgeMat, INST_FLAG_CAST_SHADOW, 2, -1000.0f, glm::vec4(0), glm::mat4(1), false);
    } else if (curMap == MapId::ArcticFjord && bf.fjordBridgePierMesh != 0) {
        pushInst(bf.fjordBridgePierMesh, bf.bridgeMat, INST_FLAG_CAST_SHADOW, 2, -1000.0f, glm::vec4(0), glm::mat4(1), false);
    } else if (!bf.hasRealBridgeProp) {
        pushInst(bf.bridgeMesh,     bf.bridgeMat,     INST_FLAG_CAST_SHADOW,   2, -1000.0f, glm::vec4(0), glm::mat4(1), false);
        pushInst(bf.bridgeRailMesh, bf.bridgeRailMat, INST_FLAG_CAST_SHADOW,   3, -1000.0f, glm::vec4(0), glm::mat4(1), false);
    }

    uint32_t propObjId = 5000;
    for (const auto& ep : bf.envProps[mi]) {
        const LoadedModel* pm = registry_.GetModel(ep.modelIndex);
        if (!pm) continue;
        if (ep.isBridge && sim.IsBridgeDestroyed()) {
            // Render dramatic blasted open bridge gap: two broken canted dark girder stubs plunging into the water!
            glm::vec3 origPos(ep.transform[3][0], 0.0f, ep.transform[3][2]);
            const float sides[2] = {-1.0f, 1.0f};
            for (int si = 0; si < 2; ++si) {
                float sgn = sides[si];
                glm::mat4 stub = glm::translate(glm::mat4(1.0f), {origPos.x + sgn * 10.5f, -0.45f, origPos.z});
                stub = glm::rotate(stub, sgn * 0.34f, {0.0f, 0.0f, 1.0f}); // pitched down into river/bay!
                stub = glm::scale(stub, {0.34f, 0.92f, 1.0f});
                glm::mat4 localM = glm::translate(glm::mat4(1.0f), {-origPos.x, 0.0f, -origPos.z}) * ep.transform;
                glm::mat4 baseM = stub * localM;
                for (const auto& node : pm->nodes) {
                    glm::mat4 wm = baseM * (node.hasMatrix ? node.localMatrix
                        : (glm::translate(glm::mat4(1.0f), node.translation) * glm::toMat4(node.rotation) * glm::scale(glm::mat4(1.0f), node.scale)));
                    for (const auto& pr : node.primitives) {
                        pushInst(pr.meshIndex, pr.materialIndex, pr.flags | ep.extraFlags, propObjId + si, -1000.0f, {0.15f, 0.14f, 0.14f, 0.7f}, wm, false);
                    }
                }
            }
            propObjId += 2;
            continue;
        }
        for (const auto& node : pm->nodes) {
            glm::mat4 wm = ep.transform * (node.hasMatrix ? node.localMatrix
                : (glm::translate(glm::mat4(1.0f), node.translation) * glm::toMat4(node.rotation) * glm::scale(glm::mat4(1.0f), node.scale)));
            for (const auto& pr : node.primitives) {
                pushInst(pr.meshIndex, pr.materialIndex, pr.flags | ep.extraFlags, propObjId, -1000.0f, ep.tint, wm, false);
            }
        }
        propObjId++;
    }

    // 2. Live Simulation Entities with Full Articulation + Damage States + Construction Clip-Plane!
    gpuLights_.clear();
    vfxVertices_.clear();
    glm::vec3 camPos = camera_.EyePosition();

    // 1b. Gleaming 3D Battlefield Bonus Crates (beveled wood + steel bands + golden/cyan beacon glint!)
    if (bf.crateWoodMesh != 0 && bf.crateBandMesh != 0) {
        uint32_t crateObjId = 8000;
        for (const auto& cr : sim.Crates()) {
            if (cr.collected) continue;
            glm::mat4 cm = glm::translate(glm::mat4(1.0f), cr.pos);
            cm = glm::rotate(cm, cr.yawRad, {0, 1, 0});
            pushInst(bf.crateWoodMesh, bf.crateWoodMat, INST_FLAG_CAST_SHADOW, crateObjId,     -1000.0f, glm::vec4(0), cm, false);
            pushInst(bf.crateBandMesh, bf.crateBandMat, INST_FLAG_CAST_SHADOW, crateObjId + 1, -1000.0f, glm::vec4(0), cm, false);
            crateObjId += 2;
            float glint = 0.70f + 0.30f * std::sin(timeSec * 5.2f + float(cr.id) * 1.7f);
            bool isBlue = (cr.kind == CrateKind::RepairSquad || cr.kind == CrateKind::FirepowerSpeed);
            glm::vec3 bCol = isBlue ? glm::vec3(0.35f, 1.85f, 2.8f) : glm::vec3(2.8f, 2.05f, 0.45f);
            AppendRadialPuff(vfxVertices_, cr.pos + glm::vec3(0.0f, 1.55f, 0.0f), 0.75f * glint, bCol, 0.52f * glint, camPos);
            AppendBeamShaft(vfxVertices_, cr.pos + glm::vec3(0.0f, 1.35f, 0.0f), cr.pos + glm::vec3(0.0f, 3.2f, 0.0f),
                            isBlue ? glm::vec3(0.32f, 0.85f, 1.0f) : glm::vec3(1.0f, 0.84f, 0.28f), 2.4f * glint, 0.14f, camPos);
            if (gpuLights_.size() < 26) {
                gpuLights_.push_back({{cr.pos.x, cr.pos.y + 1.6f, cr.pos.z, 10.0f},
                                      {isBlue ? 0.30f : 1.0f, isBlue ? 0.82f : 0.78f, isBlue ? 1.0f : 0.22f, 8.5f * glint},
                                      {0.35f, 1.0f, 0.0f, 0.0f}});
            }
        }
    }

    // 1c. Capturable Neutral Tech Oil Pads / Derricks (auto-uses real tech_oil_derrick.glb when locked Gold!)
    if (bf.techPadBaseMesh != 0 || bf.techOilDerrickModelIdx >= 0) {
        uint32_t tpObjId = 8200;
        const LoadedModel* realDerrick = registry_.GetModel(bf.techOilDerrickModelIdx);
        for (const auto& tp : sim.TechPads()) {
            glm::vec4 teamCol = (tp.owner == Faction::Allies)
                ? glm::vec4(0.14f, 0.56f, 1.0f, 1.0f)
                : ((tp.owner == Faction::Soviet)
                    ? glm::vec4(0.98f, 0.14f, 0.12f, 1.0f)
                    : glm::vec4(1.0f, 0.74f, 0.16f, 1.0f));
            glm::vec3 beamCol(teamCol.r, teamCol.g, teamCol.b);
            glm::mat4 tm = glm::translate(glm::mat4(1.0f), tp.pos);
            if (realDerrick) {
                for (const auto& node : realDerrick->nodes) {
                    glm::mat4 wm = tm * (node.hasMatrix ? node.localMatrix
                        : (glm::translate(glm::mat4(1.0f), node.translation) * glm::toMat4(node.rotation) * glm::scale(glm::mat4(1.0f), node.scale)));
                    for (const auto& pr : node.primitives) {
                        pushInst(pr.meshIndex, pr.materialIndex, pr.flags, tpObjId++, -1000.0f, teamCol, wm, false);
                    }
                }
            } else {
                pushInst(bf.techPadBaseMesh,  bf.techPadBaseMat,  INST_FLAG_CAST_SHADOW, tpObjId++, -1000.0f, glm::vec4(0), tm, false);
                pushInst(bf.techPadTowerMesh, bf.techPadTowerMat, INST_FLAG_CAST_SHADOW, tpObjId++, -1000.0f, glm::vec4(0), tm, false);
                float bob = 0.12f * std::sin(timeSec * 3.8f + float(tp.id));
                glm::mat4 bm = glm::translate(tm, {0.0f, bob, 0.0f}) * glm::rotate(glm::mat4(1.0f), timeSec * 1.4f, {0, 1, 0});
                pushInst(bf.techPadBeaconMesh, bf.techPadBeaconMat, INST_FLAG_CAST_SHADOW, tpObjId++, -1000.0f, teamCol, bm, false);
            }
            float pulse = 0.76f + 0.24f * std::sin(timeSec * (tp.captureProgress > 0.01f ? 11.0f : 4.2f) + float(tp.id));
            float crownH = realDerrick ? (realDerrick->boundsMax.y + 0.45f) : 5.65f;
            glm::vec3 crownPos = tp.pos + glm::vec3(0.0f, crownH, 0.0f);
            AppendRadialPuff(vfxVertices_, crownPos, 1.05f * pulse, beamCol * 2.6f, 0.62f * pulse, camPos);
            AppendBeamShaft(vfxVertices_, crownPos, crownPos + glm::vec3(0.0f, 4.4f, 0.0f), beamCol, 2.8f * pulse, 0.20f, camPos);
            if (gpuLights_.size() < 28) {
                gpuLights_.push_back({{crownPos.x, crownPos.y + 0.5f, crownPos.z, 15.0f},
                                      {beamCol.r, beamCol.g, beamCol.b, 12.0f * pulse},
                                      {0.45f, 1.0f, 0.0f, 0.0f}});
            }
        }
    }

    // Persistent blasted-bridge smoke, embers & river water splash plumes when bridge is destroyed!
    if (sim.IsBridgeDestroyed()) {
        const glm::vec3 smokePts[2] = {{-7.2f, 0.8f, 0.0f}, {7.2f, 0.8f, 0.0f}};
        for (int si = 0; si < 2; ++si) {
            for (int k = 0; k < 5; ++k) {
                float ph = std::fmod(timeSec * 0.42f + float(k) / 5.0f + float(si) * 0.37f, 1.0f);
                glm::vec3 sp = smokePts[si] + glm::vec3(std::sin(ph * 4.5f + k) * 0.6f, 0.2f + ph * 6.5f, std::cos(ph * 4.0f + k) * 0.6f);
                glm::vec3 col = (ph < 0.22f) ? glm::vec3(1.8f, 0.55f, 0.12f) : glm::vec3(0.04f, 0.04f, 0.045f);
                AppendRadialPuff(vfxVertices_, sp, 0.75f + ph * 1.45f, col, std::sin(ph * 3.14159f) * 0.72f, camPos);
            }
        }
        // White-cyan river water foam & splash plumes across the collapsed gap!
        for (int k = 0; k < 6; ++k) {
            float ph = std::fmod(timeSec * 0.65f + float(k) / 6.0f, 1.0f);
            float sx = -4.5f + float(k) * 1.8f;
            float sz = std::sin(float(k) * 1.9f) * 2.4f;
            glm::vec3 wp(sx, 0.1f + std::sin(ph * 3.14159f) * 3.2f, sz);
            AppendRadialPuff(vfxVertices_, wp, 0.95f + ph * 0.9f, glm::vec3(0.65f, 0.85f, 1.05f), std::sin(ph * 3.14159f) * 0.62f, camPos);
        }
        gpuLights_.push_back({{0.0f, 3.5f, 0.0f, 24.0f}, {1.0f, 0.48f, 0.14f, 22.0f}, {1.0f, 1.0f, 0.0f, 0.0f}});
    }

    for (const auto& e : sim.Entities()) {
        const AssetEntry* ae = registry_.Find(e.defId);
        const UnitDef* def = sim.Rules().Find(e.defId);
        if (!ae || !def) continue;

        // Real 3D State & LOD Switching: _HULK (wreck) -> _D (deployed GI / <50% HP) -> LOD1 (>62m) -> LOD0 (hero)
        int modelIdx = ae->intactModelIdx;
        if (e.isHulk && ae->hulkModelIdx >= 0) {
            modelIdx = ae->hulkModelIdx;
        } else if (e.defId == "all_gi" && e.deployed && ae->damagedModelIdx >= 0) {
            modelIdx = ae->damagedModelIdx;
        } else if (e.hp < e.maxHp * 0.5f && ae->damagedModelIdx >= 0) {
            modelIdx = ae->damagedModelIdx;
        } else if (ae->lod1ModelIdx >= 0 && glm::length(e.pos - camPos) >= 62.0f) {
            modelIdx = ae->lod1ModelIdx;
        }

        bool isMirageTree = (e.defId == "all_mirage" && e.disguised && !e.isHulk &&
                             registry_.Battlefield().pineTreeModelIdx >= 0);
        bool isSpyDisguised = (e.defId == "all_spy" && !e.spyDisguiseDefId.empty() && !e.isHulk);
        if (isMirageTree) {
            modelIdx = registry_.Battlefield().pineTreeModelIdx;
        } else if (isSpyDisguised) {
            if (const AssetEntry* dae = registry_.Find(e.spyDisguiseDefId)) {
                modelIdx = dae->intactModelIdx;
            }
        }

        const LoadedModel* model = registry_.GetModel(modelIdx);
        if (!model) continue;

        // Bold unmistakable Allied Cobalt (#1D63D8) and Soviet Crimson (#C81E1E) linear team colors
        Faction visFaction = isSpyDisguised ? ((e.faction == Faction::Allies) ? Faction::Soviet : Faction::Allies) : e.faction;
        glm::vec4 teamCol = isMirageTree
            ? glm::vec4(0.0f)
            : ((visFaction == Faction::Allies)
                ? glm::vec4(0.06f, 0.28f, 0.92f, 1.0f)
                : glm::vec4(0.86f, 0.06f, 0.05f, 1.0f));
        if (e.ironCurtainTimer > 0.0f) {
            // Iconic gleaming dark-obsidian / crimson Iron Curtain invulnerability field!
            float pulse = 0.70f + 0.30f * std::sin(timeSec * 10.0f);
            teamCol = glm::vec4(0.95f * pulse, 0.04f, 0.06f, 1.0f);
        }
        if (e.isHulk) {
            // Preserve real sculpted _HULK.glb charred PBR atlas (only darken fallback proxies!)
            teamCol = (ae->hulkModelIdx >= 0)
                ? glm::vec4(teamCol.r * 0.35f, teamCol.g * 0.35f, teamCol.b * 0.35f, 0.85f)
                : glm::vec4(0.14f, 0.13f, 0.12f, 0.95f);
        }

        float unfoldEase = 1.0f;
        if (e.unfoldProgress < 0.995f && (def->category == UnitCategory::Building || def->category == UnitCategory::Defense)) {
            float u = std::clamp(e.unfoldProgress, 0.0f, 1.0f);
            float inv = 1.0f - u;
            unfoldEase = 1.0f - inv * inv * inv; // crisp RA2 hydraulic ease-out expansion from slab!
        }

        float clipY = (e.buildProgress < 0.995f) ? (e.pos.y + e.buildProgress * def->height) : -1000.0f;

        uint32_t extraFlags = 0;
        if (e.selected) extraFlags |= INST_FLAG_SELECTED;
        if (e.lowPower) extraFlags |= INST_FLAG_LOW_POWER;

        glm::vec3 worldPos = e.pos;
        float effScale = isMirageTree ? 0.78f : ae->autoScale;
        float scaleXZ = effScale * (0.86f + 0.14f * unfoldEase);
        float scaleY  = effScale * (0.16f + 0.84f * unfoldEase);
        if (ae->isRealGlb || isMirageTree) {
            // Use active variant's true grounded minY when swapping to _D / _HULK / Pine Tree Disguise or Unfolding!
            float variantOffY = (def->category == UnitCategory::Aircraft) ? 0.0f : -model->boundsMin.y;
            worldPos.y += variantOffY * scaleY;
        }
        if (def->moveDomain == MoveDomain::Naval) {
            worldPos.y += e.isHulk ? -0.55f : (std::sin(timeSec * 1.15f + float(e.id)) * 0.08f);
            if (e.defId == "sov_typhoon" && !e.isHulk) {
                worldPos.y -= e.submergeDepth; // smooth stealth dive (conning tower & periscope slice through RT water!)
            }
        }
        glm::mat4 rootW = glm::translate(glm::mat4(1.0f), worldPos);
        // Blender GLB vehicles/aircraft/naval & +X-forward turrets (sov_sentry_gun, sov_flak_cannon) use +X forward (per bible/ASSET_CONTRACT.md)
        float modelYawOffset = (!isMirageTree && ae->isRealGlb &&
            (def->category == UnitCategory::Vehicle || def->category == UnitCategory::Aircraft ||
             def->category == UnitCategory::Naval || e.defId == "sov_sentry_gun" || e.defId == "sov_flak_cannon"))
            ? -1.5707963f : 0.0f;
        rootW = glm::rotate(rootW, e.headingRad + modelYawOffset, {0, 1, 0});
        if (def->moveDomain == MoveDomain::Naval) {
            if (e.isHulk) {
                rootW = glm::rotate(rootW, 0.22f, {1, 0, 0}); // listing burning battleship hulk!
            } else {
                // Gentle stately ocean swell pitch & roll bobbing in deep harbor water!
                float pitchBob = std::sin(timeSec * 1.15f + float(e.id)) * 0.018f;
                float rollBob  = std::cos(timeSec * 0.90f + float(e.id) * 1.7f) * 0.024f;
                rootW = glm::rotate(rootW, pitchBob, {0, 0, 1});
                rootW = glm::rotate(rootW, rollBob,  {1, 0, 0});
            }
        }
        if ((ae->isRealGlb || isMirageTree) && (std::fabs(scaleXZ - 1.0f) > 0.005f || std::fabs(scaleY - 1.0f) > 0.005f)) {
            rootW = glm::scale(rootW, glm::vec3(scaleXZ, scaleY, scaleXZ));
        } else if (unfoldEase < 0.995f) {
            rootW = glm::scale(rootW, glm::vec3(0.86f + 0.14f * unfoldEase, 0.16f + 0.84f * unfoldEase, 0.86f + 0.14f * unfoldEase));
        }

        // Authentic RA2 Building Unfold Construction Dust Ring & Assembly Glow!
        if (e.unfoldProgress < 0.995f && (def->category == UnitCategory::Building || def->category == UnitCategory::Defense)) {
            float u = e.unfoldProgress;
            float ringR = std::max(def->radius * 0.92f, 3.0f) * (0.72f + 0.45f * u);
            float dustA = std::sin(std::clamp(u, 0.05f, 0.95f) * 3.14159f) * 0.58f;
            for (int dk = 0; dk < 10; ++dk) {
                float a = float(dk) * 0.6283185f + float(e.id);
                glm::vec3 dp = e.pos + glm::vec3(std::cos(a) * ringR, 0.45f + u * 1.1f, std::sin(a) * ringR);
                AppendRadialPuff(vfxVertices_, dp, 1.15f + u * 0.85f, glm::vec3(0.58f, 0.54f, 0.46f), dustA, camPos);
            }
            glm::vec3 scanCol = (e.faction == Faction::Allies) ? glm::vec3(0.32f, 0.86f, 1.0f) : glm::vec3(1.0f, 0.42f, 0.28f);
            float scanY = e.pos.y + std::max(0.5f, def->height * unfoldEase);
            for (int sk = 0; sk < 4; ++sk) {
                float a0 = float(sk) * 1.570796f + 0.7854f;
                float a1 = a0 + 1.570796f;
                float sr = std::max(def->radius * 0.95f, 3.0f);
                AppendBeamShaft(vfxVertices_,
                                {e.pos.x + std::cos(a0) * sr, scanY, e.pos.z + std::sin(a0) * sr},
                                {e.pos.x + std::cos(a1) * sr, scanY, e.pos.z + std::sin(a1) * sr},
                                scanCol, 3.8f * (1.0f - u * 0.65f), 0.09f, camPos);
            }
        }
        if (e.isHulk && ae->hulkModelIdx < 0) {
            rootW = glm::rotate(rootW, 0.18f, {0, 0, 1}); // tilt fallback wreck only (real _HULK is pre-collapsed!)
        }

        std::vector<glm::mat4> nodeW(model->nodes.size(), glm::mat4(1.0f));
        std::vector<bool> done(model->nodes.size(), false);
        float relTurretYaw = e.turretYawRad - e.headingRad;

        auto eval = [&](auto&& self, size_t ni) -> glm::mat4 {
            if (done[ni]) return nodeW[ni];
            const auto& n = model->nodes[ni];
            glm::mat4 loc = n.hasMatrix ? n.localMatrix
                : (glm::translate(glm::mat4(1), n.translation) * glm::toMat4(n.rotation) * glm::scale(glm::mat4(1), n.scale));

            std::string u = n.name;
            std::transform(u.begin(), u.end(), u.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            if (u.find("TURRET") != std::string::npos) {
                if (e.defId == "sov_flak_cannon") {
                    // sov_flak_cannon GLB bakes a +38deg hero rest yaw on TURRET_0; replace with exact live tracking yaw!
                    loc = glm::translate(glm::mat4(1), n.translation)
                        * glm::rotate(glm::mat4(1), relTurretYaw, {0, 1, 0})
                        * glm::scale(glm::mat4(1), n.scale);
                } else {
                    loc = loc * glm::rotate(glm::mat4(1), relTurretYaw, {0, 1, 0});
                }
            } else if (u.find("MANTLET") != std::string::npos) {
                loc = loc * glm::rotate(glm::mat4(1), -e.barrelPitchRad, {1, 0, 0});
            } else if (u.find("BARREL") != std::string::npos) {
                if (e.defId == "sov_sentry_gun") {
                    // Twin 6-barrel rotary Vulcan (+X forward): rapid -X recoil & rotary firing vibration!
                    float vib = (e.weaponGlow > 0.05f && !e.isHulk) ? (std::sin(timeSec * 85.0f + float(e.id)) * 0.045f * e.weaponGlow) : 0.0f;
                    loc = loc * glm::translate(glm::mat4(1), {-e.recoilOffset * 0.16f + vib, 0.0f, 0.0f});
                    loc = loc * glm::rotate(glm::mat4(1), e.barrelPitchRad, {0, 0, 1});
                } else if (e.defId == "sov_flak_cannon") {
                    // Gold #38 57mm AA Flak Cannon (+X forward, baked +46deg rest pitch in GLB -> replace with live AA pitch + -X recoil!)
                    float livePitch = (e.barrelPitchRad > 0.05f) ? e.barrelPitchRad : 0.65f;
                    loc = glm::translate(glm::mat4(1), n.translation)
                        * glm::rotate(glm::mat4(1), livePitch, {0, 0, 1})
                        * glm::translate(glm::mat4(1), {-e.recoilOffset * 0.44f, 0.0f, 0.0f})
                        * glm::scale(glm::mat4(1), n.scale);
                } else {
                    loc = loc * glm::translate(glm::mat4(1), {0.0f, 0.0f, -e.recoilOffset});
                    loc = loc * glm::rotate(glm::mat4(1), -e.barrelPitchRad, {1, 0, 0});
                }
            } else if (u.find("WHEEL") != std::string::npos ||
                       (e.defId == "sov_mcv" && (u.find("SPROCKET") != std::string::npos || u.find("IDLER") != std::string::npos))) {
                if (e.defId == "sov_demo_truck" || e.defId == "sov_mcv") {
                    // +X-forward 6x6 / quad-track wheels, sprockets & idlers roll cleanly around local Z axle!
                    loc = loc * glm::rotate(glm::mat4(1), -e.wheelRollRad, {0, 0, 1});
                } else {
                    loc = loc * glm::rotate(glm::mat4(1), e.wheelRollRad, {1, 0, 0});
                }
            } else if (u.find("ROTOR") != std::string::npos || u.find("PROP") != std::string::npos) {
                if (e.defId == "sov_typhoon") {
                    // Gold #39 Typhoon Sub (+X-forward stern screw PROP_0 spins cleanly around local X shaft!)
                    loc = loc * glm::rotate(glm::mat4(1), e.rotorSpinRad, {1, 0, 0});
                } else {
                    loc = loc * glm::rotate(glm::mat4(1), e.rotorSpinRad, {0, 0, 1});
                }
            } else if (e.defId == "all_harrier" && u.rfind("NOZZLE_", 0) == 0 && !e.isHulk) {
                // Gold #45 Allied Harrier v1.7: Pegasus VTOL nozzles pitch 90 deg downward on hover -> 0 deg cruise!
                loc = loc * glm::rotate(glm::mat4(1), e.vtolNozzlePitchRad, {1, 0, 0});
            } else if (u.find("ROTATOR") != std::string::npos && e.defId == "all_gap_generator") {
                // Gold #42 Allied Gap Generator: smooth 4.0s/rev ROTATOR_0 spin while powered (freezes cleanly on Low Power!)
                loc = loc * glm::rotate(glm::mat4(1), e.gapRotatorRad, {0, 1, 0});
            } else if ((e.defId == "all_service_depot" || e.defId == "sov_service_depot") && !e.isHulk && !e.lowPower &&
                       (u == "CRANE_0" || u == "CRANE" || u == "CRANE_BOOM" || u == "ARM_BASE" || u == "ARM_LOWER" || u == "ARM_UPPER" || u == "ARM_WRIST")) {
                // Gold #41 Allied & Gold #44 Soviet Service Depots: crane/welding arm slews actively over REPAIR_PAD while repairing!
                if (u == "CRANE_0" || u == "CRANE") {
                    float yaw = e.depotRepairActive ? (std::sin(timeSec * 2.4f + float(e.id)) * 0.45f)
                                                    : (std::sin(timeSec * 0.55f + float(e.id)) * 0.12f);
                    loc = loc * glm::rotate(glm::mat4(1), yaw, {0, 1, 0});
                } else if (u == "ARM_UPPER") {
                    float dip = e.depotRepairActive ? (-0.18f + std::sin(timeSec * 4.2f) * 0.08f) : 0.0f;
                    loc = loc * glm::rotate(glm::mat4(1), dip, {1, 0, 0});
                } else if (u == "ARM_WRIST") {
                    float wag = e.depotRepairActive ? (std::sin(timeSec * 8.0f) * 0.22f) : 0.0f;
                    loc = loc * glm::rotate(glm::mat4(1), wag, {0, 1, 0});
                }
            } else if (u.find("CRANE") != std::string::npos && e.defId != "sov_mcv" && e.defId != "all_service_depot" && e.defId != "sov_service_depot" && !e.isHulk && !e.lowPower) {
                loc = loc * glm::rotate(glm::mat4(1), std::sin(timeSec * 0.45f + float(e.id)) * 0.35f, {0, 1, 0});
            } else if ((u.find("RADAR") != std::string::npos || u.find("DISH") != std::string::npos ||
                        u.find("CHRONO") != std::string::npos || (u.find("RING") != std::string::npos && e.defId != "sov_mcv")) &&
                       !e.isHulk && !e.lowPower && (e.category == UnitCategory::Building || def->moveDomain == MoveDomain::Naval)) {
                loc = loc * glm::rotate(glm::mat4(1), e.rotorSpinRad, {0, 1, 0});
            } else if (u.find("SCOOP") != std::string::npos && !e.isHulk) {
                loc = loc * glm::rotate(glm::mat4(1), std::sin(timeSec * 2.2f + float(e.id)) * 0.12f, {0, 0, 1});
            } else if (u.find("CRYSTAL") != std::string::npos && !e.isHulk && !e.lowPower && e.category == UnitCategory::Vehicle) {
                loc = loc * glm::rotate(glm::mat4(1), timeSec * 1.1f, {0, 1, 0});
            } else if (e.defId == "sov_terror_drone" && !e.isHulk) {
                // Authentic 4-leg articulated spider gait + snapping mandibles!
                float gait = e.wheelRollRad * 2.4f + timeSec * 4.5f;
                if (u == "LEG_FL" || u == "LEG_RR") {
                    loc = loc * glm::rotate(glm::mat4(1), std::sin(gait) * 0.28f, {0, 0, 1})
                              * glm::rotate(glm::mat4(1), std::cos(gait) * 0.18f, {0, 1, 0});
                } else if (u == "LEG_FR" || u == "LEG_RL") {
                    loc = loc * glm::rotate(glm::mat4(1), -std::sin(gait) * 0.28f, {0, 0, 1})
                              * glm::rotate(glm::mat4(1), -std::cos(gait) * 0.18f, {0, 1, 0});
                } else if (u.find("_LOWER") != std::string::npos) {
                    float sgn = (u.find("FL") != std::string::npos || u.find("RR") != std::string::npos) ? 1.0f : -1.0f;
                    loc = loc * glm::rotate(glm::mat4(1), sgn * std::sin(gait) * 0.22f, {0, 0, 1});
                } else if (u == "MANDIBLE_L") {
                    loc = loc * glm::rotate(glm::mat4(1), 0.14f + 0.18f * std::sin(timeSec * 14.0f + float(e.id)), {0, 1, 0});
                } else if (u == "MANDIBLE_R") {
                    loc = loc * glm::rotate(glm::mat4(1), -0.14f - 0.18f * std::sin(timeSec * 14.0f + float(e.id)), {0, 1, 0});
                }
            } else if (e.defId == "sov_nuke_silo" && e.siloLaunchTimer > 0.0f) {
                // Animate Nuclear Missile Silo blast doors opening & MISSILE_0 launching vertically!
                float elapsed = 2.8f - e.siloLaunchTimer;
                float openFrac = std::clamp(elapsed / 0.55f, 0.0f, 1.0f);
                if (u == "DOOR_L") {
                    loc = glm::translate(loc, {-1.45f * openFrac, 0.35f * openFrac, 0.0f}) *
                          glm::rotate(glm::mat4(1), 0.72f * openFrac, {0, 0, 1});
                } else if (u == "DOOR_R") {
                    loc = glm::translate(loc, {1.45f * openFrac, 0.35f * openFrac, 0.0f}) *
                          glm::rotate(glm::mat4(1), -0.72f * openFrac, {0, 0, 1});
                } else if (u.find("MISSILE") != std::string::npos && elapsed > 0.35f) {
                    float lt = elapsed - 0.35f;
                    float climb = lt * lt * 16.0f + lt * 3.5f;
                    loc = glm::translate(loc, {0.0f, climb, 0.0f});
                }
            }

            glm::mat4 pM = (n.parentIndex >= 0 && n.parentIndex < static_cast<int>(model->nodes.size()))
                ? self(self, static_cast<size_t>(n.parentIndex)) : rootW;
            nodeW[ni] = pM * loc;
            done[ni] = true;
            return nodeW[ni];
        };

        for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
            glm::mat4 wm = eval(eval, ni);
            // Hide stowed Dreadnought P-700 rail missiles while launched & reloading!
            if (e.defId == "sov_dreadnought" && !e.isHulk && e.fireTimer > 1.2f &&
                (model->nodes[ni].name == "MISSILE_0" || model->nodes[ni].name == "MISSILE_1")) {
                continue;
            }
            for (const auto& pr : model->nodes[ni].primitives) {
                pushInst(pr.meshIndex, pr.materialIndex, pr.flags | extraFlags, e.id, clipY, teamCol, wm, false);
            }
        }

        // External 3D animated HV Tesla sparks around sov_tesla_reactor v6.3's bare spun-metal electrode sphere!
        if (e.defId == "sov_tesla_reactor" && !e.isHulk && !e.lowPower && e.buildProgress >= 0.99f) {
            glm::vec3 sphereCenter = glm::vec3(rootW * glm::vec4(0.0f, 3.45f, -0.35f, 1.0f));
            glm::vec3 sphereCrown  = glm::vec3(rootW * glm::vec4(0.0f, 6.05f, -0.35f, 1.0f));
            std::vector<glm::vec3> arcSockets;
            for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                const std::string& nm = model->nodes[ni].name;
                if (nm == "POWER_FX_0") sphereCenter = glm::vec3(nodeW[ni][3]);
                else if (nm == "LIGHT_TESLA_0") sphereCrown = glm::vec3(nodeW[ni][3]);
                else if (nm.rfind("ARC_", 0) == 0) arcSockets.push_back(glm::vec3(nodeW[ni][3]));
            }
            if (arcSockets.empty()) {
                arcSockets = {
                    glm::vec3(rootW * glm::vec4(-2.45f, 4.75f,  0.65f, 1.0f)),
                    glm::vec3(rootW * glm::vec4( 2.45f, 4.45f, -0.95f, 1.0f)),
                };
            }
            // Animate 2 crisp crackling HV arcs leaping between terminal lugs & the bare stainless HV sphere surface!
            uint32_t tTick = static_cast<uint32_t>(timeSec * 14.0f) + e.id * 37u;
            for (size_t ai = 0; ai < arcSockets.size(); ++ai) {
                if (((tTick + ai) % 2u) != 0u) continue;
                glm::vec3 dirToSph = glm::normalize(sphereCenter - arcSockets[ai]);
                glm::vec3 sphereHit = sphereCenter - dirToSph * (1.85f * ae->autoScale) + glm::vec3(0.0f, 0.55f * ae->autoScale, 0.0f);
                AppendLightningArc(vfxVertices_, arcSockets[ai], sphereHit,
                                   glm::vec3(0.28f, 0.82f, 1.0f), 7.2f, 0.085f, camPos, tTick + static_cast<uint32_t>(ai * 53u));
                AppendLightningArc(vfxVertices_, arcSockets[ai], sphereHit,
                                   glm::vec3(0.88f, 0.96f, 1.0f), 9.0f, 0.032f, camPos, tTick + static_cast<uint32_t>(ai * 53u));
            }
            if (gpuLights_.size() < 28) {
                float p = 0.80f + 0.30f * std::sin(timeSec * 11.0f + float(e.id));
                gpuLights_.push_back({{sphereCrown.x, sphereCrown.y + 0.3f, sphereCrown.z, 16.0f},
                                      {0.26f, 0.80f, 1.0f, 14.0f * p},
                                      {0.45f, 1.0f, 0.0f, 0.0f}});
            }
        }

        // Classic RA2 Glowing 3D Ground/Water Corner Selection Brackets (Pure-PBR Hulls, ZERO Green Wash!)
        if (e.selected && !e.isHulk) {
            bool isMcv = (e.defId == "sov_mcv" || e.defId == "all_mcv");
            float halfL = isMcv ? 5.65f : ((def->moveDomain == MoveDomain::Naval) ? (def->radius * 1.48f) : std::max(def->radius * 1.08f, 1.45f));
            float halfW = isMcv ? 2.85f : ((def->moveDomain == MoveDomain::Naval) ? (def->radius * 0.72f) : std::max(def->radius * 1.08f, 1.45f));
            float legL  = std::clamp(halfL * 0.36f, 0.55f, 2.2f);
            float legW  = std::clamp(halfW * 0.42f, 0.55f, 1.9f);
            float by = (def->moveDomain == MoveDomain::Naval)
                     ? (BattlefieldMap::WATER_LEVEL + 0.18f)
                     : ((def->flyAltitude > 0.5f) ? (BattlefieldMap::HeightAt(e.pos.x, e.pos.z) + 0.25f) : (e.pos.y + 0.18f));
            glm::vec3 fwd(std::sin(e.headingRad), 0.0f, std::cos(e.headingRad));
            glm::vec3 right(std::cos(e.headingRad), 0.0f, -std::sin(e.headingRad));
            glm::vec3 cBase(e.pos.x, by, e.pos.z);
            glm::vec3 bCol(0.16f, 1.0f, 0.34f);
            const float signs[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
            for (int ci = 0; ci < 4; ++ci) {
                float sf = signs[ci][0], sr = signs[ci][1];
                glm::vec3 corner = cBase + fwd * (sf * halfL) + right * (sr * halfW);
                AppendBeamShaft(vfxVertices_, corner, corner - fwd * (sf * legL), bCol, 4.6f, 0.09f, camPos);
                AppendBeamShaft(vfxVertices_, corner, corner - right * (sr * legW), bCol, 4.6f, 0.09f, camPos);
            }
        }

        // Naval Vessel Animated Bow Spray & Twin Broad Stern Wake Foam Trails (socket-driven when BOW_SPRAY/WAKE_0/1 exist!)
        if (def->moveDomain == MoveDomain::Naval && !e.isHulk) {
            glm::vec3 fwd(std::sin(e.headingRad), 0.0f, std::cos(e.headingRad));
            glm::vec3 right(std::cos(e.headingRad), 0.0f, -std::sin(e.headingRad));
            float wy = BattlefieldMap::WATER_LEVEL + 0.09f;
            if (e.defId == "sov_typhoon" && e.submergeDepth > 0.75f) {
                // Stealth submerged Typhoon periscope & sail surface ripple trail!
                for (int k = 0; k < 6; ++k) {
                    float ph = std::fmod(timeSec * 0.85f + float(k) / 6.0f, 1.0f);
                    glm::vec3 sp = glm::vec3(e.pos.x, wy, e.pos.z) - fwd * (ph * 6.5f);
                    float a = std::sin(ph * 3.14159f) * 0.50f;
                    AppendRadialPuff(vfxVertices_, sp - right * (0.35f + ph * 0.9f), 0.38f + ph * 0.65f, glm::vec3(0.76f, 0.92f, 1.0f), a, camPos);
                    AppendRadialPuff(vfxVertices_, sp + right * (0.35f + ph * 0.9f), 0.38f + ph * 0.65f, glm::vec3(0.76f, 0.92f, 1.0f), a, camPos);
                }
            } else {
                glm::vec3 bow = glm::vec3(e.pos.x, wy, e.pos.z) + fwd * (def->radius * 1.45f);
                glm::vec3 wakeL = glm::vec3(e.pos.x, wy, e.pos.z) - fwd * (def->radius * 1.45f) - right * 1.45f;
                glm::vec3 wakeR = glm::vec3(e.pos.x, wy, e.pos.z) - fwd * (def->radius * 1.45f) + right * 1.45f;
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    const std::string& nm = model->nodes[ni].name;
                    if (nm == "BOW_SPRAY") { bow   = glm::vec3(nodeW[ni][3]); bow.y   = wy; }
                    else if (nm == "WAKE_0") { wakeL = glm::vec3(nodeW[ni][3]); wakeL.y = wy; }
                    else if (nm == "WAKE_1") { wakeR = glm::vec3(nodeW[ni][3]); wakeR.y = wy; }
                }
                // Broad V-shaped animated bow spray wake
                for (int k = 0; k < 6; ++k) {
                    float ph = std::fmod(timeSec * 0.72f + float(k) / 6.0f, 1.0f);
                    float spread = 0.8f + ph * (def->radius * 1.45f);
                    glm::vec3 pL = bow - fwd * (ph * def->radius * 2.5f) - right * spread;
                    glm::vec3 pR = bow - fwd * (ph * def->radius * 2.5f) + right * spread;
                    float a = std::sin(ph * 3.14159f) * 0.44f;
                    AppendRadialPuff(vfxVertices_, pL, 0.55f + ph * 1.15f, glm::vec3(0.78f, 0.92f, 0.98f), a, camPos);
                    AppendRadialPuff(vfxVertices_, pR, 0.55f + ph * 1.15f, glm::vec3(0.78f, 0.92f, 0.98f), a, camPos);
                }
                // Twin trailing stern propwash foam ribbons
                for (int k = 0; k < 6; ++k) {
                    float ph = std::fmod(timeSec * 0.65f + float(k) / 6.0f, 1.0f);
                    glm::vec3 spL = wakeL - fwd * (ph * 9.5f) - right * (ph * 1.1f);
                    glm::vec3 spR = wakeR - fwd * (ph * 9.5f) + right * (ph * 1.1f);
                    float a = (1.0f - ph) * 0.40f;
                    AppendRadialPuff(vfxVertices_, spL, 0.65f + ph * 1.55f, glm::vec3(0.72f, 0.88f, 0.96f), a, camPos);
                    AppendRadialPuff(vfxVertices_, spR, 0.65f + ph * 1.55f, glm::vec3(0.72f, 0.88f, 0.96f), a, camPos);
                }
            }
        }

        // Dynamic RT lights on Tesla Coils, Prism Towers, Chronosphere, Iron Curtain & shielded units!
        if (!e.isHulk && !e.lowPower && e.buildProgress >= 0.99f && gpuLights_.size() < 28) {
            if (e.defId == "sov_tesla_coil") {
                float p = 0.85f + 0.35f * std::sin(timeSec * 7.0f + float(e.id));
                gpuLights_.push_back({{e.pos.x, e.pos.y + 7.6f, e.pos.z, 30.0f},
                                      {0.22f, 0.78f, 1.0f, (26.0f + e.weaponGlow * 28.0f) * p},
                                      {0.8f, 1.0f, 0.0f, 0.0f}});
            } else if (e.defId == "all_prism_tower") {
                float p = 0.90f + 0.20f * std::sin(timeSec * 4.0f + float(e.id));
                gpuLights_.push_back({{e.pos.x, e.pos.y + 7.8f, e.pos.z, 30.0f},
                                      {1.0f, 0.88f, 0.48f, (24.0f + e.weaponGlow * 28.0f) * p},
                                      {0.7f, 1.0f, 0.0f, 0.0f}});
            } else if (e.defId == "all_air_command") {
                // Pulsing aviation tower beacon + warm tarmac pad glow on Gold #33 Air Force Command HQ!
                glm::vec3 beaconP = e.pos + glm::vec3(0.0f, 9.5f, 0.0f);
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    if (model->nodes[ni].name == "BEACON_0") { beaconP = glm::vec3(nodeW[ni][3]); break; }
                }
                float blink = 0.55f + 0.45f * std::sin(timeSec * 4.2f);
                gpuLights_.push_back({{beaconP.x, beaconP.y + 0.4f, beaconP.z, 24.0f},
                                      {0.35f, 0.78f, 1.0f, 18.0f * blink},
                                      {0.6f, 1.0f, 0.0f, 0.0f}});
            } else if ((e.defId == "all_service_depot" || e.defId == "sov_service_depot") && e.depotRepairActive) {
                // Gold #41 Allied & Gold #44 Soviet Service Depots: blazing golden-white welding sparks + warm RT arc light on REPAIR_PAD!
                glm::vec3 weldP = (e.defId == "sov_service_depot")
                                ? (e.pos + glm::vec3(0.0f, 1.95f, 0.0f))
                                : (e.pos + glm::vec3(1.78f, 1.55f, 1.02f));
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    if (model->nodes[ni].name == "ARM_WRIST" || model->nodes[ni].name == "CRANE_HOOK") {
                        weldP = glm::vec3(nodeW[ni][3]);
                        break;
                    }
                }
                float flk = 0.65f + 0.35f * std::sin(timeSec * 48.0f + float(e.id));
                AppendRadialPuff(vfxVertices_, weldP, 0.58f * flk, glm::vec3(3.8f, 2.9f, 1.2f), 0.92f, camPos);
                uint32_t wSeed = static_cast<uint32_t>(timeSec * 24.0f) + e.id * 59u;
                for (int sk = 0; sk < 6; ++sk) {
                    float ang = float((wSeed + sk * 61u) % 360u) * 0.017453f;
                    float el  = 0.15f + 0.55f * Hash1(wSeed + uint32_t(sk * 17));
                    glm::vec3 tip = weldP + glm::vec3(std::cos(ang) * 1.45f, el * 1.15f - 0.55f, std::sin(ang) * 1.45f);
                    AppendBeamShaft(vfxVertices_, weldP, tip, glm::vec3(1.0f, 0.86f, 0.34f), 6.2f * flk, 0.042f, camPos);
                }
                if (gpuLights_.size() < 28) {
                    gpuLights_.push_back({{weldP.x, weldP.y + 0.5f, weldP.z, 18.0f},
                                          {1.0f, 0.82f, 0.36f, 26.0f * flk},
                                          {0.45f, 1.0f, 0.0f, 0.0f}});
                }
            } else if (e.defId == "all_gap_generator") {
                // Gold #42 Allied Gap Generator: cobalt emitter crown pulse + crisp translucent 35m tactical Gap Shroud perimeter ring!
                glm::vec3 crownP = e.pos + glm::vec3(0.0f, 10.45f, 0.0f);
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    if (model->nodes[ni].name == "FX_GAP_0") { crownP = glm::vec3(nodeW[ni][3]); break; }
                }
                float pulse = 0.78f + 0.22f * std::sin(timeSec * 4.5f + float(e.id));
                AppendRadialPuff(vfxVertices_, crownP, 0.85f * pulse, glm::vec3(0.32f, 1.45f, 3.2f), 0.52f * pulse, camPos);
                if (gpuLights_.size() < 28) {
                    gpuLights_.push_back({{crownP.x, crownP.y + 0.2f, crownP.z, 26.0f},
                                          {0.20f, 0.62f, 1.0f, 20.0f * pulse},
                                          {0.65f, 1.0f, 0.0f, 0.0f}});
                }
                // Crisp subtle translucent cobalt tactical Gap Shroud perimeter ring (R=35m, zero PBR washout on units inside!)
                const float rOuter = Simulation::GAP_SHROUD_RADIUS;
                const int segs = 48;
                glm::vec3 shroudCol(0.18f, 0.68f, 1.0f);
                for (int s = 0; s < segs; ++s) {
                    if ((s % 2) == 1) continue; // crisp dashed tactical perimeter!
                    float a0 = (float(s) / float(segs)) * 6.2831853f + timeSec * 0.06f;
                    float a1 = (float(s + 1) / float(segs)) * 6.2831853f + timeSec * 0.06f;
                    float x0 = e.pos.x + std::cos(a0) * rOuter, z0 = e.pos.z + std::sin(a0) * rOuter;
                    float x1 = e.pos.x + std::cos(a1) * rOuter, z1 = e.pos.z + std::sin(a1) * rOuter;
                    float y0 = std::max(BattlefieldMap::HeightAt(x0, z0), BattlefieldMap::WATER_LEVEL) + 0.26f;
                    float y1 = std::max(BattlefieldMap::HeightAt(x1, z1), BattlefieldMap::WATER_LEVEL) + 0.26f;
                    AppendBeamShaft(vfxVertices_, {x0, y0, z0}, {x1, y1, z1}, shroudCol, 2.4f * pulse, 0.14f, camPos);
                }
                // Subtle shimmering inner radar-jammer harmonic ring (R=7.2m around tower base)
                for (int s = 0; s < 24; ++s) {
                    float a0 = (float(s) / 24.0f) * 6.2831853f - timeSec * 0.35f;
                    float a1 = (float(s + 1) / 24.0f) * 6.2831853f - timeSec * 0.35f;
                    float rH = 6.2f + std::fmod(timeSec * 2.2f, 4.5f);
                    float hf = std::clamp(1.0f - (rH - 6.2f) / 4.5f, 0.0f, 1.0f);
                    float x0 = e.pos.x + std::cos(a0) * rH, z0 = e.pos.z + std::sin(a0) * rH;
                    float x1 = e.pos.x + std::cos(a1) * rH, z1 = e.pos.z + std::sin(a1) * rH;
                    float y0 = std::max(BattlefieldMap::HeightAt(x0, z0), BattlefieldMap::WATER_LEVEL) + 0.22f;
                    float y1 = std::max(BattlefieldMap::HeightAt(x1, z1), BattlefieldMap::WATER_LEVEL) + 0.22f;
                    AppendBeamShaft(vfxVertices_, {x0, y0, z0}, {x1, y1, z1}, shroudCol, 1.9f * hf, 0.08f, camPos);
                }
            } else if (e.defId == "all_chronosphere") {
                float p = 0.85f + 0.25f * std::sin(timeSec * 5.0f);
                gpuLights_.push_back({{e.pos.x, e.pos.y + 6.5f, e.pos.z, 26.0f},
                                      {0.20f, 0.75f, 1.0f, 22.0f * p},
                                      {1.0f, 1.0f, 0.0f, 0.0f}});
            } else if (e.defId == "sov_iron_curtain") {
                float p = 0.85f + 0.25f * std::sin(timeSec * 4.5f);
                gpuLights_.push_back({{e.pos.x, e.pos.y + 7.0f, e.pos.z, 26.0f},
                                      {0.95f, 0.12f, 0.14f, 20.0f * p},
                                      {1.0f, 1.0f, 0.0f, 0.0f}});
            } else if (e.defId == "sov_sentry_gun" && e.weaponGlow > 0.08f) {
                // Blazing twin 6-barrel rotary Vulcan muzzle flashes + warm RT flash light right at MUZZLE_0 & MUZZLE_1!
                glm::vec3 muzAvg(0.0f);
                int muzHits = 0;
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    const std::string& nm = model->nodes[ni].name;
                    if (nm == "MUZZLE_0" || nm == "MUZZLE_1") {
                        glm::vec3 mp = glm::vec3(nodeW[ni][3]);
                        float flick = 0.72f + 0.38f * std::sin(timeSec * 92.0f + float(muzHits * 3 + e.id));
                        AppendRadialPuff(vfxVertices_, mp, 0.62f * e.weaponGlow * flick, glm::vec3(3.8f, 2.5f, 0.75f), 0.92f, camPos);
                        AppendRadialPuff(vfxVertices_, mp, 0.28f * e.weaponGlow * flick, glm::vec3(5.0f, 4.6f, 3.2f),  0.95f, camPos);
                        muzAvg += mp;
                        muzHits++;
                    }
                }
                if (muzHits > 0 && gpuLights_.size() < 28) {
                    muzAvg /= float(muzHits);
                    gpuLights_.push_back({{muzAvg.x, muzAvg.y, muzAvg.z, 15.0f},
                                          {1.0f, 0.76f, 0.28f, 18.0f * e.weaponGlow},
                                          {0.4f, 1.0f, 0.0f, 0.0f}});
                }
            } else if (e.defId == "sov_flak_cannon" && e.weaponGlow > 0.12f) {
                // Gold #38 Soviet Flak Cannon 57mm AA muzzle flash flare + warm orange RT light at elevated MUZZLE_0!
                glm::vec3 mPos = e.pos + glm::vec3(0.0f, 3.6f, 0.0f);
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    if (model->nodes[ni].name == "MUZZLE_0") { mPos = glm::vec3(nodeW[ni][3]); break; }
                }
                AppendRadialPuff(vfxVertices_, mPos, 0.88f * e.weaponGlow, glm::vec3(3.6f, 2.1f, 0.55f), 0.90f * e.weaponGlow, camPos);
                AppendRadialPuff(vfxVertices_, mPos, 0.42f * e.weaponGlow, glm::vec3(4.2f, 3.8f, 2.2f),  0.95f * e.weaponGlow, camPos);
                if (gpuLights_.size() < 28) {
                    gpuLights_.push_back({{mPos.x, mPos.y, mPos.z, 18.0f},
                                          {1.0f, 0.64f, 0.18f, 24.0f * e.weaponGlow},
                                          {0.55f, 1.0f, 0.0f, 0.0f}});
                }
            } else if (e.defId == "all_harrier") {
                // Authentic RA2 Harrier VTOL Pegasus 4-Nozzle Downward Exhaust Jets during Takeoff / Landing & Deck Rearm Glow!
                if (e.airState == AirSortieState::Takeoff || e.airState == AirSortieState::Landing) {
                    glm::vec3 jetAvg(0.0f);
                    int jetHits = 0;
                    for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                        if (model->nodes[ni].name.rfind("NOZZLE_", 0) == 0) {
                            glm::vec3 np = glm::vec3(nodeW[ni][3]);
                            AppendBeamShaft(vfxVertices_, np, np + glm::vec3(0.0f, -2.35f, 0.0f),
                                            glm::vec3(1.0f, 0.68f, 0.25f), 8.5f, 0.24f, camPos);
                            AppendRadialPuff(vfxVertices_, np + glm::vec3(0.0f, -0.45f, 0.0f), 0.55f,
                                             glm::vec3(3.2f, 2.2f, 0.95f), 0.78f, camPos);
                            AppendRadialPuff(vfxVertices_, np + glm::vec3(0.0f, -2.2f, 0.0f), 0.95f,
                                             glm::vec3(0.75f, 0.78f, 0.85f), 0.34f, camPos);
                            jetAvg += np;
                            jetHits++;
                        }
                    }
                    if (jetHits > 0 && gpuLights_.size() < 28) {
                        jetAvg /= float(jetHits);
                        gpuLights_.push_back({{jetAvg.x, jetAvg.y - 1.2f, jetAvg.z, 16.0f},
                                              {1.0f, 0.62f, 0.20f, 22.0f},
                                              {0.6f, 1.0f, 0.0f, 0.0f}});
                    }
                } else if (e.airState == AirSortieState::Strike || e.airState == AirSortieState::Returning) {
                    // Gold #45 Allied Harrier v1.7: twin CONTRAIL_L/R wingtip vapor ribbons in supersonic cruise!
                    glm::vec3 backDir(-std::sin(e.headingRad), 0.0f, -std::cos(e.headingRad));
                    glm::vec3 rightDir(std::cos(e.headingRad), 0.0f, -std::sin(e.headingRad));
                    int contrailCount = 0;
                    for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                        if (model->nodes[ni].name.rfind("CONTRAIL_", 0) == 0) {
                            glm::vec3 cp = glm::vec3(nodeW[ni][3]);
                            AppendBeamShaft(vfxVertices_, cp, cp + backDir * 8.5f,
                                            glm::vec3(0.88f, 0.94f, 1.0f), 1.65f, 0.11f, camPos);
                            contrailCount++;
                        }
                    }
                    if (contrailCount == 0) {
                        for (float s : {-3.9f, 3.9f}) {
                            glm::vec3 cp = e.pos + rightDir * s + backDir * 1.4f + glm::vec3(0.0f, 1.1f, 0.0f);
                            AppendBeamShaft(vfxVertices_, cp, cp + backDir * 8.5f,
                                            glm::vec3(0.88f, 0.94f, 1.0f), 1.65f, 0.11f, camPos);
                        }
                    }
                } else if (e.airState == AirSortieState::Docked && e.ammo < e.maxAmmo) {
                    // Glowing cyan-gold pad rearm ring under docked Harrier
                    float pulse = 0.65f + 0.35f * std::sin(timeSec * 8.0f + float(e.id));
                    AppendRadialPuff(vfxVertices_, e.pos + glm::vec3(0.0f, 0.35f, 0.0f), 2.2f * pulse,
                                     glm::vec3(0.32f, 1.45f, 2.2f), 0.36f * pulse, camPos);
                }
            } else if (e.defId == "sov_demo_truck") {
                // Pulsing green Cherenkov sight-glass glow + eerie nuclear emerald RT light from CORE_0!
                glm::vec3 coreP = e.pos + glm::vec3(0.0f, 1.95f, 0.0f);
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    if (model->nodes[ni].name == "CORE_0") { coreP = glm::vec3(nodeW[ni][3]); break; }
                }
                float pulse = 0.72f + 0.28f * std::sin(timeSec * 8.5f + float(e.id));
                glm::vec3 sideVec(std::cos(e.headingRad), 0.0f, -std::sin(e.headingRad));
                AppendRadialPuff(vfxVertices_, coreP + sideVec * 0.72f, 0.42f * pulse, glm::vec3(0.28f, 3.6f, 0.95f), 0.62f, camPos);
                AppendRadialPuff(vfxVertices_, coreP - sideVec * 0.72f, 0.42f * pulse, glm::vec3(0.28f, 3.6f, 0.95f), 0.62f, camPos);
                if (gpuLights_.size() < 28) {
                    gpuLights_.push_back({{coreP.x, coreP.y + 0.35f, coreP.z, 13.0f},
                                          {0.20f, 1.0f, 0.46f, 12.5f * pulse},
                                          {0.45f, 1.0f, 0.0f, 0.0f}});
                }
            } else if (e.defId == "sov_terror_drone") {
                // Menacing crimson cyclops laser eye glint + RT glow from LIGHT_EYE_0!
                glm::vec3 eyeP = e.pos + glm::vec3(0.0f, 1.15f, 0.0f);
                for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                    if (model->nodes[ni].name == "LIGHT_EYE_0") { eyeP = glm::vec3(nodeW[ni][3]); break; }
                }
                float pulse = 0.75f + 0.25f * std::sin(timeSec * 14.0f + float(e.id));
                AppendRadialPuff(vfxVertices_, eyeP, 0.36f * pulse, glm::vec3(3.2f, 0.18f, 0.14f), 0.80f, camPos);
                if (gpuLights_.size() < 28) {
                    gpuLights_.push_back({{eyeP.x, eyeP.y, eyeP.z, 9.0f},
                                          {1.0f, 0.14f, 0.10f, 8.5f * pulse},
                                          {0.25f, 1.0f, 0.0f, 0.0f}});
                }
            } else if (e.crateBuffTimer > 0.0f) {
                float p = 0.72f + 0.28f * std::sin(timeSec * 10.0f + float(e.id));
                AppendRadialPuff(vfxVertices_, e.pos + glm::vec3(0.0f, 1.5f, 0.0f), 2.1f, glm::vec3(2.2f, 1.65f, 0.32f), 0.24f * p, camPos);
            } else if (e.ironCurtainTimer > 0.0f) {
                float p = 0.75f + 0.25f * std::sin(timeSec * 12.0f);
                gpuLights_.push_back({{e.pos.x, e.pos.y + 2.4f, e.pos.z, 16.0f},
                                      {0.96f, 0.10f, 0.14f, 24.0f * p},
                                      {0.8f, 1.0f, 0.0f, 0.0f}});
                AppendRadialPuff(vfxVertices_, e.pos + glm::vec3(0, 1.6f, 0), 2.8f, glm::vec3(1.6f, 0.12f, 0.16f), 0.28f * p, camPos);
            }
        }

        // Punchy Cannon / Rocket Muzzle Flash Flare + brief dynamic RT light right on firing!
        if (!e.isHulk && e.weaponGlow > 0.72f && def->weapon != WeaponKind::None) {
            float mf = (e.weaponGlow - 0.72f) / 0.28f;
            glm::vec3 mPos = e.pos + glm::vec3(std::sin(e.turretYawRad) * 2.1f, def->height * 0.78f, std::cos(e.turretYawRad) * 2.1f);
            if (def->weapon == WeaponKind::Cannon || def->weapon == WeaponKind::DualCannon || def->weapon == WeaponKind::Rocket) {
                AppendRadialPuff(vfxVertices_, mPos, (def->weapon == WeaponKind::DualCannon ? 1.55f : 1.15f) * mf,
                                 glm::vec3(3.6f, 2.2f, 0.65f), 0.85f * mf, camPos);
                if (gpuLights_.size() < 30) {
                    gpuLights_.push_back({{mPos.x, mPos.y + 0.4f, mPos.z, 14.0f},
                                          {1.0f, 0.68f, 0.22f, 22.0f * mf},
                                          {0.5f, 1.0f, 0.0f, 0.0f}});
                }
            }
        }

        // Nuclear Missile Silo launch exhaust plume + RT flash from FX_LAUNCH_0 socket!
        if (e.defId == "sov_nuke_silo" && e.siloLaunchTimer > 0.0f && !e.isHulk) {
            glm::vec3 launchP = e.pos + glm::vec3(0.0f, 1.2f, 0.0f);
            for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                if (model->nodes[ni].name == "FX_LAUNCH_0") { launchP = glm::vec3(nodeW[ni][3]); break; }
            }
            float elapsed = 2.8f - e.siloLaunchTimer;
            float lt = std::max(0.0f, elapsed - 0.35f);
            float climb = lt * lt * 16.0f + lt * 3.5f;
            glm::vec3 tailP = launchP + glm::vec3(0.0f, std::min(climb, 36.0f), 0.0f);
            AppendBeamShaft(vfxVertices_, launchP, tailP + glm::vec3(0.0f, 3.2f, 0.0f),
                            glm::vec3(1.0f, 0.62f, 0.16f), 11.0f, 0.72f, camPos);
            AppendRadialPuff(vfxVertices_, launchP + glm::vec3(0.0f, 1.8f, 0.0f), 3.4f,
                             glm::vec3(1.6f, 0.72f, 0.22f), 0.72f, camPos);
            if (gpuLights_.size() < 28) {
                gpuLights_.push_back({{launchP.x, launchP.y + 4.5f, launchP.z, 38.0f},
                                      {1.0f, 0.58f, 0.16f, 65.0f},
                                      {1.2f, 1.0f, 0.0f, 0.0f}});
            }
        }

        // Blue-Gold Optical Shimmer Burst when Mirage Tank enters/breaks Pine-Tree Disguise!
        if (!e.isHulk && e.cloakShimmerTimer > 0.0f) {
            float sf = std::clamp(e.cloakShimmerTimer / 0.85f, 0.0f, 1.0f);
            glm::vec3 cPos = e.pos + glm::vec3(0.0f, 1.8f, 0.0f);
            AppendRadialPuff(vfxVertices_, cPos, 2.8f * (0.6f + 0.5f * sf), glm::vec3(0.35f, 0.88f, 1.2f), 0.45f * sf, camPos);
            AppendRadialPuff(vfxVertices_, cPos + glm::vec3(0.0f, 0.4f, 0.0f), 1.7f * sf, glm::vec3(1.1f, 0.90f, 0.42f), 0.55f * sf, camPos);
            uint32_t sSeed = static_cast<uint32_t>(timeSec * 18.0f) + e.id * 43u;
            for (int k = 0; k < 4; ++k) {
                float a = float(k) * 1.5708f + timeSec * 4.0f;
                glm::vec3 pA = e.pos + glm::vec3(std::cos(a) * 1.9f, 0.4f, std::sin(a) * 1.9f);
                glm::vec3 pB = e.pos + glm::vec3(std::cos(a + 0.5f) * 1.6f, 3.2f, std::sin(a + 0.5f) * 1.6f);
                AppendLightningArc(vfxVertices_, pA, pB, glm::vec3(0.32f, 0.85f, 1.0f), 7.5f * sf, 0.06f, camPos, sSeed + k * 29u);
            }
            if (gpuLights_.size() < 28) {
                gpuLights_.push_back({{cPos.x, cPos.y + 0.5f, cPos.z, 16.0f},
                                      {0.35f, 0.86f, 1.0f, 22.0f * sf},
                                      {0.6f, 1.0f, 0.0f, 0.0f}});
            }
        }

        // Internal cutting sparks & sparks bursts on vehicles infected by a Soviet Terror Drone!
        if (!e.isHulk && e.infectedByDrone) {
            uint32_t spSeed = static_cast<uint32_t>(timeSec * 20.0f) + e.id * 71u;
            glm::vec3 spOrigin = e.pos + glm::vec3(0.0f, 1.45f, 0.0f);
            for (int k = 0; k < 3; ++k) {
                float ang = float((spSeed + k * 97u) % 360u) * 0.017453f;
                glm::vec3 tip = spOrigin + glm::vec3(std::cos(ang) * 1.9f, 0.7f + float(k) * 0.45f, std::sin(ang) * 1.9f);
                AppendLightningArc(vfxVertices_, spOrigin, tip, glm::vec3(1.0f, 0.38f, 0.12f), 8.0f, 0.055f, camPos, spSeed + k * 31u);
            }
            AppendRadialPuff(vfxVertices_, spOrigin, 0.85f, glm::vec3(2.4f, 0.45f, 0.12f), 0.70f, camPos);
        }

        // Authentic RA2 Urban Garrison Bunker: team-colored 3D roof flag + 4-face firing-port muzzle flashes!
        if (!e.isHulk && e.isGarrisonBunker && !e.garrisonOccupants.empty()) {
            glm::vec3 fCol = (e.faction == Faction::Allies) ? glm::vec3(0.22f, 0.72f, 1.0f) : glm::vec3(1.0f, 0.24f, 0.20f);
            glm::vec3 poleB = e.pos + glm::vec3(0.0f, def->height * 0.95f, 0.0f);
            glm::vec3 poleT = poleB + glm::vec3(0.0f, 2.4f, 0.0f);
            AppendBeamShaft(vfxVertices_, poleB, poleT, glm::vec3(0.86f, 0.90f, 0.95f), 2.2f, 0.05f, camPos);
            float flutter = std::sin(timeSec * 6.5f + float(e.id)) * 0.22f;
            AppendBeamShaft(vfxVertices_, poleT - glm::vec3(0.0f, 0.30f, 0.0f),
                            poleT + glm::vec3(1.15f, -0.35f + flutter, 0.15f), fCol, 4.2f, 0.28f, camPos);
            if (e.weaponGlow > 0.12f) {
                for (int fk = 0; fk < 4; ++fk) {
                    float a = float(fk) * 1.5707963f;
                    glm::vec3 portP = e.pos + glm::vec3(std::cos(a) * 1.65f, 1.35f, std::sin(a) * 1.65f);
                    AppendRadialPuff(vfxVertices_, portP, 0.42f * e.weaponGlow, glm::vec3(3.4f, 2.4f, 0.72f), 0.85f * e.weaponGlow, camPos);
                }
            }
        }

        // Golden repair welding sparks around any actively repairing friendly building!
        if (!e.isHulk && e.repairing) {
            uint32_t rSeed = static_cast<uint32_t>(timeSec * 18.0f) + e.id * 41u;
            glm::vec3 rp = e.pos + glm::vec3(std::sin(timeSec * 3.1f + float(e.id)) * (def->radius * 0.45f),
                                             def->height * 0.55f,
                                             std::cos(timeSec * 2.7f + float(e.id)) * (def->radius * 0.45f));
            AppendRadialPuff(vfxVertices_, rp, 0.48f, glm::vec3(3.2f, 2.4f, 0.85f), 0.85f, camPos);
            for (int rk = 0; rk < 4; ++rk) {
                float a = float((rSeed + rk * 83u) % 360u) * 0.017453f;
                glm::vec3 tip = rp + glm::vec3(std::cos(a) * 1.15f, 0.45f, std::sin(a) * 1.15f);
                AppendBeamShaft(vfxVertices_, rp, tip, glm::vec3(1.0f, 0.86f, 0.30f), 5.5f, 0.038f, camPos);
            }
        }

        // Socket-Driven Damaged (<50% HP) & Wreck (_HULK) towering dark smoke + flickering flame plumes!
        if (e.isHulk || (e.hp < e.maxHp * 0.5f && e.buildProgress >= 0.99f)) {
            std::vector<glm::vec3> smokeSockets;
            for (size_t ni = 0; ni < model->nodes.size(); ++ni) {
                const std::string& nm = model->nodes[ni].name;
                if (nm.rfind("SMOKE_", 0) == 0 || nm.rfind("FIRE_", 0) == 0) {
                    smokeSockets.push_back(glm::vec3(nodeW[ni][3]));
                }
            }
            glm::vec3 origin = smokeSockets.empty() ? (e.pos + glm::vec3(0.0f, 1.0f, 0.0f)) : smokeSockets[0];
            int plumeN = (e.category == UnitCategory::Building || e.category == UnitCategory::Defense) ? 5 : 4;
            float riseH = (e.category == UnitCategory::Building) ? 6.4f : 4.2f;
            for (int k = 0; k < plumeN; ++k) {
                glm::vec3 baseP = smokeSockets.empty() ? origin : smokeSockets[k % smokeSockets.size()];
                float ph = std::fmod(timeSec * 0.36f + float(k) / float(plumeN) + float(e.id) * 0.19f, 1.0f);
                glm::vec3 sp = baseP + glm::vec3(
                    std::sin(ph * 5.0f + float(k)) * (0.20f + ph * 0.45f),
                    0.15f + ph * riseH,
                    std::cos(ph * 4.2f + float(k)) * (0.20f + ph * 0.45f));
                glm::vec3 col = (ph < 0.20f)
                    ? glm::vec3(1.55f, 0.48f, 0.10f)
                    : glm::mix(glm::vec3(0.08f, 0.045f, 0.03f), glm::vec3(0.022f, 0.022f, 0.022f), std::clamp((ph - 0.20f) * 2.5f, 0.0f, 1.0f));
                float sz = ((ph < 0.20f) ? (0.40f + ph * 1.10f) : (0.52f + ph * 1.05f))
                         * (e.category == UnitCategory::Building ? 1.15f : 0.85f);
                float alpha = std::sin(ph * 3.14159f) * ((ph < 0.20f) ? 0.58f : 0.65f);
                AppendRadialPuff(vfxVertices_, sp, sz, col, alpha, camPos);
            }
            if (gpuLights_.size() < 28) {
                float flk = 0.80f + 0.25f * std::sin(timeSec * 14.0f + float(e.id * 7));
                gpuLights_.push_back({{origin.x, origin.y + 0.9f, origin.z, 10.0f},
                                      {1.0f, 0.42f, 0.10f, 9.0f * flk},
                                      {0.4f, 1.0f, 0.0f, 0.0f}});
            }
        }
    }

    // 3. Active Combat Beams (Razor-Sharp Branching Tesla Arcs, Surgical Dual-Core Prism Lasers, Weather Storm Bolts!)
    for (size_t bi = 0; bi < sim.Beams().size(); ++bi) {
        const auto& b = sim.Beams()[bi];
        float fade = std::clamp(1.0f - b.age / std::max(b.duration, 0.05f), 0.0f, 1.0f);
        if (b.isLightning) {
            uint32_t seed = static_cast<uint32_t>(timeSec * 22.0f) + static_cast<uint32_t>(bi * 137);
            float boltW = std::min(b.width, 0.19f);
            AppendLightningArc(vfxVertices_, b.start, b.end, b.color, b.intensity * 0.88f * fade, boltW, camPos, seed);
            AppendLightningArc(vfxVertices_, b.start, b.end, glm::vec3(0.92f, 0.97f, 1.0f), b.intensity * 1.25f * fade, boltW * 0.30f, camPos, seed);
        } else {
            // Surgical prismatic laser sheath + blazing hairline white-gold core!
            float beamW = std::min(b.width, 0.16f);
            AppendBeamShaft(vfxVertices_, b.start, b.end, b.color, b.intensity * 0.65f * fade, beamW * 1.30f, camPos);
            AppendBeamShaft(vfxVertices_, b.start, b.end, glm::vec3(1.0f, 0.98f, 0.90f), b.intensity * 1.35f * fade, beamW * 0.36f, camPos);
            if (b.width >= 0.12f) {
                AppendRadialPuff(vfxVertices_, b.end, beamW * 5.2f * fade, b.color * (b.intensity * 0.55f), 0.68f * fade, camPos);
            }
        }
        if (gpuLights_.size() < 32) {
            glm::vec3 mid = (b.start + b.end) * 0.5f;
            gpuLights_.push_back({{mid.x, mid.y + 1.0f, mid.z, 26.0f},
                                  {b.color.r, b.color.g, b.color.b, 32.0f * fade},
                                  {0.65f, 1.0f, 0.0f, 0.0f}});
        }
    }

    // 4. Active Projectiles (Dreadnought P-700 Cruise Missiles, Typhoon Acoustic Torpedoes, Patriot SAM, Cannon, Kirov Bombs, Nuke!)
    for (const auto& p : sim.Projectiles()) {
        if (p.isTorpedo) {
            // Gold #39 Soviet Typhoon Acoustic Torpedo: crisp churning white-cyan water wake ribbon + glowing cavitation nose!
            glm::vec3 dir = glm::normalize(glm::vec3(p.vel.x, 0.0f, p.vel.z));
            float wy = BattlefieldMap::WATER_LEVEL + 0.14f;
            glm::vec3 head(p.pos.x, wy, p.pos.z);
            glm::vec3 wakeEnd = head - dir * 5.2f;
            AppendBeamShaft(vfxVertices_, wakeEnd, head, glm::vec3(0.78f, 0.94f, 1.0f), 2.8f, 0.24f, camPos);
            AppendBeamShaft(vfxVertices_, head - dir * 2.4f, head, glm::vec3(1.0f, 1.0f, 1.0f), 4.2f, 0.10f, camPos);
            AppendRadialPuff(vfxVertices_, head, 0.46f, glm::vec3(1.2f, 2.2f, 2.6f), 0.78f, camPos);
            for (int k = 0; k < 10; ++k) {
                float fk = float(k) / 9.0f;
                glm::vec3 sp = head - dir * (0.65f + float(k) * 0.92f);
                AppendRadialPuff(vfxVertices_, sp, 0.24f + fk * 0.58f, glm::vec3(0.82f, 0.94f, 1.0f), 0.62f * (1.0f - fk * 0.75f), camPos);
            }
            if (gpuLights_.size() < 32) {
                gpuLights_.push_back({{head.x, head.y + 0.6f, head.z, 10.0f},
                                      {0.45f, 0.88f, 1.0f, 8.5f},
                                      {0.35f, 1.0f, 0.0f, 0.0f}});
            }
            continue;
        }
        bool isBomb = (p.kind == WeaponKind::Bomb);
        bool isCruise = p.isCruiseMissile;
        bool isIntercept = p.isInterceptor;
        bool isRocket = (p.kind == WeaponKind::Rocket && !p.isNuke) || isCruise || isIntercept;
        float len = p.isNuke ? 6.5f : (isCruise ? 3.2f : (isIntercept ? 2.2f : (isRocket ? 2.6f : (isBomb ? 2.2f : 1.8f))));
        float wid = p.isNuke ? 0.60f : (isCruise ? 0.18f : (isIntercept ? 0.12f : (isRocket ? 0.22f : (isBomb ? 0.28f : 0.17f))));
        glm::vec3 dir = glm::normalize(p.vel);
        glm::vec3 tail = p.pos - dir * len;
        glm::vec3 col = p.isNuke ? glm::vec3(1.0f, 0.65f, 0.15f)
                      : (isCruise ? glm::vec3(1.0f, 0.68f, 0.22f)
                      : (isIntercept ? glm::vec3(0.75f, 0.92f, 1.0f)
                      : (isRocket ? glm::vec3(1.0f, 0.86f, 0.42f)
                      : (isBomb ? glm::vec3(1.0f, 0.55f, 0.18f) : glm::vec3(1.0f, 0.84f, 0.35f)))));
        float beamInt = p.isNuke ? 14.0f : (isCruise ? 7.2f : (isIntercept ? 7.0f : (isRocket ? 9.5f : 6.8f)));
        AppendBeamShaft(vfxVertices_, tail, p.pos, col, beamInt, wid, camPos);
        if (isCruise) {
            // Crisp P-700 cruise missile booster flare + sleek curling amber-to-gray contrail + dynamic RT sky light!
            AppendRadialPuff(vfxVertices_, tail, 0.48f, glm::vec3(2.4f, 1.35f, 0.40f), 0.82f, camPos);
            for (int k = 0; k < 9; ++k) {
                float dist = len * 0.78f + float(k) * 1.25f;
                glm::vec3 sp = p.pos - dir * dist;
                float fk = float(k) / 8.0f;
                glm::vec3 sCol = glm::mix(glm::vec3(1.15f, 0.68f, 0.30f), glm::vec3(0.58f, 0.60f, 0.64f), std::min(fk * 2.0f, 1.0f));
                AppendRadialPuff(vfxVertices_, sp, 0.24f + float(k) * 0.15f, sCol, 0.52f - fk * 0.40f, camPos);
            }
            if (gpuLights_.size() < 32) {
                gpuLights_.push_back({{p.pos.x, p.pos.y, p.pos.z, 26.0f},
                                      {1.0f, 0.62f, 0.20f, 28.0f},
                                      {0.8f, 1.0f, 0.0f, 0.0f}});
            }
        } else if (isIntercept) {
            // Sleek Allied Patriot SAM interceptor white smoke contrail!
            for (int k = 0; k < 7; ++k) {
                float dist = len * 0.75f + float(k) * 0.95f;
                glm::vec3 sp = p.pos - dir * dist;
                AppendRadialPuff(vfxVertices_, sp, 0.18f + float(k) * 0.11f, glm::vec3(0.84f, 0.88f, 0.95f), 0.48f - float(k) * 0.055f, camPos);
            }
        } else if (isRocket) {
            // Crisp Patriot SAM / V3 Rocket curling white-gray exhaust smoke trail!
            for (int k = 0; k < 5; ++k) {
                float dist = len * 0.75f + float(k) * 1.15f;
                glm::vec3 sp = p.pos - dir * dist + glm::vec3(0.0f, float(k) * 0.08f, 0.0f);
                AppendRadialPuff(vfxVertices_, sp, 0.32f + float(k) * 0.16f, glm::vec3(0.55f, 0.54f, 0.52f), 0.48f - float(k) * 0.07f, camPos);
            }
        } else if (isBomb) {
            // Gleaming heavy Soviet Kirov aerial bomb body + crimson nose cone + whistling air wake!
            glm::vec3 bHead = p.pos + dir * 0.95f;
            glm::vec3 bTail = p.pos - dir * 1.45f;
            AppendBeamShaft(vfxVertices_, bTail, bHead, glm::vec3(0.28f, 0.30f, 0.34f), 2.4f, 0.42f, camPos);
            AppendRadialPuff(vfxVertices_, bHead, 0.46f, glm::vec3(2.8f, 0.42f, 0.16f), 0.88f, camPos);
            for (int k = 0; k < 5; ++k) {
                glm::vec3 sp = bTail - dir * (float(k) * 0.95f);
                AppendRadialPuff(vfxVertices_, sp, 0.24f + float(k) * 0.12f, glm::vec3(0.62f, 0.65f, 0.72f), 0.36f - float(k) * 0.06f, camPos);
            }
        } else if (p.isNuke) {
            AppendRadialPuff(vfxVertices_, tail, 1.6f, glm::vec3(0.14f, 0.12f, 0.11f), 0.52f, camPos);
        }
    }

    // 5. Active Explosions: Signature RA2 Flak Airbursts + Fireballs + Towering Dark Smoke + Debris!
    for (size_t ei = 0; ei < sim.Explosions().size(); ++ei) {
        const auto& ex = sim.Explosions()[ei];
        float t = std::clamp(ex.age / std::max(ex.duration, 0.1f), 0.0f, 1.0f);
        float invT = 1.0f - t;

        if (ex.isFlakAirburst) {
            // Signature RA2 Anti-Air Flak Airburst: dense charcoal-black mid-air smoke cloud + tight blazing orange-white shrapnel core + RT sky light!
            float puffGrow = 0.72f + 0.52f * std::sqrt(t);
            float smokeAlpha = std::sin(std::clamp(t * 1.05f + 0.22f, 0.0f, 1.0f) * 3.14159f) * 0.96f;
            for (int k = 0; k < 9; ++k) {
                float a1 = float(k) * 0.6981f + float(ei) * 1.91f;
                float a2 = -0.60f + 1.20f * Hash1(uint32_t(ei * 41 + k * 13));
                float rOff = ex.radius * 0.46f * puffGrow * (0.35f + 0.65f * Hash1(uint32_t(ei * 29 + k)));
                glm::vec3 off(std::cos(a1) * std::cos(a2) * rOff, std::sin(a2) * rOff * 0.75f, std::sin(a1) * std::cos(a2) * rOff);
                float pRad = ex.radius * (0.46f + 0.24f * Hash1(uint32_t(ei * 17 + k))) * puffGrow;
                glm::vec3 darkFlak = glm::vec3(0.022f, 0.022f, 0.025f);
                AppendRadialPuff(vfxVertices_, ex.pos + off, pRad, darkFlak, smokeAlpha, camPos);
            }
            // Tight, razor-punchy orange-white shrapnel flash core nestled INSIDE the dark charcoal flak puff!
            if (t < 0.28f) {
                float ft = 1.0f - (t / 0.28f);
                AppendRadialPuff(vfxVertices_, ex.pos, ex.radius * 0.24f * (0.45f + 0.55f * ft),
                                 glm::vec3(2.8f, 1.35f, 0.30f), ft * 0.85f, camPos);
                AppendRadialPuff(vfxVertices_, ex.pos, ex.radius * 0.12f * ft,
                                 glm::vec3(3.6f, 3.1f, 1.8f), ft * 0.92f, camPos);
            }
            // Sparkling orange shrapnel flecks bursting radially around the dark flak cloud
            if (t < 0.55f) {
                for (int s = 0; s < 6; ++s) {
                    float a = float(s) * 1.0472f + float(ei) * 2.13f;
                    float el = -0.45f + 0.90f * Hash1(uint32_t(ei * 61 + s));
                    float dist = ex.radius * (0.35f + 1.05f * t);
                    glm::vec3 sp = ex.pos + glm::vec3(std::cos(a) * std::cos(el) * dist,
                                                      std::sin(el) * dist,
                                                      std::sin(a) * std::cos(el) * dist);
                    AppendRadialPuff(vfxVertices_, sp, 0.16f * (1.0f - t * 0.8f),
                                     glm::vec3(2.8f, 1.35f, 0.28f), (1.0f - t / 0.55f) * 0.88f, camPos);
                }
            }
            if (gpuLights_.size() < 32 && t < 0.45f) {
                float fl = 1.0f - (t / 0.45f);
                gpuLights_.push_back({{ex.pos.x, ex.pos.y, ex.pos.z, 26.0f},
                                      {1.0f, 0.58f, 0.16f, 28.0f * fl},
                                      {0.85f, 1.0f, 0.0f, 0.0f}});
            }
            continue;
        }

        // Blinding initial flash + fiery core (tightened HDR bloom ceiling so nuclear core reads razor-punchy!)
        float coreRad = ex.radius * (ex.isNuke ? 0.72f : 0.52f) * (0.35f + 0.65f * std::sqrt(t));
        float coreAlpha = invT * invT * (ex.isNuke ? 0.82f : 0.80f);
        glm::vec3 hotColor = (t < 0.18f) ? glm::vec3(3.1f, 2.4f, 1.2f) : ex.color * (ex.isNuke ? 4.4f : 3.2f);
        glm::vec3 fireCol = glm::mix(hotColor, glm::vec3(0.45f, 0.14f, 0.04f), std::pow(t, 0.55f));
        AppendRadialPuff(vfxVertices_, ex.pos + glm::vec3(0.0f, 0.38f + t * coreRad * 0.7f, 0.0f), coreRad, fireCol, coreAlpha, camPos);

        // Rising miniature mushroom stem/cap + expanding ground shockwave ring on Tactical-Nuke / Nuke blasts!
        if (ex.isNuke) {
            float ringR = ex.radius * (0.28f + 0.92f * std::sqrt(t));
            float ringAlpha = invT * 0.75f;
            glm::vec3 ringCol = glm::mix(glm::vec3(1.5f, 2.8f, 1.4f), ex.color * 3.2f, t);
            const int ringSegs = 20;
            for (int rs = 0; rs < ringSegs; ++rs) {
                float a0 = (float(rs) / float(ringSegs)) * 6.2831853f;
                float a1 = (float(rs + 1) / float(ringSegs)) * 6.2831853f;
                glm::vec3 rp0 = ex.pos + glm::vec3(std::cos(a0) * ringR, 0.45f, std::sin(a0) * ringR);
                glm::vec3 rp1 = ex.pos + glm::vec3(std::cos(a1) * ringR, 0.45f, std::sin(a1) * ringR);
                AppendBeamShaft(vfxVertices_, rp0, rp1, ringCol, 5.2f * ringAlpha, 0.30f * (0.6f + 0.5f * invT), camPos);
            }
            // Mushroom stem + glowing crown cap rising high above the crater
            float stemH = ex.radius * (0.42f + 0.85f * std::sqrt(t));
            for (int sk = 0; sk < 4; ++sk) {
                float frac = float(sk + 1) / 4.0f;
                glm::vec3 sp = ex.pos + glm::vec3(0.0f, stemH * frac, 0.0f);
                AppendRadialPuff(vfxVertices_, sp, coreRad * (0.46f - 0.08f * frac),
                                 glm::mix(glm::vec3(2.2f, 1.7f, 0.75f), ex.color * 2.2f, frac), invT * 0.66f, camPos);
            }
            glm::vec3 capCenter = ex.pos + glm::vec3(0.0f, stemH + coreRad * 0.38f, 0.0f);
            for (int ck = 0; ck < 6; ++ck) {
                float ca = float(ck) * 1.0472f + float(ei);
                glm::vec3 cp = capCenter + glm::vec3(std::cos(ca) * coreRad * 0.75f, std::sin(ca * 2.0f) * 0.35f, std::sin(ca) * coreRad * 0.75f);
                AppendRadialPuff(vfxVertices_, cp, coreRad * 0.72f,
                                 glm::mix(glm::vec3(2.4f, 2.0f, 1.0f), ex.color * 2.8f, 0.45f), invT * 0.72f, camPos);
            }
        }

        // Towering dark charcoal volumetric smoke plume billowing high above the blast!
        int smokeCount = ex.isNuke ? 7 : 6;
        for (int k = 0; k < smokeCount; ++k) {
            float ang = float(k) * 1.0472f + float(ei) * 1.37f;
            float spread = coreRad * (0.35f + 0.85f * t) * (0.55f + 0.45f * Hash1(uint32_t(ei * 31 + k)));
            glm::vec3 off(std::cos(ang) * spread, coreRad * (0.50f + 1.95f * t) + float(k) * 0.38f, std::sin(ang) * spread);
            float smokeRad = coreRad * (0.72f + 1.15f * t);
            float smokeAlpha = std::sin(std::clamp(t * 1.08f, 0.0f, 1.0f) * 3.14159f) * 0.86f;
            glm::vec3 smokeCol = glm::mix(glm::vec3(0.18f, 0.08f, 0.03f), glm::vec3(0.025f, 0.024f, 0.022f), std::clamp(t * 1.85f, 0.0f, 1.0f));
            AppendRadialPuff(vfxVertices_, ex.pos + off, smokeRad, smokeCol, smokeAlpha, camPos);
        }

        // Flying charred 3D-style debris chunks arcing out parabolically with gravity!
        if (t < 0.85f) {
            float dtDeb = ex.age;
            for (int d = 0; d < 8; ++d) {
                float a = float(d) * 0.7854f + float(ei) * 1.73f;
                float spdH = (3.5f + 4.8f * Hash1(uint32_t(ei * 53 + d * 7))) * (ex.isNuke ? 2.2f : 1.0f);
                float spdV = 5.5f + 5.0f * Hash1(uint32_t(ei * 71 + d * 11));
                float yOff = std::max(0.15f, spdV * dtDeb - 4.9f * dtDeb * dtDeb);
                glm::vec3 dp = ex.pos + glm::vec3(std::cos(a) * spdH * dtDeb, yOff, std::sin(a) * spdH * dtDeb);
                float chunkSz = (0.18f + 0.16f * Hash1(uint32_t(ei * 19 + d))) * (1.0f - t * 0.5f);
                glm::vec3 dCol = (d % 3 == 0 && t < 0.45f) ? glm::vec3(1.8f, 0.65f, 0.15f) : glm::vec3(0.06f, 0.055f, 0.05f);
                AppendRadialPuff(vfxVertices_, dp, chunkSz, dCol, 0.90f * (1.0f - t * 0.6f), camPos);
            }
        }

        // Sharp ballistic sparks radiating outward from the blast core
        if (t < 0.68f) {
            float sparkFade = 1.0f - (t / 0.68f);
            for (int s = 0; s < 7; ++s) {
                float a = float(s) * 0.8976f + float(ei) * 2.11f;
                float elev = 0.40f + 0.50f * std::sin(float(s) * 2.3f + float(ei));
                glm::vec3 dir = glm::normalize(glm::vec3(std::cos(a), elev, std::sin(a)));
                float dist = coreRad * (0.6f + 2.8f * t);
                glm::vec3 p0 = ex.pos + dir * dist;
                glm::vec3 p1 = p0 + dir * (0.62f * sparkFade + 0.18f) - glm::vec3(0.0f, 1.8f * t * t, 0.0f);
                AppendBeamShaft(vfxVertices_, p0, p1, glm::vec3(1.0f, 0.82f, 0.36f), 4.8f * sparkFade, 0.052f, camPos);
            }
        }

        if (ex.isNuke) {
            // Iconic rising multi-tiered Nuclear Mushroom Cloud + expanding ground shockwave dust ring!
            float stemH = 5.5f + t * 18.0f;
            AppendRadialPuff(vfxVertices_, ex.pos + glm::vec3(0, stemH * 0.45f, 0), coreRad * 0.55f, glm::vec3(0.42f, 0.24f, 0.14f), 0.72f * invT, camPos);
            AppendRadialPuff(vfxVertices_, ex.pos + glm::vec3(0, stemH, 0), coreRad * 1.55f, fireCol, coreAlpha, camPos);
            for (int r = 0; r < 8; ++r) {
                float ra = float(r) * 0.7854f;
                float ringDist = 2.5f + t * 24.0f;
                glm::vec3 rp = ex.pos + glm::vec3(std::cos(ra) * ringDist, 0.9f + t * 1.2f, std::sin(ra) * ringDist);
                AppendRadialPuff(vfxVertices_, rp, 1.8f + t * 2.5f, glm::vec3(0.32f, 0.26f, 0.20f), 0.48f * invT, camPos);
            }
        }
        if (gpuLights_.size() < 32 && t < 0.65f) {
            gpuLights_.push_back({{ex.pos.x, ex.pos.y + 1.6f, ex.pos.z, ex.isNuke ? 70.0f : 14.0f},
                                  {ex.color.r, ex.color.g, ex.color.b, (ex.isNuke ? 110.0f : 16.0f) * invT * invT},
                                  {0.6f, 1.0f, 0.0f, 0.0f}});
        }
    }

    // 5b. Authentic RA2 Expanding Cyan Anti-Submarine Sonar Ping Rings!
    for (const auto& sr : sim.SonarRings()) {
        float t = std::clamp(sr.age / std::max(sr.duration, 0.1f), 0.0f, 1.0f);
        float fade = 1.0f - t;
        float curR = std::max(1.2f, sr.maxRadius * std::sqrt(t));
        float wy = BattlefieldMap::WATER_LEVEL + 0.17f;
        glm::vec3 col = (sr.faction == Faction::Allies) ? glm::vec3(0.22f, 0.92f, 1.0f) : glm::vec3(1.0f, 0.56f, 0.24f);
        const int segs = 36;
        for (int s = 0; s < segs; ++s) {
            float a0 = (float(s) / float(segs)) * 6.2831853f;
            float a1 = (float(s + 1) / float(segs)) * 6.2831853f;
            glm::vec3 p0(sr.center.x + std::cos(a0) * curR, wy, sr.center.z + std::sin(a0) * curR);
            glm::vec3 p1(sr.center.x + std::cos(a1) * curR, wy, sr.center.z + std::sin(a1) * curR);
            AppendBeamShaft(vfxVertices_, p0, p1, col, 4.8f * fade, 0.16f * (0.65f + 0.45f * fade), camPos);
            if (curR > 4.5f) {
                float rIn = curR * 0.72f;
                glm::vec3 q0(sr.center.x + std::cos(a0) * rIn, wy, sr.center.z + std::sin(a0) * rIn);
                glm::vec3 q1(sr.center.x + std::cos(a1) * rIn, wy, sr.center.z + std::sin(a1) * rIn);
                AppendBeamShaft(vfxVertices_, q0, q1, col, 2.2f * fade, 0.08f, camPos);
            }
        }
        if (gpuLights_.size() < 32 && fade > 0.15f) {
            gpuLights_.push_back({{sr.center.x, wy + 1.5f, sr.center.z, sr.maxRadius * 0.9f},
                                  {col.r, col.g, col.b, 16.0f * fade},
                                  {0.6f, 1.0f, 0.0f, 0.0f}});
        }
    }

    // 6. Dynamic Lightweight 3D Weather Flurries: Arctic Snowflakes & Storm Rain Streaks!
    float stormWet = sim.StormWetness();
    bool showRain = (stormWet > 0.05f) || (todPreset == 3u);
    if (showRain) {
        const int rainCount = 96;
        glm::vec3 anchor = camera_.target;
        for (int ri = 0; ri < rainCount; ++ri) {
            uint32_t h0 = uint32_t(ri * 2654435761u + 17u);
            float rx = (Hash1(h0) - 0.5f) * 64.0f;
            float rz = (Hash1(h0 + 13u) - 0.5f) * 64.0f;
            float phase = std::fmod(timeSec * 2.15f + Hash1(h0 + 29u), 1.0f);
            float ry = 26.0f * (1.0f - phase) + 0.5f;
            glm::vec3 pTop = anchor + glm::vec3(rx + phase * 3.2f, ry, rz + phase * 1.4f);
            glm::vec3 pBot = pTop + glm::vec3(0.45f, -2.15f, 0.20f);
            AppendBeamShaft(vfxVertices_, pTop, pBot, glm::vec3(0.68f, 0.82f, 1.0f), 0.72f * std::max(stormWet, 0.65f), 0.032f, camPos);
        }
    } else if (biome_ == BiomePreset::ArcticSnow) {
        const int snowCount = 72;
        glm::vec3 anchor = camera_.target;
        for (int si = 0; si < snowCount; ++si) {
            uint32_t h0 = uint32_t(si * 1664525u + 1013904223u);
            float sx = (Hash1(h0) - 0.5f) * 68.0f + std::sin(timeSec * 0.9f + float(si)) * 1.8f;
            float sz = (Hash1(h0 + 7u) - 0.5f) * 68.0f + std::cos(timeSec * 0.7f + float(si)) * 1.4f;
            float phase = std::fmod(timeSec * 0.28f + Hash1(h0 + 19u), 1.0f);
            float sy = 22.0f * (1.0f - phase) + 0.6f;
            glm::vec3 sp = anchor + glm::vec3(sx + phase * 5.2f, sy, sz);
            float szFlake = 0.085f + 0.055f * Hash1(h0 + 41u);
            AppendRadialPuff(vfxVertices_, sp, szFlake, glm::vec3(0.95f, 0.98f, 1.05f), 0.52f, camPos);
        }
    }

    uint32_t numLights = static_cast<uint32_t>(gpuLights_.size());
    if (gpuLights_.empty()) gpuLights_.push_back({});

    gpuInstances_ = std::move(newInstances);
    prevModels_.resize(gpuInstances_.size());
    for (size_t i = 0; i < gpuInstances_.size(); ++i) prevModels_[i] = gpuInstances_[i].model;

    PopulateFrameUBO(timeSec, frameIdx, width, height, rtxEnabled, splitScreenEnabled, splitScreenX,
                     todPreset, numLights, stormWet);
}

} // namespace ra2r
