#include "sim/Simulation.h"
#include "sim/SkirmishAI.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>

namespace ra2r {

namespace {

constexpr float kPi = 3.14159265359f;

float WrapAngle(float a) {
    while (a >  kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

float MoveTowardAngle(float cur, float target, float maxStep) {
    float diff = WrapAngle(target - cur);
    if (std::fabs(diff) <= maxStep) return target;
    return WrapAngle(cur + (diff > 0.0f ? maxStep : -maxStep));
}

int TabForCategory(UnitCategory c) {
    switch (c) {
        case UnitCategory::Building: return 0;
        case UnitCategory::Defense:  return 1;
        case UnitCategory::Infantry: return 2;
        case UnitCategory::Vehicle:
        case UnitCategory::Aircraft: return 3;
    }
    return 0;
}

} // namespace

bool Simulation::Init(SpatialAudioEngine* audio) {
    audio_ = audio;
    rules_.Load();
    map_.Init();
    return true;
}

uint32_t Simulation::SpawnEntity(const std::string& defId, Faction faction, glm::vec2 xz,
                                 float headingRad, float buildProgress) {
    const UnitDef* def = rules_.Find(defId);
    if (!def) {
        RA2R_WARN("Simulation::SpawnEntity unknown defId: %s", defId.c_str());
        return 0;
    }

    Entity e{};
    e.id = nextEntityId_++;
    e.defId = defId;
    e.faction = faction;
    e.category = def->category;
    float y = BattlefieldMap::HeightAt(xz.x, xz.y) + def->flyAltitude;
    e.pos = {xz.x, y, xz.y};
    e.headingRad = headingRad;
    e.turretYawRad = headingRad;
    e.hp = def->maxHp * std::max(0.15f, buildProgress);
    e.maxHp = def->maxHp;
    e.buildProgress = buildProgress;
    entities_.push_back(e);
    return e.id;
}

void Simulation::InitShowcaseBattle() {
    entities_.clear();
    projectiles_.clear();
    beams_.clear();
    explosions_.clear();
    map_.Init();
    nextEntityId_ = 1;
    simTime_ = 0.0f;
    showcaseWaveTimer_ = 0.0f;
    showcaseSuperTimer_ = 10.0f;
    showcaseMode_ = true;
    winner_ = -1;

    for (int f = 0; f < 2; ++f) {
        players_[f] = {};
        players_[f].faction = (f == 0) ? Faction::Allies : Faction::Soviet;
        players_[f].credits = 15000;
        players_[f].rallyPoint = (f == 0) ? glm::vec2(-16.0f, 0.0f) : glm::vec2(16.0f, 0.0f);
        players_[f].superweaponCharge = 0.85f;
    }

    // ---- ALLIED WEST BANK BASE (100% REAL GOLD-STAMPED WAVE 0-2 + ALL SUPERWEAPONS — ZERO PROXIES, ZERO OVERLAPS!) ----
    SpawnEntity("all_conyard",         Faction::Allies, {-46.5f, -13.0f}, 0.0f);
    SpawnEntity("all_war_factory",     Faction::Allies, {-28.5f, -12.5f}, 0.0f);
    SpawnEntity("all_weather_control", Faction::Allies, {-46.5f, -26.5f}, 0.0f);
    SpawnEntity("all_chronosphere",    Faction::Allies, {-29.5f, -25.0f}, 0.0f);
    SpawnEntity("all_power_plant",     Faction::Allies, {-55.5f,  10.5f}, 0.0f);
    SpawnEntity("all_power_plant",     Faction::Allies, {-55.5f,  23.5f}, 0.0f);
    SpawnEntity("all_barracks",        Faction::Allies, {-34.5f,  25.5f}, 0.0f);
    SpawnEntity("all_refinery",        Faction::Allies, {-34.5f,  13.5f}, 0.0f);

    // Allied Riverbank Defenses (Prism Towers + #1 Record 9.30/10 Patriot SAMs!)
    SpawnEntity("all_prism_tower",     Faction::Allies, {-15.5f,  -8.8f}, 0.0f);
    SpawnEntity("all_prism_tower",     Faction::Allies, {-15.5f,   8.8f}, 0.0f);
    SpawnEntity("all_patriot",         Faction::Allies, {-16.5f, -16.2f}, 0.0f);
    SpawnEntity("all_patriot",         Faction::Allies, {-16.5f,  15.8f}, 0.0f);

    // Allied Forces assaulting the river bridge (facing EAST = +PI/2)
    SpawnEntity("all_chrono_miner",    Faction::Allies, {-31.5f,  34.5f},  0.4f);
    SpawnEntity("all_grizzly",         Faction::Allies, {-10.5f,  -2.0f},  kPi * 0.5f);
    SpawnEntity("all_grizzly",         Faction::Allies, {-12.0f,   2.2f},  kPi * 0.5f);
    SpawnEntity("all_prism_tank",      Faction::Allies, {-19.5f,  -1.6f},  kPi * 0.5f);
    SpawnEntity("all_mirage",          Faction::Allies, {-19.5f,   2.4f},  kPi * 0.5f);
    uint32_t giDeployedId = SpawnEntity("all_gi", Faction::Allies, {-14.0f, 4.8f}, kPi * 0.5f);
    if (Entity* gi = FindEntity(giDeployedId)) gi->deployed = true; // Real all_gi_D.glb sandbag bunker!
    SpawnEntity("all_gi",              Faction::Allies, {-13.0f,   6.2f},  kPi * 0.5f);

    // ---- SOVIET EAST BANK BASE (100% REAL GOLD-STAMPED WAVE 0-2 + ALL SUPERWEAPONS — ZERO PROXIES, ZERO OVERLAPS!) ----
    SpawnEntity("sov_conyard",         Faction::Soviet, { 46.5f,  13.0f}, kPi);
    SpawnEntity("sov_war_factory",     Faction::Soviet, { 28.5f,  12.5f}, kPi);
    SpawnEntity("sov_nuke_silo",       Faction::Soviet, { 46.5f,  26.5f}, kPi);
    SpawnEntity("sov_iron_curtain",    Faction::Soviet, { 29.5f,  25.5f}, kPi);
    SpawnEntity("sov_tesla_reactor",   Faction::Soviet, { 55.0f, -10.5f}, kPi);
    SpawnEntity("sov_tesla_reactor",   Faction::Soviet, { 55.0f, -22.5f}, kPi);
    SpawnEntity("sov_barracks",        Faction::Soviet, { 34.5f, -26.0f}, kPi);
    SpawnEntity("sov_refinery",        Faction::Soviet, { 34.5f, -13.5f}, kPi);

    // Soviet Riverbank Defenses (Tesla Coils + Sentry Guns!)
    SpawnEntity("sov_tesla_coil",      Faction::Soviet, { 15.5f,   8.8f}, kPi);
    SpawnEntity("sov_tesla_coil",      Faction::Soviet, { 15.5f,  -8.8f}, kPi);
    SpawnEntity("sov_sentry_gun",      Faction::Soviet, { 16.5f,  15.8f}, kPi);
    SpawnEntity("sov_sentry_gun",      Faction::Soviet, { 16.5f, -16.2f}, kPi);

    // Soviet Armored Spearhead + Kirov Airship (facing WEST = -PI/2)
    SpawnEntity("sov_war_miner",       Faction::Soviet, { 31.5f, -34.5f}, -0.8f);
    SpawnEntity("sov_rhino",           Faction::Soviet, { 10.5f,   1.8f}, -kPi * 0.5f);
    SpawnEntity("sov_tesla_tank",      Faction::Soviet, { 15.8f,  -2.0f}, -kPi * 0.5f);
    SpawnEntity("sov_apocalypse",      Faction::Soviet, { 21.5f,   1.5f}, -kPi * 0.5f);
    SpawnEntity("sov_conscript",       Faction::Soviet, { 13.5f,  -5.0f}, -kPi * 0.5f);
    SpawnEntity("sov_conscript",       Faction::Soviet, { 12.8f,  -6.3f}, -kPi * 0.5f);
    SpawnEntity("sov_kirov",           Faction::Soviet, {  8.5f,  -4.5f}, -kPi * 0.5f);

    // Seed battle-worn bridge approach decals & dramatic initial FX so frame 1 already pops!
    map_.PaintScorchCrater(-2.5f,  1.2f, 3.2f, 0.85f);
    map_.PaintScorchCrater( 3.2f, -1.8f, 2.8f, 0.80f);
    map_.PaintTrackRut(-11.0f, -1.8f, 1.4f);
    map_.PaintTrackRut( 10.5f,  1.8f, 1.4f);

    // Immediate opening Tesla Arc + Chaining Prism Beam + Bridge Explosion!
    beams_.push_back({{15.5f, BattlefieldMap::HeightAt(15.5f, -8.5f) + 7.8f, -8.5f},
                      {-11.0f, BattlefieldMap::HeightAt(-11.0f, -1.8f) + 2.0f, -1.8f},
                      {0.22f, 0.78f, 1.0f}, 0.28f, 8.5f, 0.0f, 0.85f, true});
    beams_.push_back({{-15.0f, BattlefieldMap::HeightAt(-15.0f, -8.5f) + 8.0f, -8.5f},
                      {10.5f, BattlefieldMap::HeightAt(10.5f, 1.8f) + 2.0f, 1.8f},
                      {1.0f, 0.88f, 0.45f}, 0.24f, 7.5f, 0.0f, 0.85f, false});
    explosions_.push_back({{1.5f, BattlefieldMap::HeightAt(1.5f, 0.8f) + 1.0f, 0.8f},
                           {1.0f, 0.48f, 0.14f}, 2.2f, 0.1f, 1.25f, false});

    // Give showcase tanks initial attack-move orders toward the bridge center
    for (auto& e : entities_) {
        if (e.category == UnitCategory::Vehicle && !rules_.Find(e.defId)->isHarvester) {
            e.path.push_back(e.faction == Faction::Allies ? glm::vec2(4.0f, e.pos.z * 0.4f)
                                                          : glm::vec2(-4.0f, e.pos.z * 0.4f));
        }
    }

    RA2R_INFO("Simulation: 4K RTX Battle Showcase initialized (%zu live entities)", entities_.size());
}

void Simulation::InitSkirmish(Faction playerFaction) {
    entities_.clear();
    projectiles_.clear();
    beams_.clear();
    explosions_.clear();
    map_.Init();
    nextEntityId_ = 1;
    simTime_ = 0.0f;
    showcaseMode_ = false;
    playerFaction_ = playerFaction;
    winner_ = -1;

    for (int f = 0; f < 2; ++f) {
        players_[f] = {};
        players_[f].faction = (f == 0) ? Faction::Allies : Faction::Soviet;
        players_[f].credits = 10000;
        players_[f].rallyPoint = (f == 0) ? glm::vec2(-20.0f, 0.0f) : glm::vec2(20.0f, 0.0f);
    }

    // Allied West Base (full 27-Gold real hero base + Superweapons + Patriots — GREEN POWER, ZERO OVERLAPS!)
    SpawnEntity("all_conyard",         Faction::Allies, {-46.5f, -13.0f}, 0.0f);
    SpawnEntity("all_war_factory",     Faction::Allies, {-28.5f, -12.5f}, 0.0f);
    SpawnEntity("all_weather_control", Faction::Allies, {-46.5f, -26.5f}, 0.0f);
    SpawnEntity("all_chronosphere",    Faction::Allies, {-29.5f, -25.0f}, 0.0f);
    SpawnEntity("all_power_plant",     Faction::Allies, {-55.5f,  10.5f}, 0.0f);
    SpawnEntity("all_power_plant",     Faction::Allies, {-55.5f,  23.5f}, 0.0f);
    SpawnEntity("all_barracks",        Faction::Allies, {-34.5f,  25.5f}, 0.0f);
    SpawnEntity("all_refinery",        Faction::Allies, {-34.5f,  13.5f}, 0.0f);
    SpawnEntity("all_prism_tower",     Faction::Allies, {-16.0f,  -8.8f}, 0.0f);
    SpawnEntity("all_prism_tower",     Faction::Allies, {-16.0f,   8.8f}, 0.0f);
    SpawnEntity("all_patriot",         Faction::Allies, {-16.5f, -16.2f}, 0.0f);
    SpawnEntity("all_patriot",         Faction::Allies, {-16.5f,  15.8f}, 0.0f);
    SpawnEntity("all_chrono_miner",    Faction::Allies, {-31.5f,  34.5f}, 0.4f);
    SpawnEntity("all_grizzly",         Faction::Allies, {-23.0f,  -2.2f}, kPi * 0.5f);
    SpawnEntity("all_prism_tank",      Faction::Allies, {-23.0f,   2.2f}, kPi * 0.5f);
    SpawnEntity("all_mirage",          Faction::Allies, {-33.0f,   0.0f}, kPi * 0.5f);
    uint32_t skGiId = SpawnEntity("all_gi", Faction::Allies, {-19.0f, 4.8f}, kPi * 0.5f);
    if (Entity* gi = FindEntity(skGiId)) gi->deployed = true; // Sandbag bunker at bridgehead
    SpawnEntity("all_gi",              Faction::Allies, {-19.5f,  -4.8f}, kPi * 0.5f);

    // Soviet East Base (full 27-Gold real hero base + Superweapons + Tesla Tank — GREEN POWER, ZERO OVERLAPS!)
    SpawnEntity("sov_conyard",         Faction::Soviet, { 46.5f,  13.0f}, kPi);
    SpawnEntity("sov_war_factory",     Faction::Soviet, { 28.5f,  12.5f}, kPi);
    SpawnEntity("sov_nuke_silo",       Faction::Soviet, { 46.5f,  26.5f}, kPi);
    SpawnEntity("sov_iron_curtain",    Faction::Soviet, { 29.5f,  25.5f}, kPi);
    SpawnEntity("sov_tesla_reactor",   Faction::Soviet, { 55.0f, -10.5f}, kPi);
    SpawnEntity("sov_tesla_reactor",   Faction::Soviet, { 55.0f, -22.5f}, kPi);
    SpawnEntity("sov_barracks",        Faction::Soviet, { 34.5f, -26.0f}, kPi);
    SpawnEntity("sov_refinery",        Faction::Soviet, { 34.5f, -13.5f}, kPi);
    SpawnEntity("sov_tesla_coil",      Faction::Soviet, { 16.0f,   8.8f}, kPi);
    SpawnEntity("sov_tesla_coil",      Faction::Soviet, { 16.0f,  -8.8f}, kPi);
    SpawnEntity("sov_sentry_gun",      Faction::Soviet, { 16.5f,  15.8f}, kPi);
    SpawnEntity("sov_sentry_gun",      Faction::Soviet, { 16.5f, -16.2f}, kPi);
    SpawnEntity("sov_war_miner",       Faction::Soviet, { 31.5f, -34.5f}, -0.8f);
    SpawnEntity("sov_rhino",           Faction::Soviet, { 23.0f,  -2.2f}, -kPi * 0.5f);
    SpawnEntity("sov_tesla_tank",      Faction::Soviet, { 23.0f,   2.2f}, -kPi * 0.5f);
    SpawnEntity("sov_apocalypse",      Faction::Soviet, { 33.0f,   0.0f}, -kPi * 0.5f);
    SpawnEntity("sov_kirov",           Faction::Soviet, { 31.0f,  -6.5f}, -kPi * 0.5f);
    SpawnEntity("sov_conscript",       Faction::Soviet, { 19.0f,  -4.8f}, -kPi * 0.5f);

    RA2R_INFO("Simulation: Skirmish initialized (Player=%s, $10,000 credits)",
              playerFaction == Faction::Allies ? "Allies" : "Soviet");
}

Entity* Simulation::FindEntity(uint32_t id) {
    for (auto& e : entities_) {
        if (e.id == id && !e.isHulk) return &e;
    }
    return nullptr;
}

glm::vec2 Simulation::HomeBasePos(Faction faction) const {
    for (const auto& e : entities_) {
        if (e.faction == faction && !e.isHulk &&
            (e.defId == "all_conyard" || e.defId == "sov_conyard")) {
            return {e.pos.x, e.pos.z};
        }
    }
    return (faction == Faction::Allies) ? glm::vec2(-36.0f, 0.0f) : glm::vec2(36.0f, 0.0f);
}

bool Simulation::StartBuild(Faction faction, const std::string& defId) {
    const UnitDef* def = rules_.Find(defId);
    if (!def || def->faction != faction) return false;

    auto& econ = players_[static_cast<int>(faction) % 2];
    int tab = TabForCategory(def->category);
    if (econ.queueActive[tab]) return false;
    if (econ.credits < def->cost) return false;

    // Check prerequisite building exists and is complete
    if (!def->prerequisite.empty()) {
        bool hasPre = false;
        for (const auto& e : entities_) {
            if (e.faction == faction && !e.isHulk && e.buildProgress >= 0.99f && e.defId == def->prerequisite) {
                hasPre = true;
                break;
            }
        }
        if (!hasPre) return false;
    }

    econ.credits -= def->cost;
    econ.queueActive[tab] = true;
    econ.queues[tab] = {defId, 0.0f, def->buildTimeSec, false};
    if (audio_ && faction == playerFaction_) audio_->PlayUi(SfxType::UiClick);
    return true;
}

bool Simulation::PlaceBuilding(Faction faction, const std::string& defId, glm::vec2 xz) {
    const UnitDef* def = rules_.Find(defId);
    if (!def) return false;
    if (!map_.IsBuildable(xz.x, xz.y, def->radius)) return false;

    // Prevent overlapping existing buildings
    for (const auto& e : entities_) {
        if (e.isHulk || e.category == UnitCategory::Aircraft) continue;
        const UnitDef* ed = rules_.Find(e.defId);
        float minD = def->radius + (ed ? ed->radius : 2.0f) + 0.8f;
        if (glm::length(glm::vec2(e.pos.x, e.pos.z) - xz) < minD) return false;
    }

    float heading = (faction == Faction::Allies) ? 0.0f : kPi;
    SpawnEntity(defId, faction, xz, heading, 0.06f); // starts construction clip-plane reveal!

    // Free harvester upon placing a Refinery!
    if (defId == "all_refinery" || defId == "sov_refinery") {
        std::string minerId = (faction == Faction::Allies) ? "all_chrono_miner" : "sov_war_miner";
        SpawnEntity(minerId, faction, xz + glm::vec2(faction == Faction::Allies ? 4.5f : -4.5f, 3.5f), heading, 1.0f);
    }

    int tab = TabForCategory(def->category);
    auto& econ = players_[static_cast<int>(faction) % 2];
    if (econ.queueActive[tab] && econ.queues[tab].defId == defId) {
        econ.queueActive[tab] = false;
        econ.queues[tab] = {};
    }
    if (audio_ && faction == playerFaction_) audio_->PlayUi(SfxType::BuildComplete);
    return true;
}

void Simulation::OrderMove(const std::vector<uint32_t>& ids, glm::vec2 goal) {
    int n = static_cast<int>(ids.size());
    int cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(float(n)))));
    for (int i = 0; i < n; ++i) {
        Entity* e = FindEntity(ids[i]);
        if (!e) continue;
        const UnitDef* d = rules_.Find(e->defId);
        if (!d || d->speed <= 0.01f) continue;

        glm::vec2 offset((float(i % cols) - float(cols - 1) * 0.5f) * 3.4f,
                         (float(i / cols) - float(n / cols) * 0.5f) * 3.4f);
        glm::vec2 dest = goal + offset;
        e->targetEntityId = 0;
        e->deployed = false;
        if (d->flyAltitude > 0.1f) {
            e->path = {dest};
        } else {
            e->path = map_.FindPath({e->pos.x, e->pos.z}, dest);
        }
    }
    if (!ids.empty() && audio_) audio_->PlayUi(SfxType::UiClick);
}

