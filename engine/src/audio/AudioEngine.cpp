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
        case SfxType::Cannon:        v.duration = 0.38f; break;
        case SfxType::TeslaArc:      v.duration = 0.42f; break;
        case SfxType::PrismBeam:     v.duration = 0.45f; break;
        case SfxType::Explosion:     v.duration = 0.75f; break;
        case SfxType::NukeBlast:     v.duration = 2.20f; v.gainL = volume * 0.9f; v.gainR = volume * 0.9f; break;
        case SfxType::UiClick:         v.duration = 0.07f; break;
        case SfxType::BuildComplete:   v.duration = 0.35f; break;
        case SfxType::LowPower:        v.duration = 0.55f; break;
        case SfxType::EvaReady:        v.duration = 0.36f; break;
        case SfxType::EvaWarning:      v.duration = 0.72f; break;
        case SfxType::EvaUnderAttack:  v.duration = 0.58f; break;
        case SfxType::EvaInsufficient: v.duration = 0.30f; break;
        case SfxType::EvaPromoted:     v.duration = 0.48f; break;
    }
    voices_.push_back(v);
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
        // Subtle industrial RA2 bass march pulse (very quiet ambient bed)
        marchPhase_ += dt;
        float beat = std::fmod(marchPhase_ * 2.15f, 1.0f);
        float bassEnv = std::exp(-beat * 9.0f) * 0.022f;
        float bassNote = (std::fmod(marchPhase_ * 0.5375f, 2.0f) < 1.0f) ? 55.0f : 65.4f;
        float bed = std::sin(marchPhase_ * kTwoPi * bassNote) * bassEnv;

        float L = bed, R = bed;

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
                case SfxType::UiClick: {
                    s = std::sin(t * kTwoPi * 1400.0f) * std::exp(-t * 55.0f) * 0.5f;
                    break;
                }
                case SfxType::BuildComplete: {
                    float note = (normT < 0.5f) ? 523.25f : 783.99f;
                    s = std::sin(t * kTwoPi * note) * env * 0.45f;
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

} // namespace ra2r
