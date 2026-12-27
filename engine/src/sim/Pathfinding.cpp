#include "sim/Pathfinding.h"
#include <algorithm>
#include <cmath>
#include <queue>

namespace ra2r {

namespace {

float Hash2D(float x, float z) {
    float h = std::sin(x * 127.1f + z * 311.7f) * 43758.5453f;
    return h - std::floor(h);
}

float Noise2D(float x, float z) {
    float ix = std::floor(x), iz = std::floor(z);
    float fx = x - ix, fz = z - iz;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float a = Hash2D(ix, iz);
    float b = Hash2D(ix + 1.0f, iz);
    float c = Hash2D(ix, iz + 1.0f);
    float d = Hash2D(ix + 1.0f, iz + 1.0f);
    return (a * (1.0f - fx) + b * fx) * (1.0f - fz) + (c * (1.0f - fx) + d * fx) * fz;
}

float Fbm2(float x, float z) {
    float v = 0.0f, a = 0.5f;
    for (int i = 0; i < 4; ++i) {
        v += a * Noise2D(x, z);
        x *= 2.04f; z *= 2.04f;
        a *= 0.5f;
    }
    return v;
}

float RiverCenterX(float z) {
    return 4.5f * std::sin(z * 0.055f);
}

float HarborBayCenterX(float z) {
    return 2.0f * std::sin(z * 0.038f);
}

float ArcticFjordCenterX(float z) {
    return 3.2f * std::sin(z * 0.045f);
}

float Smooth01(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

bool BattlefieldMap::IsOnBridgeFor(MapId mapId, float x, float z) {
    if (mapId == MapId::CoastalHarbor) {
        // Dual flanking causeway bridges spanning the broad harbor bay at z = -24m & z = +24m!
        bool onSpanZ = (std::fabs(z + 24.0f) < 5.2f) || (std::fabs(z - 24.0f) < 5.2f);
        return onSpanZ && (std::fabs(x) < 24.8f);
    }
    if (mapId == MapId::ArcticFjord) {
        // Dual glacial fjord steel truss bridges at z = -18m & z = +18m!
        bool onSpanZ = (std::fabs(z + 18.0f) < 5.2f) || (std::fabs(z - 18.0f) < 5.2f);
        return onSpanZ && (std::fabs(x) < 21.5f);
    }
    if (mapId == MapId::DesertOasis) {
        return false;
    }
    // Wide reinforced concrete tactical bridge spanning the river at z in [-5.5, +5.5]
    float rx = RiverCenterX(z);
    return (std::fabs(z) < 5.5f && std::fabs(x - rx) < 13.5f);
}

bool BattlefieldMap::IsInRiverFor(MapId mapId, float x, float z) {
    if (IsOnBridgeFor(mapId, x, z)) return false;
    if (mapId == MapId::CoastalHarbor || mapId == MapId::ArcticFjord || mapId == MapId::DesertOasis) {
        return TerrainHeightAtFor(mapId, x, z) < WATER_LEVEL + 0.05f;
    }
    float rx = RiverCenterX(z);
    // Shallow northern & southern rocky crossing fords at z around +/- 42
    if (std::fabs(std::fabs(z) - 42.0f) < 5.5f) return false;
    return std::fabs(x - rx) < 8.5f;
}

bool BattlefieldMap::IsRoadOrPadFor(MapId mapId, float x, float z) {
    if (mapId == MapId::CoastalHarbor) {
        // Dual flanking coastal causeway highways at z = +/-24m + west/east coastal base pads
        if ((std::fabs(z + 24.0f) < 4.5f || std::fabs(z - 24.0f) < 4.5f) && std::fabs(x) < 62.0f) return true;
        if (x > -62.0f && x < -29.0f && std::fabs(z) < 33.5f) return true;
        if (x >  29.0f && x <  62.0f && std::fabs(z) < 33.5f) return true;
        return false;
    }
    if (mapId == MapId::ArcticFjord) {
        // Dual snowy fjord highway corridors at z = +/-18m + West/East glacial outpost pads
        if ((std::fabs(z + 18.0f) < 4.4f || std::fabs(z - 18.0f) < 4.4f) && std::fabs(x) < 62.0f) return true;
        if (x > -62.0f && x < -27.5f && std::fabs(z) < 32.0f) return true;
        if (x >  27.5f && x <  62.0f && std::fabs(z) < 32.0f) return true;
        return false;
    }
    if (mapId == MapId::DesertOasis) {
        // Twin desert canyon highways at z = +/-22m + West/East desert base pads
        if ((std::fabs(z + 22.0f) < 4.5f || std::fabs(z - 22.0f) < 4.5f) && std::fabs(x) < 62.0f) return true;
        if (x > -62.0f && x < -26.0f && std::fabs(z) < 32.0f) return true;
        if (x >  26.0f && x <  62.0f && std::fabs(z) < 32.0f) return true;
        return false;
    }
    // Central East-West tactical highway + expanded Allied/Soviet concrete base aprons (fits all 4 Superweapons + Wave 0-2!)
    if (std::fabs(z) < 4.5f && std::fabs(x) < 62.0f) return true;
    // Allied west base concrete pad
    if (x > -62.0f && x < -19.5f && std::fabs(z) < 32.5f) return true;
    // Soviet east base concrete pad
    if (x > 19.5f && x < 62.0f && std::fabs(z) < 32.5f) return true;
    return false;
}

bool BattlefieldMap::IsOnBridge(float x, float z) { return IsOnBridgeFor(activeMap_, x, z); }
bool BattlefieldMap::IsInRiver(float x, float z)  { return IsInRiverFor(activeMap_, x, z); }
bool BattlefieldMap::IsRoadOrPad(float x, float z){ return IsRoadOrPadFor(activeMap_, x, z); }

float BattlefieldMap::TerrainHeightAtFor(MapId mapId, float x, float z) {
    if (mapId == MapId::DesertOasis) {
        // 4th Playable Map: Desert Canyon Oasis!
        // Sun-baked red-gold desert basin with a glistening RT-reflective Central Oasis Pool (r < ~12m),
        // twin canyon highways at z = +/-22m, flat West/East desert bases, and scenic perimeter canyon mesas!
        float bankNoise = (Fbm2(x * 0.105f + 4.2f, z * 0.105f - 3.6f) - 0.5f) * 2.1f;
        float rOasis = std::sqrt(x * x * 0.92f + z * z * 1.12f) + bankNoise;

        float dWest = std::sqrt((x + 44.0f) * (x + 44.0f) + z * z * 0.85f);
        float dEast = std::sqrt((x - 44.0f) * (x - 44.0f) + z * z * 0.85f);
        float baseFlat = std::min(Smooth01((dWest - 25.0f) / 12.0f), Smooth01((dEast - 25.0f) / 12.0f));
        float passClear = std::min(Smooth01((std::fabs(z + 22.0f) - 4.5f) / 4.5f),
                                   Smooth01((std::fabs(z - 22.0f) - 4.5f) / 4.5f));

        float edgeDist = std::max(std::fabs(x), std::fabs(z));
        float canyonRim = std::max(0.0f, (edgeDist - 54.0f) * 0.44f) * (0.72f + 0.68f * Fbm2(x * 0.055f, z * 0.055f));
        float dunes = (Fbm2(x * 0.046f + 9.1f, z * 0.046f + 6.3f) - 0.44f) * 3.4f * baseFlat * passClear;

        // Flanking low sandstone ridges at x ~ 0, |z| in [34..54] framing the twin canyon chokepoints
        float mesaX = 1.0f - Smooth01((std::fabs(x) - 6.0f) / 10.0f);
        float mesaZ = Smooth01((std::fabs(z) - 31.0f) / 6.0f) * (1.0f - Smooth01((std::fabs(z) - 52.0f) / 8.0f));
        float canyonMesa = mesaX * mesaZ * 4.2f;

        float landY = 0.95f + dunes + canyonRim + canyonMesa;
        // Central Oasis Pool basin (y dips smoothly to -2.45m -> 2.1m crystal-clear RT-reflective desert water!)
        float oasisBlend = Smooth01((rOasis - 8.2f) / 4.8f);
        return -2.45f + (landY - (-2.45f)) * oasisBlend;
    }
    if (mapId == MapId::ArcticFjord) {
        // Dramatic Arctic Snow Fjord: deep navigable glacial sea channel down the center (34-44m wide, 3.5m deep!),
        // pinched by flanking ice-shelf chokepoints near z = +/-18m (spanned by dual steel truss fjord bridges!),
        // framed by crisp snow-covered plateaus & towering alpine perimeter ridges!
        float fjordCx = ArcticFjordCenterX(z);
        float bankNoise = (Fbm2(x * 0.088f + 5.1f, z * 0.088f - 2.9f) - 0.5f) * 2.4f;
        float pinchN = 1.0f - Smooth01(std::fabs(z + 18.0f) / 9.0f);
        float pinchS = 1.0f - Smooth01(std::fabs(z - 18.0f) / 9.0f);
        float fjordHalfW = 20.5f - std::max(pinchN, pinchS) * 3.8f + Smooth01((std::fabs(z) - 34.0f) / 14.0f) * 3.5f;
        float distFjord = std::fabs(x - fjordCx) + bankNoise;

        float dWest = std::sqrt((x + 45.0f) * (x + 45.0f) + z * z * 0.85f);
        float dEast = std::sqrt((x - 45.0f) * (x - 45.0f) + z * z * 0.85f);
        float baseFlat = std::min(Smooth01((dWest - 25.0f) / 12.0f), Smooth01((dEast - 25.0f) / 12.0f));

        float edgeDist = std::max(std::fabs(x), std::fabs(z));
        float mouthClear = Smooth01((std::fabs(x) - 21.0f) / 9.0f);
        float alpineRidge = std::max(0.0f, (edgeDist - 54.0f) * 0.42f) * (0.65f + 0.75f * Fbm2(x * 0.055f, z * 0.055f)) * mouthClear;
        float snowRoll = (Fbm2(x * 0.048f + 11.3f, z * 0.048f + 3.7f) - 0.42f) * 4.4f * baseFlat;

        float landY = 1.15f + snowRoll + alpineRidge;
        float seaBlend = Smooth01((distFjord - (fjordHalfW - 4.8f)) / 6.2f);
        return -3.85f + (landY - (-3.85f)) * seaBlend;
    }
    if (mapId == MapId::CoastalHarbor) {
        // Broad navigable central sea bay channel (46-54m wide!) pre-calibrated for Wave 5 Naval ships,
        // flanked by sandy coastal beaches, dual causeway bridges at z=+/-24m, and Central Rich Gem Island (0,0)!
        float bayCx = HarborBayCenterX(z);
        float bankNoise = (Fbm2(x * 0.095f + 2.7f, z * 0.095f - 4.3f) - 0.5f) * 2.6f;
        // Opens even wider in North/South deep naval basins (|z| > 30m)
        float openHarbor = Smooth01((std::fabs(z) - 27.0f) / 14.0f);
        float bayHalfW = 22.8f + openHarbor * 5.2f;
        float distBay = std::fabs(x - bayCx) + bankNoise;

        // Flatten Allied West & Soviet East coastal plateaus (|x| in 28..60)
        float dWest = std::sqrt((x + 45.0f) * (x + 45.0f) + z * z * 0.85f);
        float dEast = std::sqrt((x - 45.0f) * (x - 45.0f) + z * z * 0.85f);
        float baseFlat = std::min(Smooth01((dWest - 26.0f) / 12.0f), Smooth01((dEast - 26.0f) / 12.0f));

        float edgeDist = std::max(std::fabs(x), std::fabs(z));
        float rimMountain = std::max(0.0f, (edgeDist - 58.0f) * 0.28f) * (0.65f + 0.70f * Fbm2(x * 0.05f, z * 0.05f));
        // Keep northern & southern open sea entrances open (no rim mountains inside the harbor mouth!)
        float harborMouthClear = Smooth01((std::fabs(x) - 24.0f) / 10.0f);
        rimMountain *= harborMouthClear;
        float rolling = (Fbm2(x * 0.042f + 7.3f, z * 0.042f + 13.1f) - 0.45f) * 3.8f * baseFlat;

        float landY = 0.90f + rolling + rimMountain;
        // Smooth coastal beach drop into deep navigable sea basin (y = -3.65m -> 3.30m deep water!)
        float seaBlend = Smooth01((distBay - (bayHalfW - 6.5f)) / 8.5f);
        float y = -3.65f + (landY - (-3.65f)) * seaBlend;

        // Central Rich Gem Island centered at (0, 0) (r <= 8.2m plateau at y = +1.18m, sandy beach out to 12.8m!)
        float rIsl = std::sqrt(x * x * 1.04f + z * z * 0.96f) + bankNoise * 0.65f;
        if (rIsl < 13.2f) {
            float islT = 1.0f - Smooth01((rIsl - 7.8f) / 5.2f);
            float islY = -3.65f + (1.18f - (-3.65f)) * islT;
            y = std::max(y, islY);
        }

        // North & South coastal stone causeway spits linking the Central Gem Island to both flanking bridges (z=+/-24m)
        if (std::fabs(z) < 25.0f && std::fabs(x) < 5.2f) {
            float spitX = 1.0f - Smooth01((std::fabs(x) - 2.6f) / 2.6f);
            float spitZ = 1.0f - Smooth01((std::fabs(z) - 23.0f) / 2.0f);
            float spitY = -3.65f + (0.68f - (-3.65f)) * spitX * spitZ;
            y = std::max(y, spitY);
        }
        return y;
    }

    float rx = RiverCenterX(z);
    // Subtle organic riverbank width meander so shorelines curve naturally
    float bankNoise = (Fbm2(x * 0.11f + 3.1f, z * 0.11f - 5.7f) - 0.5f) * 2.2f;
    float distRiver = std::fabs(x - rx) + bankNoise;

    // Continuous north-south winding river trench flowing cleanly UNDER the steel truss bridge!
    float riverCarve = 0.0f;
    float fordFactor = 1.0f;
    float dFord = std::fabs(std::fabs(z) - 42.0f);
    if (dFord < 7.5f) {
        fordFactor = 0.28f + 0.72f * std::clamp(dFord / 7.5f, 0.0f, 1.0f);
    }

    if (distRiver < 13.8f) {
        float t = std::clamp(distRiver / 13.8f, 0.0f, 1.0f);
        float s = t * t * (3.0f - 2.0f * t);
        riverCarve = -3.1f * (1.0f - s) * fordFactor;
    }

    // Gentle highway embankment approach ONLY outside the river channel (x beyond bridge abutments)
    float roadApproach = 0.0f;
    if (std::fabs(z) < 6.2f && distRiver >= 11.2f && distRiver < 22.0f) {
        float bz = 1.0f - std::clamp((std::fabs(z) - 4.4f) / 1.8f, 0.0f, 1.0f);
        float bx = std::clamp((distRiver - 11.2f) / 2.6f, 0.0f, 1.0f) *
                   (1.0f - std::clamp((distRiver - 15.0f) / 7.0f, 0.0f, 1.0f));
        roadApproach = 0.40f * bz * bx;
    }

    // Flatten Allied West & Soviet East tactical base plateaus (expanded for full 27-Gold base + all 4 Superweapons!)
    float dWest = std::sqrt((x + 40.0f) * (x + 40.0f) + z * z);
    float dEast = std::sqrt((x - 40.0f) * (x - 40.0f) + z * z);
    float baseFlat = std::min(std::clamp((dWest - 32.0f) / 14.0f, 0.0f, 1.0f),
                              std::clamp((dEast - 32.0f) / 14.0f, 0.0f, 1.0f));
    baseFlat = baseFlat * baseFlat * (3.0f - 2.0f * baseFlat);

    // Scenic perimeter hills & valley ridges
    float edgeDist = std::max(std::fabs(x), std::fabs(z));
    float rimMountain = std::max(0.0f, (edgeDist - 54.0f) * 0.32f) * (0.65f + 0.75f * Fbm2(x * 0.05f, z * 0.05f));
    float rolling = (Fbm2(x * 0.042f + 7.3f, z * 0.042f + 13.1f) - 0.45f) * 4.5f * baseFlat;

    return 0.85f + riverCarve + roadApproach + rolling + rimMountain;
}

float BattlefieldMap::TerrainHeightAt(float x, float z) {
    return TerrainHeightAtFor(activeMap_, x, z);
}

float BattlefieldMap::HeightAt(float x, float z) {
    float terrY = TerrainHeightAt(x, z);
    if (activeMap_ == MapId::ArcticFjord) {
        // Dual flanking glacial fjord bridges at z = -18.0m and z = +18.0m (deck flush at y = 1.25m!)
        float dzBridge = std::min(std::fabs(z + 18.0f), std::fabs(z - 18.0f));
        float ax = std::fabs(x);
        if (dzBridge < 5.6f && ax < 23.2f) {
            float blendX = 1.0f - std::clamp((ax - 20.2f) / 3.0f, 0.0f, 1.0f);
            float blendZ = 1.0f - std::clamp((dzBridge - 4.4f) / 1.2f, 0.0f, 1.0f);
            float w = blendX * blendZ;
            if (w > 0.001f) {
                return terrY * (1.0f - w) + 1.25f * w;
            }
        }
        return terrY;
    }
    if (activeMap_ == MapId::CoastalHarbor) {
        // Dual flanking causeway bridges at z = -24.0m and z = +24.0m (deck flush at y = 1.25m!)
        float dzBridge = std::min(std::fabs(z + 24.0f), std::fabs(z - 24.0f));
        float ax = std::fabs(x);
        if (dzBridge < 5.6f && ax < 26.8f) {
            float blendX = 1.0f - std::clamp((ax - 23.5f) / 3.3f, 0.0f, 1.0f);
            float blendZ = 1.0f - std::clamp((dzBridge - 4.4f) / 1.2f, 0.0f, 1.0f);
            float w = blendX * blendZ;
            if (w > 0.001f) {
                return terrY * (1.0f - w) + 1.25f * w;
            }
        }
        // Smooth ramp connecting Central Gem Island spits (|x| < 3.6) up to North/South bridge decks (z = +/-18..20)
        if (ax < 3.8f && std::fabs(z) > 15.0f && std::fabs(z) < 20.5f) {
            float ramp = Smooth01((std::fabs(z) - 15.0f) / 5.0f) * (1.0f - Smooth01((ax - 2.4f) / 1.4f));
            return terrY * (1.0f - ramp) + 1.25f * ramp;
        }
        return terrY;
    }

    float rx = RiverCenterX(z);
    float distRiver = std::fabs(x - rx);

    // Central steel truss bridge deck sits flush at y = 1.25m with smooth road approach ramps
    if (std::fabs(z) < 5.5f && distRiver < 15.0f) {
        float blendX = 1.0f - std::clamp((distRiver - 12.2f) / 2.8f, 0.0f, 1.0f);
        float blendZ = 1.0f - std::clamp((std::fabs(z) - 4.6f) / 0.9f, 0.0f, 1.0f);
        float w = blendX * blendZ;
        if (w > 0.001f) {
            return terrY * (1.0f - w) + 1.25f * w;
        }
    }
    return terrY;
}

glm::ivec2 BattlefieldMap::WorldToCell(float x, float z) {
    int cx = std::clamp(int((x + HALF_SIZE) / WORLD_SIZE * GRID_W), 0, GRID_W - 1);
    int cz = std::clamp(int((z + HALF_SIZE) / WORLD_SIZE * GRID_H), 0, GRID_H - 1);
    return {cx, cz};
}

glm::vec2 BattlefieldMap::CellToWorld(int cx, int cz) {
    float x = -HALF_SIZE + (float(cx) + 0.5f) / float(GRID_W) * WORLD_SIZE;
    float z = -HALF_SIZE + (float(cz) + 0.5f) / float(GRID_H) * WORLD_SIZE;
    return {x, z};
}

void BattlefieldMap::Init(MapId mapId) {
    activeMap_ = mapId;
    bridgeDestroyed_ = false;
    passable_.assign(GRID_W * GRID_H, 1);
    navalPassable_.assign(GRID_W * GRID_H, 0);
    oreAmount_.assign(GRID_W * GRID_H, 0.0f);
    oreIsGem_.assign(GRID_W * GRID_H, 0);
    splatRGBA_.assign(SPLAT_RES * SPLAT_RES * 4, 0);

    bool isHarbor = (mapId == MapId::CoastalHarbor);
    bool isArctic = (mapId == MapId::ArcticFjord);

    // 1. Build navigation grid & ore/gem fields
    std::vector<glm::vec2> oreCenters;
    std::vector<glm::vec2> gemCenters;
    float gemRadius = 6.0f;
    if (isHarbor) {
        oreCenters = {{-44.0f, -44.0f}, {-44.0f, 44.0f}, {44.0f, -44.0f}, {44.0f, 44.0f}};
        gemCenters = {{0.0f, 0.0f}}; // Central Rich Gem Island!
        gemRadius = 7.4f;
    } else if (isArctic) {
        oreCenters = {{-40.0f, -45.0f}, {-40.0f, 45.0f}, {40.0f, -45.0f}, {40.0f, 45.0f}};
        gemCenters = {{-25.5f, 0.0f}, {25.5f, 0.0f}}; // Twin Fjord Overlook Glacial Gem Shelves!
        gemRadius = 5.8f;
    } else {
        oreCenters = {{-34.0f, -39.0f}, {-32.0f, 39.0f}, {34.0f, -39.0f}, {32.0f, 39.0f}};
        gemCenters = {{-16.0f, -26.0f}, {16.0f, 26.0f}};
        gemRadius = 6.0f;
    }

    for (int cz = 0; cz < GRID_H; ++cz) {
        for (int cx = 0; cx < GRID_W; ++cx) {
            glm::vec2 wp = CellToWorld(cx, cz);
            float terrH = TerrainHeightAt(wp.x, wp.y);
            float h = HeightAt(wp.x, wp.y);
            bool inWater = (h < WATER_LEVEL + 0.05f) && !IsOnBridge(wp.x, wp.y);
            bool tooFar = (std::fabs(wp.x) > 68.0f || std::fabs(wp.y) > 68.0f);
            passable_[cz * GRID_W + cx] = (!inWater && !tooFar) ? 1 : 0;
            // Deep navigable water strictly clear of beaches, banks & islands (MoveDomain::Naval!)
            bool deepNaval = (terrH < WATER_LEVEL - 0.65f) && (std::fabs(wp.x) <= 70.0f && std::fabs(wp.y) <= 70.0f);
            navalPassable_[cz * GRID_W + cx] = deepNaval ? 1 : 0;

            if (!inWater && !tooFar && !IsRoadOrPad(wp.x, wp.y)) {
                for (const auto& oc : oreCenters) {
                    if (glm::length(wp - oc) < 9.5f) {
                        oreAmount_[cz * GRID_W + cx] = 800.0f;
                        oreIsGem_[cz * GRID_W + cx] = 0;
                    }
                }
                for (const auto& gc : gemCenters) {
                    if (glm::length(wp - gc) < gemRadius) {
                        oreAmount_[cz * GRID_W + cx] = 1200.0f;
                        oreIsGem_[cz * GRID_W + cx] = 1;
                    }
                }
            }
        }
    }

    // 2. Bake initial 512x512 Terrain Splat Map (R=asphalt/concrete pads, G=ore/gems)
    for (uint32_t py = 0; py < SPLAT_RES; ++py) {
        float wz = -HALF_SIZE + (float(py) + 0.5f) / float(SPLAT_RES) * WORLD_SIZE;
        for (uint32_t px = 0; px < SPLAT_RES; ++px) {
            float wx = -HALF_SIZE + (float(px) + 0.5f) / float(SPLAT_RES) * WORLD_SIZE;
            size_t idx = (py * SPLAT_RES + px) * 4;

            // R: 0.42 = weathered base concrete pad, 0.95 = urban asphalt highway
            auto padWeight = [](float x, float z, float cx, float cz, float hx, float hz) {
                float dx = std::max(0.0f, std::fabs(x - cx) - hx);
                float dz = std::max(0.0f, std::fabs(z - cz) - hz);
                return std::clamp(1.0f - std::sqrt(dx * dx + dz * dz) / 1.4f, 0.0f, 1.0f);
            };
            float padVal = (isHarbor || isArctic)
                ? std::max(padWeight(wx, wz, -45.5f, 0.0f, 16.5f, 31.5f),
                           padWeight(wx, wz,  45.5f, 0.0f, 16.5f, 31.5f))
                : std::max(padWeight(wx, wz, -40.5f, 0.0f, 21.0f, 31.0f),
                           padWeight(wx, wz,  40.5f, 0.0f, 21.0f, 31.0f));
            float roadVal = padVal * 0.44f;
            float roadDz = isHarbor ? std::min(std::fabs(wz + 24.0f), std::fabs(wz - 24.0f))
                         : (isArctic ? std::min(std::fabs(wz + 18.0f), std::fabs(wz - 18.0f))
                                     : std::fabs(wz));
            if (roadDz < 4.5f && std::fabs(wx) < 62.0f && TerrainHeightAt(wx, wz) > WATER_LEVEL + 0.18f) {
                float hwy = std::clamp((4.5f - roadDz) / 0.85f, 0.0f, 1.0f);
                if (hwy > 0.2f) roadVal = std::max(roadVal, 0.68f + 0.30f * hwy);
            }

            // G: Ore (0.45) & Violet Gems (0.95)
            float oreVal = 0.0f;
            if (roadVal < 0.25f && !IsInRiver(wx, wz)) {
                float n = Noise2D(wx * 0.35f, wz * 0.35f);
                for (const auto& oc : oreCenters) {
                    float d = glm::length(glm::vec2(wx, wz) - oc);
                    if (d < 9.5f) {
                        float m = std::clamp((9.5f - d) / 3.0f, 0.0f, 1.0f) * (0.6f + 0.4f * n);
                        oreVal = std::max(oreVal, m * 0.50f);
                    }
                }
                for (const auto& gc : gemCenters) {
                    float d = glm::length(glm::vec2(wx, wz) - gc);
                    if (d < gemRadius) {
                        float m = std::clamp((gemRadius - d) / 2.4f, 0.0f, 1.0f);
                        if (m > 0.22f) oreVal = std::max(oreVal, 0.72f + 0.26f * m);
                    }
                }
            }

            splatRGBA_[idx + 0] = static_cast<uint8_t>(std::clamp(roadVal * 255.0f, 0.0f, 255.0f));
            splatRGBA_[idx + 1] = static_cast<uint8_t>(std::clamp(oreVal * 255.0f, 0.0f, 255.0f));
            splatRGBA_[idx + 2] = 0; // track ruts
            splatRGBA_[idx + 3] = 0; // blast craters
        }
    }
    splatDirty_ = true;
}

bool BattlefieldMap::IsPassable(int cx, int cz) const {
    if (cx < 0 || cz < 0 || cx >= GRID_W || cz >= GRID_H) return false;
    return passable_[cz * GRID_W + cx] != 0;
}

bool BattlefieldMap::IsNavalPassable(int cx, int cz) const {
    if (cx < 0 || cz < 0 || cx >= GRID_W || cz >= GRID_H) return false;
    return !navalPassable_.empty() && navalPassable_[cz * GRID_W + cx] != 0;
}

bool BattlefieldMap::IsDeepWater(float x, float z) const {
    glm::ivec2 c = WorldToCell(x, z);
    return IsNavalPassable(c.x, c.y);
}

void BattlefieldMap::SetBridgeDestroyed(bool destroyed) {
    bridgeDestroyed_ = destroyed;
    for (int cz = 0; cz < GRID_H; ++cz) {
        for (int cx = 0; cx < GRID_W; ++cx) {
            glm::vec2 wp = CellToWorld(cx, cz);
            if (activeMap_ == MapId::CoastalHarbor) {
                float dzB = std::min(std::fabs(wp.y + 24.0f), std::fabs(wp.y - 24.0f));
                if (dzB < 5.4f && std::fabs(wp.x) > 4.2f && std::fabs(wp.x) < 21.5f) {
                    passable_[cz * GRID_W + cx] = destroyed ? 0 : 1;
                }
            } else {
                float rx = RiverCenterX(wp.y);
                if (std::fabs(wp.y) < 5.8f && std::fabs(wp.x - rx) < 9.5f) {
                    passable_[cz * GRID_W + cx] = destroyed ? 0 : 1;
                }
            }
        }
    }
}

bool BattlefieldMap::IsBuildable(float x, float z, float radius) const {
    if (std::fabs(x) > 62.0f || std::fabs(z) > 62.0f) return false;
    if (IsInRiver(x, z) || IsOnBridge(x, z)) return false;
    float h = HeightAt(x, z);
    if (h < WATER_LEVEL + 0.35f) return false;
    // Check slope smoothness under footprint
    float hR = HeightAt(x + radius, z);
    float hL = HeightAt(x - radius, z);
    float hU = HeightAt(x, z + radius);
    float hD = HeightAt(x, z - radius);
    float maxDiff = std::max({std::fabs(hR - h), std::fabs(hL - h), std::fabs(hU - h), std::fabs(hD - h)});
    return maxDiff < 1.35f;
}

std::vector<glm::vec2> BattlefieldMap::FindPath(glm::vec2 startWorld, glm::vec2 goalWorld, MoveDomain domain) const {
    if (domain == MoveDomain::Air) {
        return {goalWorld};
    }

    auto cellPassable = [&](int cx, int cz) -> bool {
        return (domain == MoveDomain::Naval) ? IsNavalPassable(cx, cz) : IsPassable(cx, cz);
    };

    glm::ivec2 s = WorldToCell(startWorld.x, startWorld.y);
    glm::ivec2 g = WorldToCell(goalWorld.x, goalWorld.y);

    // Snap start/goal to nearest passable cell for domain (land for Ground, deep water for Naval!)
    auto snapNearest = [&](glm::ivec2& cell) {
        if (cellPassable(cell.x, cell.y)) return;
        for (int r = 1; r <= 16; ++r) {
            for (int dz = -r; dz <= r; ++dz) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (cellPassable(cell.x + dx, cell.y + dz)) {
                        cell = {cell.x + dx, cell.y + dz};
                        return;
                    }
                }
            }
        }
    };
    snapNearest(s);
    snapNearest(g);
    glm::vec2 snappedGoalWorld = (domain == MoveDomain::Naval && !IsDeepWater(goalWorld.x, goalWorld.y))
                               ? CellToWorld(g.x, g.y) : goalWorld;

