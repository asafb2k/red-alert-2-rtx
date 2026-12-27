#include "core/Log.h"
#include "core/Types.h"
#include "audio/AudioEngine.h"
#include "render/VulkanContext.h"
#include "render/AccelStruct.h"
#include "render/TextureManager.h"
#include "render/Renderer.h"
#include "scene/Scene.h"
#include "sim/Simulation.h"
#include "sim/SkirmishAI.h"
#include "ui/HudOverlay.h"

#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>

namespace {

void PrintUsage() {
    printf(
        "Red Alert 2 2026 AAA 4K Hardware Ray-Tracing Engine (ra2r.exe)\n"
        "Usage:\n"
        "  ra2r.exe [options]\n\n"
        "Modes:\n"
        "  --mode menu|showcase|skirmish|scene   Startup mode (default: menu in GUI, showcase in headless)\n"
        "  --faction allies|soviet               Player faction for skirmish mode (default: allies)\n"
        "  --biome temperate|snow|desert|urban   4K PBR biome preset (default: temperate)\n"
        "  --map river|harbor                    Skirmish map: River Crossing or Coastal Harbor Basin\n"
        "  --scene <file.json>                   Asset Lab JSON (loads arbitrary .glb assets & turntables)\n\n"
        "Render & Capture Options:\n"
        "  --width <px>            Render width  (default: 1920, 4K = 3840)\n"
        "  --height <px>           Render height (default: 1080, 4K = 2160)\n"
        "  --frames <N>            Run N frames scripted and exit (0 = interactive)\n"
        "  --out <dir>             Output directory for 4K PNGs & benchmark.json\n"
        "  --headless              Run completely offscreen without creating a window\n"
        "  --capture               Clean capture mode (hides all HUD/top bars)\n"
        "  --hud                   Render 4K RA2 Tactical HUD even in headless capture\n"
        "  --turntable             Orbit camera 360 degrees across frames\n"
        "  --split-wipe            Enable live RTX OFF <| |> RTX ON split-screen wipe\n"
        "  --save-all              Save every frame PNG after warmup\n"
        "  --video-frames <N>      Dump N sequential frames (frame_0000.png..) for FFmpeg NVENC video\n"
        "  --fps <30|60>           Fixed simulation/camera FPS for --video-frames (default: 60)\n"
        "  --orbit                 Smooth cinematic camera orbit sweep during showcase/video\n"
        "  --battle-reel           35.5s 5-act scripted viral battle showcase (direct 4K60 NVENC pipe + events JSON)\n"
        "  --trailer-32gold        30.5s v2 Master 32/32 Gold-Lock trailer capture (flyovers + RTX wipe + battle + HUD)\n"
        "  --benchmark             Measure & print detailed per-pass GPU timings + FPS\n"
        "  --validate              Enable VK_LAYER_KHRONOS_validation\n"
        "  --rtx <0|1>             Start with hardware RT on (1) or off (0)\n"
        "  --tod <1..4>            Time-of-day: 1=Midday, 2=Golden Dusk, 3=Storm, 4=Night\n"
        "  --warmup <N>            Temporal accumulation warmup frames (default: 10)\n"
        "  --help                  Show this help\n"
    );
}

ra2r::AppConfig ParseArgs(int argc, char** argv) {
    ra2r::AppConfig cfg{};
    bool explicitMode = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto nextVal = [&]() -> std::string {
            return (i + 1 < argc) ? std::string(argv[++i]) : "";
        };
        if (a == "--help" || a == "-h") { PrintUsage(); std::exit(0); }
        else if (a == "--mode")       { cfg.mode = nextVal(); explicitMode = true; }
        else if (a == "--faction")    { cfg.faction = nextVal(); }
        else if (a == "--biome")      { cfg.biome = nextVal(); }
        else if (a == "--map")        { cfg.mapName = nextVal(); }
        else if (a == "--scene")      { cfg.scenePath = nextVal(); if (!explicitMode) cfg.mode = "scene"; }
        else if (a == "--width")      { cfg.width = static_cast<uint32_t>(std::stoul(nextVal())); }
        else if (a == "--height")     { cfg.height = static_cast<uint32_t>(std::stoul(nextVal())); }
        else if (a == "--frames")     { cfg.frames = static_cast<uint32_t>(std::stoul(nextVal())); }
        else if (a == "--out")        { cfg.outDir = nextVal(); }
        else if (a == "--headless")   { cfg.headless = true; }
        else if (a == "--capture")    { cfg.captureClean = true; }
        else if (a == "--hud")        { cfg.forceHud = true; }
        else if (a == "--turntable")  { cfg.turntable = true; }
        else if (a == "--split-wipe") { cfg.splitWipe = true; }
        else if (a == "--save-all")     { cfg.saveAllFrames = true; }
        else if (a == "--video-frames") { cfg.videoFrames = static_cast<uint32_t>(std::stoul(nextVal())); cfg.saveAllFrames = true; cfg.captureClean = true; cfg.headless = true; }
        else if (a == "--fps")          { cfg.videoFps = std::clamp<uint32_t>(static_cast<uint32_t>(std::stoul(nextVal())), 15u, 120u); }
        else if (a == "--orbit")        { cfg.cinematicOrbit = true; }
        else if (a == "--battle-reel")  { cfg.battleReel = true; cfg.captureClean = true; cfg.headless = true; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--trailer-32gold") { cfg.trailer32Gold = true; cfg.captureClean = true; cfg.headless = true; cfg.mode = "skirmish"; explicitMode = true; }
        else if (a == "--proof-demo")   { cfg.proofDemo = true; cfg.captureClean = true; cfg.headless = true; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--sig-proof")    { cfg.sigProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--bridge-proof") { cfg.bridgeProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--harbor-proof") { cfg.harborProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--sentry-harbor-proof") { cfg.sentryHarborProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--demotruck-proof") { cfg.demoTruckProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--dreadnought-proof") { cfg.dreadnoughtProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--lineup-proof") { cfg.lineupProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--flak-proof") { cfg.flakProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--airwar-proof") { cfg.airwarProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--arctic-proof") { cfg.arcticProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "arctic"; cfg.biome = "snow"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--tech-proof") { cfg.techProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--wipe-proof") { cfg.wipeProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.splitWipe = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--polish-proof") { cfg.polishProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--typhoon-proof") { cfg.typhoonProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--sonar-proof") { cfg.sonarProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "harbor"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--mcv-proof") { cfg.mcvProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--depot-gap-proof") { cfg.depotGapProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--skirmish-loop-proof") { cfg.skirmishLoopProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--veterancy-proof") { cfg.veterancyProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--repair-sell-proof") { cfg.repairSellProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--centurion-proof") { cfg.centurionProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--base-attack-proof") { cfg.baseAttackProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--garrison-proof") { cfg.garrisonProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--desert-engineer-proof") { cfg.desertEngineerProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "desert"; cfg.biome = "desert"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--superweapon-clash-proof") { cfg.superweaponClashProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--desert-turquoise-proof") { cfg.desertTurquoiseProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "desert"; cfg.biome = "desert"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--tesla-trooper-proof") { cfg.teslaTrooperProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--sov-depot-proof") { cfg.sovDepotProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--mirage-rtsettings-proof") { cfg.mirageRtSettingsProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--harrier-spy-proof") { cfg.harrierSpyProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--crates-micro-proof") { cfg.cratesMicroProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--prism-chain-proof") { cfg.prismChainProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "allies"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--cloning-vats-proof") { cfg.cloningVatsProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--nuclear-reactor-proof") { cfg.nuclearReactorProof = true; cfg.proofDemo = true; cfg.forceHud = true; cfg.headless = true; cfg.faction = "soviet"; cfg.mapName = "river"; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--battle-reel-v3") { cfg.battleReelV3 = true; cfg.forceHud = true; cfg.headless = true; cfg.mode = "showcase"; explicitMode = true; }
        else if (a == "--benchmark")    { cfg.benchmark = true; }
        else if (a == "--validate")   { cfg.validate = true; }
        else if (a == "--rtx")        { cfg.rtxEnabled = (std::stoi(nextVal()) != 0); }
        else if (a == "--tod")        { cfg.todPreset = static_cast<uint32_t>(std::stoul(nextVal())); }
        else if (a == "--warmup")     { cfg.warmupFrames = static_cast<uint32_t>(std::stoul(nextVal())); }
    }
    if (cfg.videoFrames > 0) {
        cfg.frames = cfg.warmupFrames + cfg.videoFrames;
        if (!explicitMode && cfg.scenePath.empty()) cfg.mode = "showcase";
    }
    if (cfg.frames > 0 && !cfg.outDir.empty()) cfg.headless = true;
    if (cfg.benchmark && cfg.frames == 0) { cfg.frames = 64; cfg.headless = true; }
    if (cfg.headless && !explicitMode && cfg.scenePath.empty()) cfg.mode = "showcase";
    return cfg;
}

std::string ResolveShaderDir(const char* argv0) {
    std::filesystem::path exeDir = std::filesystem::path(argv0).parent_path();
    auto beside = exeDir / "shaders";
    if (std::filesystem::exists(beside / "rt_lighting.comp.spv")) return beside.string();
    return RA2R_SHADER_DIR;
}

std::string ResolveScenePath(const std::string& requested, const char* argv0) {
    if (!requested.empty() && std::filesystem::exists(requested)) return requested;
    std::filesystem::path exeDir = std::filesystem::path(argv0).parent_path();
    auto beside = exeDir / "scenes" / "self_test_showcase.json";
    if (std::filesystem::exists(beside)) return beside.string();
    return std::string(RA2R_SCENE_DIR) + "/self_test_showcase.json";
}

struct InteractiveContext {
    ra2r::HudInputState* hudState = nullptr;
    ra2r::HudOverlay* hud = nullptr;
    ra2r::Simulation* sim = nullptr;
    ra2r::Scene* scene = nullptr;
    ra2r::SpatialAudioEngine* audio = nullptr;
    bool paused = false;
    bool draggingOrbit = false;
    double lastMouseX = 0.0, lastMouseY = 0.0;
    double lastLeftClickTime = -10.0;
    uint32_t lastClickedEntity = 0;
    int lastGroupKey = -1;
    double lastGroupKeyTime = -10.0;
};

int EvalBattleReelCamera(float tSec, ra2r::CameraState& cam) {
    auto smooth01 = [](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    auto lerpV3 = [](glm::vec3 a, glm::vec3 b, float u) { return a + (b - a) * u; };
    auto lerpF  = [](float a, float b, float u) { return a + (b - a) * u; };

    cam.fovDeg = 39.0f;

    if (tSec < 4.5f) {
        // ACT 1 (0.0 - 4.5s): Clear hero close-up on massive 14-tank Soviet column + low-gliding Kirovs -> pull-back reveal!
        float u = smooth01(tSec / 4.5f);
        cam.target   = lerpV3({28.0f, 3.0f,  0.0f}, {13.0f, 2.2f,  0.0f}, u);
        cam.distance = lerpF(24.5f, 40.0f, u);
        cam.pitchDeg = lerpF(26.0f, 33.5f, u);
        cam.yawDeg   = lerpF( 22.0f, -10.0f, u);
        return 0;
    } else if (tSec < 9.0f) {
        // ACT 2 (4.5 - 9.0s): Hard Cut -> Allied Defense Line (Prism Towers, Patriot 9.30/10, Grizzlies, Chronosphere) opens fire!
        float u = smooth01((tSec - 4.5f) / 4.5f);
        cam.target   = lerpV3({-17.5f, 2.8f, -1.8f}, {-13.5f, 2.5f,  0.2f}, u);
        cam.distance = lerpF(27.5f, 36.5f, u);
        cam.pitchDeg = lerpF(28.5f, 33.5f, u);
        cam.yawDeg   = lerpF( 26.0f,  14.0f, u);
        return 1;
    } else if (tSec < 21.5f) {
        // ACT 3 (9.0 - 21.5s): Hard Cut -> Chaotic Bridge Clash -> Sweeping Track West with Iron Curtain & Chronosphere!
        if (tSec < 15.5f) {
            float u = smooth01((tSec - 9.0f) / 6.5f);
            cam.target   = lerpV3({ 1.5f, 2.0f,  0.0f}, {-1.5f, 2.0f,  0.0f}, u);
            cam.distance = lerpF(35.0f, 42.5f, u);
            cam.pitchDeg = lerpF(34.0f, 37.5f, u);
            cam.yawDeg   = lerpF(-15.0f,  16.0f, u);
        } else {
            float u = smooth01((tSec - 15.5f) / 6.0f);
            cam.target   = lerpV3({-1.5f, 2.0f,  0.0f}, {-12.5f, 2.2f, -0.8f}, u);
            cam.distance = lerpF(42.5f, 34.5f, u);
            cam.pitchDeg = lerpF(37.5f, 33.5f, u);
            cam.yawDeg   = lerpF( 16.0f,   8.0f, u);
        }
        return 2;
    } else if (tSec < 32.0f) {
        // ACT 4 (21.5 - 32.0s): Hard Cut -> Allied Base Breach + Kirov Bombing + Building _D/_HULK + Weather Lightning Storm!
        float u = smooth01((tSec - 21.5f) / 10.5f);
        cam.target   = lerpV3({-25.5f, 3.2f, -4.5f}, {-20.5f, 3.2f,  0.5f}, u);
        cam.distance = lerpF(36.0f, 46.0f, u);
        cam.pitchDeg = lerpF(32.5f, 36.5f, u);
        cam.yawDeg   = lerpF( 20.0f,  -8.0f, u);
        return 3;
    } else {
        // ACT 5 (32.0 - 35.5s): Hard Cut -> Majestic Wide Pull-Back Hero Finale over cratered smoking 4K RT battlefield!
        float u = smooth01((tSec - 32.0f) / 3.5f);
        cam.target   = lerpV3({-5.0f, 2.0f,  0.0f}, {-2.0f, 2.0f,  0.0f}, u);
        cam.distance = lerpF(45.0f, 64.0f, u);
        cam.pitchDeg = lerpF(36.0f, 42.5f, u);
        cam.yawDeg   = lerpF(-10.0f,   6.0f, u);
        return 4;
    }
}

int EvalTrailer32Camera(float tSec, ra2r::CameraState& cam, bool& outSplitWipe, float& outSplitX, bool& outShowHud) {
    auto smooth01 = [](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    auto lerpV3 = [](glm::vec3 a, glm::vec3 b, float u) { return a + (b - a) * u; };
    auto lerpF  = [](float a, float b, float u) { return a + (b - a) * u; };

    cam.fovDeg = 39.0f;
    outSplitWipe = false;
    outSplitX = 0.50f;
    outShowHud = false;

    if (tSec < 6.5f) {
        // ACT 1 (0.0-6.5s): Allied West Base Flyover (MCV, Grand Cannon, Pillbox, Deployed GI, Chronosphere, Weather Control, Prism Towers!)
        float u = smooth01(tSec / 6.5f);
        cam.target   = lerpV3({-38.5f, 2.5f, -5.0f}, {-21.0f, 2.2f, -3.0f}, u);
        cam.distance = lerpF(33.5f, 36.5f, u);
        cam.pitchDeg = lerpF(33.0f, 35.5f, u);
        cam.yawDeg   = lerpF(-24.0f, -6.0f, u);
        return 0;
    } else if (tSec < 13.0f) {
        // ACT 2 (6.5-13.0s): Soviet East Base Flyover (Spun-Metal Tesla Reactor v6.3 + HV arcs, Conscripts, Iron Curtain, Nuke Silo, Kirov!)
        float u = smooth01((tSec - 6.5f) / 6.5f);
        cam.target   = lerpV3({47.0f, 3.0f, -14.0f}, {28.0f, 2.8f, 3.0f}, u);
        cam.distance = lerpF(27.5f, 38.5f, u);
        cam.pitchDeg = lerpF(30.5f, 35.5f, u);
        cam.yawDeg   = lerpF( 22.0f,  8.0f, u);
        return 1;
    } else if (tSec < 19.5f) {
        // ACT 3 (13.0-19.5s): Live Animated RTX OFF | RTX ON Horizontal Split-Wipe Across Bridge Battle!
        float u = smooth01((tSec - 13.0f) / 6.5f);
        cam.target   = lerpV3({0.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f}, u);
        cam.distance = lerpF(44.5f, 41.5f, u);
        cam.pitchDeg = lerpF(37.5f, 36.0f, u);
        cam.yawDeg   = lerpF(-6.0f,  7.0f, u);
        outSplitWipe = true;
        float phase = (tSec - 13.0f) / 6.5f;
        outSplitX = (phase < 0.55f)
            ? lerpF(0.14f, 0.86f, smooth01(phase / 0.55f))
            : lerpF(0.86f, 0.18f, smooth01((phase - 0.55f) / 0.45f));
        return 2;
    } else if (tSec < 25.5f) {
        // ACT 4A (19.5-25.5s): Zero-HUD Sweeping Close-Up Battle Clash (Prism beams, Tesla arcs, RT river reflections, _D/_HULK, Iron Curtain!)
        float u = smooth01((tSec - 19.5f) / 6.0f);
        cam.target   = lerpV3({2.0f, 2.0f, 0.0f}, {-2.0f, 2.0f, 0.0f}, u);
        cam.distance = lerpF(34.0f, 39.0f, u);
        cam.pitchDeg = lerpF(33.5f, 36.0f, u);
        cam.yawDeg   = lerpF(-14.0f, 14.0f, u);
        return 3;
    } else {
        // ACT 4B (25.5-30.5s): Live 4K Playable Skirmish HUD Showcase (Sidebar, Minimap, Cameos, Live FPS/RT ms, Weather Lightning Storm!)
        float u = smooth01((tSec - 25.5f) / 5.0f);
        cam.target   = lerpV3({-18.0f, 2.0f, -2.0f}, {-6.0f, 2.0f, 0.0f}, u);
        cam.distance = lerpF(52.0f, 60.0f, u);
        cam.pitchDeg = lerpF(40.0f, 43.0f, u);
        cam.yawDeg   = lerpF(-12.0f, -4.0f, u);
        outShowHud = true;
        return 4;
    }
}

} // namespace

int main(int argc, char** argv) {
    // Fast CPU-only 42/42 simulation self-test shortcut (--selftest) for sub-second regression checks!
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--selftest") == 0) {
            ra2r::Simulation sim;
            sim.Init(nullptr);
            std::string rep;
            bool ok = sim.RunGameplaySelfTest(rep);
            printf("==================== GAMEPLAY SELF-TEST ====================\n%s============================================================\n", rep.c_str());
            return ok ? 0 : 3;
        }
    }
    ra2r::AppConfig cfg = ParseArgs(argc, argv);

    ra2r::GameMode startMode = ra2r::GameMode::Menu;
    if (cfg.mode == "showcase") startMode = ra2r::GameMode::Showcase;
    else if (cfg.mode == "skirmish") startMode = ra2r::GameMode::Skirmish;
    else if (cfg.mode == "scene") startMode = ra2r::GameMode::AssetLab;

    ra2r::Faction startFaction = (cfg.faction == "soviet") ? ra2r::Faction::Soviet : ra2r::Faction::Allies;

    RA2R_INFO("==================================================================");
    RA2R_INFO("  Red Alert 2 2026 AAA 4K Hardware Ray-Tracing Engine (ra2r.exe)  ");
    RA2R_INFO("  Mode: %s | %ux%u | %s | RTX: %s | Validation: %s",
              cfg.mode.c_str(), cfg.width, cfg.height,
              cfg.headless ? "HEADLESS" : "INTERACTIVE",
              cfg.rtxEnabled ? "ON" : "OFF",
              cfg.validate ? "ON" : "OFF");
    RA2R_INFO("==================================================================");

    GLFWwindow* window = nullptr;
    if (!cfg.headless) {
        if (!glfwInit()) { RA2R_ERROR("glfwInit failed!"); return 1; }
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        window = glfwCreateWindow(static_cast<int>(cfg.width), static_cast<int>(cfg.height),
                                  "Red Alert 2: 2026 4K RTX Remake - Native Vulkan 1.3 Hardware RT", nullptr, nullptr);
        if (!window) { RA2R_ERROR("glfwCreateWindow failed!"); glfwTerminate(); return 1; }
    }

    ra2r::SpatialAudioEngine audio;
    audio.Init(cfg.headless);

    ra2r::VulkanContext ctx;
    if (!ctx.Init(cfg.headless, cfg.validate, window)) {
        RA2R_ERROR("VulkanContext initialization failed!");
        if (window) { glfwDestroyWindow(window); glfwTerminate(); }
        return 1;
    }
    if (!cfg.headless && !ctx.CreateSwapchain(cfg.width, cfg.height)) {
        ctx.Shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    ra2r::AccelStructManager accelMgr;
    ra2r::TextureManager texMgr;
    ra2r::Renderer renderer;
    std::string shaderDir = ResolveShaderDir(argv[0]);

    if (!accelMgr.Init(&ctx, 8192) ||
        !texMgr.Init(&ctx) ||
        !renderer.Init(&ctx, cfg.width, cfg.height, shaderDir)) {
        RA2R_ERROR("Engine subsystem initialization failed!");
        renderer.Shutdown(); texMgr.Shutdown(); accelMgr.Shutdown(); ctx.Shutdown();
        if (window) { glfwDestroyWindow(window); glfwTerminate(); }
        return 1;
    }

    // Initialize Simulation, AI, Scene & Asset Registry
    ra2r::Simulation sim;
    sim.Init(&audio);
    ra2r::SkirmishAI ai;

    auto parseBiome = [](const std::string& b) -> ra2r::BiomePreset {
        if (b == "snow" || b == "arctic") return ra2r::BiomePreset::ArcticSnow;
        if (b == "desert")                return ra2r::BiomePreset::DesertBasin;
        if (b == "urban" || b == "twilight") return ra2r::BiomePreset::UrbanTwilight;
        return ra2r::BiomePreset::Temperate;
    };
    ra2r::BiomePreset startBiome = parseBiome(cfg.biome);
    ra2r::MapId startMap = (cfg.mapName == "harbor" || cfg.mapName == "coastal")
                         ? ra2r::MapId::CoastalHarbor
                         : ((cfg.mapName == "arctic" || cfg.mapName == "fjord")
                            ? ra2r::MapId::ArcticFjord
                            : ((cfg.mapName == "desert" || cfg.mapName == "oasis")
                               ? ra2r::MapId::DesertOasis : ra2r::MapId::RiverCrossing));

    ra2r::Scene scene;
    if (startMode == ra2r::GameMode::AssetLab) {
        std::string scenePath = ResolveScenePath(cfg.scenePath, argv[0]);
        scene.LoadAssetLabScene(scenePath, accelMgr, texMgr, cfg.todPreset);
    } else {
        scene.InitBattlefield(accelMgr, texMgr, sim.Rules(), cfg.todPreset);
        scene.SetBiome(startBiome);
        if (cfg.proofDemo) {
            std::string testReport;
            bool ok = sim.RunGameplaySelfTest(testReport);
            RA2R_INFO("==================== GAMEPLAY SELF-TEST ====================\n%s============================================================", testReport.c_str());
            if (!ok) {
                RA2R_ERROR("Gameplay self-test FAILED!");
                return 3;
            }
            std::string scaleAuditMsg;
            if (!scene.Registry().AuditCanonicalScales(sim.Rules(), scaleAuditMsg)) {
                RA2R_ERROR("Canonical 5.0m/cell GPU Scale Audit FAILED: %s", scaleAuditMsg.c_str());
                return 4;
            }
            RA2R_INFO("Canonical Scale Audit: PASS (%s)", scaleAuditMsg.c_str());
            if (cfg.nuclearReactorProof) {
                sim.InitNuclearReactorProofShowcase();
                // Dramatic 4K Hero Proof of Gold #47 Soviet Nuclear Reactor v2.3 (NANRCT, 9.23/10, 4x4 = 20m, +2000 MW) + Meltdown Fallout!
                scene.Camera().target   = {22.5f, 3.8f, -10.5f};
                scene.Camera().distance = 36.0f;
                scene.Camera().pitchDeg = 28.0f;
                scene.Camera().yawDeg   = -26.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.cloningVatsProof) {
                sim.InitCloningVatsProofShowcase();
                // Dramatic 4K Hero Proof of Gold #46 Soviet Cloning Vats v1.5f (NACLON, 9.23/10) + Emerging Clones!
                scene.Camera().target   = {24.5f, 3.0f, -7.5f};
                scene.Camera().distance = 28.0f;
                scene.Camera().pitchDeg = 28.0f;
                scene.Camera().yawDeg   = -24.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.prismChainProof) {
                sim.InitPrismChainProofShowcase();
                // Dramatic 4K Proof of 3-Tower Allied Prism Chain x3 Obliteration Beam & RT River Reflections!
                scene.Camera().target   = {-9.5f, 3.0f, -3.0f};
                scene.Camera().distance = 40.0f;
                scene.Camera().pitchDeg = 31.0f;
                scene.Camera().yawDeg   = 14.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.cratesMicroProof) {
                sim.InitCratesMicroProofShowcase();
                // Dramatic 4K Proof of Battlefield Bonus Crates + [A] Attack-Move & [X] Scatter Squad Action!
                scene.Camera().target   = {-10.5f, 2.2f, -1.5f};
                scene.Camera().distance = 36.0f;
                scene.Camera().pitchDeg = 32.0f;
                scene.Camera().yawDeg   = 12.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.harrierSpyProof) {
                sim.InitHarrierSpyProofShowcase();
                // Dramatic 4K Proof of Gold #45 Allied Harrier v1.7 VTOL + Contrails + Allied Spy + Clean [F5] Panel!
                scene.Camera().target   = {-16.5f, 5.5f, -21.5f};
                scene.Camera().distance = 36.0f;
                scene.Camera().pitchDeg = 27.0f;
                scene.Camera().yawDeg   = 22.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.mirageRtSettingsProof) {
                sim.InitMirageRtSettingsProofShowcase();
                // Dramatic 4K Proof of Mirage Tank Tree-Camouflage Ambush + Live [F5] Hardware RT Settings Panel!
                scene.Camera().target   = {-5.5f, 2.2f, -6.5f};
                scene.Camera().distance = 36.0f;
                scene.Camera().pitchDeg = 30.0f;
                scene.Camera().yawDeg   = 12.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.sovDepotProof) {
                sim.InitSovDepotProofShowcase();
                // Dramatic 4K Hero Proof of Gold #44 Soviet Service Depot v1.9 (NADEPT, 9.17/10) + Slewing Crane!
                scene.Camera().target   = {33.0f, 3.0f, -2.5f};
                scene.Camera().distance = 34.0f;
                scene.Camera().pitchDeg = 29.0f;
                scene.Camera().yawDeg   = -24.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.teslaTrooperProof) {
                sim.InitTeslaTrooperProofShowcase();
                // Dramatic 4K Hero Proof of Gold #43 Soviet Tesla Trooper v1.3b (9.03/10) + Tesla Coil Supercharge!
                scene.Camera().target   = { 8.5f, 2.2f, -5.5f};
                scene.Camera().distance = 34.0f;
                scene.Camera().pitchDeg = 30.0f;
                scene.Camera().yawDeg   = -16.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.superweaponClashProof) {
                sim.InitSuperweaponClashProofShowcase();
                // Dramatic 4K All-4 Superweapon Clash: Iron Curtain vs Chronosphere + Lightning Storm + Rising Nuke!
                scene.Camera().target   = { 2.0f, 3.0f, -1.0f};
                scene.Camera().distance = 52.0f;
                scene.Camera().pitchDeg = 31.0f;
                scene.Camera().yawDeg   = -10.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.desertEngineerProof || cfg.desertTurquoiseProof) {
                sim.InitDesertEngineerProofShowcase();
                // Dramatic 4K Proof of 4th Playable Map Desert Canyon Oasis + Authentic RA2 Engineer Instant-Capture!
                scene.Camera().target   = { 4.0f, 2.2f, -6.0f};
                scene.Camera().distance = 52.0f;
                scene.Camera().pitchDeg = 33.0f;
                scene.Camera().yawDeg   = -12.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.garrisonProof) {
                sim.InitGarrisonProofShowcase();
                // Dramatic 4K Proof of Urban Garrison Bunker [4/5] Fortified Warfare + [F11] Live Tactical Scoreboard!
                scene.Camera().target   = {-10.0f, 2.2f, -9.5f};
                scene.Camera().distance = 36.0f;
                scene.Camera().pitchDeg = 30.0f;
                scene.Camera().yawDeg   = 14.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.baseAttackProof) {
                sim.InitBaseAttackProofShowcase();
                // Dramatic 4K Proof of Base-Under-Attack Red Radar Ping + Force-Fire (Ctrl+RMB) + Continuous Patrol (Alt+RMB)!
                scene.Camera().target   = {-14.0f, 2.2f,  1.5f};
                scene.Camera().distance = 42.0f;
                scene.Camera().pitchDeg = 32.0f;
                scene.Camera().yawDeg   = 14.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.centurionProof) {
                sim.InitCenturionProofShowcase();
                // Dramatic 4K CENTURION 100/100 Showcase: Collapsed Bridge + [Z] Waypoint Trail + Harrier Pip + Elite ***!
                scene.Camera().target   = {-10.5f, 2.2f, -3.5f};
                scene.Camera().distance = 40.0f;
                scene.Camera().pitchDeg = 31.0f;
                scene.Camera().yawDeg   = 12.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.repairSellProof) {
                sim.InitRepairSellProofShowcase();
                // Dramatic 4K Proof of REPAIR Wrench [K] + SELL Reverse-Unfold [L] + Surviving Infantry + Minimap!
                scene.Camera().target   = {-34.0f, 2.2f,  6.0f};
                scene.Camera().distance = 40.0f;
                scene.Camera().pitchDeg = 31.0f;
                scene.Camera().yawDeg   = 18.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.veterancyProof) {
                sim.InitVeterancyProofShowcase();
                // Dramatic 4K Proof of Elite (***) Veterancy + Golden-Crimson Tracers + Low-Power Consequences!
                scene.Camera().target   = {-16.5f, 2.2f,  1.0f};
                scene.Camera().distance = 36.0f;
                scene.Camera().pitchDeg = 30.0f;
                scene.Camera().yawDeg   = 15.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.skirmishLoopProof) {
                sim.InitSkirmishLoopProofShowcase();
                // Dramatic 4K Core RTS Skirmish Loop Showcase: Rally Flag, 3x Queue, Chrono Warp +$1400, Control Group Tabs [1..3], EVA Warning!
                scene.Camera().target   = {-24.0f, 2.2f,  2.0f};
                scene.Camera().distance = 46.0f;
                scene.Camera().pitchDeg = 32.0f;
                scene.Camera().yawDeg   = 14.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.depotGapProof) {
                sim.InitDepotGapProofShowcase();
                // Dramatic 4K Hero Showcase of Gold #41 Allied Service Depot (GADEPT) + Gold #42 Allied Gap Generator (GAGAP)!
                scene.Camera().target   = {-30.0f, 2.4f,  0.5f};
                scene.Camera().distance = 36.0f;
                scene.Camera().pitchDeg = 30.0f;
                scene.Camera().yawDeg   = 18.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.mcvProof) {
                sim.InitMcvProofShowcase();
                // Dramatic 4K Hero Showcase of Gold #40 sov_mcv v2.5 (SMCV) + Unfolding sov_conyard + Soviet Expansion!
                scene.Camera().target   = { 30.0f, 2.2f,  1.5f};
                scene.Camera().distance = 36.5f;
                scene.Camera().pitchDeg = 28.5f;
                scene.Camera().yawDeg   = -16.0f;
                scene.Camera().fovDeg   = 38.0f;
            } else if (cfg.sonarProof) {
                sim.InitSonarProofShowcase();
                // Dramatic 4K Pure-PBR Selection Brackets + Anti-Submarine Sonar Ping Reveal showcase in Coastal Harbor Basin!
                scene.Camera().target   = { 0.5f, 2.2f, 5.5f};
                scene.Camera().distance = 52.0f;
                scene.Camera().pitchDeg = 32.0f;
                scene.Camera().yawDeg   = -12.0f;
            } else if (cfg.typhoonProof) {
                sim.InitTyphoonProofShowcase();
                // Dramatic 4K naval wolfpack framing Gold #39 Soviet Typhoon Attack Subs (surfaced firing twin foaming torpedoes
                // + submerged periscope-deep wingman!) hunting alongside Gold #37 Dreadnought in Coastal Harbor's sunlit RT sea lane!
                scene.Camera().target   = { 2.5f, 2.2f, 3.5f};
                scene.Camera().distance = 52.0f;
                scene.Camera().pitchDeg = 31.5f;
                scene.Camera().yawDeg   = -14.0f;
            } else if (cfg.polishProof) {
                sim.InitPolishProofShowcase();
                // Sleek 4K showcase framing Live F4 Vulkan 1.3 Hardware-RT Profiler, mid-unfold RA2 buildings with dust & scanlines,
                // and Allied Mirage + Grizzly Ambush Squad in clickable [C] HOLD FIRE stance!
                scene.Camera().target   = {-20.5f, 3.2f, 16.5f};
                scene.Camera().distance = 44.0f;
                scene.Camera().pitchDeg = 33.0f;
                scene.Camera().yawDeg   = -18.0f;
            } else if (cfg.wipeProof) {
                sim.InitRtxWipeProofShowcase();
                // Dramatic 38-Gold-Stamp 4K 50/50 RTX OFF | RTX ON Split-Screen Showcase right across Coastal Harbor Basin:
                // Dreadnoughts in sunlit RT water, Kirov overhead, Prism & Tesla beams reflecting across bay, Oil Derricks & wet shoreline!
                scene.Camera().target   = {0.0f, 2.6f, -3.5f};
                scene.Camera().distance = 58.0f;
                scene.Camera().pitchDeg = 34.0f;
                scene.Camera().yawDeg   = -6.0f;
            } else if (cfg.techProof) {
                sim.InitTechCaptureProofShowcase();
                // Dramatic 4K showcase framing Allied G.I.s capturing the real 4K Tech Oil Derrick (+$25/s beacon + popup!)
                // while an Allied tank squad scatters radially (X) across open grass to dodge an UNCROPPED Soviet Kirov bombing run!
                scene.Camera().target   = {-21.0f, 3.8f, 20.5f};
                scene.Camera().distance = 52.0f;
                scene.Camera().pitchDeg = 31.0f;
                scene.Camera().yawDeg   = -20.0f;
            } else if (cfg.arcticProof) {
                sim.InitArcticFjordProofShowcase();
                // Dramatic 4K Arctic Snow Fjord showcase framing armored squad formations rolling across the snowy north bridge,
                // Dreadnought cruising cleanly in open icy RT fjord water below, gleaming 3D Bonus Crates + Veterancy popup & Tactical Unit Card!
                scene.Camera().target   = {-1.0f, 2.2f, -9.5f};
                scene.Camera().distance = 54.0f;
                scene.Camera().pitchDeg = 38.0f;
                scene.Camera().yawDeg   = -14.0f;
            } else if (cfg.airwarProof) {
                sim.InitAirWarProofShowcase();
                // Sweeping 4K Air War showcase framing Gold #33 Air Force Command HQ's 4 pads (Harriers docked, VTOL lifting off & returning!),
                // giant 22m Soviet Kirov dropping heavy bombs onto Allied coast, Flak airbursts, and live Selected-Unit Tactical Card!
                scene.Camera().target   = {-24.0f, 6.2f, -24.0f};
                scene.Camera().distance = 52.0f;
                scene.Camera().pitchDeg = 27.5f;
                scene.Camera().yawDeg   = 26.0f;
            } else if (cfg.flakProof) {
                sim.InitFlakProofShowcase();
                // Dramatic low-angle 4K AA showcase framing Gold #38 sov_flak_cannon v1.5 batteries elevated skyward
                // blasting incoming Allied Harriers with glowing 57mm tracers & charcoal-black/orange-core flak clouds!
                scene.Camera().target   = {17.0f, 6.8f, 0.5f};
                scene.Camera().distance = 47.0f;
                scene.Camera().pitchDeg = 24.0f;
                scene.Camera().yawDeg   = -26.0f;
            } else if (cfg.lineupProof) {
                sim.InitScaleLineupShowcase();
                // Sweeping 4K textbook scale-lineup view from West Harbor across Violet Gem Island & Dreadnought onto terraced East Coast rows!
                scene.Camera().target   = {28.0f, 3.2f, 2.0f};
                scene.Camera().distance = 76.0f;
                scene.Camera().pitchDeg = 34.5f;
                scene.Camera().yawDeg   = -64.0f;
            } else if (cfg.dreadnoughtProof) {
                sim.InitDreadnoughtProofShowcase();
                // Sweeping 4K naval showcase framing Gold #37 sov_dreadnought v3.6 (100% uncropped!) cruising in Coastal Harbor Basin's RT sea lane,
                // battle-scarred _D sister ship in open sunlit North Basin, twin crisp P-700 cruise missiles arcing toward Allied West Coast, and Patriot SAM intercept!
                scene.Camera().target   = { 2.5f, 2.8f, -8.5f};
                scene.Camera().distance = 58.0f;
                scene.Camera().pitchDeg = 32.0f;
                scene.Camera().yawDeg   = 6.0f;
            } else if (cfg.demoTruckProof) {
                sim.InitDemoTruckShowcase();
                // Hero 4K framing showcasing Gold #36 sov_demo_truck v2.4 charging west across the bridge,
                // Iron-Curtained Demo Truck behind it, and live Cherenkov tactical-nuke mushroom detonation on Allied flank!
                scene.Camera().target   = {-3.0f, 2.2f, -2.5f};
                scene.Camera().distance = 40.0f;
                scene.Camera().pitchDeg = 33.5f;
                scene.Camera().yawDeg   = 8.0f;
            } else if (cfg.sentryHarborProof) {
                sim.InitSentryHarborShowcase();
                // Dramatic 4K close-mid hero framing on Gold #35 sov_sentry_gun v1.6 firing twin Vulcan tracers
                // across the Soviet Coastal Harbor Basin South Causeway Bridgehead!
                scene.Camera().target   = {21.0f, 1.8f, 21.5f};
                scene.Camera().distance = 34.0f;
                scene.Camera().pitchDeg = 32.5f;
                scene.Camera().yawDeg   = 18.0f;
            } else if (cfg.harborProof) {
                sim.InitCoastalHarborShowcase();
                // Dramatic 4K aerial framing showcasing broad RT harbor bay, dual causeway bridges,
                // Central Rich Gem Island, sandy beaches, Kirov + Prism/Tesla water reflections!
                scene.Camera().target   = {0.0f, 1.5f, 1.5f};
                scene.Camera().distance = 68.0f;
                scene.Camera().pitchDeg = 37.5f;
                scene.Camera().yawDeg   = -6.0f;
            } else if (cfg.bridgeProof) {
                sim.InitBridgeDestructionShowcase();
                scene.Camera().target   = {0.0f, 1.8f, -1.5f};
                scene.Camera().distance = 44.0f;
                scene.Camera().pitchDeg = 35.0f;
                scene.Camera().yawDeg   = -5.0f;
            } else if (cfg.sigProof) {
                sim.InitSignatureMechanicsShowcase();
                scene.Camera().target   = {-3.0f, 1.8f, -3.5f};
                scene.Camera().distance = 48.0f;
                scene.Camera().pitchDeg = 35.0f;
                scene.Camera().yawDeg   = -6.0f;
            } else {
                sim.InitProofDemoShowcase();
                if (startBiome == ra2r::BiomePreset::UrbanTwilight) {
                    // Hero framing showcasing Gold #33 all_air_command v2.7 (9.37/10) + Allied Base + Urban Twilight!
                    scene.Camera().target   = {-23.0f, 2.0f, -15.5f};
                    scene.Camera().distance = 44.0f;
                    scene.Camera().pitchDeg = 35.0f;
                    scene.Camera().yawDeg   = -16.0f;
                } else if (startFaction == ra2r::Faction::Soviet) {
                    // Hero framing showcasing Gold #34 sov_terror_drone v1.3 (9.25/10) + Soviet East Base & Bridge!
                    scene.Camera().target   = {12.5f, 1.5f, -1.5f};
                    scene.Camera().distance = 46.0f;
                    scene.Camera().pitchDeg = 36.0f;
                    scene.Camera().yawDeg   = 12.0f;
                } else {
                    scene.Camera().target   = (startBiome == ra2r::BiomePreset::ArcticSnow)
                                            ? glm::vec3{-4.0f, 1.5f, 1.5f} : glm::vec3{1.5f, 1.5f, -3.5f};
                    scene.Camera().distance = (startBiome == ra2r::BiomePreset::ArcticSnow) ? 62.0f : 58.0f;
                    scene.Camera().pitchDeg = 37.0f;
                    scene.Camera().yawDeg   = -4.0f;
                }
            }
        } else if (cfg.trailer32Gold) {
            sim.InitTrailer32Gold();
            bool sw = false, sh = false; float sx = 0.5f;
            EvalTrailer32Camera(0.0f, scene.Camera(), sw, sx, sh);
        } else if (startMode == ra2r::GameMode::Skirmish) {
            sim.InitSkirmish(startFaction, startMap);
            ai.Reset(startFaction == ra2r::Faction::Allies ? ra2r::Faction::Soviet : ra2r::Faction::Allies);
            float baseCenterX = (startFaction == ra2r::Faction::Allies)
                ? (startMap == ra2r::MapId::CoastalHarbor ? -41.5f : -36.5f)
                : (startMap == ra2r::MapId::CoastalHarbor ?  41.5f :  36.5f);
            scene.Camera().target = {baseCenterX, 1.5f, 0.0f};
            scene.Camera().distance = 66.0f;
            scene.Camera().pitchDeg = 44.0f;
            scene.Camera().yawDeg   = (startFaction == ra2r::Faction::Allies) ? -14.0f : 14.0f;
        } else if (cfg.battleReel) {
            sim.InitBattleReel();
            EvalBattleReelCamera(0.0f, scene.Camera());
        } else {
            sim.InitShowcaseBattle();
            scene.Camera().target   = {0.0f, 1.8f, 0.0f};
            scene.Camera().distance = 58.0f;
            scene.Camera().pitchDeg = 38.0f;
            scene.Camera().yawDeg   = 0.0f;
        }
    }
    renderer.UploadMaterialsAndTextures(scene, texMgr);

    // Initialize 4K Tactical HUD when windowed OR when --hud / --trailer-32gold is requested
    bool useHud = (!cfg.headless && !cfg.captureClean) || cfg.forceHud || cfg.trailer32Gold;
    ra2r::HudOverlay hud;
    if (useHud) {
        if (hud.Init(&ctx, window, cfg.headless) && scene.IsBattlefieldMode()) {
            hud.RegisterCameos(scene.Registry(), texMgr, renderer.ClampSampler());
        }
    }

    uint32_t activeTod = (cfg.todPreset >= 1 && cfg.todPreset <= 4) ? cfg.todPreset : scene.DefaultTodPreset();

    RA2R_INFO("Hardware BLAS Summary: %u compacted BLASes | %llu triangles | %.2f MB -> %.2f MB (%.1f%% savings)",
              accelMgr.BlasCount(),
              static_cast<unsigned long long>(accelMgr.TotalBlasTriangles()),
              double(accelMgr.TotalBlasOriginalBytes()) / (1024.0 * 1024.0),
              double(accelMgr.TotalBlasCompactedBytes()) / (1024.0 * 1024.0),
              accelMgr.TotalBlasOriginalBytes() > 0
                  ? (1.0 - double(accelMgr.TotalBlasCompactedBytes()) / double(accelMgr.TotalBlasOriginalBytes())) * 100.0
                  : 0.0);

    // =========================================================================
    // V3 MULTI-MAP 4K60 HARDWARE-RT TRAILER CHOREOGRAPHY (--battle-reel-v3)
    // =========================================================================
    if (cfg.battleReelV3) {
        std::string outDir = cfg.outDir.empty() ? "battle_reel_v3" : cfg.outDir;
        std::filesystem::create_directories(outDir);
        const uint32_t totalFrames = (cfg.frames > 0) ? cfg.frames : 300u;
        const float fixedDt = 1.0f / float(std::max(cfg.videoFps, 30u));

        ra2r::HudInputState hudState{};
        hudState.mode = ra2r::GameMode::Skirmish;
        hudState.playerFaction = ra2r::Faction::Allies;
        hudState.rtxEnabled = cfg.rtxEnabled;
        hudState.todPreset = activeTod;
        hudState.preferredBuildTab = 2;

        const char* shotNames[5] = {
            "shot_01_temperate_wipe.png",
            "shot_02_harbor_naval.png",
            "shot_03_arctic_fjord.png",
            "shot_04_desert_oasis.png",
            "shot_05_superweapon_finale.png"
        };
        int prevShot = -1;
        uint32_t renderIdx = 0;
        ra2r::PassTimingsMs lastT{}, sumT{};
        uint32_t timedCount = 0;
        bool savedHero[5] = {false, false, false, false, false};

        for (uint32_t fi = 0; fi < totalFrames; ++fi) {
            float tFrac = float(fi) / float(std::max(1u, totalFrames - 1u));
            auto sh = ra2r::Simulation::EvalBattleReelV3Shot(tFrac);
            if (sh.shotIndex != prevShot) {
                scene.SetBiome(sh.biome);
                hudState.biome = sh.biome;
                hudState.lobbySettings.mapId = sh.mapId;
                if (sh.shotIndex == 0)      sim.InitDepotGapProofShowcase();
                else if (sh.shotIndex == 1) sim.InitSonarProofShowcase();
                else if (sh.shotIndex == 2) sim.InitArcticFjordProofShowcase();
                else if (sh.shotIndex == 3) sim.InitDesertEngineerProofShowcase();
                else                        sim.InitSuperweaponClashProofShowcase();
                scene.ResetTemporalHistory();
                prevShot = sh.shotIndex;
                RA2R_INFO("BattleReelV3: switching to Shot %d/5 (%s)", sh.shotIndex + 1, shotNames[sh.shotIndex]);
            }
            sim.Tick(fixedDt);
            scene.Camera().target   = sh.camTarget;
            scene.Camera().distance = sh.camDist;
            scene.Camera().pitchDeg = sh.camPitch;
            scene.Camera().yawDeg   = sh.camYaw;
            scene.Camera().fovDeg   = 38.0f;

            hudState.splitEnabled = sh.splitWipe;
            hudState.splitX = sh.splitX;
            scene.SyncFromSimulation(sim, 1.0f + float(fi) * fixedDt, renderIdx++, cfg.width, cfg.height,
                                     cfg.rtxEnabled, sh.splitWipe, sh.splitX, activeTod, accelMgr, texMgr);

            std::function<void(VkCommandBuffer)> overlayFn = nullptr;
            if (sh.showHud && hud.IsInitialized()) {
                overlayFn = [&](VkCommandBuffer cmd) {
                    ra2r::EngineStats es{accelMgr.BlasCount(), accelMgr.LastTlasInstances(),
                                         accelMgr.TotalBlasTriangles(), accelMgr.LastTlasTriangles(),
                                         accelMgr.TotalBlasOriginalBytes(), accelMgr.TotalBlasCompactedBytes(), lastT};
                    hud.Render(cmd, cfg.width, cfg.height, hudState, sim, scene, audio, es);
                };
            }
            ra2r::PassTimingsMs t{};
            if (!renderer.RenderFrame(scene, accelMgr, t, overlayFn)) break;
            if (t.totalGpuMs > 0.0) {
                lastT = t;
                sumT.totalGpuMs += t.totalGpuMs;
                timedCount++;
            }
            if (cfg.saveAllFrames) {
                std::ostringstream ss;
                ss << outDir << "/frame_" << std::setw(4) << std::setfill('0') << fi << ".png";
                renderer.SaveScreenshotPNG(ss.str());
            }
            float shotLocal = std::fmod(tFrac * 5.0f, 1.0f);
            if (!savedHero[sh.shotIndex] && (shotLocal >= 0.45f || fi + 1 == totalFrames)) {
                renderer.SaveScreenshotPNG(outDir + "/" + shotNames[sh.shotIndex]);
                savedHero[sh.shotIndex] = true;
            }
        }
        vkDeviceWaitIdle(ctx.Device());
        double avgMs = (timedCount > 0) ? (sumT.totalGpuMs / timedCount) : 0.0;
        nlohmann::json mj;
        mj["mode"] = "battle_reel_v3";
        mj["width"] = cfg.width;
        mj["height"] = cfg.height;
        mj["frames"] = totalFrames;
        mj["avg_gpu_ms"] = avgMs;
        mj["avg_gpu_fps"] = (avgMs > 0.001) ? (1000.0 / avgMs) : 0.0;
        mj["validation_errors"] = ctx.ValidationErrorCount();
        mj["shots"] = {shotNames[0], shotNames[1], shotNames[2], shotNames[3], shotNames[4]};
        {
            std::ofstream mf(outDir + "/battle_reel_v3_manifest.json");
            if (mf.is_open()) mf << mj.dump(2);
        }
        uint32_t valErrs = ctx.ValidationErrorCount();
        hud.Shutdown(); renderer.Shutdown(); texMgr.Shutdown(); accelMgr.Shutdown(); ctx.Shutdown(); audio.Shutdown();
        return (valErrs == 0) ? 0 : 2;
    }

    // =========================================================================
    // V2 MASTER 32/32 GOLD-LOCK 4K60 TRAILER CAPTURE (--trailer-32gold)
    // =========================================================================
    if (cfg.trailer32Gold) {
        std::string outDir = cfg.outDir.empty() ? "trailer_32gold" : cfg.outDir;
        std::filesystem::create_directories(outDir);

        const uint32_t fps = std::max(cfg.videoFps, 30u);
        const float fixedDt = 1.0f / float(fps);
        const float durationSec = 30.5f; // + 4.0s 4K End Card appended by build_v3_trailer.py = 34.5s total!
        const uint32_t totalVideoFrames = static_cast<uint32_t>(std::round(durationSec * float(fps)));

        std::vector<ra2r::BattleAudioEvent> trailerEvents;
        sim.SetEventLog(&trailerEvents);
        nlohmann::json camTrackJson = nlohmann::json::array();

        std::string rawVideoPath = outDir + "/raw_trailer_4k60.mp4";
        const char* envFf = std::getenv("FFMPEG_EXE");
        std::string ffExe = (envFf && envFf[0] != '\0') ? std::string(envFf) : std::string("ffmpeg");
        std::ostringstream ffCmd;
        ffCmd << ffExe
              << " -y -hide_banner -loglevel warning"
              << " -f image2pipe -vcodec bmp -r " << fps << " -i -"
              << " -c:v h264_nvenc -preset p6 -rc vbr -cq 17 -b:v 45M -maxrate 65M -bufsize 90M"
              << " -pix_fmt yuv420p -color_primaries bt709 -color_trc bt709 -colorspace bt709"
              << " -video_track_timescale 15360 -movflags +faststart " << rawVideoPath;

        uint8_t bmpHdr[122]{};
        auto putU16 = [&](size_t off, uint16_t v) { std::memcpy(bmpHdr + off, &v, 2); };
        auto putU32 = [&](size_t off, uint32_t v) { std::memcpy(bmpHdr + off, &v, 4); };
        auto putI32 = [&](size_t off, int32_t  v) { std::memcpy(bmpHdr + off, &v, 4); };
        const uint32_t imgBytes = cfg.width * cfg.height * 4u;
        bmpHdr[0] = 'B'; bmpHdr[1] = 'M';
        putU32(2, 122u + imgBytes);
        putU32(10, 122u);
        putU32(14, 108u);
        putI32(18, static_cast<int32_t>(cfg.width));
        putI32(22, -static_cast<int32_t>(cfg.height));
        putU16(26, 1u);
        putU16(28, 32u);
        putU32(30, 3u);
        putU32(34, imgBytes);
        putI32(38, 2835);
        putI32(42, 2835);
        putU32(54, 0x000000FFu);
        putU32(58, 0x0000FF00u);
        putU32(62, 0x00FF0000u);
        putU32(66, 0xFF000000u);
        putU32(70, 0x73524742u);

        RA2R_INFO("Trailer32Gold: Launching FFmpeg NVENC pipe (%ux%u @ %u fps, %u frames -> %s)",
                  cfg.width, cfg.height, fps, totalVideoFrames, rawVideoPath.c_str());
        FILE* ffPipe = _popen(ffCmd.str().c_str(), "wb");
        if (!ffPipe) {
            RA2R_ERROR("Trailer32Gold: Failed to launch FFmpeg pipe!");
            return 1;
        }

        const size_t frameByteCount = static_cast<size_t>(cfg.width) * cfg.height * 4u;
        ra2r::PassTimingsMs sumT{}, minT{1e9, 1e9, 1e9, 1e9, 1e9, 1e9}, lastT{};
        uint32_t timedCount = 0;

        ra2r::HudInputState hudState{};
        hudState.mode = ra2r::GameMode::Skirmish;
        hudState.playerFaction = ra2r::Faction::Allies;
        hudState.rtxEnabled = cfg.rtxEnabled;
        hudState.todPreset = activeTod;

        auto warmCut = [&](float tSec, uint32_t baseFrameIdx, int warmCount, bool splitWipe, float splitX) {
            scene.ResetTemporalHistory();
            for (int w = 0; w < warmCount; ++w) {
                scene.SyncFromSimulation(sim, 1.0f + tSec, baseFrameIdx + static_cast<uint32_t>(w),
                                         cfg.width, cfg.height, cfg.rtxEnabled, splitWipe, splitX,
                                         activeTod, accelMgr, texMgr);
                ra2r::PassTimingsMs wt{};
                renderer.RenderFrame(scene, accelMgr, wt, nullptr);
            }
        };

        auto wallStart = std::chrono::steady_clock::now();
        int prevAct = -1;
        uint32_t renderCounter = 0;

        const uint32_t qc1Frame = static_cast<uint32_t>(std::round(3.00f * float(fps)));
        const uint32_t qc2Frame = static_cast<uint32_t>(std::round(8.20f * float(fps)));
        const uint32_t qc3Frame = static_cast<uint32_t>(std::round(15.70f * float(fps)));
        const uint32_t qc4Frame = static_cast<uint32_t>(std::round(22.50f * float(fps)));
        const uint32_t qc5Frame = static_cast<uint32_t>(std::round(27.50f * float(fps)));

        for (uint32_t vf = 0; vf < totalVideoFrames; ++vf) {
            float tSec = float(vf) * fixedDt;
            sim.Tick(fixedDt);

            bool splitWipe = false, showHud = false;
            float splitX = 0.50f;
            int act = EvalTrailer32Camera(tSec, scene.Camera(), splitWipe, splitX, showHud);
            if (act != prevAct) {
                if (prevAct >= 0) {
                    trailerEvents.push_back({tSec, "camera_cut", scene.Camera().target, 1.0f});
                }
                warmCut(tSec, renderCounter, (prevAct < 0) ? 8 : 4, splitWipe, splitX);
                renderCounter += (prevAct < 0) ? 8u : 4u;
                prevAct = act;
            }

            if (vf % std::max(1u, fps / 10u) == 0) {
                glm::vec3 eye = scene.Camera().EyePosition();
                camTrackJson.push_back({
                    {"t", tSec},
                    {"eye", {eye.x, eye.y, eye.z}},
                    {"yaw_deg", scene.Camera().yawDeg},
                    {"act", act}
                });
            }

            scene.SyncFromSimulation(sim, 1.0f + tSec, renderCounter++, cfg.width, cfg.height,
                                     cfg.rtxEnabled, splitWipe, splitX, activeTod, accelMgr, texMgr);

            hudState.splitEnabled = splitWipe;
            hudState.splitX = splitX;
            std::function<void(VkCommandBuffer)> overlayFn = nullptr;
            if (showHud && hud.IsInitialized()) {
                overlayFn = [&](VkCommandBuffer cmd) {
                    ra2r::EngineStats es{accelMgr.BlasCount(), accelMgr.LastTlasInstances(),
                                         accelMgr.TotalBlasTriangles(), accelMgr.LastTlasTriangles(),
                                         accelMgr.TotalBlasOriginalBytes(), accelMgr.TotalBlasCompactedBytes(), lastT};
                    hud.Render(cmd, cfg.width, cfg.height, hudState, sim, scene, audio, es);
                };
            }

            ra2r::PassTimingsMs t{};
            if (!renderer.RenderFrame(scene, accelMgr, t, overlayFn)) {
                RA2R_ERROR("Trailer32Gold: RenderFrame failed at frame %u", vf);
                break;
            }
            if (t.totalGpuMs > 0.0) lastT = t;

            if (vf >= 4 && t.totalGpuMs > 0.0) {
                sumT.tlasBuildMs         += t.tlasBuildMs;
                sumT.gbufferMs           += t.gbufferMs;
                sumT.rtLightingMs        += t.rtLightingMs;
                sumT.denoiseMs           += t.denoiseMs;
                sumT.vfxBloomCompositeMs += t.vfxBloomCompositeMs;
                sumT.totalGpuMs          += t.totalGpuMs;
                minT.totalGpuMs           = std::min(minT.totalGpuMs, t.totalGpuMs);
                timedCount++;
            }

            const void* rgba = renderer.ReadbackMappedRGBA();
            if (!rgba || fwrite(bmpHdr, 1, sizeof(bmpHdr), ffPipe) != sizeof(bmpHdr) ||
                fwrite(rgba, 1, frameByteCount, ffPipe) != frameByteCount) {
                RA2R_ERROR("Trailer32Gold: Failed writing frame %u to FFmpeg pipe!", vf);
                break;
            }

            if (vf == qc1Frame) renderer.SaveScreenshotPNG(outDir + "/qc_01_allied_flyover.png");
            if (vf == qc2Frame) renderer.SaveScreenshotPNG(outDir + "/qc_02_soviet_tesla.png");
            if (vf == qc3Frame) renderer.SaveScreenshotPNG(outDir + "/qc_03_rtx_wipe.png");
            if (vf == qc4Frame) renderer.SaveScreenshotPNG(outDir + "/qc_04_battle_clash.png");
            if (vf == qc5Frame) renderer.SaveScreenshotPNG(outDir + "/qc_05_playable_hud.png");

            if ((vf + 1) % (fps * 5) == 0 || vf + 1 == totalVideoFrames) {
                double elap = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();
                RA2R_INFO("Trailer32Gold Progress: %u / %u frames (%.1fs / %.1fs) | wall %.1fs | entities %zu",
                          vf + 1, totalVideoFrames, tSec, durationSec, elap, sim.Entities().size());
            }
        }

        vkDeviceWaitIdle(ctx.Device());
        int ffRc = _pclose(ffPipe);
        double wallSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();

        nlohmann::json evArr = nlohmann::json::array();
        for (const auto& ev : trailerEvents) {
            evArr.push_back({
                {"t", ev.t},
                {"type", ev.type},
                {"pos", {ev.pos.x, ev.pos.y, ev.pos.z}},
                {"intensity", ev.intensity}
            });
        }
        nlohmann::json timelineJson;
        timelineJson["duration_sec"] = durationSec;
        timelineJson["fps"] = fps;
        timelineJson["width"] = cfg.width;
        timelineJson["height"] = cfg.height;
        timelineJson["camera_track"] = camTrackJson;
        timelineJson["events"] = evArr;
        {
            std::ofstream ef(outDir + "/trailer_events.json");
            if (ef.is_open()) ef << timelineJson.dump(2);
        }

        double avgGpuMs = (timedCount > 0) ? (sumT.totalGpuMs / timedCount) : 0.0;
        double avgFps   = (avgGpuMs > 0.001) ? (1000.0 / avgGpuMs) : 0.0;
        double peakFps  = (minT.totalGpuMs > 0.001 && minT.totalGpuMs < 1e8) ? (1000.0 / minT.totalGpuMs) : 0.0;

        RA2R_INFO("=============== TRAILER 32-GOLD 4K60 CAPTURE COMPLETE ===============");
        RA2R_INFO("  GPU: %s | %ux%u @ %u fps (%u frames) | wall %.2fs | ffmpeg exit=%d",
                  ctx.GpuName().c_str(), cfg.width, cfg.height, fps, totalVideoFrames, wallSec, ffRc);
        RA2R_INFO("  Real-Time GPU FPS: avg %.1f FPS (%.2f ms) | peak %.1f FPS (%.2f ms)",
                  avgFps, avgGpuMs, peakFps, minT.totalGpuMs);
        RA2R_INFO("  Logged Audio Events: %zu | Validation Errors: %u",
                  trailerEvents.size(), ctx.ValidationErrorCount());
        RA2R_INFO("=====================================================================");

        nlohmann::json bj;
        bj["gpu"] = ctx.GpuName();
        bj["mode"] = "trailer_32gold";
        bj["width"] = cfg.width;
        bj["height"] = cfg.height;
        bj["fps"] = fps;
        bj["frames"] = totalVideoFrames;
        bj["duration_sec"] = durationSec;
        bj["wall_sec"] = wallSec;
        bj["ffmpeg_exit"] = ffRc;
        bj["avg_gpu_fps"] = avgFps;
        bj["peak_gpu_fps"] = peakFps;
        bj["avg_gpu_ms"] = avgGpuMs;
        bj["peak_gpu_ms"] = minT.totalGpuMs;
        bj["tlas_instances"] = accelMgr.LastTlasInstances();
        bj["tlas_triangles"] = accelMgr.LastTlasTriangles();
        bj["blas_count"] = accelMgr.BlasCount();
        bj["events_logged"] = trailerEvents.size();
        bj["validation_errors"] = ctx.ValidationErrorCount();
        {
            std::ofstream bf(outDir + "/benchmark_trailer_32gold.json");
            if (bf.is_open()) bf << bj.dump(2);
        }

        uint32_t valErrs = ctx.ValidationErrorCount();
        hud.Shutdown();
        renderer.Shutdown();
        texMgr.Shutdown();
        accelMgr.Shutdown();
        ctx.Shutdown();
        audio.Shutdown();
        return (valErrs == 0 && ffRc == 0) ? 0 : 2;
    }

    // =========================================================================
    // SCRIPTED 35.5s 5-ACT VIRAL BATTLE REEL MODE (Direct 4K60 NVENC Pipe!)
    // =========================================================================
    if (cfg.battleReel) {
        std::string outDir = cfg.outDir.empty() ? "battle_showcase" : cfg.outDir;
        std::filesystem::create_directories(outDir);

        const uint32_t fps = std::max(cfg.videoFps, 30u);
        const float fixedDt = 1.0f / float(fps);
        const float durationSec = 35.5f;
        const uint32_t totalVideoFrames = static_cast<uint32_t>(std::round(durationSec * float(fps)));

        std::vector<ra2r::BattleAudioEvent> battleEvents;
        sim.SetEventLog(&battleEvents);
        nlohmann::json camTrackJson = nlohmann::json::array();

        std::string rawVideoPath = outDir + "/raw_4k60_video.mp4";
        const char* envFf = std::getenv("FFMPEG_EXE");
        std::string ffExe = (envFf && envFf[0] != '\0') ? std::string(envFf) : std::string("ffmpeg");
        std::ostringstream ffCmd;
        ffCmd << ffExe
              << " -y -hide_banner -loglevel warning"
              << " -f image2pipe -vcodec bmp -r " << fps << " -i -"
              << " -c:v h264_nvenc -preset p6 -rc vbr -cq 17 -b:v 45M -maxrate 65M -bufsize 90M"
              << " -pix_fmt yuv420p -color_primaries bt709 -color_trc bt709 -colorspace bt709"
              << " -movflags +faststart " << rawVideoPath;

        // Constant 122-byte BITMAPV4HEADER (BI_BITFIELDS RGBA8, top-down) -> ZERO channel swizzle, ZERO copy!
        uint8_t bmpHdr[122]{};
        auto putU16 = [&](size_t off, uint16_t v) { std::memcpy(bmpHdr + off, &v, 2); };
        auto putU32 = [&](size_t off, uint32_t v) { std::memcpy(bmpHdr + off, &v, 4); };
        auto putI32 = [&](size_t off, int32_t  v) { std::memcpy(bmpHdr + off, &v, 4); };
        const uint32_t imgBytes = cfg.width * cfg.height * 4u;
        bmpHdr[0] = 'B'; bmpHdr[1] = 'M';
        putU32(2, 122u + imgBytes);
        putU32(10, 122u);
        putU32(14, 108u); // BITMAPV4HEADER size
        putI32(18, static_cast<int32_t>(cfg.width));
        putI32(22, -static_cast<int32_t>(cfg.height)); // top-down scanlines
        putU16(26, 1u);
        putU16(28, 32u);  // 32 bpp
        putU32(30, 3u);   // BI_BITFIELDS
        putU32(34, imgBytes);
        putI32(38, 2835);
        putI32(42, 2835);
        putU32(54, 0x000000FFu); // Red mask
        putU32(58, 0x0000FF00u); // Green mask
        putU32(62, 0x00FF0000u); // Blue mask
        putU32(66, 0xFF000000u); // Alpha mask
        putU32(70, 0x73524742u); // 'sRGB'

        RA2R_INFO("BattleReel: Launching FFmpeg NVENC pipe (%ux%u @ %u fps, %u frames -> %s)",
                  cfg.width, cfg.height, fps, totalVideoFrames, rawVideoPath.c_str());
        FILE* ffPipe = _popen(ffCmd.str().c_str(), "wb");
        if (!ffPipe) {
            RA2R_ERROR("BattleReel: Failed to launch FFmpeg pipe!");
            return 1;
        }

        const size_t frameByteCount = static_cast<size_t>(cfg.width) * cfg.height * 4u;
        ra2r::PassTimingsMs sumT{}, minT{1e9, 1e9, 1e9, 1e9, 1e9, 1e9};
        uint32_t timedCount = 0;

        auto warmCut = [&](float tSec, uint32_t baseFrameIdx, int warmCount) {
            scene.ResetTemporalHistory();
            for (int w = 0; w < warmCount; ++w) {
                scene.SyncFromSimulation(sim, 1.0f + tSec, baseFrameIdx + static_cast<uint32_t>(w),
                                         cfg.width, cfg.height, cfg.rtxEnabled, false, 0.5f,
                                         activeTod, accelMgr, texMgr);
                ra2r::PassTimingsMs wt{};
                renderer.RenderFrame(scene, accelMgr, wt, nullptr);
            }
        };

        auto wallStart = std::chrono::steady_clock::now();
        int prevAct = -1;
        uint32_t renderCounter = 0;

        const uint32_t kf1Frame = static_cast<uint32_t>(std::round(1.60f * float(fps)));
        const uint32_t kf2Frame = static_cast<uint32_t>(std::round(6.20f * float(fps)));
        const uint32_t kf3Frame = static_cast<uint32_t>(std::round(13.50f * float(fps)));
        const uint32_t kf4Frame = static_cast<uint32_t>(std::round(26.80f * float(fps)));

        for (uint32_t vf = 0; vf < totalVideoFrames; ++vf) {
            float tSec = float(vf) * fixedDt;
            sim.Tick(fixedDt);

            int act = EvalBattleReelCamera(tSec, scene.Camera());
            if (act != prevAct) {
                if (prevAct >= 0) {
                    battleEvents.push_back({tSec, "camera_cut", scene.Camera().target, 1.0f});
                }
                warmCut(tSec, renderCounter, (prevAct < 0) ? 8 : 4);
                renderCounter += (prevAct < 0) ? 8u : 4u;
                prevAct = act;
            }

            if (vf % std::max(1u, fps / 10u) == 0) {
                glm::vec3 eye = scene.Camera().EyePosition();
                camTrackJson.push_back({
                    {"t", tSec},
                    {"eye", {eye.x, eye.y, eye.z}},
                    {"yaw_deg", scene.Camera().yawDeg},
                    {"act", act}
                });
            }

            scene.SyncFromSimulation(sim, 1.0f + tSec, renderCounter++, cfg.width, cfg.height,
                                     cfg.rtxEnabled, false, 0.5f, activeTod, accelMgr, texMgr);

            ra2r::PassTimingsMs t{};
            if (!renderer.RenderFrame(scene, accelMgr, t, nullptr)) {
                RA2R_ERROR("BattleReel: RenderFrame failed at frame %u", vf);
                break;
            }

            if (vf >= 4 && t.totalGpuMs > 0.0) {
                sumT.tlasBuildMs         += t.tlasBuildMs;
                sumT.gbufferMs           += t.gbufferMs;
                sumT.rtLightingMs        += t.rtLightingMs;
                sumT.denoiseMs           += t.denoiseMs;
                sumT.vfxBloomCompositeMs += t.vfxBloomCompositeMs;
                sumT.totalGpuMs          += t.totalGpuMs;
                minT.totalGpuMs           = std::min(minT.totalGpuMs, t.totalGpuMs);
                timedCount++;
            }

            const void* rgba = renderer.ReadbackMappedRGBA();
            if (!rgba || fwrite(bmpHdr, 1, sizeof(bmpHdr), ffPipe) != sizeof(bmpHdr) ||
                fwrite(rgba, 1, frameByteCount, ffPipe) != frameByteCount) {
                RA2R_ERROR("BattleReel: Failed writing frame %u to FFmpeg pipe!", vf);
                break;
            }

            if (vf == kf1Frame) renderer.SaveScreenshotPNG(outDir + "/kf_01_advance.png");
            if (vf == kf2Frame) renderer.SaveScreenshotPNG(outDir + "/kf_02_volley.png");
            if (vf == kf3Frame) renderer.SaveScreenshotPNG(outDir + "/kf_03_clash.png");
            if (vf == kf4Frame) renderer.SaveScreenshotPNG(outDir + "/kf_04_breach.png");

            if ((vf + 1) % (fps * 5) == 0 || vf + 1 == totalVideoFrames) {
                double elap = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();
                RA2R_INFO("BattleReel Progress: %u / %u frames (%.1fs / %.1fs) | wall %.1fs | entities %zu",
                          vf + 1, totalVideoFrames, tSec, durationSec, elap, sim.Entities().size());
            }
        }

        vkDeviceWaitIdle(ctx.Device());
        int ffRc = _pclose(ffPipe);
        double wallSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();

        // Export exact frame-synced battle_events.json for procedural 48 kHz audio synthesis!
        nlohmann::json evArr = nlohmann::json::array();
        for (const auto& ev : battleEvents) {
            evArr.push_back({
                {"t", ev.t},
                {"type", ev.type},
                {"pos", {ev.pos.x, ev.pos.y, ev.pos.z}},
                {"intensity", ev.intensity}
            });
        }
        nlohmann::json timelineJson;
        timelineJson["duration_sec"] = durationSec;
        timelineJson["fps"] = fps;
        timelineJson["width"] = cfg.width;
        timelineJson["height"] = cfg.height;
        timelineJson["camera_track"] = camTrackJson;
        timelineJson["events"] = evArr;
        {
            std::ofstream ef(outDir + "/battle_events.json");
            if (ef.is_open()) ef << timelineJson.dump(2);
        }

        double avgGpuMs = (timedCount > 0) ? (sumT.totalGpuMs / timedCount) : 0.0;
        double avgFps   = (avgGpuMs > 0.001) ? (1000.0 / avgGpuMs) : 0.0;
        double peakFps  = (minT.totalGpuMs > 0.001 && minT.totalGpuMs < 1e8) ? (1000.0 / minT.totalGpuMs) : 0.0;

        RA2R_INFO("================ BATTLE REEL 4K60 CAPTURE COMPLETE ================");
        RA2R_INFO("  GPU: %s | %ux%u @ %u fps (%u frames) | wall %.2fs | ffmpeg exit=%d",
                  ctx.GpuName().c_str(), cfg.width, cfg.height, fps, totalVideoFrames, wallSec, ffRc);
        RA2R_INFO("  Real-Time GPU FPS: avg %.1f FPS (%.2f ms) | peak %.1f FPS (%.2f ms)",
                  avgFps, avgGpuMs, peakFps, minT.totalGpuMs);
        RA2R_INFO("  Logged Audio Events: %zu | Validation Errors: %u",
                  battleEvents.size(), ctx.ValidationErrorCount());
        RA2R_INFO("===================================================================");

        nlohmann::json bj;
        bj["gpu"] = ctx.GpuName();
        bj["mode"] = "battle_reel";
        bj["width"] = cfg.width;
        bj["height"] = cfg.height;
        bj["fps"] = fps;
        bj["frames"] = totalVideoFrames;
        bj["duration_sec"] = durationSec;
        bj["wall_sec"] = wallSec;
        bj["ffmpeg_exit"] = ffRc;
        bj["avg_gpu_fps"] = avgFps;
        bj["peak_gpu_fps"] = peakFps;
        bj["avg_gpu_ms"] = avgGpuMs;
        bj["peak_gpu_ms"] = minT.totalGpuMs;
        bj["tlas_instances"] = accelMgr.LastTlasInstances();
        bj["tlas_triangles"] = accelMgr.LastTlasTriangles();
        bj["blas_count"] = accelMgr.BlasCount();
        bj["events_logged"] = battleEvents.size();
        bj["validation_errors"] = ctx.ValidationErrorCount();
        {
            std::ofstream bf(outDir + "/benchmark_battle_reel.json");
            if (bf.is_open()) bf << bj.dump(2);
        }

        uint32_t valErrs = ctx.ValidationErrorCount();
        hud.Shutdown();
        renderer.Shutdown();
        texMgr.Shutdown();
        accelMgr.Shutdown();
        ctx.Shutdown();
        audio.Shutdown();
        return (valErrs == 0 && ffRc == 0) ? 0 : 2;
    }

    // =========================================================================
    // HEADLESS / SCRIPTED 4K CAPTURE & BENCHMARK MODE
    // =========================================================================
    if (cfg.headless || cfg.frames > 0) {
        uint32_t totalFrames = std::max(cfg.frames, cfg.warmupFrames + 4u);
        float startYaw = scene.Camera().yawDeg;
        float startDist = scene.Camera().distance;
        float startPitch = scene.Camera().pitchDeg;

        ra2r::PassTimingsMs sumT{}, minT{1e9, 1e9, 1e9, 1e9, 1e9, 1e9}, lastT{};
        uint32_t timedCount = 0;

        ra2r::HudInputState hudState{};
        hudState.mode = (cfg.proofDemo && cfg.forceHud) ? ra2r::GameMode::Skirmish : startMode;
        hudState.playerFaction = startFaction;
        hudState.rtxEnabled = cfg.rtxEnabled;
        hudState.splitEnabled = cfg.splitWipe;
        hudState.todPreset = activeTod;
        hudState.biome = startBiome;
        hudState.lobbySettings.biome = startBiome;
        hudState.lobbySettings.mapId = startMap;
        hudState.shroudEnabled = (cfg.proofDemo && cfg.forceHud && !cfg.harborProof && !cfg.sentryHarborProof && !cfg.demoTruckProof && !cfg.dreadnoughtProof && !cfg.lineupProof && !cfg.flakProof && !cfg.airwarProof && !cfg.arcticProof && !cfg.techProof && !cfg.wipeProof && !cfg.polishProof && !cfg.typhoonProof && !cfg.sonarProof && !cfg.mcvProof && !cfg.depotGapProof && !cfg.skirmishLoopProof && !cfg.veterancyProof && !cfg.repairSellProof && !cfg.centurionProof && !cfg.baseAttackProof && !cfg.garrisonProof && !cfg.desertEngineerProof && !cfg.superweaponClashProof && !cfg.desertTurquoiseProof && !cfg.teslaTrooperProof && !cfg.sovDepotProof && !cfg.mirageRtSettingsProof && !cfg.harrierSpyProof && !cfg.cratesMicroProof && !cfg.prismChainProof && !cfg.cloningVatsProof && !cfg.nuclearReactorProof);
        hudState.showProfiler = cfg.polishProof;
        hudState.showScoreboard = cfg.garrisonProof;
        hudState.showRtSettings = cfg.mirageRtSettingsProof || cfg.harrierSpyProof;
        if (cfg.depotGapProof || cfg.repairSellProof || cfg.sovDepotProof || cfg.cloningVatsProof || cfg.nuclearReactorProof) hudState.preferredBuildTab = 0; // BLDG tab showing Gold #47 Nuclear Reactor $1000!
        if (cfg.sentryHarborProof || cfg.flakProof || cfg.prismChainProof) hudState.preferredBuildTab = 1; // DEF tab showing Allied Prism Tower $1500!
        if (cfg.garrisonProof || cfg.desertEngineerProof || cfg.superweaponClashProof || cfg.desertTurquoiseProof || cfg.teslaTrooperProof || cfg.harrierSpyProof) hudState.preferredBuildTab = 2; // INF tab showing Allied Spy $1000 tuxedo/fedora cameo!
        if (cfg.demoTruckProof || cfg.airwarProof || cfg.arcticProof || cfg.techProof || cfg.polishProof || cfg.mcvProof || cfg.skirmishLoopProof || cfg.veterancyProof || cfg.centurionProof || cfg.baseAttackProof || cfg.mirageRtSettingsProof || cfg.cratesMicroProof) hudState.preferredBuildTab = 3; // VEH tab showing Allied Mirage Tank $1000!
        if (cfg.dreadnoughtProof || cfg.lineupProof || cfg.wipeProof || cfg.typhoonProof || cfg.sonarProof) hudState.preferredBuildTab = 4; // NAV tab showing Typhoon Sub $1000 + Dreadnought $2000 cameos!
        if (cfg.proofDemo && cfg.forceHud && startBiome != ra2r::BiomePreset::Temperate) {
            if (startBiome == ra2r::BiomePreset::ArcticSnow) {
                // Showcase live 3D snapped 5.0m building placement grid on Arctic Snow proof capture!
                hudState.placingDefId = "all_pillbox";
                hudState.hoverWorld   = {-25.0f, ra2r::BattlefieldMap::HeightAt(-25.0f, 20.0f), 20.0f};
                hudState.hoverValid   = true;
            }
        }

        auto wallStart = std::chrono::steady_clock::now();
        const float fixedDt = 1.0f / float(std::max(cfg.videoFps, 15u));

        for (uint32_t fi = 0; fi < totalFrames; ++fi) {
            float dt = fixedDt;
            float timeSec = 1.0f + float(fi) * dt;

            if (scene.IsBattlefieldMode()) {
                sim.Tick(dt);
                if (startMode == ra2r::GameMode::Skirmish) ai.Update(sim, dt);
            }

            if (fi >= cfg.warmupFrames) {
                float frac = float(fi - cfg.warmupFrames) / float(std::max(1u, totalFrames - cfg.warmupFrames));
                if (cfg.turntable) {
                    scene.Camera().yawDeg = startYaw + frac * 360.0f;
                } else if (cfg.cinematicOrbit || (cfg.videoFrames > 0 && startMode == ra2r::GameMode::Showcase)) {
                    // Smooth cinematic showcase sweep across the river bridge & battlefront
                    scene.Camera().yawDeg   = startYaw + std::sin(frac * 6.2831853f) * 32.0f;
                    scene.Camera().distance = startDist - std::sin(frac * 3.1415926f) * 7.5f;
                    scene.Camera().pitchDeg = startPitch - std::sin(frac * 3.1415926f) * 5.0f;
                }
            }

            float splitX = 0.50f;
            if (cfg.splitWipe && cfg.saveAllFrames && totalFrames > cfg.warmupFrames + 1) {
                splitX = 0.15f + 0.70f * float(fi) / float(totalFrames - 1);
            }
            hudState.splitX = splitX;

            scene.SetRtSettings(hudState.rtSettings);
            if (scene.IsBattlefieldMode()) {
                scene.SyncFromSimulation(sim, timeSec, fi, cfg.width, cfg.height,
                                         cfg.rtxEnabled && hudState.rtSettings.rtxMaster, cfg.splitWipe, splitX, activeTod, accelMgr, texMgr);
            } else {
                scene.UpdateAssetLab(timeSec, fi, cfg.width, cfg.height,
                                     cfg.rtxEnabled, cfg.splitWipe, splitX, activeTod, accelMgr);
            }

            std::function<void(VkCommandBuffer)> overlayFn = nullptr;
            if (useHud && (cfg.forceHud || !cfg.captureClean) && hud.IsInitialized()) {
                overlayFn = [&](VkCommandBuffer cmd) {
                    ra2r::EngineStats es{accelMgr.BlasCount(), accelMgr.LastTlasInstances(),
                                         accelMgr.TotalBlasTriangles(), accelMgr.LastTlasTriangles(),
                                         accelMgr.TotalBlasOriginalBytes(), accelMgr.TotalBlasCompactedBytes(), lastT};
                    hud.Render(cmd, cfg.width, cfg.height, hudState, sim, scene, audio, es);
                };
            }

            ra2r::PassTimingsMs t{};
            if (!renderer.RenderFrame(scene, accelMgr, t, overlayFn)) break;
            if (t.totalGpuMs > 0.0) lastT = t;

            if (fi >= 3 && t.totalGpuMs > 0.0) {
                sumT.tlasBuildMs         += t.tlasBuildMs;
                sumT.gbufferMs           += t.gbufferMs;
                sumT.rtLightingMs        += t.rtLightingMs;
                sumT.denoiseMs           += t.denoiseMs;
                sumT.vfxBloomCompositeMs += t.vfxBloomCompositeMs;
                sumT.totalGpuMs          += t.totalGpuMs;

                minT.tlasBuildMs         = std::min(minT.tlasBuildMs, t.tlasBuildMs);
                minT.gbufferMs           = std::min(minT.gbufferMs, t.gbufferMs);
                minT.rtLightingMs        = std::min(minT.rtLightingMs, t.rtLightingMs);
                minT.denoiseMs           = std::min(minT.denoiseMs, t.denoiseMs);
                minT.vfxBloomCompositeMs = std::min(minT.vfxBloomCompositeMs, t.vfxBloomCompositeMs);
                minT.totalGpuMs          = std::min(minT.totalGpuMs, t.totalGpuMs);
                timedCount++;
            }

            if (!cfg.outDir.empty() && cfg.saveAllFrames && fi >= cfg.warmupFrames) {
                std::ostringstream ss;
                ss << cfg.outDir << "/frame_" << std::setw(4) << std::setfill('0') << (fi - cfg.warmupFrames) << ".png";
                renderer.SaveScreenshotPNG(ss.str());
            }
        }

        vkDeviceWaitIdle(ctx.Device());
        double wallSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count();

        if (!cfg.outDir.empty() && !cfg.saveAllFrames) {
            std::filesystem::create_directories(cfg.outDir);
            if (cfg.proofDemo) {
                std::string proofName = "/proof_damage_deploy_4k.png";
                if (cfg.nuclearReactorProof) {
                    proofName = "/proof_nuclear_reactor_4k.png";
                } else if (cfg.cloningVatsProof) {
                    proofName = "/proof_cloning_vats_4k.png";
                } else if (cfg.prismChainProof) {
                    proofName = "/proof_prism_chain_4k.png";
                } else if (cfg.cratesMicroProof) {
                    proofName = "/proof_crates_micro_4k.png";
                } else if (cfg.harrierSpyProof) {
                    proofName = "/proof_harrier_spy_4k.png";
                } else if (cfg.mirageRtSettingsProof) {
                    proofName = "/proof_mirage_rtsettings_4k.png";
                } else if (cfg.sovDepotProof) {
                    proofName = "/proof_sov_depot_4k.png";
                } else if (cfg.teslaTrooperProof) {
                    proofName = "/proof_tesla_trooper_4k.png";
                } else if (cfg.desertTurquoiseProof) {
                    proofName = "/proof_desert_oasis_turquoise_4k.png";
                } else if (cfg.superweaponClashProof) {
                    proofName = "/proof_superweapon_clash_4k.png";
                } else if (cfg.desertEngineerProof) {
                    proofName = "/proof_desert_oasis_4k.png";
                } else if (cfg.garrisonProof) {
                    proofName = "/proof_garrison_urban_4k.png";
                } else if (cfg.baseAttackProof) {
                    proofName = "/proof_base_attack_4k.png";
                } else if (cfg.centurionProof) {
                    proofName = "/proof_centurion_100_4k.png";
                } else if (cfg.repairSellProof) {
                    proofName = "/proof_repair_sell_4k.png";
                } else if (cfg.veterancyProof) {
                    proofName = "/proof_veterancy_lowpower_4k.png";
                } else if (cfg.skirmishLoopProof) {
                    proofName = "/proof_skirmish_loop_4k.png";
                } else if (cfg.depotGapProof) {
                    proofName = "/proof_depot_gap_4k.png";
                } else if (cfg.mcvProof) {
                    proofName = "/proof_sov_mcv_4k.png";
                } else if (cfg.sonarProof) {
                    proofName = "/proof_sonar_reveal_4k.png";
                } else if (cfg.typhoonProof) {
                    proofName = "/proof_typhoon_sub_4k.png";
                } else if (cfg.polishProof) {
                    proofName = "/proof_profiler_unfold_4k.png";
                } else if (cfg.wipeProof) {
                    proofName = "/proof_rtx_wipe_4k.png";
                } else if (cfg.techProof) {
                    proofName = "/proof_tech_capture_4k.png";
                } else if (cfg.arcticProof) {
                    proofName = "/proof_arctic_fjord_4k.png";
                } else if (cfg.airwarProof) {
                    proofName = "/proof_airwar_4k.png";
                } else if (cfg.flakProof) {
                    proofName = "/proof_flak_aa_4k.png";
                } else if (cfg.lineupProof) {
                    proofName = "/proof_scale_lineup_4k.png";
                } else if (cfg.dreadnoughtProof) {
                    proofName = "/proof_dreadnought_naval_4k.png";
                } else if (cfg.demoTruckProof) {
                    proofName = "/proof_demotruck_4k.png";
                } else if (cfg.sentryHarborProof) {
                    proofName = "/proof_sentry_harbor_4k.png";
                } else if (cfg.harborProof) {
                    proofName = "/proof_coastal_harbor_4k.png";
                } else if (cfg.bridgeProof) {
                    proofName = "/proof_bridge_destruction_4k.png";
                } else if (cfg.sigProof) {
                    proofName = "/proof_signature_mechanics_4k.png";
                } else if (cfg.forceHud) {
                    if (startFaction == ra2r::Faction::Soviet)               proofName = "/proof_soviet_terrordrone_4k.png";
                    else if (startBiome == ra2r::BiomePreset::ArcticSnow)    proofName = "/proof_snow_skirmish_4k.png";
                    else if (startBiome == ra2r::BiomePreset::DesertBasin)   proofName = "/proof_desert_tactical_4k.png";
                    else if (startBiome == ra2r::BiomePreset::UrbanTwilight) proofName = "/proof_urban_aircommand_4k.png";
                    else                                                     proofName = "/proof_economy_skirmish_4k.png";
                }
                renderer.SaveScreenshotPNG(cfg.outDir + proofName);
            } else {
                std::string tag = cfg.mode;
                if (cfg.splitWipe) tag += "_split_wipe";
                else if (cfg.forceHud) tag += "_hud";
                else tag += "_rtx_on";
                renderer.SaveScreenshotPNG(cfg.outDir + "/capture_4k_" + tag + ".png");
            }
        }

        ra2r::PassTimingsMs avg{};
        if (timedCount > 0) {
            avg.tlasBuildMs         = sumT.tlasBuildMs / timedCount;
            avg.gbufferMs           = sumT.gbufferMs / timedCount;
            avg.rtLightingMs        = sumT.rtLightingMs / timedCount;
            avg.denoiseMs           = sumT.denoiseMs / timedCount;
            avg.vfxBloomCompositeMs = sumT.vfxBloomCompositeMs / timedCount;
            avg.totalGpuMs          = sumT.totalGpuMs / timedCount;
        }
        double avgFps  = (avg.totalGpuMs > 0.001) ? (1000.0 / avg.totalGpuMs) : 0.0;
        double peakFps = (minT.totalGpuMs > 0.001 && minT.totalGpuMs < 1e8) ? (1000.0 / minT.totalGpuMs) : 0.0;

        RA2R_INFO("==================== GPU BENCHMARK RESULTS ====================");
        RA2R_INFO("  GPU:                %s", ctx.GpuName().c_str());
        RA2R_INFO("  Mode / Resolution:  %s | %ux%u (%u frames, wall %.2fs)", cfg.mode.c_str(), cfg.width, cfg.height, totalFrames, wallSec);
        RA2R_INFO("  Live Sim Entities:  %zu | Hardware TLAS: %u instances | %llu triangles",
                  sim.Entities().size(), accelMgr.LastTlasInstances(),
                  static_cast<unsigned long long>(accelMgr.LastTlasTriangles()));
        RA2R_INFO("  Compacted BLASes:   %u BLASes | %.2f MB -> %.2f MB",
                  accelMgr.BlasCount(),
                  double(accelMgr.TotalBlasOriginalBytes()) / (1024.0 * 1024.0),
                  double(accelMgr.TotalBlasCompactedBytes()) / (1024.0 * 1024.0));
        RA2R_INFO("  Pass 0 TLAS Build:          avg %.3f ms  (min %.3f ms)", avg.tlasBuildMs, minT.tlasBuildMs);
        RA2R_INFO("  Pass 1 G-Buffer+Water+VFX:  avg %.3f ms  (min %.3f ms)", avg.gbufferMs, minT.gbufferMs);
        RA2R_INFO("  Pass 2 RT Lighting (RQ):    avg %.3f ms  (min %.3f ms)", avg.rtLightingMs, minT.rtLightingMs);
        RA2R_INFO("  Pass 3 Temporal + A-Trous:  avg %.3f ms  (min %.3f ms)", avg.denoiseMs, minT.denoiseMs);
        RA2R_INFO("  Pass 4 Sky+Bloom+Tonemap:   avg %.3f ms  (min %.3f ms)", avg.vfxBloomCompositeMs, minT.vfxBloomCompositeMs);
        RA2R_INFO("  TOTAL GPU FRAME:            avg %.3f ms (%.1f FPS) | best %.3f ms (%.1f FPS)",
                  avg.totalGpuMs, avgFps, minT.totalGpuMs, peakFps);
        RA2R_INFO("  Vulkan Validation Errors:   %u", ctx.ValidationErrorCount());
        RA2R_INFO("===============================================================");

        if (!cfg.outDir.empty()) {
            nlohmann::json bj;
            bj["gpu"] = ctx.GpuName();
            bj["mode"] = cfg.mode;
            bj["width"] = cfg.width;
            bj["height"] = cfg.height;
            bj["frames"] = totalFrames;
            bj["entities"] = sim.Entities().size();
            bj["rtx_enabled"] = cfg.rtxEnabled;
            bj["split_wipe"] = cfg.splitWipe;
            bj["tod_preset"] = activeTod;
            bj["blas_count"] = accelMgr.BlasCount();
            bj["blas_triangles"] = accelMgr.TotalBlasTriangles();
            bj["blas_original_bytes"] = accelMgr.TotalBlasOriginalBytes();
            bj["blas_compacted_bytes"] = accelMgr.TotalBlasCompactedBytes();
            bj["tlas_instances"] = accelMgr.LastTlasInstances();
            bj["tlas_triangles"] = accelMgr.LastTlasTriangles();
            bj["validation_errors"] = ctx.ValidationErrorCount();
            bj["gpu_pass_ms_avg"] = {
                {"tlas_build", avg.tlasBuildMs}, {"gbuffer_water_vfx", avg.gbufferMs},
                {"rt_lighting_rayquery", avg.rtLightingMs}, {"denoise_temporal_atrous", avg.denoiseMs},
                {"sky_bloom_tonemap", avg.vfxBloomCompositeMs}, {"total_gpu", avg.totalGpuMs}
            };
            bj["gpu_pass_ms_min"] = {
                {"tlas_build", minT.tlasBuildMs}, {"gbuffer_water_vfx", minT.gbufferMs},
                {"rt_lighting_rayquery", minT.rtLightingMs}, {"denoise_temporal_atrous", minT.denoiseMs},
                {"sky_bloom_tonemap", minT.vfxBloomCompositeMs}, {"total_gpu", minT.totalGpuMs}
            };
            bj["avg_gpu_fps"] = avgFps;
            bj["peak_gpu_fps"] = peakFps;
            std::ofstream bf(cfg.outDir + "/benchmark_" + cfg.mode + ".json");
            if (bf.is_open()) bf << bj.dump(2);
        }

        uint32_t valErrs = ctx.ValidationErrorCount();
        hud.Shutdown();
        renderer.Shutdown();
        texMgr.Shutdown();
        accelMgr.Shutdown();
        ctx.Shutdown();
        audio.Shutdown();
        return (valErrs == 0) ? 0 : 2;
    }

    // =========================================================================
    // INTERACTIVE 4K PLAYABLE RTS + LIVE HARDWARE RT WINDOWED LOOP
    // =========================================================================
    ra2r::HudInputState hudState{};
    hudState.mode = startMode;
    hudState.playerFaction = startFaction;
    hudState.rtxEnabled = cfg.rtxEnabled;
    hudState.splitEnabled = cfg.splitWipe;
    hudState.todPreset = activeTod;
    hudState.biome = startBiome;
    hudState.lobbySettings.playerFaction = startFaction;
    hudState.lobbySettings.biome = startBiome;
    hudState.lobbySettings.mapId = startMap;

    InteractiveContext ic{};
    ic.hudState = &hudState;
    ic.hud = &hud;
    ic.sim = &sim;
    ic.scene = &scene;
    ic.audio = &audio;
    glfwSetWindowUserPointer(window, &ic);

    glfwSetKeyCallback(window, [](GLFWwindow* w, int key, int /*sc*/, int action, int mods) {
        if (action != GLFW_PRESS) return;
        auto* c = static_cast<InteractiveContext*>(glfwGetWindowUserPointer(w));
        if (key == GLFW_KEY_ESCAPE) {
            if (!c->hudState->placingDefId.empty() || c->hudState->superweaponAimMode) {
                c->hudState->placingDefId.clear();
                c->hudState->superweaponAimMode = false;
            } else if (c->hudState->mode == ra2r::GameMode::Menu) {
                glfwSetWindowShouldClose(w, GLFW_TRUE);
            } else {
                c->hudState->paused = !c->hudState->paused;
            }
        }
        else if (key == GLFW_KEY_F1) { c->hudState->showHelpOverlay = !c->hudState->showHelpOverlay; }
        else if (key == GLFW_KEY_F2) { c->hudState->cinematicCam = !c->hudState->cinematicCam; }
        else if (key == GLFW_KEY_F3) { c->hudState->photoMode = !c->hudState->photoMode; }
        else if (key == GLFW_KEY_F4) { c->hudState->showProfiler = !c->hudState->showProfiler; }
        else if (key == GLFW_KEY_MINUS || (!c->hudState->splitEnabled && key == GLFW_KEY_LEFT_BRACKET)) {
            c->hudState->gameSpeed = (c->hudState->gameSpeed > 1.5f) ? 1.0f : 0.5f;
        }
        else if (key == GLFW_KEY_EQUAL || (!c->hudState->splitEnabled && key == GLFW_KEY_RIGHT_BRACKET)) {
            c->hudState->gameSpeed = (c->hudState->gameSpeed < 0.75f) ? 1.0f : 2.0f;
        }
        else if (key >= GLFW_KEY_F5 && key <= GLFW_KEY_F8) {
            int bmSlot = key - GLFW_KEY_F5; // 0..3 -> Bookmark 1..4
            bool ctrl = (mods & GLFW_MOD_CONTROL) != 0;
            bool shift = (mods & GLFW_MOD_SHIFT) != 0;
            if (ctrl) {
                c->scene->SaveCameraBookmark(bmSlot);
                char bbuf[32];
                snprintf(bbuf, sizeof(bbuf), "[BOOKMARK %d SAVED]", bmSlot + 1);
                c->sim->PushAlert(bbuf, {0.42f, 0.92f, 1.0f}, ra2r::SfxType::UiClick);
            } else if (!shift && c->scene->HasCameraBookmark(bmSlot)) {
                c->scene->JumpCameraBookmark(bmSlot);
                if (c->audio) c->audio->PlayUi(ra2r::SfxType::UiClick, 0.35f);
            } else if (key == GLFW_KEY_F5) {
                c->hudState->showRtSettings = !c->hudState->showRtSettings;
            } else if (key == GLFW_KEY_F6) {
                c->hudState->shroudEnabled = !c->hudState->shroudEnabled;
            } else if (key == GLFW_KEY_F7) {
                c->hudState->requestDemoStorm = true;
            } else if (key == GLFW_KEY_F8) {
                c->hudState->requestDemoNuke = true;
            }
        }
        else if (key == GLFW_KEY_R) { c->hudState->rtxEnabled = !c->hudState->rtxEnabled; }
        else if (key == GLFW_KEY_V) { c->hudState->splitEnabled = !c->hudState->splitEnabled; }
        else if (key >= GLFW_KEY_1 && key <= GLFW_KEY_9) {
            int slot = key - GLFW_KEY_0;
            bool ctrl  = (mods & GLFW_MOD_CONTROL) != 0;
            bool shift = (mods & GLFW_MOD_SHIFT) != 0;
            if (ctrl) {
                c->sim->AssignControlGroup(slot, c->sim->SelectedIds());
            } else if (!shift && c->sim->HasControlGroup(slot)) {
                glm::vec2 cent(0.0f);
                if (c->sim->RecallControlGroup(slot, c->hudState->playerFaction, &cent) > 0) {
                    double now = glfwGetTime();
                    if (c->lastGroupKey == slot && (now - c->lastGroupKeyTime) < 0.38) {
                        c->scene->Camera().target.x = cent.x;
                        c->scene->Camera().target.z = cent.y;
                    }
                    c->lastGroupKey = slot;
                    c->lastGroupKeyTime = now;
                }
            } else if (slot >= 1 && slot <= 4) {
                c->hudState->todPreset = static_cast<uint32_t>(slot);
            }
        }
        else if (key == GLFW_KEY_M) { c->audio->ToggleMusic(); }
        else if (key == GLFW_KEY_D) {
            if (c->sim->HasSelectedDeployable()) {
                c->sim->OrderDeploy(c->sim->SelectedIds());
            }
        }
        else if (key == GLFW_KEY_G && !c->sim->SelectedIds().empty()) {
            c->sim->OrderGuard(c->sim->SelectedIds());
        }
        else if (key == GLFW_KEY_S && (mods & GLFW_MOD_CONTROL || !c->sim->SelectedIds().empty())) {
            c->sim->OrderStop(c->sim->SelectedIds());
        }
        else if (key == GLFW_KEY_A && !c->sim->SelectedIds().empty()) {
            c->hudState->attackMoveMode = !c->hudState->attackMoveMode;
        }
        else if (key == GLFW_KEY_X && !c->sim->SelectedIds().empty()) {
            c->sim->OrderScatter(c->sim->SelectedIds());
        }
        else if (key == GLFW_KEY_P) {
            c->sim->SelectAllCombat(c->hudState->playerFaction);
        }
        else if (key == GLFW_KEY_T) {
            c->sim->SelectAllSameType(c->hudState->playerFaction);
        }
        else if (key == GLFW_KEY_C && !c->sim->SelectedIds().empty()) {
            c->sim->CycleStance(c->sim->SelectedIds());
        }
        else if (key == GLFW_KEY_TAB && c->hud) {
            c->hudState->preferredBuildTab = (c->hud->ActiveBuildTab() + 1) % 5;
            if (c->audio) c->audio->PlayUi(ra2r::SfxType::UiClick, 0.35f);
        }
        else if (key == GLFW_KEY_K) {
            c->hudState->repairMode = !c->hudState->repairMode;
            c->hudState->sellMode = false;
            c->hudState->placingDefId.clear();
            if (c->audio) c->audio->PlayUi(ra2r::SfxType::UiClick, 0.4f);
        }
        else if (key == GLFW_KEY_L) {
            c->hudState->sellMode = !c->hudState->sellMode;
            c->hudState->repairMode = false;
            c->hudState->placingDefId.clear();
            if (c->audio) c->audio->PlayUi(ra2r::SfxType::UiClick, 0.4f);
        }
        else if (key == GLFW_KEY_F9)  { c->hudState->requestDemoChrono = true; }
        else if (key == GLFW_KEY_F10) { c->hudState->requestDemoIron   = true; }
        else if (key == GLFW_KEY_H || key == GLFW_KEY_HOME) {
            glm::vec2 hb = c->sim->HomeBasePos(c->hudState->playerFaction);
            c->scene->Camera().target.x = hb.x;
            c->scene->Camera().target.z = hb.y;
        }
        else if (key == GLFW_KEY_SPACE) {
            // Classic RA2 Spacebar: jump straight to last EVA Alert location (or Home Base)!
            glm::vec2 tgt = c->sim->HasLastAlertPos() ? c->sim->LastAlertPos()
                                                      : c->sim->HomeBasePos(c->hudState->playerFaction);
            c->scene->Camera().target.x = tgt.x;
            c->scene->Camera().target.z = tgt.y;
        }
        else if (key == GLFW_KEY_F11) {
            if (mods & GLFW_MOD_SHIFT) c->hudState->requestQuickSave = true;
            else                       c->hudState->showScoreboard = !c->hudState->showScoreboard;
        }
        else if (key == GLFW_KEY_F12) {
            if (mods & GLFW_MOD_SHIFT) c->hudState->requestScreenshot = true;
            else                       c->hudState->requestQuickLoad = true;
        }
    });

    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int mods) {
        auto* c = static_cast<InteractiveContext*>(glfwGetWindowUserPointer(w));
        if (c->hud && c->hud->WantCaptureMouse()) return;
        double mx = 0, my = 0;
        glfwGetCursorPos(w, &mx, &my);
        int fbW = 1, fbH = 1;
        glfwGetFramebufferSize(w, &fbW, &fbH);

        if (button == GLFW_MOUSE_BUTTON_MIDDLE) {
            c->draggingOrbit = (action == GLFW_PRESS);
            c->lastMouseX = mx; c->lastMouseY = my;
            return;
        }

        glm::vec3 rO, rD, hitP;
        c->scene->Camera().ScreenToRay(float(mx), float(my), uint32_t(fbW), uint32_t(fbH), rO, rD);
        bool hitGround = c->sim->RaycastTerrain(rO, rD, hitP);

        bool ctrlHeld = (mods & GLFW_MOD_CONTROL) != 0;

        if (button == GLFW_MOUSE_BUTTON_LEFT) {
            if (action == GLFW_PRESS) {
                if (ctrlHeld && hitGround && !c->sim->SelectedIds().empty()) {
                    // Authentic RA2 Force-Fire (Ctrl+Click) on ground or destructible bridge!
                    c->sim->OrderForceFire(c->sim->SelectedIds(), {hitP.x, hitP.z});
                    return;
                }
                if (!c->hudState->placingDefId.empty() && hitGround) {
                    if (c->sim->PlaceBuilding(c->hudState->playerFaction, c->hudState->placingDefId, {hitP.x, hitP.z})) {
                        c->hudState->placingDefId.clear();
                    }
                    return;
                }
                if (c->hudState->superweaponAimMode && hitGround) {
                    if (c->sim->FireSuperweaponKind(c->hudState->playerFaction, c->hudState->activeSuperweaponKind, {hitP.x, hitP.z})) {
                        c->hudState->superweaponAimMode = false;
                    }
                    return;
                }
                if (c->hudState->repairMode && hitGround && c->sim->IsBridgeDestroyed() &&
                    ra2r::BattlefieldMap::IsOnBridge(hitP.x, hitP.z)) {
                    c->sim->RepairBridge(c->hudState->playerFaction);
                    return;
                }
                uint32_t picked = c->sim->PickEntityAtRay(rO, rD);
                if (c->hudState->repairMode && picked) { c->sim->ToggleRepair(picked); return; }
                if (c->hudState->sellMode && picked)   { c->sim->SellBuilding(picked); return; }

                c->hudState->draggingMarquee = true;
                c->hudState->marqueeStart = {float(mx), float(my)};
                c->hudState->marqueeEnd   = {float(mx), float(my)};
            } else if (action == GLFW_RELEASE && c->hudState->draggingMarquee) {
                c->hudState->draggingMarquee = false;
                glm::vec2 p0 = glm::min(c->hudState->marqueeStart, c->hudState->marqueeEnd);
                glm::vec2 p1 = glm::max(c->hudState->marqueeStart, c->hudState->marqueeEnd);
                float aspect = float(fbW) / float(std::max(fbH, 1));
                glm::mat4 vp = c->scene->Camera().ProjMatrix(aspect) * c->scene->Camera().ViewMatrix();
                if (glm::length(p1 - p0) < 6.0f) {
                    // Single click pick OR Double-Click same-type visible select!
                    uint32_t clickedId = c->sim->PickEntityAtRay(rO, rD);
                    double now = glfwGetTime();
                    if (clickedId != 0 && clickedId == c->lastClickedEntity && (now - c->lastLeftClickTime) < 0.36) {
                        std::string defId = c->sim->EntityDefId(clickedId);
                        c->sim->SelectSameTypeVisible(defId, c->hudState->playerFaction, vp, uint32_t(fbW), uint32_t(fbH));
                        c->lastClickedEntity = 0;
                    } else {
                        p0 -= glm::vec2(14.0f); p1 += glm::vec2(14.0f);
                        c->sim->SelectInBox(p0, p1, vp, uint32_t(fbW), uint32_t(fbH), c->hudState->playerFaction);
                        c->lastClickedEntity = clickedId;
                        c->lastLeftClickTime = now;
                    }
                } else {
                    c->sim->SelectInBox(p0, p1, vp, uint32_t(fbW), uint32_t(fbH), c->hudState->playerFaction);
                    c->lastClickedEntity = 0;
                }
                if (!c->sim->SelectedIds().empty() && c->audio) {
                    c->audio->PlayUi(ra2r::SfxType::SelectAck, 0.35f);
                }
            }
        } else if (button == GLFW_MOUSE_BUTTON_RIGHT && action == GLFW_PRESS) {
            if (!c->hudState->placingDefId.empty()) { c->hudState->placingDefId.clear(); return; }
            auto sel = c->sim->SelectedIds();
            if (!sel.empty()) {
                if (ctrlHeld && hitGround) {
                    c->sim->OrderForceFire(sel, {hitP.x, hitP.z});
                    return;
                }
                // Production Rally Point: right-clicking terrain with a Barracks or War Factory selected!
                if (sel.size() == 1 && hitGround && c->sim->SetRallyPoint(sel[0], {hitP.x, hitP.z})) {
                    return;
                }
                uint32_t target = c->sim->PickEntityAtRay(rO, rD);
                bool shiftHeld = (mods & GLFW_MOD_SHIFT) != 0;
                bool altHeld   = (mods & GLFW_MOD_ALT) != 0;
                bool zHeld = (glfwGetKey(w, GLFW_KEY_Z) == GLFW_PRESS);
                if (target && !altHeld) {
                    // Authentic RA2 Spy/Engineer/Cloning-Vats specialist actions take priority, then garrison, then attack!
                    if (!c->sim->OrderSpyAction(sel, target) && !c->sim->OrderEngineerAction(sel, target) &&
                        !c->sim->OrderGrindInfantry(sel, target) && !c->sim->OrderGarrison(sel, target)) {
                        c->sim->OrderAttack(sel, target);
                    }
                }
                else if (hitGround) {
                    if (altHeld) {
                        c->sim->OrderPatrol(sel, {hitP.x, hitP.z});
                    } else if (shiftHeld || zHeld) {
                        c->sim->OrderAppendMove(sel, {hitP.x, hitP.z});
                    } else if (c->hudState->attackMoveMode) {
                        c->sim->OrderAttackMove(sel, {hitP.x, hitP.z});
                        c->hudState->attackMoveMode = false;
                    } else {
                        c->sim->OrderMove(sel, {hitP.x, hitP.z});
                    }
                }
            }
        }
    });