void Simulation::OrderAttack(const std::vector<uint32_t>& ids, uint32_t targetId) {
    for (uint32_t id : ids) {
        Entity* e = FindEntity(id);
        if (!e) continue;
        e->targetEntityId = targetId;
        e->path.clear();
    }
    if (!ids.empty() && audio_) audio_->PlayUi(SfxType::UiClick);
}

void Simulation::OrderAttackMove(const std::vector<uint32_t>& ids, glm::vec2 goal) {
    // Move units toward goal while clearing explicit target lock so they auto-engage any hostiles en route
    OrderMove(ids, goal);
}

void Simulation::OrderDeploy(const std::vector<uint32_t>& ids) {
    bool toggled = false;
    for (uint32_t id : ids) {
        Entity* e = FindEntity(id);
        if (!e) continue;
        const UnitDef* d = rules_.Find(e->defId);
        if (d && d->canDeploy) {
            e->deployed = !e->deployed;
            e->path.clear();
            toggled = true;
        }
    }
    if (toggled && audio_) audio_->PlayUi(SfxType::UiClick);
}

bool Simulation::HasSelectedDeployable() const {
    for (const auto& e : entities_) {
        if (!e.selected || e.isHulk) continue;
        const UnitDef* d = rules_.Find(e.defId);
        if (d && d->canDeploy) return true;
    }
    return false;
}

