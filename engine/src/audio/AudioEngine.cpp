#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include "audio/AudioEngine.h"
#include "core/Log.h"
#include <algorithm>
#include <cmath>

namespace ra2r {

namespace {

constexpr float kSampleRate = 48000.0f;
constexpr float kTwoPi = 6.28318530718f;

void AudioCallback(ma_device* pDevice, void* pOutput, const void* /*pInput*/, ma_uint32 frameCount) {
    auto* engine = static_cast<SpatialAudioEngine*>(pDevice->pUserData);
    float* out = static_cast<float*>(pOutput);
    if (engine) {
        engine->MixFrames(out, frameCount);
    } else {
        std::fill_n(out, frameCount * 2, 0.0f);
    }
}

float FastNoise(uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return float(int32_t(s >> 8)) / 8388608.0f;
}

} // namespace

bool SpatialAudioEngine::Init(bool headless) {
    headless_ = headless;
    if (headless_) {
        RA2R_INFO("SpatialAudioEngine: headless mode (audio playback skipped).");
        return true;
    }

    auto* dev = new ma_device{};
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format   = ma_format_f32;
    cfg.playback.channels = 2;
    cfg.sampleRate        = static_cast<ma_uint32>(kSampleRate);
    cfg.dataCallback      = AudioCallback;
    cfg.pUserData         = this;

    if (ma_device_init(nullptr, &cfg, dev) != MA_SUCCESS) {
        delete dev;
        RA2R_WARN("SpatialAudioEngine: no audio playback device available, running silently.");
        return true;
    }
    if (ma_device_start(dev) != MA_SUCCESS) {
        ma_device_uninit(dev);
        delete dev;
        RA2R_WARN("SpatialAudioEngine: failed to start audio device.");
        return true;
    }

    maDevice_ = dev;
    deviceReady_ = true;
    RA2R_INFO("SpatialAudioEngine: miniaudio 48kHz stereo spatial SFX active.");
    return true;
}

void SpatialAudioEngine::Shutdown() {
    if (deviceReady_ && maDevice_) {
        auto* dev = static_cast<ma_device*>(maDevice_);
        ma_device_uninit(dev);
        delete dev;
        maDevice_ = nullptr;
        deviceReady_ = false;
    }
}

void SpatialAudioEngine::SetListener(const glm::vec3& pos, const glm::vec3& rightDir) {
    std::lock_guard<std::mutex> lock(mutex_);
    listenerPos_ = pos;
    listenerRight_ = rightDir;
}

void SpatialAudioEngine::PlaySfx(SfxType type, const glm::vec3& worldPos, float volume) {
    if (!deviceReady_ || muted_.load()) return;
    std::lock_guard<std::mutex> lock(mutex_);
    if (voices_.size() >= 32) return;

    glm::vec3 d = worldPos - listenerPos_;
    float dist = glm::length(d);
    float atten = 1.0f / (1.0f + dist * 0.025f + dist * dist * 0.0004f);
    float pan = (dist > 0.1f) ? std::clamp(glm::dot(d / dist, listenerRight_), -0.85f, 0.85f) : 0.0f;

    Voice v{};
    v.type = type;
    v.gainL = volume * atten * (0.5f - 0.45f * pan);
    v.gainR = volume * atten * (0.5f + 0.45f * pan);
    v.seed = ++rng_ * 747796405u;
    v.pitch = 0.92f + 0.16f * std::fabs(FastNoise(v.seed));

    switch (type) {
        case SfxType::Cannon:          v.duration = 0.38f; break;
        case SfxType::DualCannon:      v.duration = 0.48f; break;
        case SfxType::VulcanBurst:     v.duration = 0.28f; break;
        case SfxType::FlakCannon:      v.duration = 0.42f; break;
        case SfxType::TeslaArc:        v.duration = 0.42f; break;
        case SfxType::PrismBeam:       v.duration = 0.45f; break;
        case SfxType::Explosion:       v.duration = 0.75f; break;
        case SfxType::NukeBlast:       v.duration = 2.20f; v.gainL = volume * 0.9f; v.gainR = volume * 0.9f; break;
        case SfxType::DemoDetonate:    v.duration = 1.85f; v.gainL = volume * 0.85f; v.gainR = volume * 0.85f; break;
        case SfxType::CruiseMissileLaunch: v.duration = 1.15f; break;
        case SfxType::NavalSplash:     v.duration = 0.85f; break;
        case SfxType::KirovBomb:       v.duration = 1.15f; break;
        case SfxType::KirovBombDrop:   v.duration = 1.35f; break;
        case SfxType::ChronoWarp:      v.duration = 0.65f; break;
        case SfxType::TerrorDrone:     v.duration = 0.44f; break;
        case SfxType::BridgeCollapse:  v.duration = 1.40f; break;
        case SfxType::UiClick:         v.duration = 0.07f; break;
        case SfxType::BuildComplete:   v.duration = 0.35f; break;
        case SfxType::CratePickup:     v.duration = 0.52f; break;
        case SfxType::LowPower:        v.duration = 0.55f; break;
        case SfxType::EvaReady:        v.duration = 0.36f; break;
        case SfxType::EvaWarning:      v.duration = 0.72f; break;
        case SfxType::EvaUnderAttack:  v.duration = 0.58f; break;
        case SfxType::EvaInsufficient: v.duration = 0.30f; break;
        case SfxType::EvaPromoted:     v.duration = 0.48f; break;
        case SfxType::SelectAck:       v.duration = 0.11f; break;
        case SfxType::MoveAck:         v.duration = 0.14f; break;
        case SfxType::AttackAck:       v.duration = 0.18f; break;
        case SfxType::DeployAck:       v.duration = 0.22f; break;
    }
    voices_.push_back(v);
    if (type == SfxType::Cannon || type == SfxType::DualCannon || type == SfxType::Explosion ||
        type == SfxType::NukeBlast || type == SfxType::TeslaArc || type == SfxType::PrismBeam) {
        BoostCombatIntensity(type == SfxType::NukeBlast ? 0.65f : 0.14f);
    }
}

void SpatialAudioEngine::BoostCombatIntensity(float delta) {
    float cur = combatIntensity_.load();
    combatIntensity_.store(std::clamp(cur + delta, 0.0f, 1.0f));
}

void SpatialAudioEngine::SynthesizeMusicSample(float dt, float& outL, float& outR) {
    marchPhase_ += dt;
    if (!musicEnabled_.load()) {
        outL = 0.0f;
        outR = 0.0f;
        return;
    }
    float musVol = musicVolume_.load();
    if (musVol <= 0.001f) {
        outL = 0.0f;
        outR = 0.0f;
        return;
    }
    // 100% Original Clean-Room 126 BPM Industrial RTS Soundtrack (2.10 beats/sec, 8.40 16th-steps/sec)
    // Original D-Phrygian industrial ostinato: D1, D1, F1, D1, A0, D1, Eb1, C1
    constexpr float kBps = 126.0f / 60.0f;
    float beatPos = marchPhase_ * kBps;
    int step16 = static_cast<int>(std::floor(beatPos * 4.0f)) & 15;
    float sub16 = std::fmod(beatPos * 4.0f, 1.0f);
    float subBeat = std::fmod(beatPos, 1.0f);
    int beatInBar = static_cast<int>(std::floor(beatPos)) & 3;

    // 1. Driving Metallic Stomp Kick (beats 0, 2, and syncopated 16th)
    float kick = 0.0f;
    if (step16 == 0 || step16 == 6 || step16 == 8 || step16 == 14) {
        float kt = sub16 / (kBps * 4.0f);
        float kFreq = 135.0f * std::exp(-kt * 28.0f) + 42.0f;
        kick = std::sin(kt * kTwoPi * kFreq) * std::exp(-kt * 16.0f) * 0.42f;
    }
    // 2. Industrial Anvil / Metallic Snare Clank on beats 1 & 3 (steps 4 & 12)
    float snare = 0.0f;
    if (step16 == 4 || step16 == 12) {
        float st = sub16 / (kBps * 4.0f);
        float noise = FastNoise(musicRng_);
        float metal = std::sin(st * kTwoPi * 318.0f) * 0.45f + std::sin(st * kTwoPi * 742.0f) * 0.35f;
        snare = (noise * 0.65f + metal) * std::exp(-st * 22.0f) * 0.28f;
    }
    // 3. Gritty Analog Saw + Sub-Bass Ostinato (100% original 8-note pattern)
    static constexpr float kBassHz[8] = {36.71f, 36.71f, 43.65f, 36.71f, 27.50f, 36.71f, 38.89f, 32.70f};
    float fBass = kBassHz[(step16 >> 1) & 7];
    float sawPhaseL = std::fmod(marchPhase_ * fBass * 2.0f, 1.0f) * 2.0f - 1.0f;
    float sawPhaseR = std::fmod(marchPhase_ * (fBass * 2.006f), 1.0f) * 2.0f - 1.0f;
    float subSine   = std::sin(marchPhase_ * kTwoPi * fBass);
    float gate      = std::exp(-sub16 * 3.8f);
    float bassL     = std::tanh((sawPhaseL * 0.55f + subSine * 0.85f) * 2.1f) * gate * 0.22f;
    float bassR     = std::tanh((sawPhaseR * 0.55f + subSine * 0.85f) * 2.1f) * gate * 0.22f;

    // 4. Dynamic Combat Intensity Dark Brass / Synth Power-Fifth Stabs
    float intensity = combatIntensity_.load();
    if (intensity > 0.0001f) {
        combatIntensity_.store(std::max(0.0f, intensity - dt * 0.08f));
    }
    float stabL = 0.0f, stabR = 0.0f;
    if (beatInBar == 0 || (intensity > 0.25f && beatInBar == 2)) {
        float stabEnv = std::exp(-subBeat * 4.5f) * (0.09f + 0.16f * intensity);
        float fRoot = (beatInBar == 0) ? 146.83f : 174.61f; // D3 / F3
        float fFifth = fRoot * 1.4983f;
        stabL = std::tanh((std::sin(marchPhase_ * kTwoPi * fRoot) + 0.7f * std::sin(marchPhase_ * kTwoPi * fFifth)) * 1.8f) * stabEnv;
        stabR = std::tanh((std::sin(marchPhase_ * kTwoPi * (fRoot * 1.004f)) + 0.7f * std::sin(marchPhase_ * kTwoPi * (fFifth * 0.996f))) * 1.8f) * stabEnv;
    }

    float gain = 0.22f * musVol;
    outL = (kick + snare * 0.92f + bassL + stabL) * gain;
    outR = (kick + snare * 1.08f + bassR + stabR) * gain;
}

void SpatialAudioEngine::PlayUi(SfxType type, float volume) {
    if (!deviceReady_ || muted_.load()) return;
    std::lock_guard<std::mutex> lock(mutex_);
    Voice v{};
    v.type = type;
    v.gainL = volume * 0.5f;
    v.gainR = volume * 0.5f;
    v.seed = ++rng_ * 2654435761u;
    v.duration = (type == SfxType::UiClick) ? 0.06f
               : (type == SfxType::SelectAck) ? 0.11f
               : (type == SfxType::MoveAck) ? 0.14f
               : (type == SfxType::AttackAck) ? 0.18f
               : (type == SfxType::DeployAck) ? 0.22f
               : (type == SfxType::EvaWarning) ? 0.72f
               : (type == SfxType::EvaUnderAttack) ? 0.58f
               : (type == SfxType::EvaPromoted) ? 0.48f : 0.34f;
    voices_.push_back(v);
}

void SpatialAudioEngine::MixFrames(float* outStereo, uint32_t frameCount) {
    if (muted_.load()) {
        std::fill_n(outStereo, frameCount * 2, 0.0f);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const float dt = 1.0f / kSampleRate;

    for (uint32_t i = 0; i < frameCount; ++i) {
        // 100% Original Clean-Room 126 BPM Industrial RTS Procedural Soundtrack bed
        float L = 0.0f, R = 0.0f;
        SynthesizeMusicSample(dt, L, R);

        for (auto& v : voices_) {
            float t = v.age;
            float normT = t / std::max(v.duration, 0.01f);
            float env = std::max(0.0f, 1.0f - normT);
            float s = 0.0f;

            switch (v.type) {
                case SfxType::Cannon: {
                    float freq = (145.0f * std::exp(-t * 14.0f) + 38.0f) * v.pitch;
                    s = (std::sin(t * kTwoPi * freq) * 0.7f + FastNoise(v.seed) * 0.55f * std::exp(-t * 12.0f)) * env * env;
                    break;
                }
                case SfxType::DualCannon: {
                    // Twin-125mm Apocalypse staggered heavy cannon thump
                    float t2 = std::max(0.0f, t - 0.075f);
                    float f1 = (118.0f * std::exp(-t * 11.0f) + 30.0f) * v.pitch;
                    float f2 = (112.0f * std::exp(-t2 * 11.0f) + 28.0f) * v.pitch;
                    float th1 = std::sin(t * kTwoPi * f1) * std::exp(-t * 8.0f);
                    float th2 = (t > 0.075f) ? (std::sin(t2 * kTwoPi * f2) * std::exp(-t2 * 8.0f)) : 0.0f;
                    s = ((th1 + th2) * 0.65f + FastNoise(v.seed) * 0.45f * std::exp(-t * 9.0f)) * env;
                    break;
                }
                case SfxType::VulcanBurst: {
                    // High-speed twin 6-barrel rotary Vulcan autocannon brrrt (Soviet Sentry Gun NALASR!)
                    float pulsePhase = std::fmod(t * 42.0f, 1.0f);
                    float gate = std::exp(-pulsePhase * 6.5f);
                    float bark = std::sin(t * kTwoPi * (210.0f * v.pitch)) * 0.55f
                               + std::sin(t * kTwoPi * (540.0f * v.pitch)) * 0.25f;
                    float crack = FastNoise(v.seed) * 0.72f;
                    s = (bark + crack) * gate * env * 0.75f;
                    break;
                }
                case SfxType::FlakCannon: {
                    // Punchy 57mm Soviet AA flak cannon breech thump + crisp delayed mid-air flak airburst pop!
                    float thump = std::sin(t * kTwoPi * (160.0f * std::exp(-t * 16.0f) + 48.0f) * v.pitch) * std::exp(-t * 11.0f);
                    float tPop = t - 0.14f;
                    float pop = (tPop > 0.0f) ? (FastNoise(v.seed) * std::exp(-tPop * 18.0f) * 0.95f
                                + std::sin(tPop * kTwoPi * 95.0f) * std::exp(-tPop * 14.0f) * 0.55f) : 0.0f;
                    s = (thump * 0.78f + FastNoise(v.seed) * 0.35f * std::exp(-t * 18.0f) + pop * 0.85f) * env;
                    break;
                }
                case SfxType::CruiseMissileLaunch: {
                    // Staggered dual P-700 heavy cruise missile booster ignition + roaring turbojet climb!
                    float t2 = std::max(0.0f, t - 0.18f);
                    float whoosh1 = FastNoise(v.seed) * std::exp(-t * 2.4f) * (0.45f + 0.55f * std::min(1.0f, t * 14.0f));
                    float whoosh2 = (t > 0.18f) ? (FastNoise(v.seed) * std::exp(-t2 * 2.4f) * 0.85f) : 0.0f;
                    float thrust = std::sin(t * kTwoPi * (78.0f + 65.0f * normT) * v.pitch) * 0.55f;
                    s = (thrust + (whoosh1 + whoosh2) * 0.72f) * env;
                    break;
                }
                case SfxType::TorpedoLaunch: {
                    // Authentic RA2 pressurized submarine tube air-burst + subtle sonar ping + boiling cavitation hiss!
                    float airBurst = FastNoise(v.seed) * std::exp(-t * 6.5f) * 0.85f;
                    float tubeThump = std::sin(t * kTwoPi * (92.0f * std::exp(-t * 9.0f) + 38.0f) * v.pitch) * std::exp(-t * 6.0f) * 0.65f;
                    float sonarPing = std::sin(t * kTwoPi * (1320.0f * v.pitch)) * std::exp(-t * 7.5f) * 0.28f;
                    s = (airBurst + tubeThump + sonarPing) * env * 0.78f;
                    break;
                }
                case SfxType::SonarPing: {
                    // Iconic crystal-pure active submarine sonar ping (1480 Hz) + soft underwater harmonic echo tail!
                    float ping1 = std::sin(t * kTwoPi * (1480.0f * v.pitch)) * std::exp(-t * 4.8f);
                    float tEcho = t - 0.16f;
                    float echo  = (tEcho > 0.0f) ? (std::sin(tEcho * kTwoPi * (1465.0f * v.pitch)) * std::exp(-tEcho * 5.2f) * 0.42f) : 0.0f;
                    s = (ping1 * 0.72f + echo) * env * 0.68f;
                    break;
                }
                case SfxType::NavalSplash: {
                    // Heavy warship drydock water-entry plunge + rolling ocean spray wake hiss!
                    float plunge = std::sin(t * kTwoPi * (68.0f * std::exp(-t * 4.5f) + 28.0f) * v.pitch) * std::exp(-t * 3.8f);
                    float spray = FastNoise(v.seed) * std::sin(std::clamp(normT * 1.1f, 0.0f, 1.0f) * 3.14159f) * 0.72f;
                    s = (plunge * 0.65f + spray) * env;
                    break;
                }
                case SfxType::KirovBomb: {
                    // Descending bomb whistle -> heavy low-end impact boom
                    if (normT < 0.42f) {
                        float wf = 980.0f - 540.0f * (normT / 0.42f);
                        s = std::sin(t * kTwoPi * wf) * 0.35f;
                    } else {
                        float bt = t - v.duration * 0.42f;
                        float sub = std::sin(bt * kTwoPi * (46.0f + 25.0f * std::exp(-bt * 4.0f)));
                        s = (sub * 0.75f + FastNoise(v.seed) * 0.70f) * env;
                    }
                    break;
                }
                case SfxType::KirovBombDrop: {
                    // Authentic RA2 Kirov bomb bay clank -> falling aerodynamic whistle -> thunderous crater shockwave!
                    if (normT < 0.52f) {
                        float p = normT / 0.52f;
                        float clank = (t < 0.06f) ? (FastNoise(v.seed) * 0.55f * (1.0f - t / 0.06f)) : 0.0f;
                        float wf = (1180.0f - 760.0f * p * p) * v.pitch;
                        s = (std::sin(t * kTwoPi * wf) * (0.32f + 0.25f * p) + clank);
                    } else {
                        float bt = t - v.duration * 0.52f;
                        float sub = std::sin(bt * kTwoPi * (38.0f + 24.0f * std::exp(-bt * 3.2f)));
                        float blast = FastNoise(v.seed) * std::exp(-bt * 2.2f);
                        s = (sub * 0.85f + blast * 0.80f) * env;
                    }
                    break;
                }
                case SfxType::ChronoWarp: {
                    // Crystalline FM chrono-shimmer sweep
                    float mod = std::sin(t * kTwoPi * 36.0f) * 180.0f;
                    float cf = (520.0f + 680.0f * normT) * v.pitch + mod;
                    s = (std::sin(t * kTwoPi * cf) * 0.55f + std::sin(t * kTwoPi * cf * 1.5f) * 0.30f) * env;
                    break;
                }
                case SfxType::TerrorDrone: {
                    // High-speed metallic spider skitter + drill burrow whine
                    float clack = (std::fmod(t * 28.0f, 1.0f) < 0.35f) ? 1.0f : 0.25f;
                    float whine = std::sin(t * kTwoPi * (640.0f + 420.0f * normT) * v.pitch);
                    s = (whine * 0.48f + FastNoise(v.seed) * 0.42f * clack) * env;
                    break;
                }
                case SfxType::TankCrush: {
                    // Authentic RA2 heavy tank tread rumble + crisp mechanical armor crunch!
                    float rumble = std::sin(t * kTwoPi * (56.0f * std::exp(-t * 4.5f) + 28.0f) * v.pitch) * 0.72f;
                    float crunch = FastNoise(v.seed) * std::exp(-t * 14.0f) * 0.85f
                                 + std::sin(t * kTwoPi * 185.0f) * std::exp(-t * 18.0f) * 0.35f;
                    s = (rumble + crunch) * env * 0.72f;
                    break;
                }
                case SfxType::BridgeCollapse: {
                    // Heavy steel girder groan + foaming water splash
                    float groan = std::sin(t * kTwoPi * (72.0f - 28.0f * normT)) * 0.65f;
                    float splash = FastNoise(v.seed) * (0.45f + 0.55f * std::sin(normT * 3.14159f));
                    s = (groan + splash * 0.75f) * env;
                    break;
                }
                case SfxType::SelectAck: {
                    s = std::sin(t * kTwoPi * 1120.0f) * env * 0.36f;
                    break;
                }
                case SfxType::MoveAck: {
                    float f = (normT < 0.5f) ? 784.0f : 988.0f;
                    s = std::sin(t * kTwoPi * f) * env * 0.38f;
                    break;
                }
                case SfxType::AttackAck: {
                    float f = (normT < 0.5f) ? 620.0f : 495.0f;
                    s = (std::sin(t * kTwoPi * f) * 0.65f + std::sin(t * kTwoPi * f * 1.5f) * 0.2f) * env * 0.42f;
                    break;
                }
                case SfxType::DeployAck: {
                    float f = 310.0f + 290.0f * normT;
                    s = (std::sin(t * kTwoPi * f) * 0.55f + FastNoise(v.seed) * 0.22f) * env * 0.45f;
                    break;
                }
                case SfxType::TeslaArc: {
                    float buzz = std::sin(t * kTwoPi * 120.0f * v.pitch) * 0.5f + std::sin(t * kTwoPi * 480.0f) * 0.3f;
                    float crackle = (std::fabs(FastNoise(v.seed)) > 0.72f ? FastNoise(v.seed) * 1.4f : 0.0f);
                    s = (buzz + crackle) * env * 0.65f;
                    break;
                }
                case SfxType::PrismBeam: {
                    float f1 = (880.0f + 520.0f * (1.0f - normT)) * v.pitch;
                    float f2 = f1 * 1.5f;
                    s = (std::sin(t * kTwoPi * f1) * 0.55f + std::sin(t * kTwoPi * f2) * 0.35f) * env * 0.55f;
                    break;
                }
                case SfxType::Explosion: {
                    float rumble = std::sin(t * kTwoPi * (55.0f * std::exp(-t * 3.0f) + 24.0f));
                    s = (rumble * 0.65f + FastNoise(v.seed) * 0.75f) * env * env;
                    break;
                }
                case SfxType::NukeBlast: {
                    float sub = std::sin(t * kTwoPi * (36.0f + 22.0f * env));
                    s = (sub * 0.85f + FastNoise(v.seed) * 0.85f) * env;
                    break;
                }
                case SfxType::DemoDetonate: {
                    // Brief Cherenkov supercritical whine -> shattering tactical-nuke blast & shockwave roar!
                    if (t < 0.12f) {
                        float wf = (620.0f + 1650.0f * (t / 0.12f)) * v.pitch;
                        s = (std::sin(t * kTwoPi * wf) * 0.65f + std::sin(t * kTwoPi * wf * 1.5f) * 0.25f) * 0.75f;
                    } else {
                        float bt = t - 0.12f;
                        float sub = std::sin(bt * kTwoPi * (42.0f * std::exp(-bt * 1.4f) + 22.0f));
                        float crack = FastNoise(v.seed) * (0.90f * std::exp(-bt * 1.8f) + 0.35f);
                        s = (sub * 0.85f + crack * 0.82f) * env;
                    }
                    break;
                }
                case SfxType::BridgeRepair: {
                    // Heavy steel bridge span crane lock + ascending hydraulic rivet chime!
                    float f = (normT < 0.5f) ? 330.0f : 493.88f;
                    float clang = std::sin(t * kTwoPi * f) * 0.55f + std::sin(t * kTwoPi * f * 2.0f) * 0.22f;
                    s = (clang + FastNoise(v.seed) * 0.14f * std::exp(-t * 8.0f)) * env * 0.60f;
                    break;
                }
                case SfxType::UiClick: {
                    s = std::sin(t * kTwoPi * 1400.0f) * std::exp(-t * 55.0f) * 0.5f;
                    break;
                }
                case SfxType::BuildComplete: {
                    float note = (normT < 0.5f) ? 523.25f : 783.99f;
                    s = std::sin(t * kTwoPi * note) * env * 0.45f;
                    break;
                }
                case SfxType::BuildUnfold: {
                    // Authentic RA2 hydraulic servo unfold whine + heavy steel concrete-slab foundation lock thump!
                    float servo = std::sin(t * kTwoPi * (190.0f + 240.0f * normT) * v.pitch) * 0.42f * (1.0f - normT * 0.4f);
                    float tLock = t - v.duration * 0.62f;
                    float lockThump = (tLock > 0.0f)
                        ? (std::sin(tLock * kTwoPi * (74.0f * std::exp(-tLock * 10.0f) + 32.0f)) * 0.78f + FastNoise(v.seed) * 0.45f * std::exp(-tLock * 14.0f))
                        : 0.0f;
                    s = (servo + FastNoise(v.seed) * 0.18f * (1.0f - normT) + lockThump) * env * 0.68f;
                    break;
                }
                case SfxType::RepairTick: {
                    // Crisp rhythmic metallic wrench-ratchet & welding spark tick!
                    float ping = std::sin(t * kTwoPi * 1680.0f) * std::exp(-t * 22.0f) * 0.55f;
                    float spark = FastNoise(v.seed) * std::exp(-t * 16.0f) * 0.25f;
                    s = (ping + spark) * env * 0.58f;
                    break;
                }
                case SfxType::SellClick: {
                    // Crisp RA2 cash-refund chime + descending hydraulic pack-up latch!
                    float f = (normT < 0.45f) ? 880.0f : 659.25f;
                    float chime = std::sin(t * kTwoPi * f) * 0.52f + std::sin(t * kTwoPi * f * 2.0f) * 0.18f;
                    s = chime * env * 0.54f;
                    break;
                }
                case SfxType::CratePickup: {
                    // Authentic RA2 celebratory ascending 3-step crate power-up chime (C5 -> E5 -> G5 -> C6)
                    float f = (normT < 0.25f) ? 523.25f : ((normT < 0.50f) ? 659.25f : ((normT < 0.75f) ? 783.99f : 1046.5f));
                    s = (std::sin(t * kTwoPi * f) * 0.62f + std::sin(t * kTwoPi * f * 2.0f) * 0.22f) * env * 0.58f;
                    break;
                }
                case SfxType::TechCapture: {
                    // Industrial tech structure power-online hydraulic lock + rising celebratory 3-tone relay chord!
                    float f = (normT < 0.30f) ? 392.0f : ((normT < 0.62f) ? 587.33f : 783.99f);
                    float subHum = std::sin(t * kTwoPi * 98.0f) * std::exp(-t * 3.5f) * 0.32f;
                    s = (std::sin(t * kTwoPi * f) * 0.58f + std::sin(t * kTwoPi * f * 1.5f) * 0.24f + subHum) * env * 0.62f;
                    break;
                }
                case SfxType::EngineerCapture: {
                    // Authentic RA2 Engineer keypad override chirp + celebratory 3-note building capture chord!
                    float f = (normT < 0.25f) ? 659.25f : ((normT < 0.55f) ? 880.0f : 1174.66f);
                    float beep = std::sin(t * kTwoPi * f) * 0.58f + std::sin(t * kTwoPi * f * 2.0f) * 0.20f;
                    s = beep * env * 0.60f;
                    break;
                }
                case SfxType::LowPower: {
                    s = std::sin(t * kTwoPi * (320.0f - 140.0f * normT)) * env * 0.5f;
                    break;
                }
                case SfxType::EvaReady: {
                    // Crisp ascending dual-tone original tactical radio chime (C5 -> G5)
                    float f = (normT < 0.45f) ? 587.3f : 880.0f;
                    s = (std::sin(t * kTwoPi * f) * 0.65f + std::sin(t * kTwoPi * f * 2.0f) * 0.15f) * env * 0.42f;
                    break;
                }
                case SfxType::EvaWarning: {
                    // Urgent descending siren chirp for Superweapon detection
                    float cyc = std::fmod(t * 5.0f, 1.0f);
                    float f = 920.0f - 340.0f * cyc;
                    s = std::sin(t * kTwoPi * f) * env * 0.55f;
                    break;
                }
                case SfxType::EvaUnderAttack: {
                    // Double-pulse red-alert radar klaxon ping
                    float gate = (std::fmod(t * 7.5f, 1.0f) < 0.55f) ? 1.0f : 0.15f;
                    s = std::sin(t * kTwoPi * 740.0f) * gate * env * 0.52f;
                    break;
                }
                case SfxType::EvaInsufficient: {
                    // Low flat buzz-chime for insufficient credits
                    s = (std::sin(t * kTwoPi * 220.0f) + 0.4f * std::sin(t * kTwoPi * 330.0f)) * env * 0.38f;
                    break;
                }
                case SfxType::EvaPromoted: {
                    // Rising 3-note brassy veteran fanfare arpeggio (A4 -> C#5 -> E5)
                    float f = (normT < 0.33f) ? 440.0f : ((normT < 0.66f) ? 554.37f : 659.25f);
                    s = (std::sin(t * kTwoPi * f) * 0.6f + std::sin(t * kTwoPi * f * 1.5f) * 0.25f) * env * 0.48f;
                    break;
                }
                case SfxType::UnitPromoted: {
                    // Heroic 4-note military brass promotion fanfare (C4 -> E4 -> G4 -> C5 with rich brass harmonics!)
                    float f = (normT < 0.22f) ? 261.63f : ((normT < 0.44f) ? 329.63f : ((normT < 0.68f) ? 392.00f : 523.25f));
                    float brass = std::sin(t * kTwoPi * f) * 0.56f
                                + std::sin(t * kTwoPi * f * 2.0f) * 0.28f
                                + std::sin(t * kTwoPi * f * 3.0f) * 0.14f;
                    s = brass * env * 0.62f;
                    break;
                }
            }

            L += s * v.gainL;
            R += s * v.gainR;
            v.age += dt;
        }

        // Soft limiter scaled by master volume
        float mv = masterVolume_.load();
        outStereo[i * 2 + 0] = std::tanh(L * mv);
        outStereo[i * 2 + 1] = std::tanh(R * mv);
    }

    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                 [](const Voice& v) { return v.age >= v.duration; }),
                  voices_.end());
}