    glfwSetCursorPosCallback(window, [](GLFWwindow* w, double x, double y) {
        auto* c = static_cast<InteractiveContext*>(glfwGetWindowUserPointer(w));
        if (c->draggingOrbit) {
            c->scene->Camera().yawDeg   -= float(x - c->lastMouseX) * 0.25f;
            c->scene->Camera().pitchDeg = std::clamp(c->scene->Camera().pitchDeg + float(y - c->lastMouseY) * 0.22f, 12.0f, 80.0f);
            c->lastMouseX = x; c->lastMouseY = y;
        }
        if (c->hudState->draggingMarquee) {
            c->hudState->marqueeEnd = {float(x), float(y)};
        }
        if (!c->hudState->placingDefId.empty()) {
            int fbW = 1, fbH = 1;
            glfwGetFramebufferSize(w, &fbW, &fbH);
            glm::vec3 rO, rD;
            c->scene->Camera().ScreenToRay(float(x), float(y), uint32_t(fbW), uint32_t(fbH), rO, rD);
            c->hudState->hoverValid = c->sim->RaycastTerrain(rO, rD, c->hudState->hoverWorld);
        }
    });

    glfwSetScrollCallback(window, [](GLFWwindow* w, double /*x*/, double yoff) {
        auto* c = static_cast<InteractiveContext*>(glfwGetWindowUserPointer(w));
        if (c->hud && c->hud->WantCaptureMouse()) return;
        float newDist = std::clamp(c->scene->Camera().distance - float(yoff) * 3.2f, 12.0f, 105.0f);
        c->scene->Camera().distance = newDist;
        // Smooth AAA RTS zoom-to-pitch curve: close zoom lowers toward 26 deg dramatic view, far rises to 54 deg tactical!
        float zFrac = (newDist - 12.0f) / (105.0f - 12.0f);
        float targetPitch = 26.0f + zFrac * 28.0f;
        c->scene->Camera().pitchDeg = c->scene->Camera().pitchDeg * 0.70f + targetPitch * 0.30f;
    });