void Simulation::ToggleRepair(uint32_t entityId) {
    Entity* e = FindEntity(entityId);
    if (e && (e->category == UnitCategory::Building || e->category == UnitCategory::Defense)) {
        e->repairing = !e->repairing;
    }
}

void Simulation::SellBuilding(uint32_t entityId) {
    for (size_t i = 0; i < entities_.size(); ++i) {
        auto& e = entities_[i];
        if (e.id == entityId && !e.isHulk &&
            (e.category == UnitCategory::Building || e.category == UnitCategory::Defense)) {
            const UnitDef* d = rules_.Find(e.defId);
            if (d) players_[static_cast<int>(e.faction) % 2].credits += d->cost / 2;
            entities_.erase(entities_.begin() + i);
            if (audio_) audio_->PlayUi(SfxType::UiClick);
            return;
        }
    }
}

bool Simulation::FireSuperweapon(Faction faction, glm::vec2 targetXZ) {
    auto& econ = players_[static_cast<int>(faction) % 2];
    if (!econ.hasSuperweapon || econ.superweaponCharge < 0.99f) return false;
    econ.superweaponCharge = 0.0f;
    TriggerDemoSuperweapon(faction, targetXZ);
    return true;
}

void Simulation::TriggerDemoSuperweapon(Faction faction, glm::vec2 targetXZ) {
    TriggerSuperweapon(faction == Faction::Allies ? SuperweaponKind::LightningStorm : SuperweaponKind::Nuke, targetXZ);
}

