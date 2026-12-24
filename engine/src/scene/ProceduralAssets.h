#pragma once

#include "core/Types.h"
#include "render/AccelStruct.h"
#include "render/TextureManager.h"
#include "scene/AssetLoader.h"
#include <vector>

namespace ra2r {

struct ProceduralShowcaseAssets {
    uint32_t terrainMesh = 0;
    uint32_t waterMesh = 0;
    uint32_t terrainMat = 0;
    uint32_t waterMat = 0;

    // Articulated high-poly Rhino-style Heavy Tank (HULL + TURRET + BARREL)
    LoadedModel tankModel;
    // High-poly Soviet Tesla Coil tower
    LoadedModel teslaModel;
    // High-poly Allied Prism Tower
    LoadedModel prismModel;
    // Calibrated PBR Sphere Showcase Pedestal (Chrome, Gold, Clearcoat Armor, Obsidian Glass, Matte Olive)
    LoadedModel pbrGalleryModel;
};

class ProceduralAssets {
public:
    static ProceduralShowcaseAssets BuildShowcase(AccelStructManager& accelMgr,
                                                  TextureManager& texMgr,
                                                  std::vector<GpuMaterial>& materials,
                                                  float waterLevel);

    // Terrain height query so units & structures sit cleanly on ground
    static float EvalTerrainHeight(float x, float z);

private:
    static void AppendUVSphere(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                               glm::vec3 center, float radius, uint32_t segsU, uint32_t segsV);
    static void AppendCylinder(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                               glm::vec3 base, float rBottom, float rTop, float height,
                               uint32_t radialSegs, uint32_t heightSegs, bool capEnds = true);
    static void AppendTorus(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                            glm::vec3 center, float majorR, float minorR, uint32_t majorSegs, uint32_t minorSegs);
    static void AppendBeveledBox(std::vector<Vertex>& verts, std::vector<uint32_t>& idxs,
                                 glm::vec3 center, glm::vec3 halfExtents, uint32_t subdiv = 6);
};

} // namespace ra2r