    auto prevTime = std::chrono::steady_clock::now();
    float simTime = 0.0f;
    uint32_t frameIdx = 0;
    ra2r::PassTimingsMs lastTimings{};
    glm::vec2 camVelXZ(0.0f);
    bool wasCinematicCam = false;
    ra2r::CameraState savedRtsCam{};

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        auto now = std::chrono::steady_clock::now();
        float dt = std::clamp(std::chrono::duration<float>(now - prevTime).count(), 0.001f, 0.05f);
        prevTime = now;
        simTime += dt;

        // Handle HUD Menu mode transitions
        if (hudState.requestQuit) break;
        if (hudState.requestStartShowcase) {
            hudState.requestStartShowcase = false;
            hudState.mode = ra2r::GameMode::Showcase;
            sim.InitShowcaseBattle();
            scene.Camera().target = {0.0f, 1.5f, -1.0f};
            scene.Camera().distance = 44.0f;
            scene.Camera().pitchDeg = 36.0f;
        }
        if (hudState.requestStartSkirmish) {
            hudState.requestStartSkirmish = false;
            hudState.mode = ra2r::GameMode::Skirmish;
            hudState.lobbySettings.playerFaction = hudState.requestSkirmishFaction;
            hudState.playerFaction = hudState.lobbySettings.playerFaction;
            hudState.biome = hudState.lobbySettings.biome;
            scene.SetBiome(hudState.biome);
            sim.InitSkirmish(hudState.lobbySettings);
            ai.Reset(hudState.playerFaction == ra2r::Faction::Allies ? ra2r::Faction::Soviet : ra2r::Faction::Allies,
                     hudState.lobbySettings.difficulty);
            glm::vec2 hb = sim.HomeBasePos(hudState.playerFaction);
            scene.Camera().target = {hb.x, 1.5f, hb.y};
            scene.Camera().distance = 42.0f;
            scene.Camera().pitchDeg = 46.0f;
        }
        if (hudState.requestRematch) {
            hudState.requestRematch = false;
            hudState.lobbySettings.mapId = sim.Map().ActiveMap();
            hudState.lobbySettings.playerFaction = hudState.playerFaction;
            hudState.lobbySettings.biome = hudState.biome;
            hudState.mode = ra2r::GameMode::Skirmish;
            scene.SetBiome(hudState.biome);
            sim.InitSkirmish(hudState.lobbySettings);
            ai.Reset(hudState.playerFaction == ra2r::Faction::Allies ? ra2r::Faction::Soviet : ra2r::Faction::Allies,
                     hudState.lobbySettings.difficulty);
            glm::vec2 hb = sim.HomeBasePos(hudState.playerFaction);
            scene.Camera().target = {hb.x, 1.5f, hb.y};
            scene.ResetTemporalHistory();
        }
        if (hudState.requestSwitchMap) {
            hudState.requestSwitchMap = false;
            hudState.lobbySettings.mapId = hudState.requestSwitchMapId;
            hudState.lobbySettings.playerFaction = hudState.playerFaction;
            hudState.lobbySettings.biome = hudState.biome;
            hudState.mode = ra2r::GameMode::Skirmish;
            scene.SetBiome(hudState.biome);
            sim.InitSkirmish(hudState.lobbySettings);
            ai.Reset(hudState.playerFaction == ra2r::Faction::Allies ? ra2r::Faction::Soviet : ra2r::Faction::Allies,
                     hudState.lobbySettings.difficulty);
            glm::vec2 hb = sim.HomeBasePos(hudState.playerFaction);
            scene.Camera().target = {hb.x, 1.5f, hb.y};
            scene.Camera().distance = 46.0f;
            scene.Camera().pitchDeg = 44.0f;
            scene.ResetTemporalHistory();
        }
        // Keep live 4K biome synced when toggled inside Lobby or Pause Menu!
        if (scene.Biome() != hudState.biome) {
            scene.SetBiome(hudState.biome);
        }