    const int N = GRID_W * GRID_H;
    std::vector<float> gScore(N, 1e9f);
    std::vector<int> cameFrom(N, -1);
    std::vector<uint8_t> closed(N, 0);

    auto idxOf = [](int x, int z) { return z * GRID_W + x; };
    auto heur  = [&](int x, int z) {
        float dx = float(x - g.x), dz = float(z - g.y);
        return std::sqrt(dx * dx + dz * dz);
    };

    struct Node {
        float f;
        int id;
        bool operator>(const Node& o) const { return f > o.f; }
    };
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;

    int startId = idxOf(s.x, s.y);
    int goalId  = idxOf(g.x, g.y);
    gScore[startId] = 0.0f;
    open.push({heur(s.x, s.y), startId});

    const int dx8[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    const int dz8[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    const float cost8[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.414f, 1.414f, 1.414f, 1.414f};

    int expanded = 0;
    while (!open.empty() && expanded < 8192) {
        int cur = open.top().id;
        open.pop();
        if (closed[cur]) continue;
        closed[cur] = 1;
        expanded++;

        if (cur == goalId) break;
        int cx = cur % GRID_W, cz = cur / GRID_W;

        for (int k = 0; k < 8; ++k) {
            int nx = cx + dx8[k], nz = cz + dz8[k];
            if (!cellPassable(nx, nz)) continue;
            // Prevent diagonal corner-cutting across dry shore or water edge
            if (k >= 4 && (!cellPassable(cx + dx8[k], cz) || !cellPassable(cx, cz + dz8[k]))) continue;
            int nid = idxOf(nx, nz);
            if (closed[nid]) continue;
            float ng = gScore[cur] + cost8[k];
            if (ng < gScore[nid]) {
                gScore[nid] = ng;
                cameFrom[nid] = cur;
                open.push({ng + heur(nx, nz), nid});
            }
        }
    }

    std::vector<glm::vec2> path;
    if (cameFrom[goalId] == -1 && startId != goalId) {
        if (domain == MoveDomain::Naval) return path; // never force a ship onto dry land!
        path.push_back(snappedGoalWorld);
        return path;
    }

    int cur = goalId;
    while (cur != -1 && cur != startId) {
        path.push_back(CellToWorld(cur % GRID_W, cur / GRID_W));
        cur = cameFrom[cur];
    }
    std::reverse(path.begin(), path.end());

    // Thin waypoints every 2-3 steps for smooth driving/sailing
    size_t stepStride = (domain == MoveDomain::Naval) ? 2 : 3;
    if (path.size() > 4) {
        std::vector<glm::vec2> smooth;
        for (size_t i = 0; i < path.size(); i += stepStride) smooth.push_back(path[i]);
        smooth.push_back(snappedGoalWorld);
        return smooth;
    }
    if (!path.empty()) path.back() = snappedGoalWorld;
    return path;
}

float BattlefieldMap::HarvestAt(float x, float z, float amount, bool& outIsGem) {
    glm::ivec2 c = WorldToCell(x, z);
    int id = c.y * GRID_W + c.x;
    outIsGem = (oreIsGem_[id] != 0);
    float taken = std::min(amount, oreAmount_[id]);
    oreAmount_[id] -= taken;
    return taken;
}

glm::vec2 BattlefieldMap::FindNearestOre(glm::vec2 pos) const {
    float bestD = 1e9f;
    glm::vec2 best = pos;
    for (int cz = 0; cz < GRID_H; ++cz) {
        for (int cx = 0; cx < GRID_W; ++cx) {
            if (oreAmount_[cz * GRID_W + cx] > 10.0f) {
                glm::vec2 wp = CellToWorld(cx, cz);
                float d = glm::length(wp - pos);
                if (d < bestD) {
                    bestD = d;
                    best = wp;
                }
            }
        }
    }
    return best;
}

void BattlefieldMap::PaintTrackRut(float x, float z, float radius) {
    float u = (x + HALF_SIZE) / WORLD_SIZE;
    float v = (z + HALF_SIZE) / WORLD_SIZE;
    int cx = int(u * SPLAT_RES);
    int cz = int(v * SPLAT_RES);
    int radPx = std::max(1, int(radius / WORLD_SIZE * SPLAT_RES));

    for (int dz = -radPx; dz <= radPx; ++dz) {
        int py = cz + dz;
        if (py < 0 || py >= static_cast<int>(SPLAT_RES)) continue;
        for (int dx = -radPx; dx <= radPx; ++dx) {
            int px = cx + dx;
            if (px < 0 || px >= static_cast<int>(SPLAT_RES)) continue;
            float d = std::sqrt(float(dx * dx + dz * dz)) / float(radPx + 1);
            if (d > 1.0f) continue;
            size_t idx = (py * SPLAT_RES + px) * 4;
            int add = int((1.0f - d) * 65.0f);
            splatRGBA_[idx + 2] = static_cast<uint8_t>(std::min(220, int(splatRGBA_[idx + 2]) + add));
        }
    }
    splatDirty_ = true;
}

void BattlefieldMap::PaintScorchCrater(float x, float z, float radius, float intensity) {
    float u = (x + HALF_SIZE) / WORLD_SIZE;
    float v = (z + HALF_SIZE) / WORLD_SIZE;
    int cx = int(u * SPLAT_RES);
    int cz = int(v * SPLAT_RES);
    int radPx = std::max(2, int(radius / WORLD_SIZE * SPLAT_RES));

    for (int dz = -radPx; dz <= radPx; ++dz) {
        int py = cz + dz;
        if (py < 0 || py >= static_cast<int>(SPLAT_RES)) continue;
        for (int dx = -radPx; dx <= radPx; ++dx) {
            int px = cx + dx;
            if (px < 0 || px >= static_cast<int>(SPLAT_RES)) continue;
            float d = std::sqrt(float(dx * dx + dz * dz)) / float(radPx + 1);
            if (d > 1.0f) continue;
            size_t idx = (py * SPLAT_RES + px) * 4;
            float falloff = (1.0f - d * d) * intensity;
            splatRGBA_[idx + 3] = static_cast<uint8_t>(std::max(int(splatRGBA_[idx + 3]), int(falloff * 255.0f)));
        }
    }
    splatDirty_ = true;
}

} // namespace ra2r
