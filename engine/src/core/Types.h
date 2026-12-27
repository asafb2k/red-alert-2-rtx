#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace ra2r {

// 48-byte GPU vertex layout (matches GLSL VertexBuffer buffer_reference_align=16)
struct alignas(16) Vertex {
    glm::vec3 pos;      float u;
    glm::vec3 normal;   float v;
    glm::vec4 tangent;  // xyz = tangent, w = handedness (+1 / -1)
};
static_assert(sizeof(Vertex) == 48, "Vertex must be 48 bytes");

// 3D VFX billboard/beam vertex
struct VfxVertex {
    glm::vec3 pos;
    glm::vec2 uv;
    glm::vec4 color; // HDR linear color + alpha (<0 = soft radial puff, >0 = plasma beam/arc)
};

// Instance flags
constexpr uint32_t INST_FLAG_TERRAIN      = 1u << 0;
constexpr uint32_t INST_FLAG_WATER        = 1u << 1;
constexpr uint32_t INST_FLAG_ALPHA_MASK   = 1u << 2;
constexpr uint32_t INST_FLAG_DOUBLE_SIDED = 1u << 3;
constexpr uint32_t INST_FLAG_CAST_SHADOW  = 1u << 4;
constexpr uint32_t INST_FLAG_GLASS        = 1u << 5;
constexpr uint32_t INST_FLAG_SELECTED     = 1u << 6;
constexpr uint32_t INST_FLAG_LOW_POWER    = 1u << 7;

// 176-byte GPU instance descriptor (matches GLSL GpuInstance)
struct alignas(16) GpuInstance {
    uint64_t vertexAddr = 0;
    uint64_t indexAddr  = 0;
    uint32_t materialIdx = 0;
    uint32_t flags = INST_FLAG_CAST_SHADOW;
    uint32_t objectId = 0;
    float    clipWorldY = -1000.0f; // > -900 enables bottom-up construction clip-plane reveal
    glm::vec4 teamColor = glm::vec4(0.85f, 0.12f, 0.10f, 0.0f); // rgb = linear faction color, a = mask boost
    glm::mat4 model = glm::mat4(1.0f);
    glm::mat4 prevModel = glm::mat4(1.0f);
};
static_assert(sizeof(GpuInstance) == 176, "GpuInstance must be 176 bytes");

// Material flags
constexpr uint32_t MAT_FLAG_HAS_ALB   = 1u << 0;
constexpr uint32_t MAT_FLAG_HAS_NRM   = 1u << 1;
constexpr uint32_t MAT_FLAG_HAS_ORM   = 1u << 2;
constexpr uint32_t MAT_FLAG_HAS_EMS   = 1u << 3;
constexpr uint32_t MAT_FLAG_HAS_HCM   = 1u << 4;
constexpr uint32_t MAT_FLAG_TERRAIN   = 1u << 5;
constexpr uint32_t MAT_FLAG_GLASS     = 1u << 6;
constexpr uint32_t MAT_FLAG_ALPHA_CUT = 1u << 7;

// 96-byte GPU material descriptor (matches GLSL GpuMaterial)
struct alignas(16) GpuMaterial {
    glm::vec4 baseColorFactor = glm::vec4(1.0f);
    glm::vec4 emissiveFactor  = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f); // rgb + intensity
    glm::vec4 pbrParams       = glm::vec4(0.45f, 0.0f, 1.0f, 0.0f); // roughness, metallic, aoStrength, clearcoat
    glm::uvec4 tex0           = glm::uvec4(0, 1, 2, 3); // alb, nrm, orm, ems
    glm::uvec4 tex1           = glm::uvec4(3, 0, 0x3F800000u, 0x3F000000u); // hcm, flags, uvScale(floatbits), alphaCutoff(floatbits)
    glm::vec4 extra           = glm::vec4(1.5f, 0.10f, 1.05f, 0.0f); // ior, glassF0, teamBoost, pad
};
static_assert(sizeof(GpuMaterial) == 96, "GpuMaterial must be 96 bytes");

// 48-byte GPU dynamic emissive light (matches GLSL GpuLight)
struct alignas(16) GpuLight {
    glm::vec4 posRadius       = glm::vec4(0.0f, 5.0f, 0.0f, 25.0f);
    glm::vec4 colorIntensity  = glm::vec4(0.3f, 0.75f, 1.0f, 18.0f);
    glm::vec4 params          = glm::vec4(0.6f, 1.0f, 0.0f, 0.0f); // sourceRadius, castShadow, type, pad
};
static_assert(sizeof(GpuLight) == 48, "GpuLight must be 48 bytes");