bool SpatialAudioEngine::VerifyAudioPaletteOffline() {
    const SfxType allTypes[] = {
        SfxType::Cannon, SfxType::DualCannon, SfxType::VulcanBurst, SfxType::FlakCannon, SfxType::TeslaArc, SfxType::PrismBeam,
        SfxType::Explosion, SfxType::NukeBlast, SfxType::DemoDetonate, SfxType::CruiseMissileLaunch, SfxType::TorpedoLaunch, SfxType::SonarPing, SfxType::NavalSplash, SfxType::KirovBomb, SfxType::KirovBombDrop, SfxType::ChronoWarp,
        SfxType::TerrorDrone, SfxType::TankCrush, SfxType::BridgeCollapse, SfxType::BridgeRepair, SfxType::UiClick, SfxType::BuildComplete, SfxType::BuildUnfold, SfxType::RepairTick, SfxType::SellClick, SfxType::CratePickup, SfxType::TechCapture, SfxType::EngineerCapture,
        SfxType::LowPower, SfxType::EvaReady, SfxType::EvaWarning, SfxType::EvaUnderAttack,
        SfxType::EvaInsufficient, SfxType::EvaPromoted, SfxType::UnitPromoted, SfxType::SelectAck, SfxType::MoveAck,
        SfxType::AttackAck, SfxType::DeployAck
    };
    bool prevMuted = muted_.load();
    muted_.store(false);
    std::vector<float> buf(512 * 2, 0.0f);
    bool ok = true;
    for (SfxType st : allTypes) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            voices_.clear();
            Voice v{};
            v.type = st;
            v.duration = 0.35f;
            v.gainL = 0.6f;
            v.gainR = 0.6f;
            v.pitch = 1.0f;
            v.seed = 4242u;
            voices_.push_back(v);
        }
        MixFrames(buf.data(), 512);
        double energy = 0.0;
        for (float sample : buf) {
            if (!std::isfinite(sample)) { ok = false; break; }
            energy += double(sample) * double(sample);
        }
        if (energy < 1e-6) ok = false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        voices_.clear();
    }
    // Check #40: Verify 100% Original Clean-Room 126 BPM Industrial Soundtrack synthesis + mute parity!
    bool prevMus = musicEnabled_.load();
    float prevMusVol = musicVolume_.load();
    musicEnabled_.store(true);
    musicVolume_.store(0.80f);
    combatIntensity_.store(0.75f);
    double musEnergy = 0.0;
    for (int k = 0; k < 512; ++k) {
        float ml = 0.0f, mr = 0.0f;
        SynthesizeMusicSample(1.0f / kSampleRate, ml, mr);
        if (!std::isfinite(ml) || !std::isfinite(mr)) { ok = false; break; }
        musEnergy += double(ml * ml + mr * mr);
    }
    if (musEnergy < 1e-5) ok = false;
    musicEnabled_.store(false);
    float zL = 1.0f, zR = 1.0f;
    SynthesizeMusicSample(1.0f / kSampleRate, zL, zR);
    if (std::fabs(zL) > 1e-6f || std::fabs(zR) > 1e-6f) ok = false;
    musicEnabled_.store(prevMus);
    musicVolume_.store(prevMusVol);
    muted_.store(prevMuted);
    return ok;
}

} // namespace ra2r
