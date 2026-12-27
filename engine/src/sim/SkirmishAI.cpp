#include "sim/SkirmishAI.h"
#include <cmath>

namespace ra2r {

void SkirmishAI::Reset(Faction aiFaction, AiDifficulty diff) {
    faction_ = aiFaction;
    difficulty_ = diff;
    thinkTimer_  = (diff == AiDifficulty::Brutal) ? 0.6f : ((diff == AiDifficulty::Easy) ? 3.0f : 1.5f);
    attackTimer_ = (diff == AiDifficulty::Brutal) ? 13.0f : ((diff == AiDifficulty::Easy) ? 34.0f : 20.0f);
    buildStep_ = 0;
}

void SkirmishAI::Update(Simulation& sim, float dt) {
    if (sim.IsShowcaseMode() || sim.Winner() >= 0) return;

    thinkTimer_ -= dt;
    attackTimer_ -= dt;
    if (thinkTimer_ > 0.0f) return;
    thinkTimer_ = (difficulty_ == AiDifficulty::Brutal) ? 0.9f
                : ((difficulty_ == AiDifficulty::Easy) ? 3.8f : 2.0f);

    const auto& econ = sim.Economy(faction_);
    glm::vec2 base = sim.HomeBasePos(faction_);
    float dirSign = (faction_ == Faction::Allies) ? 1.0f : -1.0f;

    // 1. Place any ready building or defense
    for (int t = 0; t <= 1; ++t) {
        if (econ.queueActive[t] && econ.queues[t].readyToPlace) {
            std::string defId = econ.queues[t].defId;
            for (int attempt = 0; attempt < 16; ++attempt) {
                float angle = float(attempt) * 0.85f;
                float dist = (t == 1) ? 16.0f : (9.5f + float(attempt % 3) * 4.2f);
                glm::vec2 candidate = base + glm::vec2(dirSign * dist * 0.7f + std::cos(angle) * 6.0f,
                                                       std::sin(angle) * 14.0f);
                if (sim.PlaceBuilding(faction_, defId, candidate)) break;
            }
        }
    }

    // 2. Active Base Repair on damaged friendly buildings/defenses
    if (econ.credits >= (difficulty_ == AiDifficulty::Brutal ? 400 : 800)) {
        for (const auto& e : sim.Entities()) {
            if (!e.isHulk && e.faction == faction_ &&
                (e.category == UnitCategory::Building || e.category == UnitCategory::Defense) &&
                e.buildProgress >= 0.99f && !e.repairing &&
                e.hp < e.maxHp * (difficulty_ == AiDifficulty::Brutal ? 0.85f : 0.72f)) {
                sim.ToggleRepair(e.id);
                break;
            }
        }
    }

    // 3. Build base progression & replace lost economy/production structures
    auto countDef = [&](const std::string& id) {
        int c = 0;
        for (const auto& e : sim.Entities()) {
            if (!e.isHulk && e.faction == faction_ && e.defId == id) c++;
        }
        return c;
    };

    if (econ.lowPower) {
        sim.StartBuild(faction_, faction_ == Faction::Allies ? "all_power_plant" : "sov_tesla_reactor");
    } else if (countDef(faction_ == Faction::Allies ? "all_refinery" : "sov_refinery") == 0) {
        sim.StartBuild(faction_, faction_ == Faction::Allies ? "all_refinery" : "sov_refinery");
    } else if (countDef(faction_ == Faction::Allies ? "all_barracks" : "sov_barracks") == 0) {
        sim.StartBuild(faction_, faction_ == Faction::Allies ? "all_barracks" : "sov_barracks");
    } else if (countDef(faction_ == Faction::Allies ? "all_war_factory" : "sov_war_factory") == 0) {
        sim.StartBuild(faction_, faction_ == Faction::Allies ? "all_war_factory" : "sov_war_factory");
    } else if (countDef(faction_ == Faction::Allies ? "all_prism_tower" : "sov_tesla_coil") < (difficulty_ == AiDifficulty::Brutal ? 3 : 2)) {
        sim.StartBuild(faction_, faction_ == Faction::Allies ? "all_prism_tower" : "sov_tesla_coil");
    } else if (countDef(faction_ == Faction::Allies ? "all_patriot" : "sov_flak_cannon") < 2) {
        sim.StartBuild(faction_, faction_ == Faction::Allies ? "all_patriot" : "sov_flak_cannon");
    } else if (sim.SuperweaponsEnabled() && difficulty_ != AiDifficulty::Easy &&
               countDef(faction_ == Faction::Allies ? "all_weather_control" : "sov_nuke_silo") == 0 && econ.credits >= 5200) {
        sim.StartBuild(faction_, faction_ == Faction::Allies ? "all_weather_control" : "sov_nuke_silo");
    }

    // 4. Continuously train infantry (tab 2) AND armored/harvester/air forces (tab 3)
    const char* infId = (faction_ == Faction::Allies) ? "all_gi" : "sov_conscript";
    int infCap = (difficulty_ == AiDifficulty::Brutal) ? 8 : ((difficulty_ == AiDifficulty::Easy) ? 3 : 6);
    if (!econ.queueActive[2] && econ.credits >= 600 && countDef(infId) < infCap) {
        sim.StartBuild(faction_, infId);
    }

    const char* minerId = (faction_ == Faction::Allies) ? "all_chrono_miner" : "sov_war_miner";
    int minerCap = (difficulty_ == AiDifficulty::Easy) ? 1 : 2;
    if (!econ.queueActive[3] && econ.credits >= 1400 && countDef(minerId) < minerCap) {
        sim.StartBuild(faction_, minerId);
    } else if (!econ.queueActive[3] && econ.credits >= 1000) {
        const char* unitPick = nullptr;
        if (faction_ == Faction::Soviet) {
            const char* roster[6] = {"sov_terror_drone", "sov_rhino", "sov_tesla_tank", "sov_apocalypse", "sov_v3", "sov_kirov"};
            unitPick = roster[buildStep_ % 6];
        } else {
            const char* roster[4] = {"all_grizzly", "all_prism_tank", "all_mirage", "all_harrier"};
            unitPick = roster[buildStep_ % 4];
        }
        if (sim.StartBuild(faction_, unitPick)) buildStep_++;
    }

    // 4b. Naval Counter-Wave Production on Harbor & Arctic Fjord maps (Typhoon Subs + Dreadnoughts!)
    if (faction_ == Faction::Soviet &&
        (sim.Map().ActiveMap() == MapId::CoastalHarbor || sim.Map().ActiveMap() == MapId::ArcticFjord) &&
        !econ.queueActive[4] && econ.credits >= 1200) {
        const char* navPick = (countDef("sov_typhoon") < 2) ? "sov_typhoon" : "sov_dreadnought";
        if (econ.credits >= (std::string(navPick) == "sov_dreadnought" ? 2000 : 1000)) {
            sim.StartBuild(faction_, navPick);
        }
    }

    // 5. Base Defense Intercept: rally idle combat forces if enemy intrudes near home base!
    Faction enemy = (faction_ == Faction::Allies) ? Faction::Soviet : Faction::Allies;
    uint32_t intruderId = 0;
    for (const auto& e : sim.Entities()) {
        if (e.isHulk || e.faction != enemy) continue;
        if (glm::length(glm::vec2(e.pos.x, e.pos.z) - base) < 28.0f) {
            intruderId = e.id;
            break;
        }
    }
    if (intruderId != 0) {
        std::vector<uint32_t> defenders;
        for (const auto& e : sim.Entities()) {
            if (e.isHulk || e.faction != faction_) continue;
            const UnitDef* d = sim.Rules().Find(e.defId);
            if (d && !d->isHarvester && d->speed > 0.1f && e.path.empty()) defenders.push_back(e.id);
        }
        if (!defenders.empty()) sim.OrderAttack(defenders, intruderId);
    }

    // 6. Launch coordinated combined-arms (Infantry + Armor + Air) attack waves across the central bridge!
    if (attackTimer_ <= 0.0f) {
        attackTimer_ = (difficulty_ == AiDifficulty::Brutal) ? 13.0f
                     : ((difficulty_ == AiDifficulty::Easy) ? 34.0f : 20.0f);
        size_t minWave = (difficulty_ == AiDifficulty::Brutal) ? 2u : 3u;
        std::vector<uint32_t> strikeTeam;
        for (const auto& e : sim.Entities()) {
            if (e.isHulk || e.faction != faction_) continue;
            const UnitDef* d = sim.Rules().Find(e.defId);
            if (d && (d->category == UnitCategory::Vehicle || d->category == UnitCategory::Aircraft ||
                      d->category == UnitCategory::Infantry || d->category == UnitCategory::Naval) && !d->isHarvester) {
                strikeTeam.push_back(e.id);
            }
        }
        if (strikeTeam.size() >= minWave) {
            // Brutal AI prioritizes high-value enemy structures (Superweapon / Refinery / ConYard)!
            glm::vec2 targetPos = sim.HomeBasePos(enemy);
            if (difficulty_ == AiDifficulty::Brutal) {
                for (const auto& e : sim.Entities()) {
                    if (!e.isHulk && e.faction == enemy &&
                        (e.defId == "all_weather_control" || e.defId == "sov_nuke_silo" ||
                         e.defId == "all_refinery" || e.defId == "sov_refinery")) {
                        targetPos = {e.pos.x, e.pos.z};
                        break;
                    }
                }
            }
            sim.OrderAttackMove(strikeTeam, targetPos);
        }
    }

    // 7. Fire Superweapon at enemy base when charged!
    if (sim.SuperweaponsEnabled() && difficulty_ != AiDifficulty::Easy &&
        econ.hasSuperweapon && econ.superweaponCharge >= 0.99f) {
        sim.FireSuperweapon(faction_, sim.HomeBasePos(enemy));
    }
}

} // namespace ra2r