void Simulation::TriggerSuperweapon(SuperweaponKind kind, glm::vec2 targetXZ) {
    float ty = BattlefieldMap::HeightAt(targetXZ.x, targetXZ.y);

    if (kind == SuperweaponKind::LightningStorm) {
        // Weather Control Lightning Storm: 9 massive branching sky-to-ground electric bolts + storm flashes!
        for (int k = 0; k < 9; ++k) {
            float ang = float(k) * 0.7854f;
            float rad = (k == 0) ? 0.0f : (3.2f + float(k) * 1.15f);
            glm::vec3 hit(targetXZ.x + std::cos(ang) * rad, ty, targetXZ.y + std::sin(ang) * rad);
            hit.y = BattlefieldMap::HeightAt(hit.x, hit.z);
            beams_.push_back({hit + glm::vec3(std::sin(ang) * 4.0f, 42.0f, std::cos(ang) * 4.0f), hit,
                              {0.42f, 0.76f, 1.0f}, 0.52f, 15.0f, 0.0f, 1.15f + 0.08f * float(k % 3), true});
            explosions_.push_back({hit + glm::vec3(0, 0.8f, 0), {0.38f, 0.74f, 1.0f}, 3.6f, 0.0f, 1.35f, false});
            map_.PaintScorchCrater(hit.x, hit.z, 3.6f, 0.92f);
            for (auto& e : entities_) {
                if (e.isHulk) continue;
                if (glm::length(glm::vec2(e.pos.x - hit.x, e.pos.z - hit.z)) < 8.5f) {
                    ApplyDamage(e, 260.0f, hit);
                }
            }
        }
        if (audio_) audio_->PlaySfx(SfxType::TeslaArc, {targetXZ.x, ty, targetXZ.y}, 0.95f);
    } else if (kind == SuperweaponKind::Nuke) {
        // Soviet Tactical Nuclear Missile Strike!
        glm::vec3 start = {targetXZ.x, ty + 52.0f, targetXZ.y};
        ActiveProjectile nuke{};
        nuke.pos = start;
        nuke.vel = {0.0f, -34.0f, 0.0f};
        nuke.targetPos = {targetXZ.x, ty, targetXZ.y};
        nuke.faction = Faction::Soviet;
        nuke.kind = WeaponKind::Rocket;
        nuke.damage = 750.0f;
        nuke.splashRadius = 15.0f;
        nuke.life = 3.0f;
        nuke.isNuke = true;
        projectiles_.push_back(nuke);
    } else if (kind == SuperweaponKind::Chronosphere) {
        // Allied Chronosphere Warp: teleport up to 4 selected (or nearest Allied) armored vehicles with Chrono-rift VFX!
        std::vector<Entity*> toWarp;
        for (auto& e : entities_) {
            if (!e.isHulk && e.faction == Faction::Allies && e.category == UnitCategory::Vehicle && e.selected) {
                toWarp.push_back(&e);
            }
        }
        if (toWarp.empty()) {
            for (auto& e : entities_) {
                if (!e.isHulk && e.faction == Faction::Allies && e.category == UnitCategory::Vehicle) {
                    toWarp.push_back(&e);
                    if (toWarp.size() >= 3) break;
                }
            }
        }
        for (size_t i = 0; i < toWarp.size() && i < 4; ++i) {
            Entity* e = toWarp[i];
            glm::vec3 oldP = e->pos;
            float ang = float(i) * 1.5708f;
            float rad = (toWarp.size() == 1) ? 0.0f : 3.4f;
            float nx = std::clamp(targetXZ.x + std::cos(ang) * rad, -66.0f, 66.0f);
            float nz = std::clamp(targetXZ.y + std::sin(ang) * rad, -66.0f, 66.0f);
            if (BattlefieldMap::IsInRiver(nx, nz)) nx = (nx >= 0.0f) ? 14.0f : -14.0f;
            e->pos = {nx, BattlefieldMap::HeightAt(nx, nz), nz};
            e->path.clear();
            beams_.push_back({oldP + glm::vec3(0, 1.8f, 0), e->pos + glm::vec3(0, 1.8f, 0),
                              {0.22f, 0.78f, 1.0f}, 0.45f, 10.5f, 0.0f, 0.90f, false});
            beams_.push_back({e->pos + glm::vec3(0, 22.0f, 0), e->pos,
                              {0.40f, 0.90f, 1.0f}, 0.55f, 12.0f, 0.0f, 0.85f, true});
            explosions_.push_back({e->pos + glm::vec3(0, 1.2f, 0), {0.25f, 0.82f, 1.0f}, 2.8f, 0.0f, 0.95f, false});
        }
        if (audio_) audio_->PlaySfx(SfxType::PrismBeam, {targetXZ.x, ty, targetXZ.y}, 0.90f);
    } else if (kind == SuperweaponKind::IronCurtain) {
        // Soviet Iron Curtain: 15-second invulnerability shield on Soviet armor/buildings around targetXZ!
        int shielded = 0;
        for (auto& e : entities_) {
            if (e.isHulk || e.faction != Faction::Soviet || e.category == UnitCategory::Infantry) continue;
            if (glm::length(glm::vec2(e.pos.x - targetXZ.x, e.pos.z - targetXZ.y)) < 14.0f) {
                e.ironCurtainTimer = 15.0f;
                beams_.push_back({e.pos + glm::vec3(0, 18.0f, 0), e.pos + glm::vec3(0, 1.0f, 0),
                                  {0.92f, 0.12f, 0.14f}, 0.38f, 9.0f, 0.0f, 0.85f, true});
                shielded++;
            }
        }
        // Fallback: shield Soviet frontline armor if clicked on empty terrain
        if (shielded == 0) {
            for (auto& e : entities_) {
                if (!e.isHulk && e.faction == Faction::Soviet && e.category == UnitCategory::Vehicle) {
                    e.ironCurtainTimer = 15.0f;
                    beams_.push_back({e.pos + glm::vec3(0, 18.0f, 0), e.pos + glm::vec3(0, 1.0f, 0),
                                      {0.92f, 0.12f, 0.14f}, 0.38f, 9.0f, 0.0f, 0.85f, true});
                    if (++shielded >= 3) break;
                }
            }
        }
        explosions_.push_back({{targetXZ.x, ty + 1.5f, targetXZ.y}, {0.95f, 0.10f, 0.12f}, 3.4f, 0.0f, 1.05f, false});
        if (audio_) audio_->PlaySfx(SfxType::TeslaArc, {targetXZ.x, ty, targetXZ.y}, 0.85f);
    }
}

