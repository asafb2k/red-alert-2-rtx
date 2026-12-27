#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace ra2r {

// 160m x 160m Temperate River Valley Battlefield with Allied West Bank, Soviet East Bank,
// Central River Channel, Reinforced Concrete Highway Bridge, and Ore/Gem Deposits!
class BattlefieldMap {
public:
    static constexpr int   GRID_W = 128;
    static constexpr int   GRID_H = 128;
    static constexpr float HALF_SIZE = 80.0f;
    static constexpr float WORLD_SIZE = 160.0f;
    static constexpr float WATER_LEVEL = -0.35f;

    void Init();

    // Exact terrain surface height (continuous river channel flowing under bridge)
    static float TerrainHeightAt(float x, float z);
    // Exact navigable height for units/buildings (returns bridge deck y=1.25 on bridge, else TerrainHeightAt)
    static float HeightAt(float x, float z);
    static bool  IsOnBridge(float x, float z);
    static bool  IsInRiver(float x, float z);
    static bool  IsRoadOrPad(float x, float z);

    // Grid coordinate helpers
    static glm::ivec2 WorldToCell(float x, float z);
    static glm::vec2  CellToWorld(int cx, int cz);

    bool IsPassable(int cx, int cz) const;
    bool IsBuildable(float x, float z, float radius) const;
    void SetBridgeDestroyed(bool destroyed);
    bool IsBridgeDestroyed() const { return bridgeDestroyed_; }

    // A* pathfinding across terrain & central bridge
    std::vector<glm::vec2> FindPath(glm::vec2 startWorld, glm::vec2 goalWorld) const;

    // Resource harvesting queries
    float HarvestAt(float x, float z, float amount, bool& outIsGem);
    glm::vec2 FindNearestOre(glm::vec2 pos) const;

    // Dynamic Terrain Splat + Persistent Decal 512x512 RGBA8 map
    static constexpr uint32_t SPLAT_RES = 512;
    void PaintTrackRut(float x, float z, float radius = 0.65f);
    void PaintScorchCrater(float x, float z, float radius = 2.8f, float intensity = 0.95f);

    const std::vector<uint8_t>& SplatPixels() const { return splatRGBA_; }
    bool ConsumeSplatDirty() {
        bool d = splatDirty_;
        splatDirty_ = false;
        return d;
    }

private:
    std::vector<uint8_t> passable_;  // 1 = walkable/drivable, 0 = deep water/cliff
    std::vector<float>   oreAmount_; // 0..1000 per cell
    std::vector<uint8_t> oreIsGem_;  // 1 = violet gem (2x credits)

    std::vector<uint8_t> splatRGBA_; // R=asphalt/pad, G=ore/gem, B=track ruts, A=scorch craters
    bool splatDirty_ = true;
    bool bridgeDestroyed_ = false;
};

} // namespace ra2r
