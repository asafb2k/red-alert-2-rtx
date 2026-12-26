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
};

} // namespace

int main(int argc, char** argv) {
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
                                  "Red Alert 2: 2026 4K RTX Remake — Native Vulkan 1.3 Hardware RT", nullptr, nullptr);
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

    ra2r::Scene scene;
    if (startMode == ra2r::GameMode::AssetLab) {
        std::string scenePath = ResolveScenePath(cfg.scenePath, argv[0]);
        scene.LoadAssetLabScene(scenePath, accelMgr, texMgr, cfg.todPreset);
    } else {
        scene.InitBattlefield(accelMgr, texMgr, sim.Rules(), cfg.todPreset);
        if (startMode == ra2r::GameMode::Skirmish) {
            sim.InitSkirmish(startFaction);
            ai.Reset(startFaction == ra2r::Faction::Allies ? ra2r::Faction::Soviet : ra2r::Faction::Allies);
            float baseCenterX = (startFaction == ra2r::Faction::Allies) ? -36.5f : 36.5f;
            scene.Camera().target = {baseCenterX, 1.5f, 0.0f};
            scene.Camera().distance = 66.0f;
            scene.Camera().pitchDeg = 44.0f;
            scene.Camera().yawDeg   = (startFaction == ra2r::Faction::Allies) ? -14.0f : 14.0f;
        } else {
            sim.InitShowcaseBattle();
            scene.Camera().target   = {0.0f, 1.8f, 0.0f};
            scene.Camera().distance = 58.0f;
            scene.Camera().pitchDeg = 38.0f;
            scene.Camera().yawDeg   = 0.0f;
        }
    }
    renderer.UploadMaterialsAndTextures(scene, texMgr);

    // Initialize 4K Tactical HUD when windowed OR when --hud is requested
    bool useHud = (!cfg.headless && !cfg.captureClean) || cfg.forceHud;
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
        hudState.mode = startMode;
        hudState.playerFaction = startFaction;
        hudState.rtxEnabled = cfg.rtxEnabled;
        hudState.splitEnabled = cfg.splitWipe;
        hudState.todPreset = activeTod;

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

            if (scene.IsBattlefieldMode()) {
                scene.SyncFromSimulation(sim, timeSec, fi, cfg.width, cfg.height,
                                         cfg.rtxEnabled, cfg.splitWipe, splitX, activeTod, accelMgr, texMgr);
            } else {
                scene.UpdateAssetLab(timeSec, fi, cfg.width, cfg.height,
                                     cfg.rtxEnabled, cfg.splitWipe, splitX, activeTod, accelMgr);
            }

            std::function<void(VkCommandBuffer)> overlayFn = nullptr;
            if (useHud && (cfg.forceHud || !cfg.captureClean) && hud.IsInitialized()) {
                overlayFn = [&](VkCommandBuffer cmd) {
                    hud.Render(cmd, cfg.width, cfg.height, hudState, sim, scene, audio, lastT, accelMgr.LastTlasTriangles());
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
            std::string tag = cfg.mode;
            if (cfg.splitWipe) tag += "_split_wipe";
            else if (cfg.forceHud) tag += "_hud";
            else tag += "_rtx_on";
            renderer.SaveScreenshotPNG(cfg.outDir + "/capture_4k_" + tag + ".png");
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

    InteractiveContext ic{};
    ic.hudState = &hudState;
    ic.hud = &hud;
    ic.sim = &sim;
    ic.scene = &scene;
    ic.audio = &audio;
    glfwSetWindowUserPointer(window, &ic);

    glfwSetKeyCallback(window, [](GLFWwindow* w, int key, int /*sc*/, int action, int /*mods*/) {
        if (action != GLFW_PRESS) return;
        auto* c = static_cast<InteractiveContext*>(glfwGetWindowUserPointer(w));
        if (key == GLFW_KEY_ESCAPE) {
            if (!c->hudState->placingDefId.empty() || c->hudState->superweaponAimMode) {
                c->hudState->placingDefId.clear();
                c->hudState->superweaponAimMode = false;
            } else if (c->hudState->mode == ra2r::GameMode::Menu) {
                glfwSetWindowShouldClose(w, GLFW_TRUE);
            } else {
                c->hudState->mode = ra2r::GameMode::Menu;
            }
        }
        else if (key == GLFW_KEY_R) { c->hudState->rtxEnabled = !c->hudState->rtxEnabled; }
        else if (key == GLFW_KEY_V) { c->hudState->splitEnabled = !c->hudState->splitEnabled; }
        else if (key == GLFW_KEY_1) { c->hudState->todPreset = 1; }
        else if (key == GLFW_KEY_2) { c->hudState->todPreset = 2; }
        else if (key == GLFW_KEY_3) { c->hudState->todPreset = 3; }
        else if (key == GLFW_KEY_4) { c->hudState->todPreset = 4; }
        else if (key == GLFW_KEY_M) { c->audio->ToggleMute(); }
        else if (key == GLFW_KEY_D) {
            if (c->sim->HasSelectedDeployable()) {
                c->sim->OrderDeploy(c->sim->SelectedIds());
            }
        }
        else if (key == GLFW_KEY_A && !c->sim->SelectedIds().empty()) {
            c->hudState->attackMoveMode = !c->hudState->attackMoveMode;
        }
        else if (key == GLFW_KEY_F7)  { c->hudState->requestDemoStorm  = true; }
        else if (key == GLFW_KEY_F8)  { c->hudState->requestDemoNuke   = true; }
        else if (key == GLFW_KEY_F9)  { c->hudState->requestDemoChrono = true; }
        else if (key == GLFW_KEY_F10) { c->hudState->requestDemoIron   = true; }
        else if (key == GLFW_KEY_H || key == GLFW_KEY_SPACE) {
            glm::vec2 hb = c->sim->HomeBasePos(c->hudState->playerFaction);
            c->scene->Camera().target.x = hb.x;
            c->scene->Camera().target.z = hb.y;
        }
        else if (key == GLFW_KEY_F12) { c->hudState->requestScreenshot = true; }
    });

    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int /*mods*/) {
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

        if (button == GLFW_MOUSE_BUTTON_LEFT) {
            if (action == GLFW_PRESS) {
                if (!c->hudState->placingDefId.empty() && hitGround) {
                    if (c->sim->PlaceBuilding(c->hudState->playerFaction, c->hudState->placingDefId, {hitP.x, hitP.z})) {
                        c->hudState->placingDefId.clear();
                    }
                    return;
                }
                if (c->hudState->superweaponAimMode && hitGround) {
                    if (c->sim->FireSuperweapon(c->hudState->playerFaction, {hitP.x, hitP.z})) {
                        c->hudState->superweaponAimMode = false;
                    }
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
                    // Single click pick
                    p0 -= glm::vec2(14.0f); p1 += glm::vec2(14.0f);
                }
                c->sim->SelectInBox(p0, p1, vp, uint32_t(fbW), uint32_t(fbH), c->hudState->playerFaction);
            }
        } else if (button == GLFW_MOUSE_BUTTON_RIGHT && action == GLFW_PRESS) {
            if (!c->hudState->placingDefId.empty()) { c->hudState->placingDefId.clear(); return; }
            auto sel = c->sim->SelectedIds();
            if (!sel.empty()) {
                uint32_t target = c->sim->PickEntityAtRay(rO, rD);
                if (target) c->sim->OrderAttack(sel, target);
                else if (hitGround) {
                    if (c->hudState->attackMoveMode) {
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
        c->scene->Camera().distance = std::clamp(c->scene->Camera().distance - float(yoff) * 3.0f, 12.0f, 105.0f);
    });

    auto prevTime = std::chrono::steady_clock::now();
    float simTime = 0.0f;
    uint32_t frameIdx = 0;
    ra2r::PassTimingsMs lastTimings{};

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
            hudState.playerFaction = hudState.requestSkirmishFaction;
            sim.InitSkirmish(hudState.playerFaction);
            ai.Reset(hudState.playerFaction == ra2r::Faction::Allies ? ra2r::Faction::Soviet : ra2r::Faction::Allies);
            glm::vec2 hb = sim.HomeBasePos(hudState.playerFaction);
            scene.Camera().target = {hb.x, 1.5f, hb.y};
            scene.Camera().distance = 42.0f;
            scene.Camera().pitchDeg = 46.0f;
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

        // RTS Camera WASD + Arrow keys + Q/E + split slider (D deploys G.I.s when selected!)
        if (!hud.WantCaptureKeyboard()) {
            float yawRad = scene.Camera().yawDeg * 0.0174532925f;
            glm::vec3 fwd(-std::sin(yawRad), 0.0f, -std::cos(yawRad));
            glm::vec3 right(std::cos(yawRad), 0.0f, -std::sin(yawRad));
            float panSpd = scene.Camera().distance * 0.85f * dt;
            if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS)    scene.Camera().target += fwd * panSpd;
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS)  scene.Camera().target -= fwd * panSpd;
            if ((glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS && !sim.HasSelectedDeployable()) || glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) scene.Camera().target += right * panSpd;
            if ((glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS && !hudState.attackMoveMode) || glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS)       scene.Camera().target -= right * panSpd;
            if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) scene.Camera().yawDeg -= 52.0f * dt;
            if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) scene.Camera().yawDeg += 52.0f * dt;
            if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_PRESS)  hudState.splitX = std::clamp(hudState.splitX - 0.5f * dt, 0.05f, 0.95f);
            if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS) hudState.splitX = std::clamp(hudState.splitX + 0.5f * dt, 0.05f, 0.95f);
            scene.Camera().target.x = std::clamp(scene.Camera().target.x, -68.0f, 68.0f);
            scene.Camera().target.z = std::clamp(scene.Camera().target.z, -68.0f, 68.0f);
        }

        // Update Spatial Audio Listener
        float yawRad = scene.Camera().yawDeg * 0.0174532925f;
        audio.SetListener(scene.Camera().EyePosition(), {std::cos(yawRad), 0.0f, -std::sin(yawRad)});

        // Tick RTS Simulation
        if (scene.IsBattlefieldMode()) {
            sim.Tick(dt);
            if (hudState.mode == ra2r::GameMode::Skirmish) ai.Update(sim, dt);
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
                hud.Render(cmd, renderer.Width(), renderer.Height(), hudState, sim, scene, audio,
                           lastTimings, accelMgr.LastTlasTriangles());
            };
        }

        ra2r::PassTimingsMs t{};
        renderer.RenderFrame(scene, accelMgr, t, overlayFn);
        if (t.totalGpuMs > 0.0) lastTimings = t;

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