        auto resolveSuperTarget = [&]() -> glm::vec2 {
            double mx = 0, my = 0; glfwGetCursorPos(window, &mx, &my);
            int fbW = 1, fbH = 1; glfwGetFramebufferSize(window, &fbW, &fbH);
            glm::vec3 rO, rD, hitP;
            scene.Camera().ScreenToRay(float(mx), float(my), uint32_t(fbW), uint32_t(fbH), rO, rD);
            return sim.RaycastTerrain(rO, rD, hitP) ? glm::vec2(hitP.x, hitP.z)
                                                    : glm::vec2(scene.Camera().target.x, scene.Camera().target.z);
        };
        if (hudState.requestDemoStorm)  { hudState.requestDemoStorm  = false; sim.TriggerSuperweapon(ra2r::SuperweaponKind::LightningStorm, resolveSuperTarget()); }
        if (hudState.requestDemoNuke)   { hudState.requestDemoNuke   = false; sim.TriggerSuperweapon(ra2r::SuperweaponKind::Nuke,           resolveSuperTarget()); }
        if (hudState.requestDemoChrono) { hudState.requestDemoChrono = false; sim.TriggerSuperweapon(ra2r::SuperweaponKind::Chronosphere,   resolveSuperTarget()); }
        if (hudState.requestDemoIron)   { hudState.requestDemoIron   = false; sim.TriggerSuperweapon(ra2r::SuperweaponKind::IronCurtain,    resolveSuperTarget()); }

