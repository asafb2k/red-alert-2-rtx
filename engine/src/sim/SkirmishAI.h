#pragma once

#include "sim/Simulation.h"

namespace ra2r {

// Autonomous Red Alert 2 Skirmish AI Commander (base building, economy, defenses, attack waves, superweapons)
class SkirmishAI {
public:
    void Reset(Faction aiFaction);
    void Update(Simulation& sim, float dt);

private:
    Faction faction_ = Faction::Soviet;
    float thinkTimer_ = 0.0f;
    float attackTimer_ = 0.0f;
    int buildStep_ = 0;
};

} // namespace ra2r
