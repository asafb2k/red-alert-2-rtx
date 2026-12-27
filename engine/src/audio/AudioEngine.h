#pragma once

#include <glm/glm.hpp>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace ra2r {

enum class SfxType {
    Cannon,
    DualCannon,
    VulcanBurst,
    FlakCannon,
    TeslaArc,
    PrismBeam,
    Explosion,
    NukeBlast,
    DemoDetonate,
    CruiseMissileLaunch,
    TorpedoLaunch,
    SonarPing,
    NavalSplash,
    KirovBomb,
    KirovBombDrop,
    ChronoWarp,
    TerrorDrone,
    TankCrush,
    BridgeCollapse,
    BridgeRepair,
    UiClick,
    BuildComplete,
    BuildUnfold,
    RepairTick,
    SellClick,
    CratePickup,
    TechCapture,
    EngineerCapture,
    LowPower,
    EvaReady,
    EvaWarning,
    EvaUnderAttack,
    EvaInsufficient,
    EvaPromoted,
    UnitPromoted,
    SelectAck,
    MoveAck,
    AttackAck,
    DeployAck
};

// Real miniaudio procedural spatial combat SFX & industrial march synth engine
class SpatialAudioEngine {
public:
    bool Init(bool headless);
    void Shutdown();

    void SetListener(const glm::vec3& pos, const glm::vec3& rightDir);
    void PlaySfx(SfxType type, const glm::vec3& worldPos, float volume = 0.65f);
    void PlayUi(SfxType type, float volume = 0.50f);

    void SetMuted(bool m) { muted_.store(m); }
    bool IsMuted() const { return muted_.load(); }
    void ToggleMute() { muted_.store(!muted_.load()); }
    void SetMasterVolume(float v) { masterVolume_.store(v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v)); }
    float MasterVolume() const { return masterVolume_.load(); }

    // 100% Original Clean-Room 126 BPM Industrial RTS Procedural Soundtrack controls
    void SetMusicEnabled(bool on) { musicEnabled_.store(on); }
    bool IsMusicEnabled() const { return musicEnabled_.load(); }
    void ToggleMusic() { musicEnabled_.store(!musicEnabled_.load()); }
    void SetMusicVolume(float v) { musicVolume_.store(v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v)); }
    float MusicVolume() const { return musicVolume_.load(); }
    void BoostCombatIntensity(float delta);
    void SynthesizeMusicSample(float dt, float& outL, float& outR);

    void MixFrames(float* outStereo, uint32_t frameCount);
    bool VerifyAudioPaletteOffline();

private:
    struct Voice {
        SfxType type;
        float age = 0.0f;
        float duration = 0.4f;
        float gainL = 0.5f;
        float gainR = 0.5f;
        float pitch = 1.0f;
        uint32_t seed = 1;
    };

    bool headless_ = true;
    bool deviceReady_ = false;
    std::atomic<bool> muted_{false};
    std::atomic<float> masterVolume_{0.80f};
    std::atomic<bool> musicEnabled_{true};
    std::atomic<float> musicVolume_{0.55f};
    std::atomic<float> combatIntensity_{0.0f};
    void* maDevice_ = nullptr;

    std::mutex mutex_;
    glm::vec3 listenerPos_{0.0f, 15.0f, 15.0f};
    glm::vec3 listenerRight_{1.0f, 0.0f, 0.0f};
    std::vector<Voice> voices_;
    float marchPhase_ = 0.0f;
    uint32_t musicRng_ = 88421u;
    uint32_t rng_ = 1337u;
};

} // namespace ra2r
