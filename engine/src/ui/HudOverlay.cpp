#include "ui/HudOverlay.h"
#include "core/Log.h"

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ra2r {

namespace {

PFN_vkVoidFunction VolkLoaderForImGui(const char* name, void* userData) {
    auto* ctx = static_cast<VulkanContext*>(userData);
    PFN_vkVoidFunction fn = vkGetInstanceProcAddr(ctx->Instance(), name);
    if (!fn && ctx->Device()) fn = vkGetDeviceProcAddr(ctx->Device(), name);
    return fn;
}

} // namespace

bool HudOverlay::Init(VulkanContext* ctx, GLFWwindow* window, bool headless) {
    ctx_ = ctx;
    headless_ = headless;

    // Dedicated descriptor pool for ImGui font atlas + cameo textures
    VkDescriptorPoolSize poolSizes[] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 128}
    };
    VkDescriptorPoolCreateInfo pCI{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pCI.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pCI.maxSets = 128;
    pCI.poolSizeCount = 1;
    pCI.pPoolSizes = poolSizes;
    if (vkCreateDescriptorPool(ctx_->Device(), &pCI, nullptr, &imguiPool_) != VK_SUCCESS) {
        RA2R_ERROR("HudOverlay: failed to create ImGui descriptor pool");
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // keep workspace clean
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    if (!headless_ && window) {
        ImGui_ImplGlfw_InitForVulkan(window, true);
    }

    ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_3, VolkLoaderForImGui, ctx_);

    VkFormat colorFmt = VK_FORMAT_R8G8B8A8_UNORM;
    ImGui_ImplVulkan_InitInfo initInfo{};
    initInfo.Instance            = ctx_->Instance();
    initInfo.PhysicalDevice      = ctx_->PhysicalDevice();
    initInfo.Device              = ctx_->Device();
    initInfo.QueueFamily         = ctx_->GraphicsQueueFamily();
    initInfo.Queue               = ctx_->GraphicsQueue();
    initInfo.DescriptorPool      = imguiPool_;
    initInfo.MinImageCount       = 2;
    initInfo.ImageCount          = 2;
    initInfo.MSAASamples         = VK_SAMPLE_COUNT_1_BIT;
    initInfo.UseDynamicRendering = true;
    initInfo.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    initInfo.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    initInfo.PipelineRenderingCreateInfo.pColorAttachmentFormats = &colorFmt;

    if (!ImGui_ImplVulkan_Init(&initInfo)) {
        RA2R_ERROR("HudOverlay: ImGui_ImplVulkan_Init failed");
        return false;
    }

    initialized_ = true;
    RA2R_INFO("HudOverlay: Vulkan 1.3 Dynamic-Rendering 4K RA2 Tactical HUD initialized.");
    return true;
}

void HudOverlay::RegisterCameos(const AssetRegistry& registry, const TextureManager& texMgr, VkSampler clampSampler) {
    if (!initialized_) return;
    cameoDescSets_.clear();
    // Auto-register EVERY loaded cameo texture from AssetRegistry via ImGui_ImplVulkan_AddTexture!
    for (const auto& kv : registry.AllEntries()) {
        const AssetEntry& ae = kv.second;
        if (ae.cameoTexIdx != TextureManager::TEX_WHITE) {
            VkImageView iv = texMgr.GetImageView(ae.cameoTexIdx);
            if (iv) {
                VkDescriptorSet ds = ImGui_ImplVulkan_AddTexture(clampSampler, iv, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                cameoDescSets_[kv.first] = reinterpret_cast<void*>(ds);
            }
        }
    }
}

void HudOverlay::ApplyRa2Style(Faction faction) {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 4.0f;
    st.FrameRounding  = 3.0f;
    st.GrabRounding   = 3.0f;
    st.WindowBorderSize = 1.5f;
    st.FrameBorderSize  = 1.0f;
    st.WindowPadding    = ImVec2(10, 10);
    st.ItemSpacing      = ImVec2(6, 6);

    bool isSoviet = (faction == Faction::Soviet);
    ImVec4 accent      = isSoviet ? ImVec4(0.86f, 0.14f, 0.14f, 1.0f) : ImVec4(0.12f, 0.48f, 0.96f, 1.0f);
    ImVec4 accentHi    = isSoviet ? ImVec4(0.98f, 0.28f, 0.22f, 1.0f) : ImVec4(0.26f, 0.64f, 1.00f, 1.0f);
    ImVec4 accentDim   = isSoviet ? ImVec4(0.45f, 0.08f, 0.08f, 0.85f) : ImVec4(0.08f, 0.24f, 0.52f, 0.85f);

    auto* c = st.Colors;
    c[ImGuiCol_WindowBg]        = ImVec4(0.055f, 0.070f, 0.095f, 0.88f);
    c[ImGuiCol_Border]          = ImVec4(accent.x, accent.y, accent.z, 0.72f);
    c[ImGuiCol_TitleBg]         = ImVec4(0.04f, 0.05f, 0.07f, 0.95f);
    c[ImGuiCol_TitleBgActive]   = accentDim;
    c[ImGuiCol_FrameBg]         = ImVec4(0.10f, 0.12f, 0.16f, 0.92f);
    c[ImGuiCol_FrameBgHovered]  = ImVec4(0.16f, 0.20f, 0.26f, 0.95f);
    c[ImGuiCol_Button]          = ImVec4(0.12f, 0.15f, 0.20f, 0.94f);
    c[ImGuiCol_ButtonHovered]   = accent;
    c[ImGuiCol_ButtonActive]    = accentHi;
    c[ImGuiCol_Tab]             = ImVec4(0.09f, 0.11f, 0.15f, 0.92f);
    c[ImGuiCol_TabHovered]      = accent;
    c[ImGuiCol_TabSelected]     = accent;
    c[ImGuiCol_PlotHistogram]   = accentHi;
    c[ImGuiCol_Text]            = ImVec4(0.94f, 0.96f, 0.99f, 1.0f);
    c[ImGuiCol_Separator]       = ImVec4(accent.x, accent.y, accent.z, 0.45f);
}

void HudOverlay::DrawMenuOverlay(uint32_t w, uint32_t h, HudInputState& state) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    ImVec2 panelSize(state.showSkirmishLobby ? 630.0f * scale : 520.0f * scale,
                     state.showSkirmishLobby ? 630.0f * scale : 460.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.5f - panelSize.x * 0.5f, float(h) * 0.5f - panelSize.y * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(panelSize, ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
    if (ImGui::Begin("##RA2TitleMenu", nullptr, flags)) {
        ImGui::SetWindowFontScale(scale * 1.45f);
        ImGui::TextColored(ImVec4(1.0f, 0.24f, 0.20f, 1.0f), "RED ALERT 2 : 2026 RTX");
        ImGui::SetWindowFontScale(scale * 0.92f);
        ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), "Native C++20 / Vulkan 1.3 Hardware Ray Tracing (4K)");
        ImGui::Separator();
        ImGui::Spacing();

        if (!state.showSkirmishLobby) {
            ImVec2 btnSz(-1.0f, 50.0f * scale);
            ImGui::SetWindowFontScale(scale * 1.12f);
            if (ImGui::Button("4K RTX BATTLE SHOWCASE", btnSz)) {
                state.requestStartShowcase = true;
            }
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.52f, 0.28f, 0.96f));
            if (ImGui::Button("SKIRMISH SETUP LOBBY  (MULTI-BIOME)", btnSz)) {
                state.showSkirmishLobby = true;
            }
            ImGui::PopStyleColor();
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.08f, 0.28f, 0.62f, 0.95f));
            if (ImGui::Button("QUICK SKIRMISH  -  ALLIED FORCES", btnSz)) {
                state.lobbySettings.playerFaction = Faction::Allies;
                state.requestSkirmishFaction = Faction::Allies;
                state.requestStartSkirmish = true;
            }
            ImGui::PopStyleColor();
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.10f, 0.10f, 0.95f));
            if (ImGui::Button("QUICK SKIRMISH  -  SOVIET UNION", btnSz)) {
                state.lobbySettings.playerFaction = Faction::Soviet;
                state.requestSkirmishFaction = Faction::Soviet;
                state.requestStartSkirmish = true;
            }
            ImGui::PopStyleColor();
            ImGui::Spacing();
            if (ImGui::Button("QUIT", ImVec2(-1.0f, 38.0f * scale))) {
                state.requestQuit = true;
            }
            ImGui::Spacing();
            ImGui::SetWindowFontScale(scale * 0.78f);
            ImGui::TextDisabled("Ctrl+1..9 Groups | A Attack-Move | G Guard | S Stop | D Deploy | F6 Shroud | R RTX | ESC Pause");
        } else {
            auto& cfg = state.lobbySettings;
            ImGui::SetWindowFontScale(scale * 1.12f);
            ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.28f, 1.0f), "SKIRMISH SETUP LOBBY");
            ImGui::Spacing();
            ImGui::SetWindowFontScale(scale * 0.94f);

            // 1. Faction
            ImGui::Text("Player Faction:");
            float halfW = (panelSize.x - 32.0f * scale) * 0.5f;
            bool isAll = (cfg.playerFaction == Faction::Allies);
            if (isAll) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.44f, 0.90f, 1.0f));
            if (ImGui::Button("ALLIED FORCES", ImVec2(halfW, 34.0f * scale))) cfg.playerFaction = Faction::Allies;
            if (isAll) ImGui::PopStyleColor();
            ImGui::SameLine();
            if (!isAll) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.84f, 0.14f, 0.14f, 1.0f));
            if (ImGui::Button("SOVIET UNION", ImVec2(halfW, 34.0f * scale))) cfg.playerFaction = Faction::Soviet;
            if (!isAll) ImGui::PopStyleColor();

            ImGui::Spacing();
            // 1B. Battlefield Map Selector (4 Playable Maps: River Crossing | Coastal Harbor | Arctic Fjord | Desert Oasis)
            ImGui::Text("Battlefield Map (4 Playable Arenas):");
            float qMapW = (panelSize.x - 42.0f * scale) * 0.25f;
            const char* mNames[4] = {"RIVER VALLEY", "COASTAL HARBOR", "ARCTIC FJORD", "DESERT OASIS"};
            for (int mi = 0; mi < 4; ++mi) {
                if (mi > 0) ImGui::SameLine();
                bool act = (static_cast<int>(cfg.mapId) == mi);
                if (act) ImGui::PushStyleColor(ImGuiCol_Button, (mi == 0) ? ImVec4(0.16f, 0.56f, 0.34f, 1.0f)
                                                               : ((mi == 1) ? ImVec4(0.10f, 0.48f, 0.78f, 1.0f)
                                                                            : ((mi == 2) ? ImVec4(0.28f, 0.62f, 0.88f, 1.0f)
                                                                                         : ImVec4(0.82f, 0.56f, 0.16f, 1.0f))));
                if (ImGui::Button(mNames[mi], ImVec2(qMapW, 32.0f * scale))) {
                    cfg.mapId = static_cast<MapId>(mi);
                    if (cfg.mapId == MapId::ArcticFjord) {
                        cfg.biome = BiomePreset::ArcticSnow;
                        state.biome = BiomePreset::ArcticSnow;
                    } else if (cfg.mapId == MapId::DesertOasis) {
                        cfg.biome = BiomePreset::DesertBasin;
                        state.biome = BiomePreset::DesertBasin;
                    }
                }
                if (act) ImGui::PopStyleColor();
            }

            ImGui::Spacing();
            // 2. Biome / Map Preset (switches live 4K CC0 ground + atmosphere immediately!)
            ImGui::Text("Biome / Map Preset (Live 4K PBR Terrain):");
            const char* biomeNames[4] = {"Temperate Valley", "Arctic Snow", "Desert Basin", "Urban Twilight"};
            float qW = (panelSize.x - 42.0f * scale) * 0.25f;
            for (int b = 0; b < 4; ++b) {
                if (b > 0) ImGui::SameLine();
                bool act = (static_cast<int>(cfg.biome) == b);
                if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.56f, 0.88f, 1.0f));
                if (ImGui::Button(biomeNames[b], ImVec2(qW, 32.0f * scale))) {
                    cfg.biome = static_cast<BiomePreset>(b);
                    state.biome = cfg.biome;
                }
                if (act) ImGui::PopStyleColor();
            }

            ImGui::Spacing();
            // 3. Starting Credits
            ImGui::Text("Starting Credits:");
            const int credOpts[3] = {5000, 10000, 25000};
            const char* credLabels[3] = {"$ 5,000", "$ 10,000", "$ 25,000"};
            float tW = (panelSize.x - 36.0f * scale) / 3.0f;
            for (int c = 0; c < 3; ++c) {
                if (c > 0) ImGui::SameLine();
                bool act = (cfg.startingCredits == credOpts[c]);
                if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.58f, 0.10f, 1.0f));
                if (ImGui::Button(credLabels[c], ImVec2(tW, 30.0f * scale))) cfg.startingCredits = credOpts[c];
                if (act) ImGui::PopStyleColor();
            }

            ImGui::Spacing();
            // 4. AI Difficulty
            ImGui::Text("AI Commander Difficulty:");
            const char* diffNames[3] = {"Easy", "Normal", "Brutal"};
            for (int d = 0; d < 3; ++d) {
                if (d > 0) ImGui::SameLine();
                bool act = (static_cast<int>(cfg.difficulty) == d);
                if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.20f, 0.18f, 1.0f));
                if (ImGui::Button(diffNames[d], ImVec2(tW, 30.0f * scale))) cfg.difficulty = static_cast<AiDifficulty>(d);
                if (act) ImGui::PopStyleColor();
            }

            ImGui::Spacing();
            // 5. Superweapons & Crates ON / OFF
            ImGui::Checkbox("Superweapons Enabled (Lightning Storm / Nuclear Silo / Chronosphere / Iron Curtain)", &cfg.superweaponsEnabled);
            ImGui::Checkbox("Battlefield Bonus Crates Enabled (Money / Heal / Veterancy / Boost / Map Reveal)", &cfg.cratesEnabled);

            ImGui::Separator();
            ImGui::Spacing();
            ImGui::SetWindowFontScale(scale * 1.15f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.62f, 0.26f, 1.0f));
            if (ImGui::Button("LAUNCH 4K RTX SKIRMISH", ImVec2(-1.0f, 48.0f * scale))) {
                state.biome = cfg.biome;
                state.requestSkirmishFaction = cfg.playerFaction;
                state.requestStartSkirmish = true;
                state.showSkirmishLobby = false;
            }
            ImGui::PopStyleColor();
            ImGui::Spacing();
            ImGui::SetWindowFontScale(scale * 0.94f);
            if (ImGui::Button("BACK TO TITLE MENU", ImVec2(-1.0f, 32.0f * scale))) {
                state.showSkirmishLobby = false;
            }
        }
    }
    ImGui::End();
}

