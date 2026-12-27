#pragma once

#include "core/Types.h"
#include "render/VulkanContext.h"
#include "render/TextureManager.h"
#include "scene/AssetRegistry.h"
#include "scene/Scene.h"
#include "sim/Simulation.h"
#include "audio/AudioEngine.h"

#include <glm/glm.hpp>
#include <string>
#include <unordered_map>

struct GLFWwindow;

namespace ra2r {

struct HudInputState {
    GameMode mode = GameMode::Menu;
    Faction playerFaction = Faction::Allies;
    bool rtxEnabled = true;
    bool splitEnabled = false;
    float splitX = 0.50f;
    uint32_t todPreset = 1;
    bool showTopBar = true;
    bool shroudEnabled = false;
    bool paused = false;
    bool showHelpOverlay = false;
    bool showSkirmishLobby = false;
    float gameSpeed = 1.0f;        // 0.5x Slow-Mo | 1.0x Normal | 2.0x Fast
    bool photoMode = false;        // F3: Clean Zero-HUD 4K Photo Mode
    bool cinematicCam = false;     // F2: Free-Orbit Low Cinematic Camera
    bool showProfiler = false;     // F4: Live Vulkan 1.3 Hardware-RT Profiler HUD
    BiomePreset biome = BiomePreset::Temperate;
    SkirmishSettings lobbySettings{};

    // Interactive RTS placement / command states
    std::string placingDefId;
    bool repairMode = false;
    bool sellMode = false;
    bool superweaponAimMode = false;
    SuperweaponKind activeSuperweaponKind = SuperweaponKind::LightningStorm;
    bool draggingMarquee = false;
    glm::vec2 marqueeStart{0.0f};
    glm::vec2 marqueeEnd{0.0f};
    glm::vec3 hoverWorld{0.0f};
    bool hoverValid = false;

    // Actions triggered by HUD buttons
    bool requestStartShowcase = false;
    bool requestStartSkirmish = false;
    bool requestRematch = false;
    bool requestSwitchMap = false;
    MapId requestSwitchMapId = MapId::RiverCrossing;
    Faction requestSkirmishFaction = Faction::Allies;
    bool requestDemoStorm = false;
    bool requestDemoNuke = false;
    bool requestDemoChrono = false;
    bool requestDemoIron = false;
    bool requestQuit = false;
    bool requestScreenshot = false;
    bool requestQuickSave = false;
    bool requestQuickLoad = false;
    bool showSkirmishSetup = false; // In-game ESC -> New Skirmish Setup modal!
    bool showScoreboard = false;    // F11 Live Tactical Match Scoreboard overlay!
    bool showRtSettings = false;    // F5 Live Hardware RT & Graphics Settings panel!
    bool continueObserving = false; // Dismisses Victory/Defeat debrief modal to keep observing battlefield!
    RtQualitySettings rtSettings{};
    bool attackMoveMode = false;
    int  preferredBuildTab = -1; // >=0 forces initial build tab (e.g. 1=DEF for defense proof!)
};

class HudOverlay {
public:
    bool Init(VulkanContext* ctx, GLFWwindow* window, bool headless);
    void Shutdown();

    void RegisterCameos(const AssetRegistry& registry, const TextureManager& texMgr, VkSampler clampSampler);

    // Record crisp 4K RA2 Tactical HUD + Menus into active dynamic rendering pass on ldrOutput_
    void Render(VkCommandBuffer cmd,
                uint32_t width, uint32_t height,
                HudInputState& state,
                Simulation& sim,
                Scene& scene,
                SpatialAudioEngine& audio,
                const EngineStats& stats);

    bool WantCaptureMouse() const;
    bool WantCaptureKeyboard() const;
    bool IsInitialized() const { return initialized_; }
    int  ActiveBuildTab() const { return activeBuildTab_; }

private:
    void ApplyRa2Style(Faction faction);
    void DrawMenuOverlay(uint32_t w, uint32_t h, HudInputState& state);
    void DrawPauseOverlay(uint32_t w, uint32_t h, HudInputState& state, SpatialAudioEngine& audio);
    void DrawMatchSummaryModal(uint32_t w, uint32_t h, HudInputState& state, const Simulation& sim);
    void DrawScoreboardOverlay(uint32_t w, uint32_t h, const HudInputState& state, const Simulation& sim);
    void DrawHelpOverlay(uint32_t w, uint32_t h, HudInputState& state);
    void DrawTacticalSidebar(uint32_t w, uint32_t h, HudInputState& state, Simulation& sim, Scene& scene);
    void DrawTopRtxBar(uint32_t w, uint32_t h, HudInputState& state, SpatialAudioEngine& audio,
                       const PassTimingsMs& timings, uint64_t tlasTriangles);
    void DrawRtProfilerOverlay(uint32_t w, uint32_t h, const EngineStats& stats, const Simulation& sim);
    void DrawRtSettingsOverlay(uint32_t w, uint32_t h, HudInputState& state);
    void DrawSelectedUnitCard(uint32_t w, uint32_t h, const HudInputState& state, Simulation& sim);
    void DrawControlGroupTabs(uint32_t w, uint32_t h, const HudInputState& state, Simulation& sim, Scene& scene);
    void DrawWorldOverlays(uint32_t w, uint32_t h, const HudInputState& state, const Simulation& sim, const Scene& scene);

    VulkanContext* ctx_ = nullptr;
    bool headless_ = false;
    bool initialized_ = false;
    VkDescriptorPool imguiPool_ = VK_NULL_HANDLE;
    int activeBuildTab_ = 0;
    float displayedCredits_ = 10000.0f;
    float radarSweepAngle_ = 0.0f;
    float fpsHistory_[64]{};
    int   fpsHistCount_ = 0;
    int   fpsHistCursor_ = 0;

    std::unordered_map<std::string, void*> cameoDescSets_; // ImTextureID per defId
};

} // namespace ra2r
