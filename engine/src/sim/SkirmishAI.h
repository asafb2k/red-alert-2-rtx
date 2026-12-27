#pragma once

#include "sim/Simulation.h"

namespace ra2r {

// Autonomous Red Alert 2 Skirmish AI Commander (base building, economy, defenses, attack waves, superweapons)
class SkirmishAI {
public:
    void Reset(Faction aiFaction, AiDifficulty diff = AiDifficulty::Normal);
    void Update(Simulation& sim, float dt);
    AiDifficulty Difficulty() const { return difficulty_; }

private:
    Faction faction_ = Faction::Soviet;
    AiDifficulty difficulty_ = AiDifficulty::Normal;
    float thinkTimer_ = 0.0f;
    float attackTimer_ = 0.0f;
    int buildStep_ = 0;
};

} // namespace ra2r