void HudOverlay::DrawPauseOverlay(uint32_t w, uint32_t h, HudInputState& state, SpatialAudioEngine& audio) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    ImVec2 panelSize(500.0f * scale, 535.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.5f - panelSize.x * 0.5f, float(h) * 0.5f - panelSize.y * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(panelSize, ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
    if (ImGui::Begin("##TacticalPauseMenu", nullptr, flags)) {
        ImGui::SetWindowFontScale(scale * 1.40f);
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "TACTICAL PAUSE");
        ImGui::SetWindowFontScale(scale * 0.88f);
        ImGui::TextDisabled("Simulation paused - live 4K Hardware RTX preview active");
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::SetWindowFontScale(scale * 1.05f);
        if (ImGui::Button("RESUME BATTLE  [ESC]", ImVec2(-1.0f, 44.0f * scale))) {
            state.paused = false;
        }
        ImGui::Spacing();

        ImGui::SetWindowFontScale(scale * 0.92f);
        ImGui::Checkbox("Hardware Ray Tracing (RTX)  [R]", &state.rtxEnabled);
        state.rtSettings.rtxMaster = state.rtxEnabled;
        if (ImGui::Button("HARDWARE RT & GRAPHICS SETTINGS  [F5]", ImVec2(-1.0f, 30.0f * scale))) {
            state.showRtSettings = !state.showRtSettings;
            state.paused = false;
        }
        ImGui::Checkbox("RTX OFF | RTX ON Split-Screen Wipe  [V]", &state.splitEnabled);
        ImGui::Checkbox("Tactical Fog-of-War / Shroud  [F6]", &state.shroudEnabled);

        ImGui::Spacing();
        ImGui::Text("Lighting Preset:");
        const char* todLabels[4] = {"1 Midday", "2 Golden", "3 Night", "4 Storm"};
        float btnW = (panelSize.x - 42.0f * scale) * 0.25f;
        for (uint32_t t = 1; t <= 4; ++t) {
            if (t > 1) ImGui::SameLine();
            bool active = (state.todPreset == t);
            if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.54f, 0.92f, 1.0f));
            if (ImGui::Button(todLabels[t - 1], ImVec2(btnW, 28.0f * scale))) state.todPreset = t;
            if (active) ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::Text("Biome Terrain (Live 4K PBR):");
        const char* bLabels[4] = {"Temperate", "Arctic Snow", "Desert", "Urban"};
        for (int b = 0; b < 4; ++b) {
            if (b > 0) ImGui::SameLine();
            bool active = (static_cast<int>(state.biome) == b);
            if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.54f, 0.92f, 1.0f));
            if (ImGui::Button(bLabels[b], ImVec2(btnW, 26.0f * scale))) {
                state.biome = static_cast<BiomePreset>(b);
                state.lobbySettings.biome = state.biome;
            }
            if (active) ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::Text("Battlefield Map (Live 4-Way Switch):");
        float qMapW = (panelSize.x - 42.0f * scale) * 0.25f;
        const char* pMapNames[4] = {"RIVER", "HARBOR", "ARCTIC", "DESERT"};
        for (int mi = 0; mi < 4; ++mi) {
            if (mi > 0) ImGui::SameLine();
            bool act = (static_cast<int>(state.lobbySettings.mapId) == mi);
            if (act) ImGui::PushStyleColor(ImGuiCol_Button, (mi == 0) ? ImVec4(0.16f, 0.56f, 0.34f, 1.0f)
                                                           : ((mi == 1) ? ImVec4(0.10f, 0.48f, 0.78f, 1.0f)
                                                                        : ((mi == 2) ? ImVec4(0.28f, 0.62f, 0.88f, 1.0f)
                                                                                     : ImVec4(0.82f, 0.56f, 0.16f, 1.0f))));
            if (ImGui::Button(pMapNames[mi], ImVec2(qMapW, 28.0f * scale))) {
                state.lobbySettings.mapId = static_cast<MapId>(mi);
                state.requestSwitchMapId = static_cast<MapId>(mi);
                if (state.requestSwitchMapId == MapId::ArcticFjord) {
                    state.biome = BiomePreset::ArcticSnow;
                    state.lobbySettings.biome = BiomePreset::ArcticSnow;
                } else if (state.requestSwitchMapId == MapId::DesertOasis) {
                    state.biome = BiomePreset::DesertBasin;
                    state.lobbySettings.biome = BiomePreset::DesertBasin;
                }
                state.requestSwitchMap = true;
                state.paused = false;
            }
            if (act) ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        float volPct = audio.MasterVolume() * 100.0f;
        if (ImGui::SliderFloat("Master Audio Volume", &volPct, 0.0f, 100.0f, "%.0f%%")) {
            audio.SetMasterVolume(volPct * 0.01f);
        }
        float musPct = audio.MusicVolume() * 100.0f;
        if (ImGui::SliderFloat("Industrial Music Volume", &musPct, 0.0f, 100.0f, "%.0f%%")) {
            audio.SetMusicVolume(musPct * 0.01f);
        }
        bool musOn = audio.IsMusicEnabled();
        if (ImGui::Checkbox("Industrial RTS Soundtrack  [M]", &musOn)) {
            audio.SetMusicEnabled(musOn);
        }
        bool muted = audio.IsMuted();
        if (ImGui::Checkbox("Mute All Audio", &muted)) {
            audio.SetMuted(muted);
        }

        ImGui::Separator();
        ImGui::Spacing();
        float halfP = (panelSize.x - 32.0f * scale) * 0.5f;
        if (ImGui::Button("QUICKSAVE  [F11]", ImVec2(halfP, 32.0f * scale))) {
            state.requestQuickSave = true;
            state.paused = false;
        }
        ImGui::SameLine();
        if (ImGui::Button("QUICKLOAD  [F12]", ImVec2(halfP, 32.0f * scale))) {
            state.requestQuickLoad = true;
            state.paused = false;
        }
        ImGui::Spacing();
        if (ImGui::Button("NEW SKIRMISH SETUP...", ImVec2(-1.0f, 34.0f * scale))) {
            state.showSkirmishSetup = !state.showSkirmishSetup;
        }
        if (state.showSkirmishSetup) {
            ImGui::Indent(8.0f * scale);
            ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f), "NEW SKIRMISH CONFIGURATION:");
            // Faction
            float halfS = (panelSize.x - 46.0f * scale) * 0.5f;
            bool isAll = (state.lobbySettings.playerFaction == Faction::Allies);
            if (isAll) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.44f, 0.88f, 1.0f));
            if (ImGui::Button("ALLIES##ns", ImVec2(halfS, 26.0f * scale))) state.lobbySettings.playerFaction = Faction::Allies;
            if (isAll) ImGui::PopStyleColor();
            ImGui::SameLine();
            if (!isAll) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.82f, 0.16f, 0.16f, 1.0f));
            if (ImGui::Button("SOVIET##ns", ImVec2(halfS, 26.0f * scale))) state.lobbySettings.playerFaction = Faction::Soviet;
            if (!isAll) ImGui::PopStyleColor();

            // Starting Credits ($5k / $10k / $25k)
            const int credOpts[3] = {5000, 10000, 25000};
            const char* credLbls[3] = {"$5,000##ns", "$10,000##ns", "$25,000##ns"};
            float thirdS = (panelSize.x - 52.0f * scale) / 3.0f;
            for (int ci = 0; ci < 3; ++ci) {
                if (ci > 0) ImGui::SameLine();
                bool act = (state.lobbySettings.startingCredits == credOpts[ci]);
                if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.56f, 0.12f, 1.0f));
                if (ImGui::Button(credLbls[ci], ImVec2(thirdS, 24.0f * scale))) state.lobbySettings.startingCredits = credOpts[ci];
                if (act) ImGui::PopStyleColor();
            }

            // AI Difficulty (Easy / Normal / Brutal)
            const char* diffLbls[3] = {"EASY AI##ns", "NORMAL AI##ns", "BRUTAL AI##ns"};
            for (int di = 0; di < 3; ++di) {
                if (di > 0) ImGui::SameLine();
                bool act = (static_cast<int>(state.lobbySettings.difficulty) == di);
                if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.22f, 0.18f, 1.0f));
                if (ImGui::Button(diffLbls[di], ImVec2(thirdS, 24.0f * scale))) state.lobbySettings.difficulty = static_cast<AiDifficulty>(di);
                if (act) ImGui::PopStyleColor();
            }

            ImGui::Checkbox("Battlefield Bonus Crates##ns", &state.lobbySettings.cratesEnabled);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.62f, 0.30f, 1.0f));
            if (ImGui::Button("LAUNCH NEW SKIRMISH", ImVec2(-1.0f, 30.0f * scale))) {
                state.playerFaction = state.lobbySettings.playerFaction;
                state.requestSkirmishFaction = state.lobbySettings.playerFaction;
                state.requestStartSkirmish = true;
                state.showSkirmishSetup = false;
                state.paused = false;
            }
            ImGui::PopStyleColor();
            ImGui::Unindent(8.0f * scale);
        }
        if (ImGui::Button("RESTART SKIRMISH (REMATCH)", ImVec2(-1.0f, 36.0f * scale))) {
            state.paused = false;
            state.requestStartSkirmish = true;
            state.requestSkirmishFaction = state.playerFaction;
        }
        if (ImGui::Button("MAIN MENU", ImVec2(-1.0f, 34.0f * scale))) {
            state.paused = false;
            state.mode = GameMode::Menu;
        }
        if (ImGui::Button("QUIT", ImVec2(-1.0f, 32.0f * scale))) {
            state.requestQuit = true;
        }
    }
    ImGui::End();
}

void HudOverlay::DrawHelpOverlay(uint32_t w, uint32_t h, HudInputState& state) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    ImVec2 sz(570.0f * scale, 450.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(float(w) * 0.5f - sz.x * 0.5f, float(h) * 0.5f - sz.y * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(sz, ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
    if (ImGui::Begin("##HotkeysCard", nullptr, flags)) {
        ImGui::SetWindowFontScale(scale * 1.25f);
        ImGui::TextColored(ImVec4(0.42f, 0.88f, 1.0f, 1.0f), "RED ALERT 2 RTX - TACTICAL CONTROLS [F1]");
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::SetWindowFontScale(scale * 0.90f);
        auto row = [](const char* k, const char* desc) {
            ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.30f, 1.0f), "%-22s", k);
            ImGui::SameLine();
            ImGui::Text("%s", desc);
        };
        row("WASD / Arrows",        "Pan Tactical Camera");
        row("Scroll / Middle-Drag", "Zoom & Free 3D Orbit Camera");
        row("LMB Drag / Dbl-Click", "Box Select / Select All Visible Same Type");
        row("RMB / Z+RMB / Shift+RMB","Move, Attack, Set Rally / Queue Multi-Leg Waypoints");
        row("A / G / S / D / C",    "Attack-Move / Guard / Stop / Deploy / Cycle Stance");
        row("X / P / T",            "Scatter Squad / Select All Combat / Select Same Type");
        row("Ctrl+1..9 / 1..9",     "Assign / Recall Control Group (Dbl-Tap Centers)");
        row("Ctrl+F5..F8 / F5..F8", "Save / Jump to Camera Bookmark (Slots 1-4)");
        row("Ctrl+RMB / Alt+RMB",   "Force-Fire on Ground or Bridge / Continuous Patrol Loop");
        row("Space / H / Home",     "Jump to Last EVA Alert / Jump to Home ConYard");
        row("F11 / Shift+F11 / F12", "Live Scoreboard / QuickSave / QuickLoad");
        row("F2 / F3 / F4 / - +",   "Cinematic Orbit / Photo Mode / RT Profiler / Speed");
        row("Shift+LMB / RMB Cameo","Queue +5 Units / Right-Click Cancel & Refund");
        row("Tab / K / L",          "Cycle Sidebar Tabs / Repair Wrench / Sell Building");
        row("F6 / F7-F10",          "Toggle Fog-of-War Shroud / Superweapon Payloads");
        row("R / V / Shift+1..4",   "Toggle Hardware RTX / Split-Wipe / Time of Day");
        row("ESC / M / F1",         "Pause & Master Audio / Mute SFX / Toggle Help");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        if (ImGui::Button("CLOSE CONTROLS  [F1]", ImVec2(-1.0f, 34.0f * scale))) {
            state.showHelpOverlay = false;
        }
    }
    ImGui::End();
}

void HudOverlay::DrawTopRtxBar(uint32_t /*w*/, uint32_t h, HudInputState& state, SpatialAudioEngine& audio,
                               const PassTimingsMs& timings, uint64_t tlasTriangles) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    ImGui::SetNextWindowPos(ImVec2(14.0f * scale, 12.0f * scale), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove;

    if (ImGui::Begin("##TopRtxBar", nullptr, flags)) {
        ImGui::SetWindowFontScale(scale * 0.92f);
        double fps = (timings.totalGpuMs > 0.01) ? (1000.0 / timings.totalGpuMs) : 0.0;
        ImGui::TextColored(ImVec4(0.35f, 0.88f, 1.0f, 1.0f), "RTX 4090");
        ImGui::SameLine();
        ImGui::Text("| %.1f FPS (%.2f ms | RT %.2f ms) | %lluk tris",
                    fps, timings.totalGpuMs, timings.rtLightingMs,
                    static_cast<unsigned long long>(tlasTriangles / 1000));
        ImGui::SameLine();
        if (ImGui::SmallButton(state.rtxEnabled ? "RTX: ON [R]" : "RTX: OFF [R]")) state.rtxEnabled = !state.rtxEnabled;
        ImGui::SameLine();
        if (ImGui::SmallButton(state.splitEnabled ? "WIPE: ON [V]" : "WIPE: OFF [V]")) state.splitEnabled = !state.splitEnabled;
        ImGui::SameLine();
        if (ImGui::SmallButton("STORM [F7]")) state.requestDemoStorm = true;
        ImGui::SameLine();
        if (ImGui::SmallButton("NUKE [F8]")) state.requestDemoNuke = true;
        ImGui::SameLine();
        if (ImGui::SmallButton("CHRONO [F9]")) state.requestDemoChrono = true;
        ImGui::SameLine();
        if (ImGui::SmallButton("IRON [F10]")) state.requestDemoIron = true;
        ImGui::SameLine();
        if (ImGui::SmallButton(state.shroudEnabled ? "SHROUD: ON [F6]" : "SHROUD: OFF [F6]")) state.shroudEnabled = !state.shroudEnabled;
        ImGui::SameLine();
        char spdBuf[24];
        snprintf(spdBuf, sizeof(spdBuf), "SPD:%.1fx", state.gameSpeed);
        if (ImGui::SmallButton(spdBuf)) {
            state.gameSpeed = (state.gameSpeed < 0.75f) ? 1.0f : ((state.gameSpeed < 1.5f) ? 2.0f : 0.5f);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(state.cinematicCam ? "CAM:ORB [F2]" : "CAM:RTS [F2]")) state.cinematicCam = !state.cinematicCam;
        ImGui::SameLine();
        if (ImGui::SmallButton("PHOTO [F3]")) state.photoMode = !state.photoMode;
        ImGui::SameLine();
        if (ImGui::SmallButton(state.showProfiler ? "PROF: ON [F4]" : "PROF [F4]")) state.showProfiler = !state.showProfiler;
        ImGui::SameLine();
        if (ImGui::SmallButton(state.showRtSettings ? "RT: ON [F5]" : "RT [F5]")) state.showRtSettings = !state.showRtSettings;
        ImGui::SameLine();
        if (ImGui::SmallButton(audio.IsMusicEnabled() ? "MUS: ON [M]" : "MUS: OFF [M]")) audio.ToggleMusic();
        ImGui::SameLine();
        if (ImGui::SmallButton(audio.IsMuted() ? "SFX: MUTE" : "SFX: ON")) audio.ToggleMute();
        ImGui::SameLine();
        if (ImGui::SmallButton("KEYS [F1]")) state.showHelpOverlay = !state.showHelpOverlay;
        ImGui::SameLine();
        if (ImGui::SmallButton("PAUSE [ESC]")) state.paused = !state.paused;
    }
    ImGui::End();
}