        // Smooth Inertial RTS Camera (WASD + Arrow Keys + Screen Edge-Scroll + Q/E Orbit + Split Slider!)
        if (!hud.WantCaptureKeyboard()) {
            float yawRad = scene.Camera().yawDeg * 0.0174532925f;
            glm::vec2 fwd(-std::sin(yawRad), -std::cos(yawRad));
            glm::vec2 right(std::cos(yawRad), -std::sin(yawRad));
            glm::vec2 moveDir(0.0f);
            if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS)    moveDir += fwd;
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS)  moveDir -= fwd;
            if ((glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS && !sim.HasSelectedDeployable()) || glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) moveDir += right;
            if ((glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS && !hudState.attackMoveMode) || glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS)       moveDir -= right;

            // Gentle RTS Screen Edge-Scroll when focused & not hovering HUD
            if (!hud.WantCaptureMouse() && !hudState.paused && hudState.mode != ra2r::GameMode::Menu) {
                double mx = 0, my = 0; int winW = 1, winH = 1;
                glfwGetCursorPos(window, &mx, &my);
                glfwGetWindowSize(window, &winW, &winH);
                const double edge = 12.0;
                if (mx >= 0 && mx <= winW && my >= 0 && my <= winH) {
                    if (mx < edge)        moveDir -= right * 0.75f;
                    if (mx > winW - edge) moveDir += right * 0.75f;
                    if (my < edge)        moveDir += fwd * 0.75f;
                    if (my > winH - edge) moveDir -= fwd * 0.75f;
                }
            }
            if (glm::length(moveDir) > 1.0f) moveDir = glm::normalize(moveDir);
            float maxPanSpd = scene.Camera().distance * 0.92f;
            glm::vec2 desiredVel = moveDir * maxPanSpd;
            camVelXZ = glm::mix(camVelXZ, desiredVel, std::clamp(dt * 12.0f, 0.0f, 1.0f));
            scene.Camera().target.x = std::clamp(scene.Camera().target.x + camVelXZ.x * dt, -68.0f, 68.0f);
            scene.Camera().target.z = std::clamp(scene.Camera().target.z + camVelXZ.y * dt, -68.0f, 68.0f);

            if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) scene.Camera().yawDeg -= 56.0f * dt;
            if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) scene.Camera().yawDeg += 56.0f * dt;
            if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_PRESS)  hudState.splitX = std::clamp(hudState.splitX - 0.5f * dt, 0.05f, 0.95f);
            if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS) hudState.splitX = std::clamp(hudState.splitX + 0.5f * dt, 0.05f, 0.95f);
        }

        // Update Spatial Audio Listener
        float yawRad = scene.Camera().yawDeg * 0.0174532925f;
        audio.SetListener(scene.Camera().EyePosition(), {std::cos(yawRad), 0.0f, -std::sin(yawRad)});

        // F2 Free-Orbit Low Cinematic Camera Mode (smoothly saves & restores RTS isometric camera!)
        if (hudState.cinematicCam && !wasCinematicCam) {
            savedRtsCam = scene.Camera();
            wasCinematicCam = true;
        } else if (!hudState.cinematicCam && wasCinematicCam) {
            scene.Camera().distance = savedRtsCam.distance;
            scene.Camera().pitchDeg = savedRtsCam.pitchDeg;
            scene.Camera().yawDeg   = savedRtsCam.yawDeg;
            wasCinematicCam = false;
        }
        if (hudState.cinematicCam) {
            scene.Camera().distance = glm::mix(scene.Camera().distance, 26.0f, std::clamp(dt * 4.0f, 0.0f, 1.0f));
            scene.Camera().pitchDeg = glm::mix(scene.Camera().pitchDeg, 20.0f, std::clamp(dt * 4.0f, 0.0f, 1.0f));
            scene.Camera().yawDeg  += 14.0f * dt;
        }

        // Tick RTS Simulation with Game Speed (0.5x Slow-Mo / 1.0x Normal / 2.0x Fast, frozen when paused!)
        if (scene.IsBattlefieldMode() && !hudState.paused) {
            int subSteps = (hudState.gameSpeed > 1.5f) ? 2 : 1;
            float subDt = (dt * hudState.gameSpeed) / float(subSteps);
            for (int ss = 0; ss < subSteps; ++ss) {
                sim.Tick(subDt);
                if (hudState.mode == ra2r::GameMode::Skirmish) ai.Update(sim, subDt);
            }
        }

        int fbW = 0, fbH = 0;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        if (fbW > 0 && fbH > 0 && (uint32_t(fbW) != renderer.Width() || uint32_t(fbH) != renderer.Height())) {
            renderer.Resize(uint32_t(fbW), uint32_t(fbH));
        }

        if (scene.IsBattlefieldMode()) {
            scene.SyncFromSimulation(sim, simTime, frameIdx++, renderer.Width(), renderer.Height(),
                                     hudState.rtxEnabled, hudState.splitEnabled, hudState.splitX,
                                     hudState.todPreset, accelMgr, texMgr);
        } else {
            scene.UpdateAssetLab(simTime, frameIdx++, renderer.Width(), renderer.Height(),
                                 hudState.rtxEnabled, hudState.splitEnabled, hudState.splitX,
                                 hudState.todPreset, accelMgr);
        }

        std::function<void(VkCommandBuffer)> overlayFn = nullptr;
        if (useHud && !cfg.captureClean && hud.IsInitialized()) {
            overlayFn = [&](VkCommandBuffer cmd) {
                ra2r::EngineStats es{accelMgr.BlasCount(), accelMgr.LastTlasInstances(),
                                     accelMgr.TotalBlasTriangles(), accelMgr.LastTlasTriangles(),
                                     accelMgr.TotalBlasOriginalBytes(), accelMgr.TotalBlasCompactedBytes(), lastTimings};
                hud.Render(cmd, renderer.Width(), renderer.Height(), hudState, sim, scene, audio, es);
            };
        }

        ra2r::PassTimingsMs t{};
        renderer.RenderFrame(scene, accelMgr, t, overlayFn);
        if (t.totalGpuMs > 0.0) lastTimings = t;

        if (hudState.requestQuickSave) {
            hudState.requestQuickSave = false;
            if (sim.SaveQuickSave("D:/RA2-Graphics/saves/quicksave.json", hudState.biome)) {
                sim.PushAlert("QUICKSAVE COMPLETE", {0.42f, 0.95f, 0.62f}, ra2r::SfxType::EvaReady);
            }
        }
        if (hudState.requestQuickLoad) {
            hudState.requestQuickLoad = false;
            ra2r::BiomePreset loadedBiome = hudState.biome;
            if (sim.LoadQuickSave("D:/RA2-Graphics/saves/quicksave.json", loadedBiome)) {
                hudState.biome = loadedBiome;
                hudState.lobbySettings.biome = loadedBiome;
                hudState.lobbySettings.mapId = sim.Map().ActiveMap();
                scene.SetBiome(loadedBiome);
                sim.PushAlert("QUICKLOAD RESTORED", {0.42f, 0.88f, 1.0f}, ra2r::SfxType::EvaReady);
            }
        }
        if (hudState.requestScreenshot) {
            hudState.requestScreenshot = false;
            std::string dir = cfg.outDir.empty() ? "D:/RA2-Graphics/build/engine/captures" : cfg.outDir;
            renderer.SaveScreenshotPNG(dir + "/screenshot_" + std::to_string(frameIdx) + ".png");
        }
    }

    hud.Shutdown();
    renderer.Shutdown();
    texMgr.Shutdown();
    accelMgr.Shutdown();
    ctx.Shutdown();
    audio.Shutdown();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
