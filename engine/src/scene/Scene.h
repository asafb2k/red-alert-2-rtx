#pragma once

#include "core/Types.h"
#include "render/AccelStruct.h"
#include "render/TextureManager.h"
#include "scene/AssetLoader.h"
#include "scene/AssetRegistry.h"
#include "scene/ProceduralAssets.h"
#include "sim/Simulation.h"
#include <string>
#include <vector>

namespace ra2r {

struct SceneActor {
    std::string name;
    int modelIndex = -1;
    glm::vec3 position = glm::vec3(0.0f);
    glm::vec3 rotationDeg = glm::vec3(0.0f);
    glm::vec3 scale = glm::vec3(1.0f);
    glm::vec4 teamColor = glm::vec4(0.85f, 0.10f, 0.08f, 1.0f);
    float turretSpinSpeed = 0.0f;
    bool snapToTerrain = true;
};

struct SceneVfxEmitter {
    std::string type = "tesla_arc";
    glm::vec3 start = glm::vec3(0.0f);
    glm::vec3 end   = glm::vec3(0.0f);
    glm::vec3 color = glm::vec3(0.35f, 0.82f, 1.0f);
    float intensity = 6.0f;
    float width = 0.18f;
};

struct SceneLightDef {
    glm::vec3 position = glm::vec3(0.0f, 5.0f, 0.0f);
    glm::vec3 color = glm::vec3(0.35f, 0.82f, 1.0f);
    float intensity = 18.0f;
    float radius = 28.0f;
    float sourceRadius = 0.65f;
    float pulseSpeed = 0.0f;
};

struct DrawItem {
    uint32_t meshIndex = 0;
    uint32_t gpuInstanceIndex = 0;
    bool isWater = false;
};

struct CameraState {
    glm::vec3 target = glm::vec3(0.0f, 1.5f, 0.0f);
    float distance = 44.0f;
    float yawDeg   = 0.0f;
    float pitchDeg = 46.0f; // Classic RA2 RTS isometric angle (orbitable!)
    float fovDeg   = 38.0f;
    float nearZ    = 0.35f;
    float farZ     = 520.0f;

    glm::vec3 EyePosition() const;
    glm::mat4 ViewMatrix() const;
    glm::mat4 ProjMatrix(float aspect) const;
    void ScreenToRay(float sx, float sy, uint32_t width, uint32_t height,
                     glm::vec3& outOrig, glm::vec3& outDir) const;
};

class Scene {
public:
    // Asset Lab / Scripted Scene JSON mode (100% preserved for per-element turntables & benchmarks!)
    bool LoadAssetLabScene(const std::string& sceneJsonPath,
                           AccelStructManager& accelMgr,
                           TextureManager& texMgr,
                           uint32_t todOverride = 0);

    // Live Playable RTS Battlefield & Showcase mode (backed by Simulation + AssetRegistry!)
    bool InitBattlefield(AccelStructManager& accelMgr,
                         TextureManager& texMgr,
                         const RulesLoader& rules,
                         uint32_t todOverride = 1);

    void UpdateAssetLab(float timeSec, uint32_t frameIdx, uint32_t width, uint32_t height,
                        bool rtxEnabled, bool splitScreenEnabled, float splitScreenX,
                        uint32_t todPreset, const AccelStructManager& accelMgr);

    void SyncFromSimulation(const Simulation& sim,
                            float timeSec, uint32_t frameIdx, uint32_t width, uint32_t height,
                            bool rtxEnabled, bool splitScreenEnabled, float splitScreenX,
                            uint32_t todPreset,
                            const AccelStructManager& accelMgr,
                            TextureManager& texMgr);

    CameraState& Camera() { return camera_; }
    const CameraState& Camera() const { return camera_; }
    void SaveCameraBookmark(int slot);
    bool JumpCameraBookmark(int slot);
    bool HasCameraBookmark(int slot) const;
    const AssetRegistry& Registry() const { return registry_; }

    // Call on hard camera cuts to guarantee zero temporal denoiser ghosting on the next frame!
    void ResetTemporalHistory() {
        hasPrevFrame_ = false;
        forceResetHistory_ = true;
        prevModels_.clear();
    }

    const FrameUBO& GetFrameUBO() const { return frameUBO_; }
    const std::vector<GpuMaterial>& Materials() const { return materials_; }
    const std::vector<GpuInstance>& GpuInstances() const { return gpuInstances_; }
    const std::vector<TlasInstanceInput>& TlasInstances() const { return tlasInstances_; }
    const std::vector<DrawItem>& OpaqueDraws() const { return opaqueDraws_; }
    const std::vector<DrawItem>& WaterDraws() const { return waterDraws_; }
    const std::vector<GpuLight>& Lights() const { return gpuLights_; }
    const std::vector<VfxVertex>& VfxVertices() const { return vfxVertices_; }

    uint32_t DefaultTodPreset() const { return defaultTod_; }
    bool IsBattlefieldMode() const { return battlefieldMode_; }
    void SetBiome(BiomePreset b) { biome_ = b; }
    BiomePreset Biome() const { return biome_; }
    void SetRtSettings(const RtQualitySettings& s) { rtSettings_ = s; }
    const RtQualitySettings& RtSettings() const { return rtSettings_; }

private:
    void PopulateFrameUBO(float timeSec, uint32_t frameIdx, uint32_t width, uint32_t height,
                          bool rtxEnabled, bool splitScreenEnabled, float splitScreenX,
                          uint32_t todPreset, uint32_t activeLightCount, float stormWetness = 0.0f);
    void BuildVfxGeometry(float timeSec, const glm::vec3& camPos,
                          const std::vector<SceneVfxEmitter>& emitters);

    CameraState camera_{};
    CameraBookmarkBank bookmarks_{};
    glm::mat4 prevViewProj_ = glm::mat4(1.0f);
    bool hasPrevFrame_ = false;
    bool forceResetHistory_ = false;
    bool battlefieldMode_ = false;
    BiomePreset biome_ = BiomePreset::Temperate;
    RtQualitySettings rtSettings_{};
    MapId activeMap_ = MapId::RiverCrossing;

    std::vector<GpuMaterial> materials_;
    AssetRegistry registry_;

    // Asset Lab state
    std::vector<LoadedModel> labModels_;
    std::vector<SceneActor> labActors_;
    std::vector<SceneLightDef> labLights_;
    std::vector<SceneVfxEmitter> labVfx_;
    bool labHasTerrain_ = true;
    uint32_t labTerrainMesh_ = 0;
    uint32_t labTerrainMat_ = 0;
    uint32_t labWaterMesh_ = 0;
    uint32_t labWaterMat_ = 0;
    float waterLevel_ = -0.35f;
    uint32_t defaultTod_ = 1;

    // Shared GPU frame lists
    FrameUBO frameUBO_{};
    std::vector<GpuInstance> gpuInstances_;
    std::vector<glm::mat4> prevModels_;
    std::vector<TlasInstanceInput> tlasInstances_;
    std::vector<DrawItem> opaqueDraws_;
    std::vector<DrawItem> waterDraws_;
    std::vector<GpuLight> gpuLights_;
    std::vector<VfxVertex> vfxVertices_;
};

} // namespace ra2r
