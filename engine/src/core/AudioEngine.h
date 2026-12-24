#pragma once

#include "core/Log.h"
#include <string>

namespace ra2r {

// Lightweight miniaudio-backed audio engine stub (non-blocking, safe in headless mode)
class AudioEngine {
public:
    bool Init(bool headless) {
        headless_ = headless;
        if (headless_) {
            RA2R_INFO("AudioEngine: headless mode (audio device skipped).");
            return true;
        }
        initialized_ = true;
        return true;
    }

    void PlayOneShot(const std::string& /*path*/, float /*volume*/ = 1.0f) {
        if (!initialized_ || headless_) return;
    }

    void Shutdown() {
        initialized_ = false;
    }

private:
    bool headless_ = false;
    bool initialized_ = false;
};

} // namespace ra2r