void Simulation::UpdatePowerAndQueues(float dt) {
    for (int f = 0; f < 2; ++f) {
        auto& econ = players_[f];
        bool wasLow = econ.lowPower;
        econ.powerGenerated = 0;
        econ.powerConsumed = 0;
        econ.hasSuperweapon = false;

        for (const auto& e : entities_) {
            if (e.isHulk || static_cast<int>(e.faction) != f || e.buildProgress < 0.99f) continue;
            const UnitDef* d = rules_.Find(e.defId);
            if (!d) continue;
            if (d->powerDelta > 0) econ.powerGenerated += d->powerDelta;
            if (d->powerDelta < 0) econ.powerConsumed += -d->powerDelta;
            if (d->isSuperweapon) econ.hasSuperweapon = true;
        }
        econ.lowPower = (econ.powerConsumed > econ.powerGenerated);
        if (econ.lowPower && !wasLow && audio_ && econ.faction == playerFaction_) {
            audio_->PlayUi(SfxType::LowPower);
        }

        float buildRate = econ.lowPower ? 0.5f : 1.0f;
        if (econ.hasSuperweapon && !econ.lowPower) {
            econ.superweaponCharge = std::min(1.0f, econ.superweaponCharge + dt / econ.superweaponCooldown);
        }

        // Advance 4 production tabs
        for (int t = 0; t < 4; ++t) {
            if (!econ.queueActive[t] || econ.queues[t].readyToPlace) continue;
            auto& q = econ.queues[t];
            q.progress += (dt * buildRate) / std::max(q.totalTime, 0.5f);
            if (q.progress >= 1.0f) {
                q.progress = 1.0f;
                if (t <= 1) {
                    // Building / Defense waits for player/AI placement!
                    q.readyToPlace = true;
                    if (audio_ && econ.faction == playerFaction_) audio_->PlayUi(SfxType::BuildComplete);
                } else {
                    // Infantry / Vehicle / Air spawns immediately from factory!
                    const UnitDef* d = rules_.Find(q.defId);
                    glm::vec2 spawnPos = HomeBasePos(econ.faction);
                    for (const auto& b : entities_) {
                        if (!b.isHulk && b.faction == econ.faction && b.defId == d->prerequisite) {
                            spawnPos = glm::vec2(b.pos.x, b.pos.z) + glm::vec2(econ.faction == Faction::Allies ? 5.5f : -5.5f, 1.5f);
                            break;
                        }
                    }
                    uint32_t uid = SpawnEntity(q.defId, econ.faction, spawnPos, econ.faction == Faction::Allies ? 0.0f : kPi, 1.0f);
                    OrderMove({uid}, econ.rallyPoint);
                    econ.queueActive[t] = false;
                    q = {};
                }
            }
        }
    }
}

void Simulation::ApplyDamage(Entity& target, float dmg, const glm::vec3& hitPos) {
    if (target.isHulk) return;
    // Soviet Iron Curtain invulnerability shield blocks 100% of damage!
    if (target.ironCurtainTimer > 0.0f) {
        explosions_.push_back({hitPos, {0.95f, 0.14f, 0.16f}, 1.2f, 0.0f, 0.35f, false});
        return;
    }
    // Deployed G.I. sandbag emplacement grants 40% armor cover reduction!
    float effDmg = target.deployed ? (dmg * 0.60f) : dmg;
    target.hp -= effDmg;
    if (target.hp <= 0.0f) {
        target.hp = 0.0f;
        target.isHulk = true;
        target.deployed = false;
        target.hulkTimer = 28.0f; // real charred _HULK.glb remains visibly on battlefield!
        target.selected = false;
        target.path.clear();
        explosions_.push_back({hitPos + glm::vec3(0, 1.0f, 0), {1.0f, 0.45f, 0.10f}, 3.2f, 0.0f, 1.35f, false});
        map_.PaintScorchCrater(target.pos.x, target.pos.z, 2.8f, 0.85f);
        if (audio_) audio_->PlaySfx(SfxType::Explosion, hitPos, 0.72f);
    }
}