// Frame Uniform Buffer (matches GLSL FrameUBO std140)
struct alignas(16) FrameUBO {
    glm::mat4 view;
    glm::mat4 proj;
    glm::mat4 viewProj;
    glm::mat4 invView;
    glm::mat4 invProj;
    glm::mat4 invViewProj;
    glm::mat4 prevViewProj;
    glm::vec4 cameraPosTime;      // xyz = camPos, w = time
    glm::vec4 sunDirAngle;        // xyz = normalized sun dir, w = angular radius (rad)
    glm::vec4 sunColorIntensity;  // rgb = color, w = intensity
    glm::vec4 skyZenithExposure;  // rgb = zenith, w = exposure
    glm::vec4 skyHorizonFog;      // rgb = horizon, w = fogDensity
    glm::vec4 groundAmbient;      // rgb = ground bounce tint, w = ambientIntensity
    glm::vec4 rtParams;           // x = rtxEnabled, y = splitEnabled, z = splitX, w = frameIdxFloat
    glm::vec4 rtQuality;          // x = shadowRays, y = aoRays, z = aoRadius, w = giStrength
    glm::vec4 waterParams;        // x = waterLevel, y = waveStrength, z = mirrorStrength, w = clarity
    glm::vec4 resolutionParams;   // x = width, y = height, z = 1/w, w = 1/h
    glm::vec4 lookParams;         // x = contrast, y = saturation, z = sharpen, w = bloomIntensity
    glm::uvec4 counts;            // x = numLights, y = numInstances, z = frameIdx, w = todPreset
    glm::uvec4 terrainTexIds;     // x = splatDecalTex, y = unused, z = unused, w = unused
    glm::vec4  terrainBounds;     // x = minX, y = minZ, z = invSizeX, w = invSizeZ
    glm::uvec4 terrainLayers[7];  // [0]=grass, [1]=dirt, [2]=shore_pebbles, [3]=cliff_rock, [4]=road_asphalt, [5]=base_concrete, [6]=ore_gold (xyz=alb,nrm,orm)
};

enum class GameMode {
    Menu,
    Showcase,
    Skirmish,
    AssetLab
};

enum class Faction {
    Allies = 0,
    Soviet = 1,
    Neutral = 2
};

enum class BiomePreset {
    Temperate     = 0,
    ArcticSnow    = 1,
    DesertBasin   = 2,
    UrbanTwilight = 3
};

enum class MapId {
    RiverCrossing = 0,
    CoastalHarbor = 1,
    ArcticFjord   = 2,
    DesertOasis   = 3
};

enum class MoveDomain {
    Ground = 0,
    Air    = 1,
    Naval  = 2
};

enum class AiDifficulty {
    Easy   = 0,
    Normal = 1,
    Brutal = 2
};

struct SkirmishSettings {
    Faction playerFaction = Faction::Allies;
    BiomePreset biome = BiomePreset::Temperate;
    MapId mapId = MapId::RiverCrossing;
    int startingCredits = 10000;
    AiDifficulty difficulty = AiDifficulty::Normal;
    bool superweaponsEnabled = true;
    bool cratesEnabled = true;
};

struct BattleAudioEvent {
    float t = 0.0f;
    std::string type;
    glm::vec3 pos = glm::vec3(0.0f);
    float intensity = 1.0f;
};