void HudOverlay::DrawTacticalSidebar(uint32_t w, uint32_t h, HudInputState& state, Simulation& sim, Scene& scene) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.25f);
    // 4K crisp RA2 Command Sidebar (wider for 96x72 cameos + vertical segmented power bar!)
    float sideW = 340.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(float(w) - sideW, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(sideW, float(h)), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
    const auto& econ = sim.Economy(state.playerFaction);
    bool isSoviet = (state.playerFaction == Faction::Soviet);

    // Smooth rolling gold credits counter
    float creditDiff = float(econ.credits) - displayedCredits_;
    if (std::fabs(creditDiff) < 2.0f) displayedCredits_ = float(econ.credits);
    else displayedCredits_ += creditDiff * 0.18f;
    radarSweepAngle_ = std::fmod(radarSweepAngle_ + 0.035f, 6.2831853f);

    if (ImGui::Begin("##RA2Sidebar", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSz  = ImGui::GetWindowSize();

        // Metallic beveled gunmetal border + glowing faction spine
        ImU32 accentCol = isSoviet ? IM_COL32(215, 34, 34, 255) : IM_COL32(29, 110, 230, 255);
        ImU32 accentDim = isSoviet ? IM_COL32(115, 18, 18, 220) : IM_COL32(18, 56, 128, 220);
        dl->AddRectFilled(ImVec2(winPos.x, winPos.y), ImVec2(winPos.x + 4.0f * scale, winPos.y + winSz.y), accentCol);
        dl->AddRect(ImVec2(winPos.x + 5.0f * scale, winPos.y + 4.0f * scale),
                    ImVec2(winPos.x + winSz.x - 4.0f * scale, winPos.y + winSz.y - 4.0f * scale),
                    IM_COL32(95, 110, 130, 110), 4.0f, 0, 1.5f);

        // ---- 1. STYLIZED FACTION CREST HEADER + ROLLING GOLD CREDITS ----
        ImVec2 hdrPos = ImGui::GetCursorScreenPos();
        float hdrH = 66.0f * scale;
        dl->AddRectFilledMultiColor(
            hdrPos, ImVec2(hdrPos.x + sideW - 20.0f * scale, hdrPos.y + hdrH),
            accentDim, IM_COL32(16, 20, 28, 230), IM_COL32(12, 15, 22, 240), accentDim);
        dl->AddRect(hdrPos, ImVec2(hdrPos.x + sideW - 20.0f * scale, hdrPos.y + hdrH), accentCol, 3.0f, 0, 1.5f);

        // Vector Faction Crest Emblem (left side of header)
        ImVec2 crestC(hdrPos.x + 28.0f * scale, hdrPos.y + hdrH * 0.5f);
        float cr = 18.0f * scale;
        dl->AddCircleFilled(crestC, cr, IM_COL32(14, 18, 26, 255), 24);
        dl->AddCircle(crestC, cr, accentCol, 24, 2.2f * scale);
        // 5-point stylized star emblem
        ImVec2 starPts[10];
        for (int k = 0; k < 10; ++k) {
            float a = -1.570796f + float(k) * 0.6283185f;
            float r = (k % 2 == 0) ? cr * 0.72f : cr * 0.30f;
            starPts[k] = ImVec2(crestC.x + std::cos(a) * r, crestC.y + std::sin(a) * r);
        }
        dl->AddConvexPolyFilled(starPts, 10, isSoviet ? IM_COL32(255, 195, 45, 255) : IM_COL32(150, 215, 255, 255));

        ImGui::SetCursorScreenPos(ImVec2(hdrPos.x + 56.0f * scale, hdrPos.y + 6.0f * scale));
        ImGui::SetWindowFontScale(scale * 1.02f);
        ImGui::TextColored(isSoviet ? ImVec4(1.0f, 0.36f, 0.30f, 1.0f) : ImVec4(0.38f, 0.76f, 1.0f, 1.0f),
                           isSoviet ? "SOVIET UNION" : "ALLIED FORCES");
        ImGui::SetCursorScreenPos(ImVec2(hdrPos.x + 56.0f * scale, hdrPos.y + 28.0f * scale));
        ImGui::SetWindowFontScale(scale * 1.48f);
        ImGui::TextColored(ImVec4(1.0f, 0.87f, 0.28f, 1.0f), "$ %d", static_cast<int>(displayedCredits_ + 0.5f));

        ImGui::SetCursorScreenPos(ImVec2(hdrPos.x, hdrPos.y + hdrH + 8.0f * scale));

        // ---- 2. SHADED 4K TACTICAL RADAR MINIMAP ----
        float mapSz = sideW - 22.0f * scale;
        ImVec2 mapOrigin = ImGui::GetCursorScreenPos();

        // Elevation-shaded 24x24 tactical relief background
        const int RGRID = 24;
        float cellPx = mapSz / float(RGRID);
        for (int gz = 0; gz < RGRID; ++gz) {
            float wz = -BattlefieldMap::HALF_SIZE + (float(gz) + 0.5f) / float(RGRID) * BattlefieldMap::WORLD_SIZE;
            for (int gx = 0; gx < RGRID; ++gx) {
                float wx = -BattlefieldMap::HALF_SIZE + (float(gx) + 0.5f) / float(RGRID) * BattlefieldMap::WORLD_SIZE;
                float y = BattlefieldMap::HeightAt(wx, wz);
                ImU32 c;
                if (BattlefieldMap::IsOnBridge(wx, wz)) {
                    c = IM_COL32(145, 152, 160, 255);
                } else if (y < BattlefieldMap::WATER_LEVEL + 0.05f) {
                    c = (scene.Biome() == BiomePreset::ArcticSnow) ? IM_COL32(34, 96, 158, 255) : IM_COL32(18, 72, 128, 255);
                } else if (BattlefieldMap::IsRoadOrPad(wx, wz)) {
                    c = IM_COL32(72, 78, 86, 255);
                } else {
                    int shade = std::clamp(int(26.0f + y * 16.0f), 18, 105);
                    if (scene.Biome() == BiomePreset::ArcticSnow) {
                        int sw = std::clamp(175 + int(y * 14.0f), 155, 232);
                        c = IM_COL32(sw - 12, sw, std::min(248, sw + 14), 255);
                    } else if (scene.Biome() == BiomePreset::DesertBasin) {
                        int ds = std::clamp(135 + int(y * 14.0f), 108, 205);
                        c = IM_COL32(ds, int(ds * 0.80f), int(ds * 0.50f), 255);
                    } else if (scene.Biome() == BiomePreset::UrbanTwilight) {
                        int ub = std::clamp(48 + int(y * 10.0f), 36, 92);
                        c = IM_COL32(ub, ub + 4, ub + 10, 255);
                    } else {
                        c = IM_COL32(shade, std::min(140, shade + 24), std::max(14, shade - 6), 255);
                    }
                }
                ImVec2 p0(mapOrigin.x + gx * cellPx, mapOrigin.y + gz * cellPx);
                dl->AddRectFilled(p0, ImVec2(p0.x + cellPx + 0.5f, p0.y + cellPx + 0.5f), c);
                // Tactical Shroud / Fog-of-War overlay on minimap when enabled (F6)
                if (state.shroudEnabled) {
                    uint8_t fog = sim.FogCell(state.playerFaction, gx, gz);
                    if (fog == 0) {
                        dl->AddRectFilled(p0, ImVec2(p0.x + cellPx + 0.5f, p0.y + cellPx + 0.5f), IM_COL32(5, 7, 10, 238));
                    } else if (fog == 1) {
                        dl->AddRectFilled(p0, ImVec2(p0.x + cellPx + 0.5f, p0.y + cellPx + 0.5f), IM_COL32(6, 10, 14, 130));
                    }
                }
            }
        }
        // Ore & Gem resource blips on radar (map-aware across all 4 maps!)
        MapId activeM = sim.Map().ActiveMap();
        const glm::vec2 riverOre[4]  = {{-34, -39}, {-32, 39}, {34, -39}, {32, 39}};
        const glm::vec2 harborOre[4] = {{-44, -44}, {-44, 44}, {44, -44}, {44, 44}};
        const glm::vec2 arcticOre[4] = {{-40, -45}, {-40, 45}, {40, -45}, {40, 45}};
        const glm::vec2 desertOre[4] = {{-38, -40}, {-38, 40}, {38, -40}, {38, 40}};
        const glm::vec2* orePtr = (activeM == MapId::CoastalHarbor) ? harborOre
                                : ((activeM == MapId::ArcticFjord) ? arcticOre
                                   : ((activeM == MapId::DesertOasis) ? desertOre : riverOre));
        for (int oi = 0; oi < 4; ++oi) {
            const auto& oc = orePtr[oi];
            float nx = (oc.x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            float nz = (oc.y + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            dl->AddCircleFilled(ImVec2(mapOrigin.x + nx * mapSz, mapOrigin.y + nz * mapSz), 6.5f * scale, IM_COL32(225, 175, 40, 175));
        }
        if (activeM == MapId::CoastalHarbor) {
            // Central Rich Gem Island (0, 0)
            dl->AddCircleFilled(ImVec2(mapOrigin.x + 0.5f * mapSz, mapOrigin.y + 0.5f * mapSz), 6.2f * scale, IM_COL32(195, 75, 255, 225));
        } else if (activeM == MapId::DesertOasis) {
            // Central Oasis Gem Ring surrounding (0, 0)
            dl->AddCircle(ImVec2(mapOrigin.x + 0.5f * mapSz, mapOrigin.y + 0.5f * mapSz), 10.5f * scale, IM_COL32(195, 75, 255, 225), 24, 2.2f * scale);
        } else {
            const glm::vec2 riverGems[2]  = {{-16, -26}, {16, 26}};
            const glm::vec2 arcticGems[2] = {{-25.5f, 0}, {25.5f, 0}};
            const glm::vec2* gPtr = (activeM == MapId::ArcticFjord) ? arcticGems : riverGems;
            for (int gi = 0; gi < 2; ++gi) {
                float nx = (gPtr[gi].x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
                float nz = (gPtr[gi].y + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
                dl->AddCircleFilled(ImVec2(mapOrigin.x + nx * mapSz, mapOrigin.y + nz * mapSz), 4.5f * scale, IM_COL32(195, 75, 255, 210));
            }
        }
        // Crisp gleaming golden diamond Bonus Crate markers on radar!
        for (const auto& cr : sim.Crates()) {
            if (cr.collected) continue;
            float nx = (cr.pos.x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            float nz = (cr.pos.z + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            ImVec2 c(mapOrigin.x + nx * mapSz, mapOrigin.y + nz * mapSz);
            float d = 4.2f * scale;
            dl->AddQuadFilled(ImVec2(c.x, c.y - d), ImVec2(c.x + d, c.y), ImVec2(c.x, c.y + d), ImVec2(c.x - d, c.y), IM_COL32(255, 224, 64, 255));
            dl->AddQuad(ImVec2(c.x, c.y - d), ImVec2(c.x + d, c.y), ImVec2(c.x, c.y + d), ImVec2(c.x - d, c.y), IM_COL32(255, 255, 255, 235), 1.1f * scale);
        }
        // Strategic Capturable Tech Oil Pad diamonds on radar (Amber=Neutral, Blue=Allies, Crimson=Soviet)!
        for (const auto& tp : sim.TechPads()) {
            float nx = (tp.pos.x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            float nz = (tp.pos.z + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            ImVec2 c(mapOrigin.x + nx * mapSz, mapOrigin.y + nz * mapSz);
            float d = 5.2f * scale;
            ImU32 fill = (tp.owner == Faction::Allies) ? IM_COL32(55, 175, 255, 255)
                       : ((tp.owner == Faction::Soviet) ? IM_COL32(255, 62, 56, 255)
                                                        : IM_COL32(255, 195, 48, 255));
            dl->AddQuadFilled(ImVec2(c.x, c.y - d), ImVec2(c.x + d, c.y), ImVec2(c.x, c.y + d), ImVec2(c.x - d, c.y), fill);
            dl->AddQuad(ImVec2(c.x, c.y - d), ImVec2(c.x + d, c.y), ImVec2(c.x, c.y + d), ImVec2(c.x - d, c.y), IM_COL32(255, 255, 255, 235), 1.4f * scale);
        }
        // Subtle radar sweep beam
        ImVec2 radCenter(mapOrigin.x + mapSz * 0.5f, mapOrigin.y + mapSz * 0.5f);
        dl->AddLine(radCenter,
                    ImVec2(radCenter.x + std::cos(radarSweepAngle_) * mapSz * 0.48f,
                           radCenter.y + std::sin(radarSweepAngle_) * mapSz * 0.48f),
                    IM_COL32(110, 235, 165, 65), 1.5f * scale);

        // Live Allied & Soviet units/buildings on radar (respecting Shroud / Fog-of-War!)
        for (const auto& e : sim.Entities()) {
            if (e.isHulk) continue;
            if (state.shroudEnabled && e.faction != state.playerFaction &&
                !sim.IsVisibleTo(state.playerFaction, {e.pos.x, e.pos.z})) {
                continue;
            }
            float nx = (e.pos.x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            float nz = (e.pos.z + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            ImVec2 p(mapOrigin.x + nx * mapSz, mapOrigin.y + nz * mapSz);
            ImU32 col = (e.faction == Faction::Allies) ? IM_COL32(65, 175, 255, 255) : IM_COL32(255, 62, 58, 255);
            float sz = (e.category == UnitCategory::Building) ? 4.2f * scale : 2.6f * scale;
            dl->AddRectFilled(ImVec2(p.x - sz, p.y - sz), ImVec2(p.x + sz, p.y + sz), col);
            if (e.selected) dl->AddRect(ImVec2(p.x - sz - 1, p.y - sz - 1), ImVec2(p.x + sz + 1, p.y + sz + 1), IM_COL32(255, 255, 255, 255));
        }
        // Expanding Radar Ping Rings (Base-Under-Attack / Superweapon Launch Alerts!)
        for (const auto& rp : sim.RadarPings()) {
            float nx = (rp.worldXZ.x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            float nz = (rp.worldXZ.y + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            ImVec2 pp(mapOrigin.x + nx * mapSz, mapOrigin.y + nz * mapSz);
            float ph1 = std::fmod(rp.age * 1.15f, 1.0f);
            float ph2 = std::fmod(rp.age * 1.15f + 0.5f, 1.0f);
            ImU32 c1 = IM_COL32(int(rp.color.r * 255), int(rp.color.g * 255), int(rp.color.b * 255), int((1.0f - ph1) * 245));
            ImU32 c2 = IM_COL32(int(rp.color.r * 255), int(rp.color.g * 255), int(rp.color.b * 255), int((1.0f - ph2) * 245));
            dl->AddCircle(pp, (4.0f + ph1 * 24.0f) * scale, c1, 24, 2.2f * scale);
            dl->AddCircle(pp, (4.0f + ph2 * 24.0f) * scale, c2, 24, 2.0f * scale);
        }

        // Low-Power Radar Minimap Static Flicker Overlay (authentic RA2 power outage!)
        if (econ.lowPower) {
            dl->AddRectFilled(mapOrigin, ImVec2(mapOrigin.x + mapSz, mapOrigin.y + mapSz), IM_COL32(8, 10, 14, 175));
            uint32_t stSeed = static_cast<uint32_t>(sim.SimTime() * 45.0f) * 2654435761u;
            for (int sl = 0; sl < 22; ++sl) {
                stSeed = stSeed * 1664525u + 1013904223u;
                float sy = mapOrigin.y + float(stSeed % 1000u) / 1000.0f * mapSz;
                uint8_t br = static_cast<uint8_t>(65 + ((stSeed >> 16) % 125));
                dl->AddLine(ImVec2(mapOrigin.x, sy), ImVec2(mapOrigin.x + mapSz, sy), IM_COL32(br, br + 10, br + 15, 130), 2.0f * scale);
            }
            dl->AddRectFilled(ImVec2(mapOrigin.x + 12.0f * scale, mapOrigin.y + mapSz * 0.43f),
                              ImVec2(mapOrigin.x + mapSz - 12.0f * scale, mapOrigin.y + mapSz * 0.57f),
                              IM_COL32(115, 14, 14, 225), 3.0f);
            dl->AddText(ImGui::GetFont(), 13.0f * scale, ImVec2(mapOrigin.x + 26.0f * scale, mapOrigin.y + mapSz * 0.47f),
                        IM_COL32(255, 220, 80, 255), "LOW POWER - RADAR OFFLINE");
        }

        // Camera viewport frustum box on radar + powered friendly Gap Generator 35m shroud domes!
        for (const auto& ge : sim.Entities()) {
            if (ge.isHulk || ge.lowPower || ge.buildProgress < 0.99f || ge.defId != "all_gap_generator") continue;
            if (ge.faction != state.playerFaction) continue;
            float gx = (ge.pos.x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            float gz = (ge.pos.z + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
            float gr = (Simulation::GAP_SHROUD_RADIUS / BattlefieldMap::WORLD_SIZE) * mapSz;
            ImVec2 gp(mapOrigin.x + gx * mapSz, mapOrigin.y + gz * mapSz);
            dl->AddCircleFilled(gp, gr, IM_COL32(28, 120, 245, 36), 32);
            dl->AddCircle(gp, gr, IM_COL32(72, 188, 255, 195), 32, 1.4f * scale);
        }
        float cx = (scene.Camera().target.x + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
        float cz = (scene.Camera().target.z + BattlefieldMap::HALF_SIZE) / BattlefieldMap::WORLD_SIZE;
        ImVec2 cp(mapOrigin.x + cx * mapSz, mapOrigin.y + cz * mapSz);
        dl->AddRect(ImVec2(cp.x - 19.0f * scale, cp.y - 12.0f * scale),
                    ImVec2(cp.x + 19.0f * scale, cp.y + 12.0f * scale), IM_COL32(255, 255, 255, 235), 0.0f, 0, 1.8f * scale);
        dl->AddRect(mapOrigin, ImVec2(mapOrigin.x + mapSz, mapOrigin.y + mapSz), accentCol, 2.0f, 0, 2.0f);

        ImGui::InvisibleButton("##RadarMinimap", ImVec2(mapSz, mapSz));
        if (ImGui::IsItemActive() || (ImGui::IsItemHovered() && ImGui::IsMouseDown(0))) {
            ImVec2 mp = ImGui::GetMousePos();
            float rx = std::clamp((mp.x - mapOrigin.x) / mapSz, 0.05f, 0.95f);
            float rz = std::clamp((mp.y - mapOrigin.y) / mapSz, 0.05f, 0.95f);
            scene.Camera().target.x = -BattlefieldMap::HALF_SIZE + rx * BattlefieldMap::WORLD_SIZE;
            scene.Camera().target.z = -BattlefieldMap::HALF_SIZE + rz * BattlefieldMap::WORLD_SIZE;
        }
        // Classic RA2 Minimap Right-Click: issue Move / Attack-Move straight to clicked world coordinate!
        if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            auto sel = sim.SelectedIds();
            if (!sel.empty()) {
                ImVec2 mp = ImGui::GetMousePos();
                float rx = std::clamp((mp.x - mapOrigin.x) / mapSz, 0.04f, 0.96f);
                float rz = std::clamp((mp.y - mapOrigin.y) / mapSz, 0.04f, 0.96f);
                glm::vec2 goal(-BattlefieldMap::HALF_SIZE + rx * BattlefieldMap::WORLD_SIZE,
                               -BattlefieldMap::HALF_SIZE + rz * BattlefieldMap::WORLD_SIZE);
                if (state.attackMoveMode) {
                    sim.OrderAttackMove(sel, goal);
                    state.attackMoveMode = false;
                } else {
                    sim.OrderMove(sel, goal);
                }
            }
        }

        ImGui::Spacing();

        // ---- 3. REPAIR / SELL / HOME / SHROUD + DEPLOY + SUPERWEAPON ----
        ImGui::SetWindowFontScale(scale * 0.84f);
        float qW = (sideW - 40.0f * scale) * 0.25f;
        if (ImGui::Button(state.repairMode ? "[REP]" : "REPAIR", ImVec2(qW, 26.0f * scale))) {
            state.repairMode = !state.repairMode; state.sellMode = false; state.placingDefId.clear();
        }
        ImGui::SameLine();
        if (ImGui::Button(state.sellMode ? "[SELL]" : "SELL", ImVec2(qW, 26.0f * scale))) {
            state.sellMode = !state.sellMode; state.repairMode = false; state.placingDefId.clear();
        }
        ImGui::SameLine();
        if (ImGui::Button("HOME", ImVec2(qW, 26.0f * scale))) {
            glm::vec2 hb = sim.HomeBasePos(state.playerFaction);
            scene.Camera().target.x = hb.x;
            scene.Camera().target.z = hb.y;
        }
        ImGui::SameLine();
        if (ImGui::Button(state.shroudEnabled ? "[FOG]" : "SHROUD", ImVec2(qW, 26.0f * scale))) {
            state.shroudEnabled = !state.shroudEnabled;
        }

        // True RA2 Bridge Repair Button whenever central steel truss bridge is destroyed!
        if (sim.IsBridgeDestroyed()) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.48f, 0.08f, 1.0f));
            if (ImGui::Button("REPAIR BRIDGE  ($500)", ImVec2(-1.0f, 28.0f * scale))) {
                sim.RepairBridge(state.playerFaction);
            }
            ImGui::PopStyleColor();
        }

        // True RA2 Deploy Button whenever G.I.s or MCV are selected!
        if (sim.HasSelectedDeployable()) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.58f, 0.24f, 1.0f));
            if (ImGui::Button("DEPLOY SELECTED UNIT [D]", ImVec2(-1.0f, 28.0f * scale))) {
                sim.OrderDeploy(sim.SelectedIds());
            }
            ImGui::PopStyleColor();
        }

        if (econ.hasSuperweapon || econ.hasSecondarySuperweapon) {
            float pulse = 0.72f + 0.28f * std::sin(sim.SimTime() * 6.5f);
            SuperweaponKind priKind = isSoviet ? SuperweaponKind::Nuke        : SuperweaponKind::LightningStorm;
            SuperweaponKind secKind = isSoviet ? SuperweaponKind::IronCurtain : SuperweaponKind::Chronosphere;
            const char* swPrimary   = isSoviet ? "NUCLEAR MISSILE [F8]" : "LIGHTNING STORM [F7]";
            const char* swSecondary = isSoviet ? "IRON CURTAIN [F10]"   : "CHRONOSPHERE [F9]";
            if (econ.hasSuperweapon) {
                if (econ.superweaponCharge >= 0.99f) {
                    bool aimPri = state.superweaponAimMode && (state.activeSuperweaponKind == priKind);
                    ImVec4 colPri = isSoviet ? ImVec4(0.95f * pulse, 0.22f, 0.10f, 1.0f)
                                             : ImVec4(0.14f, 0.62f * pulse, 0.98f * pulse, 1.0f);
                    ImGui::PushStyleColor(ImGuiCol_Button, aimPri ? ImVec4(1.0f, 0.82f, 0.14f, 1.0f) : colPri);
                    if (ImGui::Button(aimPri ? "CLICK MAP TO UNLEASH!" : (std::string("READY: ") + swPrimary).c_str(),
                                      ImVec2(-1.0f, 28.0f * scale))) {
                        state.superweaponAimMode = !aimPri;
                        state.activeSuperweaponKind = priKind;
                        state.placingDefId.clear();
                    }
                    ImGui::PopStyleColor();
                } else {
                    char swBuf[64];
                    snprintf(swBuf, sizeof(swBuf), "%s %d%%", isSoviet ? "NUCLEAR MISSILE" : "LIGHTNING STORM", int(econ.superweaponCharge * 100.0f));
                    ImGui::ProgressBar(econ.superweaponCharge, ImVec2(-1.0f, 18.0f * scale), swBuf);
                }
            }
            if (econ.hasSecondarySuperweapon) {
                if (econ.secondarySuperweaponCharge >= 0.99f) {
                    bool aimSec = state.superweaponAimMode && (state.activeSuperweaponKind == secKind);
                    ImVec4 colSec = isSoviet ? ImVec4(0.76f * pulse, 0.08f, 0.14f, 1.0f)
                                             : ImVec4(0.10f, 0.78f * pulse, 0.95f * pulse, 1.0f);
                    ImGui::PushStyleColor(ImGuiCol_Button, aimSec ? ImVec4(1.0f, 0.82f, 0.14f, 1.0f) : colSec);
                    if (ImGui::Button(aimSec ? "CLICK TARGET TO ACTIVATE!" : (std::string("READY: ") + swSecondary).c_str(),
                                      ImVec2(-1.0f, 26.0f * scale))) {
                        state.superweaponAimMode = !aimSec;
                        state.activeSuperweaponKind = secKind;
                        state.placingDefId.clear();
                    }
                    ImGui::PopStyleColor();
                } else {
                    char sw2Buf[64];
                    snprintf(sw2Buf, sizeof(sw2Buf), "%s %d%%", isSoviet ? "IRON CURTAIN" : "CHRONOSPHERE", int(econ.secondarySuperweaponCharge * 100.0f));
                    ImGui::ProgressBar(econ.secondarySuperweaponCharge, ImVec2(-1.0f, 18.0f * scale), sw2Buf);
                }
            }
        }

        ImGui::Separator();

        // ---- 4. SEGMENTED VERTICAL POWER BAR + 5 BUILD TABS (BLDG|DEF|INF|VEH|NAV) + CRISP 96x72 CAMEOS ----
        const char* tabNames[5] = {"BLDG", "DEF", "INF", "VEH", "NAV"};
        if (ImGui::BeginTabBar("##BuildTabs")) {
            for (int t = 0; t < 5; ++t) {
                ImGuiTabItemFlags tFlags = (state.preferredBuildTab == t) ? ImGuiTabItemFlags_SetSelected : 0;
                if (ImGui::BeginTabItem(tabNames[t], nullptr, tFlags)) {
                    activeBuildTab_ = t;
                    ImGui::EndTabItem();
                }
            }
            if (state.preferredBuildTab >= 0) state.preferredBuildTab = -1;
            ImGui::EndTabBar();
        }

        ImVec2 bodyStart = ImGui::GetCursorScreenPos();
        float bodyH = std::max(140.0f * scale, (winPos.y + winSz.y) - bodyStart.y - 16.0f * scale);
        float pwrBarW = 24.0f * scale;

        // Draw authentic RA2 glowing segmented vertical power bar on the left spine!
        dl->AddRectFilled(bodyStart, ImVec2(bodyStart.x + pwrBarW, bodyStart.y + bodyH), IM_COL32(10, 13, 18, 255), 2.0f);
        dl->AddRect(bodyStart, ImVec2(bodyStart.x + pwrBarW, bodyStart.y + bodyH), IM_COL32(75, 90, 110, 190), 2.0f);
        const int kSegs = 24;
        float maxScaleMW = float(std::max({econ.powerGenerated, econ.powerConsumed, 400}));
        int litSegs = std::clamp(int(std::round(float(econ.powerGenerated) / maxScaleMW * kSegs)), 0, kSegs);
        int drainSeg = std::clamp(int(std::round(float(econ.powerConsumed) / maxScaleMW * kSegs)), 0, kSegs);
        float segH = (bodyH - 12.0f * scale) / float(kSegs);
        for (int s = 0; s < kSegs; ++s) {
            float yBot = bodyStart.y + bodyH - 6.0f * scale - float(s) * segH;
            float yTop = yBot - segH + 2.0f * scale;
            bool isLit = (s < litSegs);
            ImU32 segCol = IM_COL32(28, 34, 42, 200);
            if (isLit) {
                if (econ.lowPower) segCol = IM_COL32(245, 48, 40, 255);
                else if (s < kSegs / 3) segCol = IM_COL32(245, 195, 40, 255);
                else segCol = IM_COL32(42, 235, 95, 255);
            }
            dl->AddRectFilled(ImVec2(bodyStart.x + 4.0f * scale, yTop),
                              ImVec2(bodyStart.x + pwrBarW - 4.0f * scale, yBot), segCol, 1.0f);
            if (s == drainSeg) {
                dl->AddLine(ImVec2(bodyStart.x + 1.0f, yTop), ImVec2(bodyStart.x + pwrBarW - 1.0f, yTop),
                            IM_COL32(255, 255, 255, 240), 2.0f);
            }
        }

        // Cameo Build Grid to the right of the vertical power bar
        ImGui::SetCursorScreenPos(ImVec2(bodyStart.x + pwrBarW + 8.0f * scale, bodyStart.y));
        ImGui::BeginGroup();

        ImGui::SetWindowFontScale(scale * 0.78f);
        ImGui::TextColored(econ.lowPower ? ImVec4(1.0f, 0.25f, 0.2f, 1.0f) : ImVec4(0.45f, 0.95f, 0.55f, 1.0f),
                           "PWR %d / %d MW%s", econ.powerGenerated, econ.powerConsumed, econ.lowPower ? "  [LOW POWER!]" : "");

        std::vector<const UnitDef*> list;
        if (activeBuildTab_ == 0) list = sim.Rules().DefsFor(state.playerFaction, UnitCategory::Building);
        else if (activeBuildTab_ == 1) list = sim.Rules().DefsFor(state.playerFaction, UnitCategory::Defense);
        else if (activeBuildTab_ == 2) list = sim.Rules().DefsFor(state.playerFaction, UnitCategory::Infantry);
        else if (activeBuildTab_ == 3) {
            list = sim.Rules().DefsFor(state.playerFaction, UnitCategory::Vehicle);
            auto air = sim.Rules().DefsFor(state.playerFaction, UnitCategory::Aircraft);
            list.insert(list.end(), air.begin(), air.end());
        } else {
            list = sim.Rules().DefsFor(state.playerFaction, UnitCategory::Naval);
        }

        // Crisp 4K cameo cards (96x72 cameo art at 4K, cleanly scaled at 1080p!)
        float gridW = sideW - pwrBarW - 34.0f * scale;
        float cardW = (gridW - 8.0f * scale) * 0.5f;
        float cameoH = cardW * 0.75f; // exact 4:3 (e.g. ~96x72 at 4K!)
        float cardH  = cameoH + 22.0f * scale;

        int colIdx = 0;
        for (const UnitDef* def : list) {
            if (def->id == "all_conyard" || def->id == "sov_conyard") continue;
            if (colIdx % 2 == 1) ImGui::SameLine();

            bool isQueued = econ.queueActive[activeBuildTab_] && econ.queues[activeBuildTab_].defId == def->id;
            bool isReady  = isQueued && econ.queues[activeBuildTab_].readyToPlace;

            ImGui::PushID(def->id.c_str());
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImVec2 p1(p0.x + cardW, p0.y + cardH);

            if (ImGui::InvisibleButton("##CameoCard", ImVec2(cardW, cardH))) {
                if (isReady) {
                    state.placingDefId = def->id;
                    state.repairMode = false;
                    state.sellMode = false;
                } else {
                    int qty = ImGui::GetIO().KeyShift ? 5 : 1;
                    sim.StartBuild(state.playerFaction, def->id, qty);
                }
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                sim.CancelBuild(state.playerFaction, def->id);
            }
            int qCount = sim.QueuedCount(state.playerFaction, def->id);
            bool hovered = ImGui::IsItemHovered();

            // Check Tech-Tree Prerequisite Satisfaction for Crisp Visual & Tooltip Feedback!
            bool prereqMet = true;
            std::string prereqLabel;
            if (!def->prerequisite.empty()) {
                prereqMet = false;
                for (const auto& ent : sim.Entities()) {
                    if (!ent.isHulk && !ent.selling && ent.faction == state.playerFaction &&
                        ent.buildProgress >= 0.99f && ent.defId == def->prerequisite) {
                        prereqMet = true;
                        break;
                    }
                }
                const UnitDef* preDef = sim.Rules().Find(def->prerequisite);
                prereqLabel = preDef ? preDef->displayName : def->prerequisite;
            }

            if (hovered) {
                ImGui::SetNextWindowPos(ImVec2(winPos.x - 256.0f * scale, std::clamp(p0.y, 12.0f * scale, float(h) - 140.0f * scale)), ImGuiCond_Always);
                ImGui::BeginTooltip();
                ImGui::SetWindowFontScale(scale * 0.86f);
                ImGui::TextColored(ImVec4(0.95f, 0.98f, 1.0f, 1.0f), "%s  ($%d)", def->displayName.c_str(), def->cost);
                ImGui::TextColored(ImVec4(0.76f, 0.86f, 0.96f, 1.0f), "HP: %.0f%s", def->maxHp,
                                   def->speed > 0.1f ? "  |  Mobile Unit" : "  |  Structure");
                if (def->speed > 0.1f) {
                    ImGui::TextColored(ImVec4(0.72f, 0.90f, 1.0f, 1.0f), "Speed: %.1f m/s  |  Dmg: %.0f", def->speed, def->damage);
                }
                if (def->powerDelta != 0) {
                    ImGui::TextColored(def->powerDelta > 0 ? ImVec4(0.35f, 1.0f, 0.52f, 1.0f) : ImVec4(1.0f, 0.72f, 0.30f, 1.0f),
                                       "Power: %+d MW", def->powerDelta);
                }
                if (!prereqLabel.empty()) {
                    ImGui::TextColored(prereqMet ? ImVec4(0.45f, 0.95f, 0.55f, 1.0f) : ImVec4(1.0f, 0.74f, 0.22f, 1.0f),
                                       "REQUIRES: %s%s", prereqLabel.c_str(), prereqMet ? " [OK]" : " [LOCKED]");
                }
                if (econ.lowPower) {
                    ImGui::TextColored(ImVec4(1.0f, 0.32f, 0.25f, 1.0f), "Low Power: 0.5x Build Speed");
                }
                ImGui::EndTooltip();
            }

            // Metallic dark-steel card frame + cameo artwork
            dl->AddRectFilled(p0, p1, hovered ? IM_COL32(34, 44, 58, 245) : IM_COL32(18, 22, 30, 240), 3.0f);
            auto itC = cameoDescSets_.find(def->id);
            if (itC != cameoDescSets_.end() && itC->second) {
                dl->AddImage(reinterpret_cast<ImTextureID>(itC->second),
                             ImVec2(p0.x + 2.0f * scale, p0.y + 2.0f * scale),
                             ImVec2(p1.x - 2.0f * scale, p0.y + cameoH),
                             ImVec2(0, 0), ImVec2(1, 1),
                             prereqMet ? IM_COL32(255, 255, 255, 255) : IM_COL32(110, 115, 125, 210));
            }
            if (!prereqMet) {
                dl->AddRectFilled(ImVec2(p0.x + 2, p0.y + cameoH * 0.38f), ImVec2(p1.x - 2, p0.y + cameoH * 0.66f), IM_COL32(12, 14, 18, 200));
                dl->AddText(ImGui::GetFont(), 11.5f * scale, ImVec2(p0.x + cardW * 0.22f, p0.y + cameoH * 0.44f), IM_COL32(255, 110, 95, 255), "LOCKED");
            }
            // Footer label bar
            dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + cameoH), ImVec2(p1.x - 1, p1.y - 1), IM_COL32(10, 13, 19, 235));

            // Cost badge (top-right pill) + Classic RA2 Queue Count Badge (top-left xN pill!)
            char costBuf[24];
            snprintf(costBuf, sizeof(costBuf), "$%d", def->cost);
            dl->AddRectFilled(ImVec2(p1.x - 46.0f * scale, p0.y + 3.0f * scale),
                              ImVec2(p1.x - 3.0f * scale, p0.y + 18.0f * scale), IM_COL32(8, 10, 14, 210), 2.0f);
            dl->AddText(ImGui::GetFont(), 12.0f * scale, ImVec2(p1.x - 43.0f * scale, p0.y + 4.0f * scale),
                        IM_COL32(255, 222, 72, 255), costBuf);
            if (qCount > 0) {
                char qBuf[16];
                snprintf(qBuf, sizeof(qBuf), "x%d", qCount);
                dl->AddRectFilled(ImVec2(p0.x + 3.0f * scale, p0.y + 3.0f * scale),
                                  ImVec2(p0.x + 30.0f * scale, p0.y + 19.0f * scale), IM_COL32(20, 118, 225, 235), 2.0f);
                dl->AddText(ImGui::GetFont(), 12.0f * scale, ImVec2(p0.x + 6.0f * scale, p0.y + 4.0f * scale),
                            IM_COL32(255, 255, 255, 255), qBuf);
            }

            // Unit short name in footer (fits full Allied/Soviet structure & unit names cleanly!)
            std::string shortNm = def->displayName;
            if (shortNm.size() > 19) shortNm = shortNm.substr(0, 19);
            dl->AddText(ImGui::GetFont(), 10.5f * scale, ImVec2(p0.x + 4.0f * scale, p0.y + cameoH + 4.0f * scale),
                        IM_COL32(238, 244, 252, 255), shortNm.c_str());

            // Build progress sweep overlay & READY border
            if (isQueued && !isReady) {
                float p = econ.queues[activeBuildTab_].progress;
                dl->AddRectFilled(ImVec2(p0.x + 2, p0.y + cameoH * (1.0f - p)),
                                  ImVec2(p1.x - 2, p0.y + cameoH), IM_COL32(45, 195, 255, 75));
                char pct[16];
                snprintf(pct, sizeof(pct), "%d%%", int(p * 100.0f));
                dl->AddText(ImGui::GetFont(), 16.0f * scale, ImVec2(p0.x + cardW * 0.35f, p0.y + cameoH * 0.38f),
                            IM_COL32(255, 255, 255, 255), pct);
            } else if (isReady) {
                dl->AddRectFilled(ImVec2(p0.x + 2, p0.y + cameoH * 0.32f),
                                  ImVec2(p1.x - 2, p0.y + cameoH * 0.68f), IM_COL32(22, 165, 58, 220));
                dl->AddText(ImGui::GetFont(), 14.0f * scale, ImVec2(p0.x + cardW * 0.24f, p0.y + cameoH * 0.40f),
                            IM_COL32(255, 255, 255, 255), "READY");
            }

            ImU32 borderC = isReady ? IM_COL32(60, 255, 110, 255)
                          : (hovered ? accentCol : IM_COL32(82, 96, 116, 185));
            dl->AddRect(p0, p1, borderC, 3.0f, 0, isReady || hovered ? 2.2f : 1.2f);

            ImGui::PopID();
            colIdx++;
        }

        if (sim.Winner() >= 0) {
            ImGui::Spacing();
            bool won = (sim.Winner() == static_cast<int>(state.playerFaction));
            ImGui::SetWindowFontScale(scale * 1.25f);
            ImGui::TextColored(won ? ImVec4(0.2f, 1.0f, 0.35f, 1.0f) : ImVec4(1.0f, 0.22f, 0.2f, 1.0f),
                               won ? "MISSION ACCOMPLISHED" : "BASE DESTROYED");
        }
        ImGui::EndGroup();
    }
    ImGui::End();

    // Centered Victory / Defeat Tactical Debrief Banner with Battle Stats & Instant Rematch!
    if (sim.Winner() >= 0) {
        bool won = (sim.Winner() == static_cast<int>(state.playerFaction));
        ImVec2 bSz(460.0f * scale, 290.0f * scale);
        ImGui::SetNextWindowPos(ImVec2((float(w) - sideW) * 0.5f - bSz.x * 0.5f, float(h) * 0.5f - bSz.y * 0.5f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(bSz, ImGuiCond_Always);
        ImGuiWindowFlags bFlags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
        if (ImGui::Begin("##VictoryDebrief", nullptr, bFlags)) {
            ImGui::SetWindowFontScale(scale * 1.65f);
            ImGui::TextColored(won ? ImVec4(0.22f, 1.0f, 0.42f, 1.0f) : ImVec4(1.0f, 0.24f, 0.20f, 1.0f),
                               won ? "MISSION ACCOMPLISHED" : "MISSION FAILED");
            ImGui::SetWindowFontScale(scale * 0.92f);
            ImGui::Text("%s", won ? "Enemy command network neutralized." : "All command structures lost.");
            ImGui::Separator();
            int mins = static_cast<int>(sim.SimTime()) / 60;
            int secs = static_cast<int>(sim.SimTime()) % 60;
            ImGui::TextColored(ImVec4(1.0f, 0.87f, 0.30f, 1.0f), "Credits Harvested: $%d   |   Match Time: %02d:%02d",
                               econ.totalCreditsHarvested, mins, secs);
            ImGui::Text("Enemy Units Destroyed: %d   |   Units Lost: %d", econ.unitsDestroyed, econ.unitsLost);
            ImGui::Separator();
            ImGui::Spacing();
            if (ImGui::Button("REMATCH  (PLAY AGAIN)", ImVec2(-1.0f, 40.0f * scale))) {
                state.requestStartSkirmish = true;
                state.requestSkirmishFaction = state.playerFaction;
            }
            if (ImGui::Button("SWITCH FACTION", ImVec2(-1.0f, 36.0f * scale))) {
                state.requestStartSkirmish = true;
                state.requestSkirmishFaction = (state.playerFaction == Faction::Allies) ? Faction::Soviet : Faction::Allies;
            }
            if (ImGui::Button("MAIN MENU", ImVec2(-1.0f, 34.0f * scale))) {
                state.mode = GameMode::Menu;
            }
        }
        ImGui::End();
    }
}

void HudOverlay::DrawRtProfilerOverlay(uint32_t w, uint32_t h, const EngineStats& stats, const Simulation& sim) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    float pw = 360.0f * scale;
    float ph = 248.0f * scale;
    ImGui::SetNextWindowPos(ImVec2(14.0f * scale, 52.0f * scale), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(pw, ph), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.84f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##VulkanRtProfiler", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        dl->AddRectFilled(wp, ImVec2(wp.x + 3.5f * scale, wp.y + ws.y), IM_COL32(55, 215, 255, 255));
        dl->AddRect(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(65, 185, 235, 195), 4.0f, 0, 1.4f);

        const auto& tm = stats.timings;
        double fps = (tm.totalGpuMs > 0.01) ? (1000.0 / tm.totalGpuMs) : 0.0;
        if (fps > 0.1) {
            fpsHistory_[fpsHistCursor_] = float(fps);
            fpsHistCursor_ = (fpsHistCursor_ + 1) % 64;
            if (fpsHistCount_ < 64) fpsHistCount_++;
        }

        float x0 = wp.x + 12.0f * scale;
        float y = wp.y + 8.0f * scale;
        float innerW = ws.x - 24.0f * scale;

        dl->AddText(ImGui::GetFont(), 13.5f * scale, ImVec2(x0, y), IM_COL32(75, 222, 255, 255),
                    "VULKAN 1.3 HARDWARE-RT PROFILER  [F4]");
        y += 18.0f * scale;
        char hdr[96];
        snprintf(hdr, sizeof(hdr), "%ux%u Native | %.1f FPS (%.2f ms)", w, h, fps, tm.totalGpuMs);
        dl->AddText(ImGui::GetFont(), 12.0f * scale, ImVec2(x0, y), IM_COL32(235, 244, 255, 255), hdr);
        y += 18.0f * scale;

        // Per-Pass GPU Breakdown Horizontal Bars
        struct PassRow { const char* lbl; double ms; ImU32 col; };
        const PassRow rows[5] = {
            {"Pass 0  TLAS Build",        tm.tlasBuildMs,         IM_COL32(140, 195, 255, 245)},
            {"Pass 1  G-Buf+Water+VFX",   tm.gbufferMs,           IM_COL32(85,  228, 165, 245)},
            {"Pass 2  RT Lighting (RQ)",  tm.rtLightingMs,        IM_COL32(255, 195,  55, 255)},
            {"Pass 3  SVGF Denoise",      tm.denoiseMs,           IM_COL32(195, 130, 255, 245)},
            {"Pass 4  Sky+Bloom+AgX",     tm.vfxBloomCompositeMs, IM_COL32(255, 120,  95, 245)}
        };
        float maxMs = std::max(10.0f, float(tm.totalGpuMs) * 1.05f);
        for (int i = 0; i < 5; ++i) {
            float frac = std::clamp(float(rows[i].ms) / maxMs, 0.01f, 1.0f);
            float barX = x0 + 162.0f * scale;
            float barW = innerW - 216.0f * scale;
            float barH = 10.0f * scale;
            dl->AddText(ImGui::GetFont(), 11.0f * scale, ImVec2(x0, y - 1.0f * scale), IM_COL32(205, 218, 232, 240), rows[i].lbl);
            dl->AddRectFilled(ImVec2(barX, y + 1.0f * scale), ImVec2(barX + barW, y + 1.0f * scale + barH), IM_COL32(18, 24, 34, 235), 2.0f);
            dl->AddRectFilled(ImVec2(barX, y + 1.0f * scale), ImVec2(barX + barW * frac, y + 1.0f * scale + barH), rows[i].col, 2.0f);
            char mbuf[24];
            snprintf(mbuf, sizeof(mbuf), "%5.2fms", rows[i].ms);
            dl->AddText(ImGui::GetFont(), 11.0f * scale, ImVec2(barX + barW + 6.0f * scale, y - 1.0f * scale), rows[i].col, mbuf);
            y += 15.0f * scale;
        }

        y += 4.0f * scale;
        dl->AddLine(ImVec2(x0, y), ImVec2(x0 + innerW, y), IM_COL32(70, 95, 125, 160), 1.0f);
        y += 6.0f * scale;

        // Hardware BLAS & Live TLAS Geometry Counters
        double origMB = double(stats.blasOriginalBytes) / (1024.0 * 1024.0);
        double compMB = double(stats.blasCompactedBytes) / (1024.0 * 1024.0);
        double savPct = (origMB > 0.01) ? (1.0 - compMB / origMB) * 100.0 : 0.0;
        char bBuf[96], tBuf[96];
        snprintf(bBuf, sizeof(bBuf), "BLAS: %u compacted | %.1f MB (%.1f%% saved)", stats.blasCount, compMB, savPct);
        snprintf(tBuf, sizeof(tBuf), "TLAS: %u inst | %.2fM tris | %zu entities",
                 stats.tlasInstances, double(stats.totalTlasTriangles) / 1e6, sim.Entities().size());
        dl->AddText(ImGui::GetFont(), 11.2f * scale, ImVec2(x0, y), IM_COL32(145, 228, 255, 245), bBuf);
        y += 15.0f * scale;
        dl->AddText(ImGui::GetFont(), 11.2f * scale, ImVec2(x0, y), IM_COL32(255, 218, 110, 245), tBuf);
        y += 18.0f * scale;

        // Rolling 64-Frame FPS Bar Sparkline Graph
        float gH = 44.0f * scale;
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + innerW, y + gH), IM_COL32(10, 14, 22, 230), 3.0f);
        dl->AddRect(ImVec2(x0, y), ImVec2(x0 + innerW, y + gH), IM_COL32(60, 88, 118, 185), 3.0f);
        // 60 FPS reference line
        float y60 = y + gH * (1.0f - 60.0f / 120.0f);
        dl->AddLine(ImVec2(x0 + 2.0f, y60), ImVec2(x0 + innerW - 2.0f, y60), IM_COL32(90, 220, 130, 110), 1.0f);
        dl->AddText(ImGui::GetFont(), 9.5f * scale, ImVec2(x0 + 4.0f * scale, y60 - 10.5f * scale), IM_COL32(120, 230, 155, 190), "60 FPS");
        if (fpsHistCount_ > 0) {
            float barStep = (innerW - 6.0f) / 64.0f;
            int start = (fpsHistCount_ < 64) ? 0 : fpsHistCursor_;
            for (int k = 0; k < fpsHistCount_; ++k) {
                float fVal = fpsHistory_[(start + k) % 64];
                float hFrac = std::clamp(fVal / 120.0f, 0.04f, 1.0f);
                ImU32 c = (fVal >= 60.0f) ? IM_COL32(55, 228, 128, 220)
                        : ((fVal >= 35.0f) ? IM_COL32(250, 195, 55, 220) : IM_COL32(245, 68, 58, 220));
                float bx = x0 + 3.0f + float(k) * barStep;
                dl->AddRectFilled(ImVec2(bx, y + gH - hFrac * (gH - 4.0f) - 2.0f),
                                  ImVec2(bx + std::max(1.5f, barStep - 1.0f), y + gH - 2.0f), c);
            }
        }
    }
    ImGui::End();
}

void HudOverlay::DrawSelectedUnitCard(uint32_t w, uint32_t h, const HudInputState& state, Simulation& sim) {
    auto selIds = sim.SelectedIds();
    if (selIds.empty()) return;

    const Entity* lead = nullptr;
    for (const auto& e : sim.Entities()) {
        if (!e.isHulk && e.id == selIds[0]) { lead = &e; break; }
    }
    if (!lead) return;
    const UnitDef* def = sim.Rules().Find(lead->defId);
    if (!def) return;

    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    float sideW = (state.mode == GameMode::Skirmish) ? (340.0f * scale) : 0.0f;
    float cardW = std::min(480.0f * scale, float(w) - sideW - 28.0f * scale);
    float cardH = 114.0f * scale;
    ImVec2 p0(14.0f * scale, float(h) - cardH - 14.0f * scale);

    ImGui::SetNextWindowPos(p0, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(cardW, cardH), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##SelectedUnitCard", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        bool isSov = (lead->faction == Faction::Soviet);
        ImU32 accent = isSov ? IM_COL32(220, 40, 38, 255) : IM_COL32(36, 132, 245, 255);

        // Left faction spine + subtle metallic inner border
        dl->AddRectFilled(wp, ImVec2(wp.x + 4.5f * scale, wp.y + ws.y), accent);
        dl->AddRect(ImVec2(wp.x + 1, wp.y + 1), ImVec2(wp.x + ws.x - 1, wp.y + ws.y - 1), accent, 4.0f, 0, 1.5f);

        // 1. Cameo Portrait (left, 112x84 at 1x -> 224x168 at 4K)
        float camW = 112.0f * scale;
        float camH = 84.0f * scale;
        ImVec2 c0(wp.x + 12.0f * scale, wp.y + (ws.y - camH) * 0.5f);
        ImVec2 c1(c0.x + camW, c0.y + camH);
        dl->AddRectFilled(c0, c1, IM_COL32(14, 18, 26, 255), 3.0f);
        auto itC = cameoDescSets_.find(lead->defId);
        if (itC != cameoDescSets_.end() && itC->second) {
            dl->AddImage(reinterpret_cast<ImTextureID>(itC->second),
                         ImVec2(c0.x + 2, c0.y + 2), ImVec2(c1.x - 2, c1.y - 2));
        }
        dl->AddRect(c0, c1, accent, 3.0f, 0, 1.6f);

        // Multi-selection badge if >1 units selected
        if (selIds.size() > 1) {
            char mBuf[24];
            snprintf(mBuf, sizeof(mBuf), "x%zu", selIds.size());
            dl->AddRectFilled(ImVec2(c1.x - 32.0f * scale, c0.y + 3.0f * scale),
                              ImVec2(c1.x - 3.0f * scale, c0.y + 20.0f * scale), IM_COL32(16, 22, 32, 235), 2.0f);
            dl->AddText(ImGui::GetFont(), 12.5f * scale, ImVec2(c1.x - 28.0f * scale, c0.y + 4.0f * scale),
                        IM_COL32(255, 222, 72, 255), mBuf);
        }

        // 2. Unit Telemetry Column (right of portrait)
        float tx = c1.x + 12.0f * scale;
        float ty = wp.y + 10.0f * scale;
        float colW = (wp.x + ws.x - 12.0f * scale) - tx;

        // Name + Veterancy badge
        dl->AddText(ImGui::GetFont(), 15.5f * scale, ImVec2(tx, ty), IM_COL32(244, 248, 255, 255), def->displayName.c_str());
        const char* vetLbl = (lead->veterancy >= 2) ? "*** ELITE" : ((lead->veterancy == 1) ? "^ VETERAN" : "ROOKIE");
        ImU32 vetCol = (lead->veterancy >= 2) ? IM_COL32(255, 86, 68, 255)
                     : ((lead->veterancy == 1) ? IM_COL32(255, 215, 58, 255) : IM_COL32(155, 175, 198, 225));
        char vkBuf[48];
        snprintf(vkBuf, sizeof(vkBuf), "%s  |  %d KILLS", vetLbl, lead->kills);
        dl->AddText(ImGui::GetFont(), 12.0f * scale, ImVec2(tx, ty + 20.0f * scale), vetCol, vkBuf);

        // Crisp Green/Amber/Red HP Bar + Exact HP Readout
        float hpFrac = std::clamp(lead->hp / std::max(lead->maxHp, 1.0f), 0.0f, 1.0f);
        ImU32 hpCol = (hpFrac > 0.55f) ? IM_COL32(48, 232, 92, 255)
                    : ((hpFrac > 0.25f) ? IM_COL32(245, 192, 42, 255) : IM_COL32(245, 52, 46, 255));
        float barY = ty + 38.0f * scale;
        float barH = 14.0f * scale;
        dl->AddRectFilled(ImVec2(tx, barY), ImVec2(tx + colW, barY + barH), IM_COL32(12, 16, 22, 255), 2.0f);
        dl->AddRectFilled(ImVec2(tx + 1.5f, barY + 1.5f),
                          ImVec2(tx + 1.5f + (colW - 3.0f) * hpFrac, barY + barH - 1.5f), hpCol, 2.0f);
        dl->AddRect(ImVec2(tx, barY), ImVec2(tx + colW, barY + barH), IM_COL32(95, 112, 132, 210), 2.0f);
        char hpTxt[40];
        snprintf(hpTxt, sizeof(hpTxt), "HP %d / %d", int(std::ceil(lead->hp)), int(std::ceil(lead->maxHp)));
        dl->AddText(ImGui::GetFont(), 11.5f * scale, ImVec2(tx + 6.0f * scale, barY + 1.0f * scale), IM_COL32(255, 255, 255, 255), hpTxt);

        // Live Contextual Status Line (Harrier Ammo/Pad, Harvester Cargo, Building Power/Status)
        char stBuf[96] = {};
        ImU32 stCol = IM_COL32(125, 212, 255, 255);
        if (lead->defId == "all_harrier") {
            const char* aNames[5] = {"DOCKED", "VTOL TAKEOFF", "STRIKE RUN", "RETURNING", "VTOL LANDING"};
            int ai = std::clamp(static_cast<int>(lead->airState), 0, 4);
            snprintf(stBuf, sizeof(stBuf), "AMMO %d/%d  |  PAD %d  |  %s",
                     lead->ammo, lead->maxAmmo, std::max(1, lead->homePadIndex + 1), aNames[ai]);
            stCol = (lead->ammo > 0) ? IM_COL32(92, 228, 255, 255) : IM_COL32(255, 195, 68, 255);
        } else if (lead->defId == "sov_typhoon") {
            bool sub = (lead->submergeDepth > 0.80f);
            if (lead->sonarRevealedTimer > 0.0f) {
                snprintf(stBuf, sizeof(stBuf), "SONAR DETECTED! (%.1fs)  |  %s",
                         lead->sonarRevealedTimer, sub ? "SUBMERGED" : "SURFACED");
                stCol = IM_COL32(255, 208, 62, 255);
            } else {
                snprintf(stBuf, sizeof(stBuf), "DEPTH: %s  |  TWIN TORPEDOES", sub ? "SUBMERGED [STEALTH]" : "SURFACED [ATTACK]");
                stCol = sub ? IM_COL32(82, 222, 255, 255) : IM_COL32(255, 128, 72, 255);
            }
        } else if (lead->defId == "all_spy") {
            if (!lead->spyDisguiseDefId.empty()) {
                snprintf(stBuf, sizeof(stBuf), "[DISGUISED]  INFILTRATOR  |  RMB ENEMY BLDG");
                stCol = IM_COL32(72, 245, 172, 255);
            } else {
                snprintf(stBuf, sizeof(stBuf), "SPY  |  RMB ENEMY INF DISGUISE / BLDG INFILTRATE");
                stCol = IM_COL32(132, 214, 255, 255);
            }
        } else if (lead->defId == "all_mirage") {
            if (lead->disguised) {
                snprintf(stBuf, sizeof(stBuf), "[CAMOUFLAGED]  TREE DISGUISE  |  +25%% AMBUSH");
                stCol = IM_COL32(62, 245, 138, 255);
            } else {
                snprintf(stBuf, sizeof(stBuf), "MIRAGE THERMAL CANNON  |  SPEED %.1f m/s", def->speed);
                stCol = IM_COL32(255, 186, 68, 255);
            }
        } else if (lead->defId == "sov_mcv" || lead->defId == "all_mcv") {
            snprintf(stBuf, sizeof(stBuf), "MOBILE CONSTRUCTION VEHICLE  |  SPEED %.1f m/s", def->speed);
            stCol = IM_COL32(255, 206, 72, 255);
        } else if (def->isHarvester) {
            snprintf(stBuf, sizeof(stBuf), "CARGO: $%d %s", int(lead->cargoCredits), lead->cargoHasGems ? "GEMS" : "ORE");
            stCol = lead->cargoHasGems ? IM_COL32(210, 120, 255, 255) : IM_COL32(255, 210, 68, 255);
        } else if (lead->isGarrisonBunker) {
            snprintf(stBuf, sizeof(stBuf), "GARRISON %zu / %d  |  +35%% RNG  |  -50%% DMG",
                     lead->garrisonOccupants.size(), Simulation::MAX_GARRISON_OCCUPANTS);
            stCol = lead->garrisonOccupants.empty() ? IM_COL32(180, 196, 212, 235) : IM_COL32(82, 238, 152, 255);
        } else if (lead->defId == "all_service_depot") {
            snprintf(stBuf, sizeof(stBuf), "%s  |  PURGES DRONES",
                     lead->depotRepairActive ? "PAD: WELDING" : "PAD: READY");
            stCol = lead->depotRepairActive ? IM_COL32(255, 212, 68, 255) : IM_COL32(92, 238, 148, 255);
        } else if (lead->defId == "all_gap_generator") {
            snprintf(stBuf, sizeof(stBuf), "GAP SHROUD (R=35m): %s",
                     lead->lowPower ? "LOW POWER - OFFLINE" : "ACTIVE [STEALTH DOME]");
            stCol = lead->lowPower ? IM_COL32(255, 72, 62, 255) : IM_COL32(82, 205, 255, 255);
        } else if (def->category == UnitCategory::Building || def->category == UnitCategory::Defense) {
            snprintf(stBuf, sizeof(stBuf), "POWER %+d MW  |  %s", def->powerDelta, lead->lowPower ? "LOW POWER" : "ONLINE");
            stCol = lead->lowPower ? IM_COL32(255, 72, 62, 255) : IM_COL32(92, 238, 128, 255);
        } else {
            snprintf(stBuf, sizeof(stBuf), "COST $%d  |  SPEED %.1f m/s", def->cost, def->speed);
        }
        dl->AddText(ImGui::GetFont(), 11.8f * scale, ImVec2(tx, barY + barH + 5.0f * scale), stCol, stBuf);

        // Contextual Command Hint Footer + Clickable Tactical Stance Pill ([C] AGGRESSIVE | GUARD | HOLD FIRE)!
        if (def->category != UnitCategory::Building && def->weapon != WeaponKind::None) {
            const char* stLbl = (lead->stance == UnitStance::HoldFire) ? "[C] HOLD FIRE"
                              : ((lead->stance == UnitStance::Guard)   ? "[C] GUARD" : "[C] AGGRESSIVE");
            ImVec4 stBtnCol = (lead->stance == UnitStance::HoldFire) ? ImVec4(0.72f, 0.48f, 0.14f, 0.92f)
                            : ((lead->stance == UnitStance::Guard)   ? ImVec4(0.14f, 0.48f, 0.72f, 0.92f)
                                                                     : ImVec4(0.72f, 0.20f, 0.18f, 0.92f));
            ImGui::SetCursorScreenPos(ImVec2(wp.x + ws.x - 118.0f * scale, ty + 2.0f * scale));
            ImGui::PushStyleColor(ImGuiCol_Button, stBtnCol);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(stBtnCol.x + 0.14f, stBtnCol.y + 0.14f, stBtnCol.z + 0.14f, 1.0f));
            ImGui::SetWindowFontScale(scale * 0.78f);
            if (ImGui::Button(stLbl, ImVec2(106.0f * scale, 22.0f * scale))) {
                sim.CycleStance(selIds);
            }
            ImGui::PopStyleColor(2);
            ImGui::SetWindowFontScale(1.0f);
        }
        const char* hint = lead->isGarrisonBunker
            ? (lead->garrisonOccupants.empty() ? "Right-Click w/ G.I. or Conscript to Garrison" : "[D] Eject Garrison  |  Fortified Fire")
            : ((lead->defId == "sov_mcv" || lead->defId == "all_mcv")
               ? "[D] Deploy -> Construction Yard  |  [X] Scatter"
               : ((lead->defId == "sov_conyard" || lead->defId == "all_conyard")
                  ? "[D] Pack Up -> MCV  |  REPAIR / SELL"
                  : (def->canDeploy
                     ? "[A] Atk-Move  [G] Guard  [C] Stance  [D] Deploy"
                     : ((def->category == UnitCategory::Building)
                        ? "[RMB] Set Rally Point  |  REPAIR / SELL"
                        : "[A] Atk-Move  [X] Scatter  [C] Stance  [Ctrl+1..9]"))));
        dl->AddText(ImGui::GetFont(), 10.6f * scale, ImVec2(tx, barY + barH + 22.0f * scale), IM_COL32(175, 192, 212, 220), hint);
    }
    ImGui::End();
}

void HudOverlay::DrawControlGroupTabs(uint32_t w, uint32_t h, const HudInputState& state, Simulation& sim, Scene& scene) {
    auto groups = sim.GetControlGroupSummaries(state.playerFaction);
    if (groups.empty()) return;

    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    float sideW = (state.mode == GameMode::Skirmish) ? (340.0f * scale) : 0.0f;
    float tabW = 64.0f * scale;
    float tabH = 44.0f * scale;
    float gap  = 6.0f * scale;
    float totalW = float(groups.size()) * tabW + float(groups.size() - 1) * gap + 14.0f * scale;
    float availW = float(w) - sideW;
    // Place cleanly bottom-center right of the Unit Card (never overlapping!)
    float minX = 14.0f * scale + 488.0f * scale;
    float cx = std::max(minX, (availW - totalW) * 0.5f);
    ImVec2 winP(cx, float(h) - tabH - 22.0f * scale);

    ImGui::SetNextWindowPos(winP, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(totalW, tabH + 12.0f * scale), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##ControlGroupTabs", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        bool isSov = (state.playerFaction == Faction::Soviet);
        ImU32 accent = isSov ? IM_COL32(220, 40, 38, 255) : IM_COL32(36, 132, 245, 255);
        for (size_t gi = 0; gi < groups.size(); ++gi) {
            if (gi > 0) ImGui::SameLine(0.0f, gap);
            const auto& g = groups[gi];
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImVec2 p1(p0.x + tabW, p0.y + tabH);
            char btnId[24];
            snprintf(btnId, sizeof(btnId), "##cgTab%d", g.slot);
            bool clicked = ImGui::InvisibleButton(btnId, ImVec2(tabW, tabH));
            bool hovered = ImGui::IsItemHovered();
            bool dblClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
            if (clicked || dblClicked) {
                glm::vec2 cent{};
                if (sim.RecallControlGroup(g.slot, state.playerFaction, &cent) > 0 && dblClicked) {
                    scene.Camera().target.x = cent.x;
                    scene.Camera().target.z = cent.y;
                }
            }
            dl->AddRectFilled(p0, p1, hovered ? IM_COL32(30, 42, 58, 245) : IM_COL32(14, 19, 28, 232), 3.0f);
            dl->AddRect(p0, p1, hovered ? IM_COL32(255, 222, 72, 255) : accent, 3.0f, 0, 1.5f);
            char lbl[24];
            snprintf(lbl, sizeof(lbl), "[%d] x%d", g.slot, g.count);
            dl->AddText(ImGui::GetFont(), 13.0f * scale, ImVec2(p0.x + 8.0f * scale, p0.y + 6.0f * scale),
                        IM_COL32(242, 248, 255, 255), lbl);
            // Average Squad HP Bar at bottom of tab
            float bx0 = p0.x + 6.0f * scale, bx1 = p1.x - 6.0f * scale;
            float by0 = p1.y - 12.0f * scale, by1 = p1.y - 5.0f * scale;
            ImU32 hpCol = (g.avgHpFrac > 0.55f) ? IM_COL32(55, 235, 96, 255)
                        : ((g.avgHpFrac > 0.25f) ? IM_COL32(248, 200, 44, 255) : IM_COL32(245, 55, 45, 255));
            dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), IM_COL32(8, 12, 16, 255), 1.5f);
            dl->AddRectFilled(ImVec2(bx0 + 1.0f, by0 + 1.0f),
                              ImVec2(bx0 + 1.0f + (bx1 - bx0 - 2.0f) * std::clamp(g.avgHpFrac, 0.0f, 1.0f), by1 - 1.0f),
                              hpCol, 1.5f);
        }
    }
    ImGui::End();
}

void HudOverlay::DrawScoreboardOverlay(uint32_t w, uint32_t h, const HudInputState& state, const Simulation& sim) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    float sideW = (state.mode == GameMode::Skirmish) ? (340.0f * scale) : 0.0f;
    ImVec2 sz(430.0f * scale, 228.0f * scale);
    ImVec2 pos(float(w) - sideW - sz.x - 16.0f * scale, 54.0f * scale);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(sz, ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##LiveScoreboard", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        dl->AddRect(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(65, 165, 245, 220), 4.0f, 0, 1.6f);

        const auto& aE = sim.Economy(Faction::Allies);
        const auto& sE = sim.Economy(Faction::Soviet);
        ImGui::SetWindowFontScale(scale * 1.05f);
        ImGui::TextColored(ImVec4(0.42f, 0.88f, 1.0f, 1.0f), "LIVE TACTICAL SCOREBOARD  [F11]");
        ImGui::Separator();
        ImGui::SetWindowFontScale(scale * 0.90f);

        auto sRow = [&](const char* label, const char* aVal, const char* sVal) {
            ImGui::TextColored(ImVec4(0.82f, 0.88f, 0.95f, 1.0f), "%-21s", label);
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.32f, 0.78f, 1.0f, 1.0f), "%11s", aVal);
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 0.36f, 0.32f, 1.0f), "%11s", sVal);
        };
        sRow("METRIC", "ALLIES", "SOVIET");
        ImGui::Separator();
        char a1[24], s1[24], a2[24], s2[24], a3[24], s3[24], a4[24], s4[24], a5[24], s5[24];
        snprintf(a1, sizeof(a1), "$%d", aE.totalCreditsHarvested); snprintf(s1, sizeof(s1), "$%d", sE.totalCreditsHarvested);
        snprintf(a2, sizeof(a2), "%d",  aE.unitsBuilt);            snprintf(s2, sizeof(s2), "%d",  sE.unitsBuilt);
        snprintf(a3, sizeof(a3), "%d",  aE.unitsDestroyed);        snprintf(s3, sizeof(s3), "%d",  sE.unitsDestroyed);
        snprintf(a4, sizeof(a4), "%d",  aE.structuresDestroyed);   snprintf(s4, sizeof(s4), "%d",  sE.structuresDestroyed);
        snprintf(a5, sizeof(a5), "%d",  aE.superweaponsFired);     snprintf(s5, sizeof(s5), "%d",  sE.superweaponsFired);
        sRow("Credits Harvested", a1, s1);
        sRow("Units Trained",     a2, s2);
        sRow("Units Destroyed",   a3, s3);
        sRow("Buildings Razed",   a4, s4);
        sRow("Superweapons Fired",a5, s5);
    }
    ImGui::End();
}