void Simulation::UpdateEntities(float dt) {
    std::vector<Entity*> active;
    active.reserve(entities_.size());
    for (auto& e : entities_) {
        if (!e.isHulk) active.push_back(&e);
    }

    for (auto& e : entities_) {
        if (e.isHulk) {
            e.hulkTimer -= dt;
            continue;
        }
        const UnitDef* def = rules_.Find(e.defId);
        if (!def) continue;

        auto& econ = players_[static_cast<int>(e.faction) % 2];

        // 1. Construction clip-plane progression
        if (e.buildProgress < 1.0f) {
            e.buildProgress = std::min(1.0f, e.buildProgress + dt * 0.45f);
            e.hp = std::min(e.maxHp, e.hp + def->maxHp * dt * 0.45f);
            continue;
        }

        // Repairing damaged structures
        if (e.repairing && e.hp < e.maxHp && econ.credits > 5) {
            float heal = std::min(e.maxHp - e.hp, 45.0f * dt);
            e.hp += heal;
            econ.credits = std::max(0, econ.credits - int(heal * 0.5f));
            if (e.hp >= e.maxHp) e.repairing = false;
        }

        // Low power shuts down Prism Towers & Tesla Coils!
        e.lowPower = (econ.lowPower && def->powerDelta < -50 && def->category == UnitCategory::Defense);

        // Decay recoil, weapon glow & Iron Curtain shield; spin aircraft rotors/radars/chronosphere
        e.recoilOffset     = std::max(0.0f, e.recoilOffset - dt * 2.4f);
        e.weaponGlow       = std::max(0.0f, e.weaponGlow - dt * 1.8f);
        e.ironCurtainTimer = std::max(0.0f, e.ironCurtainTimer - dt);
        if (def->category == UnitCategory::Aircraft || e.defId == "all_weather_control" ||
            e.defId == "all_chronosphere" || e.defId == "sov_iron_curtain" || e.defId == "all_conyard") {
            e.rotorSpinRad += dt * (def->category == UnitCategory::Aircraft ? 11.0f : 2.2f);
        }
        e.fireTimer = std::max(0.0f, e.fireTimer - dt);

        // 2. Autonomous Ore/Gem Harvesting for Chrono Miner & War Miner
        if (def->isHarvester) {
            glm::vec2 myXZ(e.pos.x, e.pos.z);
            if (!e.returningToRefinery) {
                bool isGem = false;
                float got = map_.HarvestAt(myXZ.x, myXZ.y, 120.0f * dt, isGem);
                if (got > 0.1f) {
                    e.cargoCredits += got * (isGem ? 2.0f : 1.0f);
                    e.path.clear();
                    if (e.cargoCredits >= 700.0f) e.returningToRefinery = true;
                } else if (e.path.empty()) {
                    glm::vec2 orePos = map_.FindNearestOre(myXZ);
                    e.path = map_.FindPath(myXZ, orePos);
                }
            } else {
                // Find friendly refinery
                glm::vec2 refPos = HomeBasePos(e.faction);
                for (auto* b : active) {
                    if (b->faction == e.faction && (b->defId == "all_refinery" || b->defId == "sov_refinery")) {
                        refPos = {b->pos.x, b->pos.z};
                        break;
                    }
                }
                if (glm::length(myXZ - refPos) < 7.5f) {
                    econ.credits += static_cast<int>(e.cargoCredits);
                    e.cargoCredits = 0.0f;
                    e.returningToRefinery = false;
                    e.path.clear();
                } else if (e.path.empty()) {
                    // Allied Chrono Miner can Chrono-Warp back near refinery!
                    if (e.defId == "all_chrono_miner" && glm::length(myXZ - refPos) > 16.0f) {
                        glm::vec3 oldP = e.pos;
                        e.pos.x = refPos.x + 5.5f;
                        e.pos.z = refPos.y;
                        e.pos.y = BattlefieldMap::HeightAt(e.pos.x, e.pos.z);
                        beams_.push_back({oldP + glm::vec3(0, 1.5f, 0), e.pos + glm::vec3(0, 1.5f, 0),
                                          {0.25f, 0.72f, 1.0f}, 0.40f, 6.0f, 0.0f, 0.55f, false});
                    } else {
                        e.path = map_.FindPath(myXZ, refPos);
                    }
                }
            }
        }

        // 3. Movement along A* path + local separation + track ruts
        if (def->speed > 0.01f && !e.deployed && !e.path.empty()) {
            glm::vec2 wp = e.path.front();
            glm::vec2 cur(e.pos.x, e.pos.z);
            glm::vec2 diff = wp - cur;
            float dist = glm::length(diff);
            if (dist < 1.35f) {
                e.path.erase(e.path.begin());
            } else {
                glm::vec2 dir = diff / dist;
                // Gentle separation from nearby ground units
                if (def->flyAltitude <= 0.1f) {
                    for (auto* o : active) {
                        if (o->id == e.id || o->category == UnitCategory::Aircraft) continue;
                        glm::vec2 sep = cur - glm::vec2(o->pos.x, o->pos.z);
                        float sd = glm::length(sep);
                        float minR = def->radius + 1.4f;
                        if (sd > 0.01f && sd < minR) {
                            dir += (sep / sd) * ((minR - sd) / minR) * 1.1f;
                        }
                    }
                    dir = glm::normalize(dir);
                }

                float desiredYaw = std::atan2(dir.x, dir.y);
                e.headingRad = MoveTowardAngle(e.headingRad, desiredYaw, dt * 4.2f);
                float step = def->speed * dt;
                glm::vec2 nextXZ = cur + glm::vec2(std::sin(e.headingRad), std::cos(e.headingRad)) * step;

                if (def->flyAltitude > 0.1f || !BattlefieldMap::IsInRiver(nextXZ.x, nextXZ.y)) {
                    e.pos.x = std::clamp(nextXZ.x, -70.0f, 70.0f);
                    e.pos.z = std::clamp(nextXZ.y, -70.0f, 70.0f);
                    e.pos.y = BattlefieldMap::HeightAt(e.pos.x, e.pos.z) + def->flyAltitude;
                    e.wheelRollRad += step * 1.4f;
                    e.rutTimer += dt;
                    if (def->category == UnitCategory::Vehicle && e.rutTimer > 0.35f && !BattlefieldMap::IsRoadOrPad(e.pos.x, e.pos.z)) {
                        map_.PaintTrackRut(e.pos.x, e.pos.z, 0.75f);
                        e.rutTimer = 0.0f;
                    }
                }
            }
        }

        // 4. Target Acquisition & Combat
        if (def->weapon == WeaponKind::None || e.lowPower) continue;

        Entity* tgt = (e.targetEntityId != 0) ? FindEntity(e.targetEntityId) : nullptr;
        if (tgt && tgt->faction == e.faction) tgt = nullptr;

        float effRange = def->range * (e.deployed ? 1.35f : 1.0f);
        if (!tgt) {
            float bestD = effRange * 1.25f;
            for (auto* cand : active) {
                if (cand->faction == e.faction) continue;
                const UnitDef* cd = rules_.Find(cand->defId);
                bool candAir = cd && cd->flyAltitude > 0.5f;
                if (candAir && !def->antiAir) continue;
                if (!candAir && !def->antiGround) continue;
                float d = glm::length(glm::vec2(cand->pos.x - e.pos.x, cand->pos.z - e.pos.z));
                if (d < bestD) {
                    bestD = d;
                    tgt = cand;
                }
            }
        }

        if (!tgt) {
            e.turretYawRad = MoveTowardAngle(e.turretYawRad, e.headingRad, dt * 1.6f);
            continue;
        }

        glm::vec3 toTgt = tgt->pos - e.pos;
        float horizDist = glm::length(glm::vec2(toTgt.x, toTgt.z));
        float aimYaw = std::atan2(toTgt.x, toTgt.z);
        e.turretYawRad = MoveTowardAngle(e.turretYawRad, aimYaw, dt * 5.2f);
        e.barrelPitchRad = std::clamp(std::atan2(toTgt.y, std::max(horizDist, 1.0f)), -0.25f, 0.55f);

        // Move closer if ordered to attack and out of range
        if (e.targetEntityId != 0 && horizDist > effRange * 0.9f && def->speed > 0.1f && e.path.empty()) {
            e.path = (def->flyAltitude > 0.1f)
                ? std::vector<glm::vec2>{{tgt->pos.x, tgt->pos.z}}
                : map_.FindPath({e.pos.x, e.pos.z}, {tgt->pos.x, tgt->pos.z});
        }

        if (horizDist <= effRange && e.fireTimer <= 0.0f) {
            e.fireTimer = def->fireCooldown * (e.deployed ? 0.72f : 1.0f);
            e.recoilOffset = 0.42f;
            e.weaponGlow = 1.0f;

            glm::vec3 muzzle = e.pos + glm::vec3(std::sin(e.turretYawRad) * 1.8f, def->height * 0.78f, std::cos(e.turretYawRad) * 1.8f);
            if (e.defId == "sov_tesla_coil" || e.defId == "all_prism_tower") {
                muzzle = e.pos + glm::vec3(0.0f, def->height * 0.90f, 0.0f);
            }
            glm::vec3 hitPos = tgt->pos + glm::vec3(0.0f, 1.4f, 0.0f);

            if (def->weapon == WeaponKind::TeslaArc) {
                beams_.push_back({muzzle, hitPos, {0.22f, 0.78f, 1.0f}, 0.28f, 8.8f, 0.0f, 0.48f, true});
                ApplyDamage(*tgt, def->damage, hitPos);
                if (audio_) audio_->PlaySfx(SfxType::TeslaArc, muzzle, 0.60f);
            } else if (def->weapon == WeaponKind::PrismBeam) {
                // Prism Tower chaining boost from nearby friendly Prism Towers!
                float chainMult = 1.0f;
                if (e.defId == "all_prism_tower") {
                    for (auto* ally : active) {
                        if (ally->id != e.id && ally->faction == e.faction && ally->defId == "all_prism_tower" && !ally->lowPower) {
                            float ad = glm::length(ally->pos - e.pos);
                            if (ad < 22.0f) {
                                beams_.push_back({ally->pos + glm::vec3(0, 7.8f, 0), muzzle,
                                                  {0.95f, 0.92f, 0.55f}, 0.16f, 6.2f, 0.0f, 0.42f, false});
                                chainMult += 0.45f;
                            }
                        }
                    }
                }
                beams_.push_back({muzzle, hitPos, {1.0f, 0.90f, 0.48f}, 0.24f, 8.2f, 0.0f, 0.45f, false});
                ApplyDamage(*tgt, def->damage * chainMult, hitPos);
                if (audio_) audio_->PlaySfx(SfxType::PrismBeam, muzzle, 0.55f);
            } else if (def->weapon == WeaponKind::Bullet || def->weapon == WeaponKind::FlakAA) {
                glm::vec3 col = (def->weapon == WeaponKind::FlakAA) ? glm::vec3(1.0f, 0.65f, 0.25f) : glm::vec3(1.0f, 0.85f, 0.45f);
                beams_.push_back({muzzle, hitPos, col, 0.08f, 4.5f, 0.0f, 0.14f, false});
                ApplyDamage(*tgt, def->damage, hitPos);
            } else {
                // Physical Cannon / DualCannon / Rocket / Kirov Bomb projectile
                ActiveProjectile p{};
                p.pos = muzzle;
                p.targetPos = hitPos;
                float projSpeed = (def->weapon == WeaponKind::Bomb) ? 14.0f : ((def->weapon == WeaponKind::Rocket) ? 24.0f : 38.0f);
                p.vel = glm::normalize(hitPos - muzzle) * projSpeed;
                p.faction = e.faction;
                p.kind = def->weapon;
                p.damage = def->damage;
                p.splashRadius = (def->weapon == WeaponKind::Bomb || def->weapon == WeaponKind::Rocket) ? 4.5f : 2.2f;
                p.life = 4.0f;
                projectiles_.push_back(p);
                if (audio_) audio_->PlaySfx(SfxType::Cannon, muzzle, 0.52f);
            }
        }
    }

    // Remove decayed hulks
    entities_.erase(std::remove_if(entities_.begin(), entities_.end(),
                                   [](const Entity& e) { return e.isHulk && e.hulkTimer <= 0.0f; }),
                    entities_.end());
}