struct AppConfig {
    uint32_t width = 1920;
    uint32_t height = 1080;
    uint32_t frames = 0;          // 0 = interactive until window closes
    std::string scenePath = "";
    std::string outDir = "";
    std::string mode = "menu";    // menu | showcase | skirmish | scene
    std::string faction = "allies"; // allies | soviet
    std::string biome = "temperate"; // temperate | snow | desert | urban
    std::string mapName = "river";   // river | harbor
    bool headless = false;
    bool turntable = false;
    bool splitWipe = false;
    bool benchmark = false;
    bool validate = false;
    bool rtxEnabled = true;
    bool captureClean = false;    // hides HUD for clean marketing captures
    bool forceHud = false;        // renders HUD even in headless capture
    uint32_t todPreset = 1;       // 1 = Midday, 2 = Golden Dusk, 3 = Storm, 4 = Night
    uint32_t warmupFrames = 8;
    bool saveAllFrames = false;
    uint32_t videoFrames = 0;     // --video-frames <N>: dump N deterministic sequential PNGs
    uint32_t videoFps = 60;       // --fps 30|60: fixed sim/camera timestep for video capture
    bool cinematicOrbit = false;  // --orbit: smooth cinematic camera orbit during showcase/video
    bool battleReel = false;      // --battle-reel: 35.5s scripted 5-act viral battle showcase + NVENC pipe
    bool trailer32Gold = false;   // --trailer-32gold: 30.5s v2 Master 32/32 Gold-Lock trailer capture (+4s end card)
    bool proofDemo = false;       // --proof-demo: automated gameplay/deploy/damage/superweapon self-test + 4K proof still
    bool sigProof = false;        // --sig-proof: 4K proof showcase of Prism chaining, Prism split beams & Mirage tree ambush!
    bool bridgeProof = false;     // --bridge-proof: 4K proof showcase of destructible bridge collapse + Force-Fire + QuickSave!
    bool harborProof = false;     // --harbor-proof: 4K proof showcase of Coastal Harbor Basin (dual bridges, Gem island, RT water!)
    bool sentryHarborProof = false; // --sentry-harbor-proof: 4K proof of Gold #35 sov_sentry_gun v1.6 on Coastal Harbor Basin!
    bool demoTruckProof = false;    // --demotruck-proof: 4K proof of Gold #36 sov_demo_truck v2.4 + Tactical-Nuke Detonation!
    bool dreadnoughtProof = false;  // --dreadnought-proof: 4K proof of Gold #37 sov_dreadnought v3.6 sailing in Coastal Harbor Basin!
    bool lineupProof = false;       // --lineup-proof: 4K canonical 5.0m/cell RA2 scale & proportion lineup along Coastal Harbor!
    bool flakProof = false;         // --flak-proof: 4K proof of Gold #38 sov_flak_cannon v1.5 AA flak airbursts over Coastal Harbor!
    bool airwarProof = false;       // --airwar-proof: 4K proof of Air Command 4-pad Harrier VTOL sorties, Kirov bombing & Unit Card!
    bool arcticProof = false;       // --arctic-proof: 4K proof of 3rd map Arctic Snow Fjord, Bonus Crates & Squad Formations!
    bool techProof = false;         // --tech-proof: 4K proof of Neutral Tech Oil Pad Capture (+$25/s), X Scatter vs Kirov & Veteran Hotkeys!
    bool wipeProof = false;         // --wipe-proof: Fresh 38-Gold-Stamp 4K RTX OFF | RTX ON Split-Screen Coastal Harbor Showcase!
    bool polishProof = false;       // --polish-proof: 4K proof of Building Unfold, Unit Stances & Live F4 Vulkan RT Profiler!
    bool typhoonProof = false;      // --typhoon-proof: 4K proof of Gold #39 sov_typhoon v1.3 Stealth Dive/Surface & Torpedoes!
    bool sonarProof = false;        // --sonar-proof: 4K proof of Pure-PBR 3D Corner Brackets & Anti-Sub Sonar Ping Reveal!
    bool mcvProof = false;          // --mcv-proof: 4K proof of Gold #40 sov_mcv v2.5 Drive, Deploy -> sov_conyard Unfold & Pack-Up!
    bool depotGapProof = false;     // --depot-gap-proof: 4K proof of Gold #41 all_service_depot Repair Pad + Gold #42 all_gap_generator Shroud!
    bool skirmishLoopProof = false; // --skirmish-loop-proof: 4K proof of 5x Queue, Rally Flag, Chrono Miner Warp, Squad Tabs [1..9] & AI Director!
    bool veterancyProof = false;    // --veterancy-proof: 4K proof of Elite (***) Veterancy, Low-Power Consequences & Skirmish Setup!
    bool repairSellProof = false;   // --repair-sell-proof: 4K proof of REPAIR Wrench [K], SELL Reverse-Unfold [L], Tooltips & Minimap!
    bool centurionProof = false;    // --centurion-proof: 100/100 Centurion 4K proof (Collapsed Bridge, [Z] Waypoints, Harrier Pip, Elite ***)!
    bool baseAttackProof = false;   // --base-attack-proof: 104/104 4K proof (Base-Under-Attack Red Radar Ping, Force-Fire & Alt+RMB Patrol)!
    bool garrisonProof = false;     // --garrison-proof: 108/108 4K proof (Urban Garrison [4/5] Fortified Fire + [F11] Live Scoreboard)!
    bool desertEngineerProof = false; // --desert-engineer-proof: 112/112 4K proof (4th Map Desert Canyon Oasis + Engineer Capture/Repair)!
    bool superweaponClashProof = false; // --superweapon-clash-proof: 116/116 4K proof (All 4 Superweapons + Procedural Cameos)!
    bool desertTurquoiseProof = false; // --desert-turquoise-proof: 120/120 4K proof (Turquoise Desert Oasis + Procedural Engineer Cameo)!
    bool battleReelV3 = false;         // --battle-reel-v3: Native 4K60 5-Shot Multi-Map Live Hardware-RT Trailer Choreography!
    bool teslaTrooperProof = false;    // --tesla-trooper-proof: 124/124 4K proof (Gold #43 sov_tesla_trooper + Tesla Coil Supercharge)!
    bool sovDepotProof = false;        // --sov-depot-proof: 128/128 4K proof (Gold #44 sov_service_depot NADEPT + Slewing Crane)!
    bool mirageRtSettingsProof = false; // --mirage-rtsettings-proof: 132/132 4K proof (Mirage Tree Ambush + [F5] RT Settings Panel)!
    bool harrierSpyProof = false;      // --harrier-spy-proof: 136/136 4K proof (Gold #45 all_harrier v1.7 VTOL + Allied Spy Infiltration)!
    bool cratesMicroProof = false;     // --crates-micro-proof: 140/140 4K proof (Battlefield Crates + [A] Attack-Move + [X] Scatter)!
    bool prismChainProof = false;      // --prism-chain-proof: 144/144 4K proof (3-Tower Prism Chain x3 + Post-Match Debrief)!
    bool cloningVatsProof = false;     // --cloning-vats-proof: 148/148 4K proof (Gold #46 sov_cloning_vats NACLON + Bonus Clone)!
    bool nuclearReactorProof = false;  // --nuclear-reactor-proof: 152/152 4K proof (Gold #47 sov_nuclear_reactor NANRCT + Meltdown Fallout)!
};