void HudOverlay::DrawWorldOverlays(uint32_t w, uint32_t h, const HudInputState& state,
                                   const Simulation& sim, const Scene& scene) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    float sideScale = std::clamp(float(h) / 1080.0f, 0.85f, 2.25f);
    float clipRight = (state.mode == GameMode::Skirmish) ? (float(w) - 340.0f * sideScale) : float(w);
    dl->PushClipRect(ImVec2(0.0f, 0.0f), ImVec2(clipRight, float(h)), true);
    float aspect = float(w) / float(std::max(h, 1u));
    glm::mat4 vp = scene.Camera().ProjMatrix(aspect) * scene.Camera().ViewMatrix();

    // 1. Unit / Building health bars & RA2 Gold Veterancy Chevrons (^ / ***)
    float uiScale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    for (const auto& e : sim.Entities()) {
        if (e.isHulk) continue;
        if (state.shroudEnabled && e.faction != state.playerFaction &&
            !sim.IsVisibleTo(state.playerFaction, {e.pos.x, e.pos.z})) {
            continue;
        }
        if (!e.selected && e.veterancy == 0 && e.sonarRevealedTimer <= 0.0f && !e.lowPower &&
            e.defId != "all_harrier" && !e.isGarrisonBunker &&
            e.hp >= e.maxHp * 0.98f && e.buildProgress >= 0.99f) continue;

        const UnitDef* d = sim.Rules().Find(e.defId);
        float topY = (d ? d->height : 2.5f) + 0.9f;
        glm::vec4 clip = vp * glm::vec4(e.pos.x, e.pos.y + topY, e.pos.z, 1.0f);
        if (clip.w <= 0.1f) continue;
        glm::vec2 ndc = glm::vec2(clip.x, clip.y) / clip.w;
        float sx = (ndc.x * 0.5f + 0.5f) * float(w);
        float sy = (ndc.y * 0.5f + 0.5f) * float(h);
        if (sx < 0 || sx > float(w) || sy < 0 || sy > float(h)) continue;

        float barW = ((e.category == UnitCategory::Building) ? 54.0f : 38.0f) * uiScale;
        float barH = (e.selected ? 6.0f : 5.0f) * uiScale;
        float frac = std::clamp(e.hp / std::max(e.maxHp, 1.0f), 0.0f, 1.0f);
        ImU32 fillCol = (frac > 0.55f) ? IM_COL32(68, 240, 102, 245)
                      : (frac > 0.25f) ? IM_COL32(248, 206, 44, 245)
                                       : IM_COL32(248, 60, 48, 245);
        float bx0 = sx - barW * 0.5f;
        float bx1 = sx + barW * 0.5f;
        dl->AddRectFilled(ImVec2(bx0, sy), ImVec2(bx1, sy + barH), IM_COL32(8, 12, 16, 225));
        dl->AddRectFilled(ImVec2(bx0 + 1.0f, sy + 1.0f),
                          ImVec2(bx0 + 1.0f + (barW - 2.0f) * frac, sy + barH - 1.0f), fillCol);
        // Classic RA2 segmented HP pips + crisp thin screen-space selection corner ticks (zero hull green wash!)
        if (e.selected) {
            int pips = (e.category == UnitCategory::Building) ? 10 : 6;
            for (int p = 1; p < pips; ++p) {
                float px = bx0 + (barW * float(p)) / float(pips);
                dl->AddLine(ImVec2(px, sy + 1.0f), ImVec2(px, sy + barH - 1.0f), IM_COL32(8, 12, 16, 210), 1.0f);
            }
            dl->AddRect(ImVec2(bx0, sy), ImVec2(bx1, sy + barH), IM_COL32(180, 255, 195, 220), 0.0f, 0, 1.0f);
            // Crisp thin classic RA2 L-ticks flanking the top HP bar
            ImU32 tickCol = IM_COL32(115, 255, 145, 245);
            float pad = 4.0f * uiScale;
            float tLen = 5.5f * uiScale;
            float lw = 1.6f * uiScale;
            dl->AddLine(ImVec2(bx0 - pad, sy - 1.0f), ImVec2(bx0 - pad + tLen, sy - 1.0f), tickCol, lw);
            dl->AddLine(ImVec2(bx0 - pad, sy - 1.0f), ImVec2(bx0 - pad, sy + barH + 1.0f), tickCol, lw);
            dl->AddLine(ImVec2(bx1 + pad, sy - 1.0f), ImVec2(bx1 + pad - tLen, sy - 1.0f), tickCol, lw);
            dl->AddLine(ImVec2(bx1 + pad, sy - 1.0f), ImVec2(bx1 + pad, sy + barH + 1.0f), tickCol, lw);
        }

        // Anti-Submarine Sonar Detection Lock-On Badge!
        if (e.sonarRevealedTimer > 0.0f) {
            float pulse = 0.65f + 0.35f * std::sin(sim.SimTime() * 12.0f);
            ImU32 sc = IM_COL32(55, 232, 255, int(pulse * 255.0f));
            dl->AddRectFilled(ImVec2(sx - 52.0f * uiScale, sy - 22.0f * uiScale),
                              ImVec2(sx + 52.0f * uiScale, sy - 5.0f * uiScale),
                              IM_COL32(6, 20, 28, 225), 3.0f);
            dl->AddRect(ImVec2(sx - 52.0f * uiScale, sy - 22.0f * uiScale),
                        ImVec2(sx + 52.0f * uiScale, sy - 5.0f * uiScale), sc, 3.0f, 0, 1.5f * uiScale);
            dl->AddText(ImGui::GetFont(), 11.2f * uiScale, ImVec2(sx - 46.0f * uiScale, sy - 20.0f * uiScale), sc, "SONAR DETECTED");
        }

        // Draw crisp RA2 Veterancy Chevron badge right beside health bar!
        if (e.veterancy >= 1) {
            ImVec2 vPos(sx + barW * 0.5f + 4.0f * uiScale, sy - 4.0f * uiScale);
            if (e.veterancy >= 2) {
                // Elite: blazing gold triple-star chevron badge
                dl->AddText(ImGui::GetFont(), 13.0f * uiScale, ImVec2(vPos.x + 1, vPos.y + 1), IM_COL32(0, 0, 0, 230), "***");
                dl->AddText(ImGui::GetFont(), 13.0f * uiScale, vPos, IM_COL32(255, 224, 48, 255), "***");
            } else {
                // Veteran: crisp cyan-silver single chevron
                dl->AddText(ImGui::GetFont(), 13.0f * uiScale, ImVec2(vPos.x + 1, vPos.y + 1), IM_COL32(0, 0, 0, 230), "^");
                dl->AddText(ImGui::GetFont(), 13.0f * uiScale, vPos, IM_COL32(120, 238, 255, 255), "^");
            }
        }

        // Crisp Harrier Missile-Ready Pip ([●] cyan armed vs [○] amber returning to Air Command HQ to rearm!)
        if (e.defId == "all_harrier") {
            ImVec2 pipC(bx0 - 9.0f * uiScale, sy + barH * 0.5f);
            float pr = 4.2f * uiScale;
            if (e.ammo > 0) {
                dl->AddCircleFilled(pipC, pr, IM_COL32(55, 232, 255, 250), 12);
                dl->AddCircle(pipC, pr, IM_COL32(235, 252, 255, 240), 12, 1.2f * uiScale);
            } else {
                dl->AddCircleFilled(pipC, pr, IM_COL32(18, 22, 28, 220), 12);
                dl->AddCircle(pipC, pr, IM_COL32(255, 192, 55, 245), 12, 1.6f * uiScale);
            }
        }

        if (e.disguised && e.faction == state.playerFaction) {
            ImU32 dc = IM_COL32(75, 225, 255, 230);
            dl->AddRectFilled(ImVec2(sx - 44.0f * uiScale, sy - 20.0f * uiScale),
                              ImVec2(sx + 44.0f * uiScale, sy - 4.0f * uiScale),
                              IM_COL32(8, 22, 28, 210), 3.0f);
            dl->AddRect(ImVec2(sx - 44.0f * uiScale, sy - 20.0f * uiScale),
                        ImVec2(sx + 44.0f * uiScale, sy - 4.0f * uiScale), dc, 3.0f, 0, 1.3f * uiScale);
            dl->AddText(ImGui::GetFont(), 11.0f * uiScale, ImVec2(sx - 36.0f * uiScale, sy - 18.0f * uiScale), dc, "MIRAGE CLOAK");
        }
        if (e.infectedByDrone) {
            float pulse = 0.55f + 0.45f * std::sin(sim.SimTime() * 14.0f);
            ImU32 ic = IM_COL32(255, 62, 42, int(pulse * 255.0f));
            dl->AddRectFilled(ImVec2(sx - 44.0f * uiScale, sy - 20.0f * uiScale),
                              ImVec2(sx + 44.0f * uiScale, sy - 4.0f * uiScale),
                              IM_COL32(24, 6, 6, 220), 3.0f);
            dl->AddRect(ImVec2(sx - 44.0f * uiScale, sy - 20.0f * uiScale),
                        ImVec2(sx + 44.0f * uiScale, sy - 4.0f * uiScale), ic, 3.0f, 0, 1.5f * uiScale);
            dl->AddText(ImGui::GetFont(), 11.5f * uiScale, ImVec2(sx - 36.0f * uiScale, sy - 18.0f * uiScale), ic, "! INFECTED");
        }
        // Urban Garrison Bunker Badge ([GARRISON X/5])!
        if (e.isGarrisonBunker) {
            ImU32 gc = e.garrisonOccupants.empty()
                ? IM_COL32(205, 215, 228, 220)
                : ((e.faction == Faction::Allies) ? IM_COL32(72, 195, 255, 245) : IM_COL32(255, 86, 72, 245));
            char gBuf[32];
            snprintf(gBuf, sizeof(gBuf), "GARRISON %zu/%d", e.garrisonOccupants.size(), Simulation::MAX_GARRISON_OCCUPANTS);
            dl->AddRectFilled(ImVec2(sx - 46.0f * uiScale, sy - 22.0f * uiScale),
                              ImVec2(sx + 46.0f * uiScale, sy - 5.0f * uiScale),
                              IM_COL32(10, 14, 22, 225), 3.0f);
            dl->AddRect(ImVec2(sx - 46.0f * uiScale, sy - 22.0f * uiScale),
                        ImVec2(sx + 46.0f * uiScale, sy - 5.0f * uiScale), gc, 3.0f, 0, 1.5f * uiScale);
            dl->AddText(ImGui::GetFont(), 11.2f * uiScale, ImVec2(sx - 40.0f * uiScale, sy - 20.0f * uiScale), gc, gBuf);
        }
        // Pulsing amber [LOW POWER] offline indicator on powered defenses / radar when powerRatio < 1.0!
        if (e.lowPower && (e.category == UnitCategory::Defense || e.defId == "all_air_command")) {
            float pulse = 0.62f + 0.38f * std::sin(sim.SimTime() * 10.0f);
            ImU32 lc = IM_COL32(255, 196, 48, int(pulse * 255.0f));
            dl->AddRectFilled(ImVec2(sx - 44.0f * uiScale, sy - 22.0f * uiScale),
                              ImVec2(sx + 44.0f * uiScale, sy - 5.0f * uiScale),
                              IM_COL32(28, 16, 4, 225), 3.0f);
            dl->AddRect(ImVec2(sx - 44.0f * uiScale, sy - 22.0f * uiScale),
                        ImVec2(sx + 44.0f * uiScale, sy - 5.0f * uiScale), lc, 3.0f, 0, 1.5f * uiScale);
            dl->AddText(ImGui::GetFont(), 11.2f * uiScale, ImVec2(sx - 35.0f * uiScale, sy - 20.0f * uiScale), lc, "LOW POWER");
        }
        // Pulsing [REPAIRING] wrench indicator over actively repairing structures!
        if (e.repairing) {
            float pulse = 0.65f + 0.35f * std::sin(sim.SimTime() * 8.0f);
            ImU32 rc = IM_COL32(255, 224, 52, int(pulse * 255.0f));
            dl->AddRectFilled(ImVec2(sx - 44.0f * uiScale, sy - 20.0f * uiScale),
                              ImVec2(sx + 44.0f * uiScale, sy - 4.0f * uiScale),
                              IM_COL32(10, 18, 12, 215), 3.0f);
            dl->AddRect(ImVec2(sx - 44.0f * uiScale, sy - 20.0f * uiScale),
                        ImVec2(sx + 44.0f * uiScale, sy - 4.0f * uiScale), rc, 3.0f, 0, 1.4f * uiScale);
            dl->AddText(ImGui::GetFont(), 11.5f * uiScale, ImVec2(sx - 38.0f * uiScale, sy - 18.0f * uiScale), rc, "+ REPAIRING");
        }
    }

    // 1a. Production Rally Point Lines + Animated Rally Flags (for selected Barracks / War Factory)
    auto projWorld = [&](glm::vec3 wp, ImVec2& outPt) -> bool {
        glm::vec4 c = vp * glm::vec4(wp, 1.0f);
        if (c.w <= 0.1f) return false;
        outPt = ImVec2(((c.x / c.w) * 0.5f + 0.5f) * float(w), ((c.y / c.w) * 0.5f + 0.5f) * float(h));
        return true;
    };
    for (const auto& e : sim.Entities()) {
        if (e.isHulk || !e.selected || !e.hasRallyPoint) continue;
        ImU32 rCol = (e.faction == Faction::Allies) ? IM_COL32(75, 195, 255, 235) : IM_COL32(255, 85, 70, 235);
        glm::vec3 p0 = e.pos + glm::vec3(0.0f, 2.2f, 0.0f);
        glm::vec3 p1(e.rallyPoint.x, BattlefieldMap::HeightAt(e.rallyPoint.x, e.rallyPoint.y) + 0.35f, e.rallyPoint.y);
        for (int s = 0; s < 12; s += 2) {
            glm::vec3 a = glm::mix(p0, p1, float(s) / 12.0f);
            glm::vec3 b = glm::mix(p0, p1, float(s + 1) / 12.0f);
            ImVec2 sa, sb;
            if (projWorld(a, sa) && projWorld(b, sb)) {
                dl->AddLine(sa, sb, rCol, 2.4f * uiScale);
            }
        }
        ImVec2 basePt, topPt;
        if (projWorld(p1, basePt) && projWorld(p1 + glm::vec3(0.0f, 3.8f, 0.0f), topPt)) {
            dl->AddCircle(basePt, 6.0f * uiScale, rCol, 16, 2.0f * uiScale);
            dl->AddLine(basePt, topPt, IM_COL32(240, 245, 252, 245), 2.5f * uiScale);
            float wave = std::sin(sim.SimTime() * 6.0f) * 3.0f * uiScale;
            dl->AddTriangleFilled(topPt,
                                  ImVec2(topPt.x + 22.0f * uiScale, topPt.y + 6.0f * uiScale + wave),
                                  ImVec2(topPt.x, topPt.y + 13.0f * uiScale), rCol);
            dl->AddText(ImGui::GetFont(), 11.0f * uiScale, ImVec2(basePt.x + 8.0f * uiScale, basePt.y - 6.0f * uiScale), rCol, "RALLY");
        }
    }

    // 1ab. Shift/Z+Right-Click Multi-Waypoint Tactical Chevron Lines & Alt+RMB Patrol Loops (for selected units!)
    for (const auto& e : sim.Entities()) {
        if (e.isHulk || !e.selected) continue;
        if (e.patrolMode) {
            ImU32 pCol = IM_COL32(65, 205, 255, 235);
            glm::vec3 pA(e.patrolA.x, BattlefieldMap::HeightAt(e.patrolA.x, e.patrolA.y) + 0.35f, e.patrolA.y);
            glm::vec3 pB(e.patrolB.x, BattlefieldMap::HeightAt(e.patrolB.x, e.patrolB.y) + 0.35f, e.patrolB.y);
            for (int ds = 0; ds < 14; ds += 2) {
                glm::vec3 q0 = glm::mix(pA, pB, float(ds) / 14.0f);
                glm::vec3 q1 = glm::mix(pA, pB, float(ds + 1) / 14.0f);
                ImVec2 s0, s1;
                if (projWorld(q0, s0) && projWorld(q1, s1)) {
                    dl->AddLine(s0, s1, pCol, 2.2f * uiScale);
                }
            }
            ImVec2 sa, sb;
            float d = 6.5f * uiScale;
            if (projWorld(pA, sa)) {
                dl->AddQuad(ImVec2(sa.x, sa.y - d), ImVec2(sa.x + d, sa.y), ImVec2(sa.x, sa.y + d), ImVec2(sa.x - d, sa.y), pCol, 1.8f * uiScale);
            }
            if (projWorld(pB, sb)) {
                dl->AddQuadFilled(ImVec2(sb.x, sb.y - d), ImVec2(sb.x + d, sb.y), ImVec2(sb.x, sb.y + d), ImVec2(sb.x - d, sb.y), pCol);
                dl->AddText(ImGui::GetFont(), 11.5f * uiScale, ImVec2(sb.x + 9.0f * uiScale, sb.y - 6.0f * uiScale), pCol, "PATROL");
            }
        }
        if (e.waypoints.empty()) continue;
        ImU32 wpCol = IM_COL32(65, 255, 165, 230);
        glm::vec3 prevP = e.pos + glm::vec3(0.0f, 0.6f, 0.0f);
        for (size_t wi = 0; wi < e.waypoints.size(); ++wi) {
            glm::vec2 wp = e.waypoints[wi];
            glm::vec3 curP(wp.x, BattlefieldMap::HeightAt(wp.x, wp.y) + 0.35f, wp.y);
            ImVec2 s0, s1;
            if (projWorld(prevP, s0) && projWorld(curP, s1)) {
                dl->AddLine(s0, s1, wpCol, 2.2f * uiScale);
                float d = 6.5f * uiScale;
                dl->AddQuadFilled(ImVec2(s1.x, s1.y - d), ImVec2(s1.x + d, s1.y),
                                  ImVec2(s1.x, s1.y + d), ImVec2(s1.x - d, s1.y), wpCol);
                char wbuf[8];
                snprintf(wbuf, sizeof(wbuf), "W%zu", wi + 1);
                dl->AddText(ImGui::GetFont(), 11.5f * uiScale, ImVec2(s1.x + 9.0f * uiScale, s1.y - 6.0f * uiScale), wpCol, wbuf);
            }
            prevP = curP;
        }
    }

    // 1ac. Original EVA Tactical Alert Banner (non-intrusive top-left below RTX bar)
    // Plus Destructible Bridge Status Badge over the central river span!
    if (sim.IsBridgeDestroyed() || sim.BridgeHp() < sim.BridgeMaxHp() * 0.98f) {
        ImVec2 bp;
        if (projWorld({0.0f, 2.8f, 0.0f}, bp)) {
            if (sim.IsBridgeDestroyed()) {
                ImU32 bc = IM_COL32(255, 72, 48, 245);
                dl->AddRectFilled(ImVec2(bp.x - 74.0f * uiScale, bp.y - 12.0f * uiScale),
                                  ImVec2(bp.x + 74.0f * uiScale, bp.y + 12.0f * uiScale),
                                  IM_COL32(24, 8, 8, 225), 3.0f);
                dl->AddRect(ImVec2(bp.x - 74.0f * uiScale, bp.y - 12.0f * uiScale),
                            ImVec2(bp.x + 74.0f * uiScale, bp.y + 12.0f * uiScale), bc, 3.0f, 0, 1.6f * uiScale);
                dl->AddText(ImGui::GetFont(), 12.5f * uiScale, ImVec2(bp.x - 64.0f * uiScale, bp.y - 7.0f * uiScale), bc, "BRIDGE DESTROYED");
            } else {
                float frac = std::clamp(sim.BridgeHp() / std::max(sim.BridgeMaxHp(), 1.0f), 0.0f, 1.0f);
                float bw = 64.0f * uiScale;
                dl->AddRectFilled(ImVec2(bp.x - bw * 0.5f, bp.y), ImVec2(bp.x + bw * 0.5f, bp.y + 6.0f * uiScale), IM_COL32(10, 12, 16, 220));
                dl->AddRectFilled(ImVec2(bp.x - bw * 0.5f + 1, bp.y + 1),
                                  ImVec2(bp.x - bw * 0.5f + 1 + (bw - 2) * frac, bp.y + 6.0f * uiScale - 1), IM_COL32(250, 185, 45, 240));
            }
        }
    }
    if (!sim.Alerts().empty()) {
        float ay = 52.0f * uiScale;
        for (const auto& al : sim.Alerts()) {
            float fade = std::clamp((al.duration - al.age) / 0.8f, 0.0f, 1.0f);
            ImU32 bg = IM_COL32(10, 14, 22, int(215 * fade));
            ImU32 fg = IM_COL32(int(al.color.r * 255), int(al.color.g * 255), int(al.color.b * 255), int(255 * fade));
            std::string line = "[EVA] " + al.text + (al.hasLocation ? "  [SPACE]" : "");
            float boxW = std::max(260.0f, float(line.size()) * 9.2f) * uiScale;
            float boxH = 26.0f * uiScale;
            ImVec2 p0(14.0f * uiScale, ay);
            ImVec2 p1(p0.x + boxW, p0.y + boxH);
            dl->AddRectFilled(p0, p1, bg, 3.0f);
            dl->AddRectFilled(p0, ImVec2(p0.x + 4.0f * uiScale, p1.y), fg, 2.0f);
            dl->AddRect(p0, p1, fg, 3.0f, 0, 1.2f);
            dl->AddText(ImGui::GetFont(), 13.0f * uiScale, ImVec2(p0.x + 10.0f * uiScale, p0.y + 5.0f * uiScale), fg, line.c_str());
            ay += boxH + 5.0f * uiScale;
        }
    }

    // 1b. World-space Capturable Tech Oil Pad Badges & Capture Progress Bars!
    for (const auto& tp : sim.TechPads()) {
        ImVec2 tpPt;
        if (projWorld(tp.pos + glm::vec3(0.0f, 6.2f, 0.0f), tpPt)) {
            ImU32 col = (tp.owner == Faction::Allies) ? IM_COL32(65, 195, 255, 245)
                      : ((tp.owner == Faction::Soviet) ? IM_COL32(255, 78, 65, 245)
                                                       : IM_COL32(255, 205, 65, 245));
            const char* lbl = (tp.owner == Faction::Allies) ? "ALLIED OIL PAD (+$25/s)"
                            : ((tp.owner == Faction::Soviet) ? "SOVIET OIL PAD (+$25/s)"
                                                             : "NEUTRAL TECH PAD [INF CAPTURE]");
            float bw = (tp.owner == Faction::Neutral ? 168.0f : 146.0f) * uiScale;
            dl->AddRectFilled(ImVec2(tpPt.x - bw * 0.5f, tpPt.y - 11.0f * uiScale),
                              ImVec2(tpPt.x + bw * 0.5f, tpPt.y + 10.0f * uiScale), IM_COL32(8, 12, 18, 205), 3.0f);
            dl->AddRect(ImVec2(tpPt.x - bw * 0.5f, tpPt.y - 11.0f * uiScale),
                        ImVec2(tpPt.x + bw * 0.5f, tpPt.y + 10.0f * uiScale), col, 3.0f, 0, 1.3f * uiScale);
            dl->AddText(ImGui::GetFont(), 11.5f * uiScale, ImVec2(tpPt.x - bw * 0.5f + 8.0f * uiScale, tpPt.y - 6.5f * uiScale), col, lbl);
            if (tp.captureProgress > 0.01f) {
                float frac = std::clamp(tp.captureProgress / 2.5f, 0.0f, 1.0f);
                ImU32 capCol = (tp.capturingFaction == Faction::Allies) ? IM_COL32(65, 195, 255, 255) : IM_COL32(255, 78, 65, 255);
                float pw = 88.0f * uiScale;
                dl->AddRectFilled(ImVec2(tpPt.x - pw * 0.5f, tpPt.y + 13.0f * uiScale),
                                  ImVec2(tpPt.x + pw * 0.5f, tpPt.y + 20.0f * uiScale), IM_COL32(10, 12, 16, 230));
                dl->AddRectFilled(ImVec2(tpPt.x - pw * 0.5f + 1.0f, tpPt.y + 14.0f * uiScale),
                                  ImVec2(tpPt.x - pw * 0.5f + 1.0f + (pw - 2.0f) * frac, tpPt.y + 19.0f * uiScale), capCol);
            }
        }
    }

    // 1c. Floating Economy (+$700 ORE / +$1400 GEM / TECH PAD CAPTURED!) & Promotion Popups!
    for (const auto& pop : sim.Popups()) {
        glm::vec4 clip = vp * glm::vec4(pop.pos, 1.0f);
        if (clip.w <= 0.1f) continue;
        glm::vec2 ndc = glm::vec2(clip.x, clip.y) / clip.w;
        float sx = (ndc.x * 0.5f + 0.5f) * float(w);
        float sy = (ndc.y * 0.5f + 0.5f) * float(h);
        if (sx < 0 || sx > float(w) || sy < 0 || sy > float(h)) continue;
        float alpha = std::clamp(1.0f - (pop.age / std::max(pop.duration, 0.1f)), 0.0f, 1.0f);
        ImU32 col = IM_COL32(int(pop.color.r * 255.0f), int(pop.color.g * 255.0f), int(pop.color.b * 255.0f), int(alpha * 255.0f));
        ImU32 shd = IM_COL32(0, 0, 0, int(alpha * 220.0f));
        dl->AddText(ImGui::GetFont(), 15.0f * uiScale, ImVec2(sx - 24.0f * uiScale + 1.5f, sy + 1.5f), shd, pop.text.c_str());
        dl->AddText(ImGui::GetFont(), 15.0f * uiScale, ImVec2(sx - 24.0f * uiScale, sy), col, pop.text.c_str());
    }

    // 2. Snapped 5.0m 3D RA2 Building Placement Cell Grid (Green=Buildable, Red=Blocked, Amber=Out-of-Range!)
    if (!state.placingDefId.empty() && state.hoverValid) {
        const UnitDef* d = sim.Rules().Find(state.placingDefId);
        float r = d ? d->radius : 3.5f;
        glm::vec2 snapped{};
        PlacementStatus st = sim.CheckPlacement(state.playerFaction, state.placingDefId,
                                                {state.hoverWorld.x, state.hoverWorld.z}, snapped);
        ImU32 lineCol = (st == PlacementStatus::Valid)      ? IM_COL32(55, 255, 115, 240)
                      : (st == PlacementStatus::OutOfRange) ? IM_COL32(255, 185, 40, 240)
                                                            : IM_COL32(255, 58, 52, 240);
        ImU32 fillCol = (st == PlacementStatus::Valid)      ? IM_COL32(36, 225, 92, 82)
                      : (st == PlacementStatus::OutOfRange) ? IM_COL32(235, 155, 25, 82)
                                                            : IM_COL32(235, 42, 42, 88);

        int cells = std::clamp(int(std::ceil((r * 2.0f) / Simulation::BUILD_GRID_STEP)), 2, 3);
        float cellSz = Simulation::BUILD_GRID_STEP;
        float halfSpan = float(cells) * cellSz * 0.5f;

        auto projPt = [&](float wx, float wz, ImVec2& outPt) -> bool {
            float wy = BattlefieldMap::HeightAt(wx, wz) + 0.18f;
            glm::vec4 c = vp * glm::vec4(wx, wy, wz, 1.0f);
            if (c.w <= 0.1f) return false;
            outPt = ImVec2(((c.x / c.w) * 0.5f + 0.5f) * float(w), ((c.y / c.w) * 0.5f + 0.5f) * float(h));
            return true;
        };

        for (int cz = 0; cz < cells; ++cz) {
            for (int cx = 0; cx < cells; ++cx) {
                float x0 = snapped.x - halfSpan + float(cx) * cellSz + 0.15f;
                float z0 = snapped.y - halfSpan + float(cz) * cellSz + 0.15f;
                float x1 = x0 + cellSz - 0.30f;
                float z1 = z0 + cellSz - 0.30f;
                ImVec2 pts[4];
                if (projPt(x0, z0, pts[0]) && projPt(x1, z0, pts[1]) &&
                    projPt(x1, z1, pts[2]) && projPt(x0, z1, pts[3])) {
                    dl->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], fillCol);
                    dl->AddQuad(pts[0], pts[1], pts[2], pts[3], lineCol, 2.2f * uiScale);
                }
            }
        }
        ImVec2 centerPt;
        if (projPt(snapped.x, snapped.y, centerPt)) {
            const char* lbl = (st == PlacementStatus::Valid)      ? "CLICK TO PLACE [5m GRID]"
                            : (st == PlacementStatus::OutOfRange) ? "OUT OF BUILD RANGE"
                                                                  : "BLOCKED TERRAIN";
            dl->AddRectFilled(ImVec2(centerPt.x - 86.0f * uiScale, centerPt.y - 12.0f * uiScale),
                              ImVec2(centerPt.x + 86.0f * uiScale, centerPt.y + 12.0f * uiScale),
                              IM_COL32(8, 12, 18, 215), 3.0f);
            dl->AddText(ImGui::GetFont(), 13.0f * uiScale, ImVec2(centerPt.x - 76.0f * uiScale, centerPt.y - 7.0f * uiScale),
                        lineCol, lbl);
        }
    }

    // 3. Live RTX OFF | RTX ON Split-Screen Comparator Divider & Badges!
    if (state.splitEnabled) {
        float sx = std::clamp(state.splitX, 0.05f, 0.95f) * float(w);
        dl->AddLine(ImVec2(sx, 0.0f), ImVec2(sx, float(h)), IM_COL32(255, 255, 255, 235), 2.5f * uiScale);
        float badgeY = 58.0f * uiScale;
        float bw = 132.0f * uiScale;
        float bh = 28.0f * uiScale;
        // Left: RTX OFF badge
        dl->AddRectFilled(ImVec2(sx - bw - 12.0f * uiScale, badgeY), ImVec2(sx - 12.0f * uiScale, badgeY + bh), IM_COL32(18, 22, 30, 225), 4.0f);
        dl->AddRect(ImVec2(sx - bw - 12.0f * uiScale, badgeY), ImVec2(sx - 12.0f * uiScale, badgeY + bh), IM_COL32(165, 175, 190, 220), 4.0f, 0, 1.5f * uiScale);
        dl->AddText(ImGui::GetFont(), 15.0f * uiScale, ImVec2(sx - bw + 4.0f * uiScale, badgeY + 5.5f * uiScale), IM_COL32(220, 228, 240, 255), "<  RTX OFF");
        // Right: RTX ON badge
        dl->AddRectFilled(ImVec2(sx + 12.0f * uiScale, badgeY), ImVec2(sx + bw + 12.0f * uiScale, badgeY + bh), IM_COL32(10, 26, 46, 235), 4.0f);
        dl->AddRect(ImVec2(sx + 12.0f * uiScale, badgeY), ImVec2(sx + bw + 12.0f * uiScale, badgeY + bh), IM_COL32(65, 210, 255, 255), 4.0f, 0, 1.8f * uiScale);
        dl->AddText(ImGui::GetFont(), 15.0f * uiScale, ImVec2(sx + 28.0f * uiScale, badgeY + 5.5f * uiScale), IM_COL32(95, 230, 255, 255), "RTX ON  >");
    }

    // 4. Marquee Drag Selection Box
    if (state.draggingMarquee) {
        ImVec2 p0(std::min(state.marqueeStart.x, state.marqueeEnd.x), std::min(state.marqueeStart.y, state.marqueeEnd.y));
        ImVec2 p1(std::max(state.marqueeStart.x, state.marqueeEnd.x), std::max(state.marqueeStart.y, state.marqueeEnd.y));
        dl->AddRectFilled(p0, p1, IM_COL32(45, 235, 100, 40));
        dl->AddRect(p0, p1, IM_COL32(80, 255, 130, 220), 0.0f, 0, 1.8f);
    }
    dl->PopClipRect();
}