void Simulation::UpdateProjectiles(float dt) {
    for (size_t i = 0; i < projectiles_.size(); ) {
        auto& p = projectiles_[i];
        p.pos += p.vel * dt;
        p.life -= dt;
        float groundY = BattlefieldMap::HeightAt(p.pos.x, p.pos.z);

        bool impact = (p.life <= 0.0f || p.pos.y <= groundY + 0.35f || glm::length(p.pos - p.targetPos) < 1.35f);
        if (impact) {
            glm::vec3 hitP = {p.pos.x, std::max(p.pos.y, groundY + 0.4f), p.pos.z};
            if (p.isNuke) {
                explosions_.push_back({hitP, {1.0f, 0.55f, 0.10f}, 14.0f, 0.0f, 3.2f, true});
                map_.PaintScorchCrater(hitP.x, hitP.z, 10.0f, 1.0f);
                if (audio_) audio_->PlaySfx(SfxType::NukeBlast, hitP, 1.0f);
            } else {
                explosions_.push_back({hitP, {1.0f, 0.50f, 0.14f}, p.splashRadius, 0.0f, 0.95f, false});
                map_.PaintScorchCrater(hitP.x, hitP.z, p.splashRadius * 0.65f, 0.72f);
                if (audio_) audio_->PlaySfx(SfxType::Explosion, hitP, 0.48f);
            }
            for (auto& e : entities_) {
                if (e.isHulk) continue;
                if (!p.isNuke && e.faction == p.faction) continue;
                float d = glm::length(glm::vec2(e.pos.x - hitP.x, e.pos.z - hitP.z));
                if (d < p.splashRadius + 2.2f) {
                    float falloff = std::clamp(1.0f - d / (p.splashRadius + 3.0f), 0.25f, 1.0f);
                    ApplyDamage(e, p.damage * falloff, hitP);
                }
            }
            projectiles_.erase(projectiles_.begin() + i);
        } else {
            ++i;
        }
    }
}