struct RtQualitySettings {
    bool rtxMaster = true;
    bool softShadows = true;
    bool specularReflections = true;
    bool rtgiBounce = true;
    bool denoiser = true;
    bool bloom = true;
    int  preset = 0; // 0 = ULTRA RT (4K), 1 = BALANCED RT, 2 = RASTER ONLY

    void ApplyPreset(int p) {
        preset = p;
        if (p == 0) {
            rtxMaster = true; softShadows = true; specularReflections = true;
            rtgiBounce = true; denoiser = true; bloom = true;
        } else if (p == 1) {
            rtxMaster = true; softShadows = true; specularReflections = true;
            rtgiBounce = false; denoiser = true; bloom = true;
        } else {
            rtxMaster = false; softShadows = false; specularReflections = false;
            rtgiBounce = false; denoiser = false; bloom = true;
        }
    }
};

struct PassTimingsMs {
    double tlasBuildMs = 0.0;
    double gbufferMs = 0.0;
    double rtLightingMs = 0.0;
    double denoiseMs = 0.0;
    double vfxBloomCompositeMs = 0.0;
    double totalGpuMs = 0.0;
};

struct EngineStats {
    uint32_t blasCount = 0;
    uint32_t tlasInstances = 0;
    uint64_t totalBlasTriangles = 0;
    uint64_t totalTlasTriangles = 0;
    uint64_t blasOriginalBytes = 0;
    uint64_t blasCompactedBytes = 0;
    PassTimingsMs timings{};
};

struct CameraBookmark {
    bool set = false;
    glm::vec3 target = glm::vec3(0.0f, 1.5f, 0.0f);
    float distance = 44.0f;
    float yawDeg   = 0.0f;
    float pitchDeg = 46.0f;
};

struct CameraBookmarkBank {
    CameraBookmark slots[4]{};
    void Save(int slot, const glm::vec3& target, float distance, float yawDeg, float pitchDeg) {
        if (slot < 0 || slot >= 4) return;
        slots[slot] = {true, target, distance, yawDeg, pitchDeg};
    }
    bool Recall(int slot, glm::vec3& target, float& distance, float& yawDeg, float& pitchDeg) const {
        if (slot < 0 || slot >= 4 || !slots[slot].set) return false;
        target   = slots[slot].target;
        distance = slots[slot].distance;
        yawDeg   = slots[slot].yawDeg;
        pitchDeg = slots[slot].pitchDeg;
        return true;
    }
    bool Has(int slot) const { return (slot >= 0 && slot < 4) && slots[slot].set; }
};

} // namespace ra2r