void HudOverlay::DrawMatchSummaryModal(uint32_t w, uint32_t h, HudInputState& state, const Simulation& sim) {
    int win = sim.Winner();
    if (win < 0) return;

    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    bool playerWon = (win == static_cast<int>(state.playerFaction));
    ImVec2 winSz(640.0f * scale, 470.0f * scale);
    ImGui::SetNextWindowPos(ImVec2((float(w) - winSz.x) * 0.5f, (float(h) - winSz.y) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar;
    if (ImGui::Begin("##MatchBattleReport", nullptr, flags)) {
        ImGui::SetWindowFontScale(scale * 1.45f);
        ImVec4 hdrCol = playerWon ? ImVec4(0.35f, 0.96f, 0.55f, 1.0f) : ImVec4(1.0f, 0.30f, 0.24f, 1.0f);
        ImGui::TextColored(hdrCol, playerWon ? "MISSION ACCOMPLISHED - VICTORY!" : "BATTLEFIELD LOST - DEFEAT");
        ImGui::SetWindowFontScale(scale * 0.98f);
        int secs = static_cast<int>(sim.MatchSeconds());
        ImGui::TextColored(ImVec4(0.82f, 0.88f, 0.96f, 1.0f),
                           "Winner: %s  |  Duration: %02d:%02d",
                           (win == 0) ? "ALLIED FORCES" : "SOVIET UNION", secs / 60, secs % 60);
        ImGui::Separator();
        ImGui::Spacing();

        const auto& a = sim.Economy(Faction::Allies);
        const auto& s = sim.Economy(Faction::Soviet);
        if (ImGui::BeginTable("##BattleStatsTbl", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Tactical Metric", ImGuiTableColumnFlags_WidthStretch, 1.5f);
            ImGui::TableSetupColumn("ALLIES", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("SOVIET", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableHeadersRow();

            auto statRow = [](const char* label, const char* av, const char* sv) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::Text("%s", label);
                ImGui::TableSetColumnIndex(1); ImGui::TextColored(ImVec4(0.45f, 0.80f, 1.0f, 1.0f), "%s", av);
                ImGui::TableSetColumnIndex(2); ImGui::TextColored(ImVec4(1.0f, 0.44f, 0.38f, 1.0f), "%s", sv);
            };
            char ab[32], sb[32];
            snprintf(ab, sizeof(ab), "%d", a.unitsBuilt);          snprintf(sb, sizeof(sb), "%d", s.unitsBuilt);          statRow("Units & Structures Built", ab, sb);
            snprintf(ab, sizeof(ab), "%d", a.unitsDestroyed);      snprintf(sb, sizeof(sb), "%d", s.unitsDestroyed);      statRow("Enemy Kills", ab, sb);
            snprintf(ab, sizeof(ab), "%d", a.structuresDestroyed); snprintf(sb, sizeof(sb), "%d", s.structuresDestroyed); statRow("Structures Destroyed", ab, sb);
            snprintf(ab, sizeof(ab), "%d", a.unitsLost);           snprintf(sb, sizeof(sb), "%d", s.unitsLost);           statRow("Friendly Losses", ab, sb);
            snprintf(ab, sizeof(ab), "$%d", a.totalCreditsHarvested); snprintf(sb, sizeof(sb), "$%d", s.totalCreditsHarvested); statRow("Total Credits Earned", ab, sb);
            snprintf(ab, sizeof(ab), "$%d (%d)", a.techCreditsEarned, a.techPadsOwned);
            snprintf(sb, sizeof(sb), "$%d (%d)", s.techCreditsEarned, s.techPadsOwned);
            statRow("Tech Oil Pad Income (Held)", ab, sb);
            snprintf(ab, sizeof(ab), "%d", a.cratesCollected);     snprintf(sb, sizeof(sb), "%d", s.cratesCollected);     statRow("Bonus Crates Collected", ab, sb);
            snprintf(ab, sizeof(ab), "%d", a.superweaponsFired);   snprintf(sb, sizeof(sb), "%d", s.superweaponsFired);   statRow("Superweapons Fired", ab, sb);
            ImGui::EndTable();
        }

        // Proportional Allied vs. Soviet Combat Score Bar
        float aScore = float(std::max(1, a.unitsDestroyed * 100 + a.structuresDestroyed * 300 + a.totalCreditsHarvested / 50));
        float sScore = float(std::max(1, s.unitsDestroyed * 100 + s.structuresDestroyed * 300 + s.totalCreditsHarvested / 50));
        float aFrac = aScore / (aScore + sScore);
        ImGui::Spacing();
        ImGui::TextDisabled("Tactical Dominance (Allies %.0f%% vs Soviet %.0f%%):", aFrac * 100.0f, (1.0f - aFrac) * 100.0f);
        ImVec2 bp = ImGui::GetCursorScreenPos();
        float bw = winSz.x - 24.0f * scale;
        float bh = 14.0f * scale;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(bp, ImVec2(bp.x + bw * aFrac, bp.y + bh), IM_COL32(36, 130, 245, 255), 3.0f);
        dl->AddRectFilled(ImVec2(bp.x + bw * aFrac, bp.y), ImVec2(bp.x + bw, bp.y + bh), IM_COL32(230, 46, 42, 255), 3.0f);
        ImGui::Dummy(ImVec2(bw, bh));

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        float btnW = (winSz.x - 48.0f * scale) / 3.0f;
        if (ImGui::Button("PLAY AGAIN", ImVec2(btnW, 40.0f * scale))) {
            state.continueObserving = false;
            state.requestRematch = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("NEW SKIRMISH", ImVec2(btnW, 40.0f * scale))) {
            state.continueObserving = false;
            state.paused = true;
            state.showSkirmishSetup = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("CONTINUE OBSERVING", ImVec2(btnW, 40.0f * scale))) {
            state.continueObserving = true;
        }
    }
    ImGui::End();
}

void HudOverlay::DrawRtSettingsOverlay(uint32_t /*w*/, uint32_t h, HudInputState& state) {
    float scale = std::clamp(float(h) / 1080.0f, 0.85f, 2.0f);
    float pw = 336.0f * scale;
    float ph = 258.0f * scale;
    float py = state.showProfiler ? (310.0f * scale) : (112.0f * scale);
    ImGui::SetNextWindowPos(ImVec2(14.0f * scale, py), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(pw, ph), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##HardwareRtSettings", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        dl->AddRectFilled(wp, ImVec2(wp.x + 3.5f * scale, wp.y + ws.y), IM_COL32(55, 225, 165, 255));
        dl->AddRect(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), IM_COL32(65, 205, 165, 195), 4.0f, 0, 1.4f);

        ImGui::SetWindowFontScale(scale * 0.96f);
        ImGui::TextColored(ImVec4(0.32f, 0.96f, 0.72f, 1.0f), "HARDWARE RT & GRAPHICS SETTINGS  [F5]");
        ImGui::Separator();

        auto& rt = state.rtSettings;
        rt.rtxMaster = state.rtxEnabled;

        // Preset buttons: ULTRA RT (4K) / BALANCED RT / RASTER ONLY
        ImGui::SetWindowFontScale(scale * 0.82f);
        float bW = (pw - 32.0f * scale) / 3.0f;
        const char* pLabels[3] = {"ULTRA RT (4K)", "BALANCED RT", "RASTER ONLY"};
        for (int pi = 0; pi < 3; ++pi) {
            if (pi > 0) ImGui::SameLine();
            bool act = (rt.preset == pi);
            if (act) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.58f, 0.42f, 1.0f));
            if (ImGui::Button(pLabels[pi], ImVec2(bW, 24.0f * scale))) {
                rt.ApplyPreset(pi);
                state.rtxEnabled = rt.rtxMaster;
            }
            if (act) ImGui::PopStyleColor();
        }
        ImGui::Spacing();

        ImGui::SetWindowFontScale(scale * 0.88f);
        if (ImGui::Checkbox("Hardware RT Master  [R]", &rt.rtxMaster)) {
            state.rtxEnabled = rt.rtxMaster;
        }
        ImGui::Checkbox("RT Soft Sun Shadows (VK_KHR_ray_query)", &rt.softShadows);
        ImGui::Checkbox("RT Rough-Aware Specular Reflections", &rt.specularReflections);
        ImGui::Checkbox("RTGI 1-Bounce Diffuse Global Illumination", &rt.rtgiBounce);
        ImGui::Checkbox("Temporal + A-Trous Spatial Denoiser", &rt.denoiser);
        ImGui::Checkbox("5-Mip Filmic HDR Bloom", &rt.bloom);
    }
    ImGui::End();
}

void HudOverlay::Render(VkCommandBuffer cmd,
                        uint32_t width, uint32_t height,
                        HudInputState& state,
                        Simulation& sim,
                        Scene& scene,
                        SpatialAudioEngine& audio,
                        const EngineStats& stats) {
    if (!initialized_) return;

    ImGui_ImplVulkan_NewFrame();
    if (!headless_) {
        ImGui_ImplGlfw_NewFrame();
    } else {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(float(width), float(height));
        io.DeltaTime = 1.0f / 60.0f;
    }

    ApplyRa2Style(state.playerFaction);
    ImGui::NewFrame();

    if (state.mode == GameMode::Menu) {
        DrawMenuOverlay(width, height, state);
    } else if (!state.photoMode && (state.mode == GameMode::Skirmish || state.mode == GameMode::Showcase)) {
        DrawWorldOverlays(width, height, state, sim, scene);
        if (state.showTopBar) {
            DrawTopRtxBar(width, height, state, audio, stats.timings, stats.totalTlasTriangles);
        }
        if (state.showProfiler) {
            DrawRtProfilerOverlay(width, height, stats, sim);
        }
        if (state.showRtSettings) {
            DrawRtSettingsOverlay(width, height, state);
        }
        if (state.showScoreboard) {
            DrawScoreboardOverlay(width, height, state, sim);
        }
        if (state.mode == GameMode::Skirmish) {
            DrawTacticalSidebar(width, height, state, sim, scene);
        }
        DrawSelectedUnitCard(width, height, state, sim);
        DrawControlGroupTabs(width, height, state, sim, scene);
        if (state.mode == GameMode::Skirmish && sim.Winner() >= 0 && !state.continueObserving) {
            DrawMatchSummaryModal(width, height, state, sim);
        } else if (state.paused) {
            DrawPauseOverlay(width, height, state, audio);
        } else if (state.showHelpOverlay) {
            DrawHelpOverlay(width, height, state);
        }
    }

    ImGui::Render();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
}

bool HudOverlay::WantCaptureMouse() const {
    return initialized_ && ImGui::GetIO().WantCaptureMouse;
}

bool HudOverlay::WantCaptureKeyboard() const {
    return initialized_ && ImGui::GetIO().WantCaptureKeyboard;
}

void HudOverlay::Shutdown() {
    if (!initialized_) return;
    vkDeviceWaitIdle(ctx_->Device());
    ImGui_ImplVulkan_Shutdown();
    if (!headless_) ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    if (imguiPool_) {
        vkDestroyDescriptorPool(ctx_->Device(), imguiPool_, nullptr);
        imguiPool_ = VK_NULL_HANDLE;
    }
    initialized_ = false;
}

} // namespace ra2r
