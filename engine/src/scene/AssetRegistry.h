#pragma once

#include "core/Types.h"
#include "render/AccelStruct.h"
#include "render/TextureManager.h"
#include "scene/AssetLoader.h"
#include "sim/RulesLoader.h"

#include <glm/glm.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace ra2r {

struct AssetEntry {
    std::string id;
    int intactModelIdx = -1;
    int lod1ModelIdx = -1;    // optional _lod1.glb for mid/far RTS performance (>62m)
    int damagedModelIdx = -1; // optional _D.glb (<50% HP, or deployed sandbag bunker for all_gi)
    int hulkModelIdx = -1;    // optional _HULK.glb (destroyed charred wreck)
    uint32_t cameoTexIdx = TextureManager::TEX_WHITE;
    bool isRealGlb = false;
    float groundOffsetY = 0.0f; // auto-computed -boundsMin.y so minY sits cleanly on ground
    float autoScale = 1.0f;     // canonical 5.0m/cell RA2 proportion scale
    float scaledMaxXZ = 0.0f;   // resulting world footprint length (meters)
    float scaledHeightY = 0.0f; // resulting world height (meters)
};

struct EnvPropInstance {
    int modelIndex = -1;
    glm::mat4 transform = glm::mat4(1.0f);
    glm::vec4 tint = glm::vec4(0.0f);
    uint32_t extraFlags = 0;
    bool isBridge = false;
};

struct BattlefieldRenderAssets {
    uint32_t terrainMesh[4]{0, 0, 0, 0}; // 0=RiverCrossing, 1=CoastalHarbor, 2=ArcticFjord, 3=DesertOasis
    uint32_t waterMesh = 0;
    uint32_t bridgeMesh = 0;
    uint32_t bridgeRailMesh = 0;
    uint32_t harborBridgePierMesh = 0; // submerged concrete piers for CoastalHarbor dual causeway bridges
    uint32_t fjordBridgePierMesh = 0;  // submerged glacial concrete piers for ArcticFjord dual bridges
    uint32_t crateWoodMesh = 0;        // beveled 3D wood supply crate body (minY = 0.0)
    uint32_t crateBandMesh = 0;        // corner iron straps + lid clasps for 3D Bonus Crates
    uint32_t techPadBaseMesh = 0;      // reinforced concrete oil-pad plinth + fuel tank (minY = 0.0)
    uint32_t techPadTowerMesh = 0;     // industrial steel derrick lattice & pumpjack frame (minY = 0.0)
    uint32_t techPadBeaconMesh = 0;    // team-colored glowing capture beacon crystal & ring
    bool hasRealBridgeProp = false;

    uint32_t terrainMat = 0;
    uint32_t waterMat = 0;
    uint32_t bridgeMat = 0;
    uint32_t bridgeRailMat = 0;
    uint32_t crateWoodMat = 0;
    uint32_t crateBandMat = 0;
    uint32_t techPadBaseMat = 0;
    uint32_t techPadTowerMat = 0;
    uint32_t techPadBeaconMat = 0;
    int techOilDerrickModelIdx = -1;   // Auto-binds real tech_oil_derrick_lod0.glb when Gold-locked!
    int pineTreeModelIdx = -1; // Gold prop_pine_tree_lod0.glb used for Mirage Tank optical disguise!
    int oreModelIdx = -1;
    int gemModelIdx = -1;
    float minOreScale = 0.0f, maxOreScale = 0.0f;
    float minGemScale = 0.0f, maxGemScale = 0.0f;

    uint32_t splatDecalTex = TextureManager::TEX_BLACK;
    // 7 4K PBR Terrain Layers: 0=grass, 1=dirt, 2=pebbles, 3=cliff, 4=asphalt, 5=concrete, 6=ore_gold
    glm::uvec4 terrainLayers[7]{};
    // 4 Multi-Biome Primary/Secondary Ground 4K CC0 PBR Sets: 0=Temperate, 1=ArcticSnow, 2=DesertBasin, 3=UrbanTwilight
    glm::uvec4 biomeGroundLayers[4][2]{};

    std::vector<EnvPropInstance> envProps[4]; // 0=RiverCrossing, 1=CoastalHarbor, 2=ArcticFjord, 3=DesertOasis
};

class AssetRegistry {
public:
    static constexpr float kOreMinScale = 0.36f;
    static constexpr float kOreMaxScale = 0.56f;
    static constexpr float kGemMinScale = 0.36f;
    static constexpr float kGemMaxScale = 0.56f;

    // Canonical 5.0m/cell RA2 target metric length (or height for Infantry) for every registered element!
    static float CanonicalTargetMeters(const UnitDef& def);

    bool Init(AccelStructManager& accelMgr,
              TextureManager& texMgr,
              std::vector<GpuMaterial>& materials,
              const RulesLoader& rules,
              const std::string& assetsRoot = "D:/RA2-Graphics/assets_src");

    bool AuditCanonicalScales(const RulesLoader& rules, std::string& outSummary) const;

    const AssetEntry* Find(const std::string& id) const;
    const std::unordered_map<std::string, AssetEntry>& AllEntries() const { return entries_; }
    const LoadedModel* GetModel(int modelIdx) const {
        return (modelIdx >= 0 && modelIdx < static_cast<int>(models_.size())) ? &models_[modelIdx] : nullptr;
    }

    const BattlefieldRenderAssets& Battlefield() const { return bf_; }
    uint32_t RealGlbCount() const { return realGlbCount_; }
    uint32_t TotalRegistered() const { return static_cast<uint32_t>(entries_.size()); }

private:
    int BuildProceduralFallback(const UnitDef& def,
                                AccelStructManager& accelMgr,
                                uint32_t matArmor, uint32_t matGunmetal, uint32_t matCopper,
                                uint32_t matTeslaGlow, uint32_t matChrome, uint32_t matPrism,
                                uint32_t matConcrete, uint32_t matGlass, uint32_t matRedGlow);

    void BuildBattlefieldGeometry(AccelStructManager& accelMgr,
                                  TextureManager& texMgr,
                                  std::vector<GpuMaterial>& materials,
                                  const std::string& assetsRoot);

    void PopulateEnvironmentProps(AccelStructManager& accelMgr,
                                  TextureManager& texMgr,
                                  std::vector<GpuMaterial>& materials,
                                  const std::string& assetsRoot);

    std::vector<LoadedModel> models_;
    std::unordered_map<std::string, AssetEntry> entries_;
    BattlefieldRenderAssets bf_{};
    uint32_t realGlbCount_ = 0;
};

} // namespace ra2r
