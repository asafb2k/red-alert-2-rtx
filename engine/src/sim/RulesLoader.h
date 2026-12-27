#pragma once

#include "core/Types.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace ra2r {

enum class UnitCategory {
    Building,
    Defense,
    Infantry,
    Vehicle,
    Aircraft,
    Naval
};

enum class WeaponKind {
    None,
    Bullet,
    Cannon,
    DualCannon,
    PrismBeam,
    TeslaArc,
    Rocket,
    FlakAA,
    Bomb,
    Parasite,
    Demolition,
    DreadMissile,
    Torpedo
};

struct UnitDef {
    std::string id;          // canonical manifest id (e.g. "sov_rhino", "sov_tesla_coil")
    std::string ra2Id;       // original RA2 internal id (e.g. "HTNK", "TESLA", "MTNK")
    std::string displayName; // e.g. "Rhino Heavy Tank"
    Faction faction = Faction::Allies;
    UnitCategory category = UnitCategory::Vehicle;

    int cost = 900;
    float buildTimeSec = 5.0f;
    float maxHp = 400.0f;
    float speed = 6.5f;       // m/s
    float radius = 2.0f;      // collision/footprint radius
    float height = 3.0f;      // visual height for construction clip-plane
    int powerDelta = 0;       // +200 for power plant, -50 for defenses/factories

    WeaponKind weapon = WeaponKind::Cannon;
    float damage = 45.0f;
    float range = 20.0f;
    float fireCooldown = 1.6f;
    bool antiAir = false;
    bool antiGround = true;
    bool hasTurret = true;
    bool isHarvester = false;
    bool isSuperweapon = false;
    bool canDeploy = false;
    float flyAltitude = 0.0f; // > 0 for Harrier / Kirov

    std::string prerequisite; // e.g. "all_war_factory", "sov_barracks"
    MoveDomain moveDomain = MoveDomain::Ground;
};

class RulesLoader {
public:
    static constexpr float kOreMinScale = 0.36f;
    static constexpr float kOreMaxScale = 0.56f;
    static constexpr float kGemMinScale = 0.36f;
    static constexpr float kGemMaxScale = 0.56f;

    // Canonical 5.0m/cell RA2 target metric length (or height for Infantry) for every registered element!
    static float CanonicalTargetMeters(const UnitDef& def);

    bool Load(const std::string& catalogJsonPath = "D:/RA2-Graphics/ra2_extracted/ra2_catalog.json");

    const UnitDef* Find(const std::string& id) const;
    const std::vector<UnitDef>& AllDefs() const { return defs_; }
    std::vector<const UnitDef*> DefsFor(Faction faction, UnitCategory cat) const;

private:
    std::vector<UnitDef> defs_;
    std::unordered_map<std::string, size_t> indexById_;
};

} // namespace ra2r