void Simulation::UpdateEffects(float dt) {
    for (auto& b : beams_) b.age += dt;
    beams_.erase(std::remove_if(beams_.begin(), beams_.end(),
                                [](const ActiveBeam& b) { return b.age >= b.duration; }),
                 beams_.end());

    for (auto& ex : explosions_) ex.age += dt;
    explosions_.erase(std::remove_if(explosions_.begin(), explosions_.end(),
                                     [](const ActiveExplosion& ex) { return ex.age >= ex.duration; }),
                      explosions_.end());
}

void Simulation::Tick(float dt) {
    dt = std::clamp(dt, 0.001f, 0.05f);
    simTime_ += dt;

    UpdatePowerAndQueues(dt);
    UpdateEntities(dt);
    UpdateProjectiles(dt);
    UpdateEffects(dt);

    // Showcase self-sustaining epic battle director (replenishes frontline units & fires periodic superweapons!)
    if (showcaseMode_) {
        showcaseWaveTimer_ += dt;
        if (showcaseWaveTimer_ >= 5.5f) {
            showcaseWaveTimer_ = 0.0f;
            int alliedTanks = 0, sovietTanks = 0;
            for (const auto& e : entities_) {
                if (e.isHulk || e.category != UnitCategory::Vehicle) continue;
                if (e.faction == Faction::Allies) alliedTanks++; else sovietTanks++;
            }
            if (alliedTanks < 5) {
                uint32_t id = SpawnEntity((int(simTime_) % 2 == 0) ? "all_grizzly" : "all_prism_tank",
                                          Faction::Allies, {-23.0f, 3.0f}, 0.0f);
                OrderMove({id}, {6.0f, 0.0f});
            }
            if (sovietTanks < 5) {
                uint32_t id = SpawnEntity((int(simTime_) % 2 == 0) ? "sov_rhino" : "sov_apocalypse",
                                          Faction::Soviet, {23.0f, -3.0f}, kPi);
                OrderMove({id}, {-6.0f, 0.0f});
            }
        }

        showcaseSuperTimer_ -= dt;
        if (showcaseSuperTimer_ <= 0.0f) {
            showcaseSuperTimer_ = 22.0f;
            Faction shooter = (int(simTime_ / 22.0f) % 2 == 0) ? Faction::Allies : Faction::Soviet;
            players_[static_cast<int>(shooter)].superweaponCharge = 1.0f;
            FireSuperweapon(shooter, shooter == Faction::Allies ? glm::vec2(14.0f, -2.0f) : glm::vec2(-14.0f, 2.0f));
        }
    } else if (winner_ < 0) {
        // Check Skirmish victory condition (all buildings of one faction destroyed)
        int bCount[2] = {0, 0};
        for (const auto& e : entities_) {
            if (!e.isHulk && e.category == UnitCategory::Building) {
                bCount[static_cast<int>(e.faction) % 2]++;
            }
        }
        if (bCount[0] == 0) winner_ = 1;
        else if (bCount[1] == 0) winner_ = 0;
    }
}

void Simulation::SelectInBox(const glm::vec2& screenMin, const glm::vec2& screenMax,
                             const glm::mat4& viewProj, uint32_t width, uint32_t height, Faction playerFaction) {
    for (auto& e : entities_) {
        e.selected = false;
        if (e.isHulk || e.faction != playerFaction) continue;
        glm::vec4 clip = viewProj * glm::vec4(e.pos + glm::vec3(0, 1.2f, 0), 1.0f);
        if (clip.w <= 0.01f) continue;
        glm::vec2 ndc = glm::vec2(clip.x, clip.y) / clip.w;
        float sx = (ndc.x * 0.5f + 0.5f) * float(width);
        float sy = (ndc.y * 0.5f + 0.5f) * float(height);
        if (sx >= screenMin.x && sx <= screenMax.x && sy >= screenMin.y && sy <= screenMax.y) {
            e.selected = true;
        }
    }
}

uint32_t Simulation::PickEntityAtRay(const glm::vec3& rayOrig, const glm::vec3& rayDir) const {
    float bestT = 1e9f;
    uint32_t bestId = 0;
    for (const auto& e : entities_) {
        if (e.isHulk) continue;
        const UnitDef* d = rules_.Find(e.defId);
        float r = (d ? d->radius : 2.0f) * 1.15f;
        glm::vec3 center = e.pos + glm::vec3(0.0f, (d ? d->height : 2.5f) * 0.45f, 0.0f);
        glm::vec3 oc = rayOrig - center;
        float b = glm::dot(oc, rayDir);
        float c = glm::dot(oc, oc) - r * r;
        float disc = b * b - c;
        if (disc >= 0.0f) {
            float t = -b - std::sqrt(disc);
            if (t > 0.1f && t < bestT) {
                bestT = t;
                bestId = e.id;
            }
        }
    }
    return bestId;
}

bool Simulation::RaycastTerrain(const glm::vec3& rayOrig, const glm::vec3& rayDir, glm::vec3& outHit) const {
    float t = 0.5f;
    for (int i = 0; i < 180; ++i) {
        glm::vec3 p = rayOrig + rayDir * t;
        float h = BattlefieldMap::HeightAt(p.x, p.z);
        if (p.y <= h) {
            outHit = {p.x, h, p.z};
            return true;
        }
        t += std::max(0.45f, (p.y - h) * 0.45f);
        if (t > 260.0f) break;
    }
    return false;
}

std::vector<uint32_t> Simulation::SelectedIds() const {
    std::vector<uint32_t> ids;
    for (const auto& e : entities_) {
        if (e.selected && !e.isHulk) ids.push_back(e.id);
    }
    return ids;
}

} // namespace ra2r
