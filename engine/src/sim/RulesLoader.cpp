#include "sim/RulesLoader.h"
#include "core/Log.h"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>

namespace ra2r {

bool RulesLoader::Load(const std::string& catalogJsonPath) {
    defs_.clear();
    indexById_.clear();

    // Complete authentic Red Alert 2 Allied & Soviet roster matching production/manifest.csv IDs
    defs_ = {
        // ---- ALLIED BUILDINGS ----
        {"all_conyard", "GACNST", "Allied Construction Yard", Faction::Allies, UnitCategory::Building,
         3000, 10.0f, 1500.0f, 0.0f, 6.8f, 9.2f, +100, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, true, 0.0f, ""},
        {"all_power_plant", "GAPOWR", "Power Plant", Faction::Allies, UnitCategory::Building,
         800, 4.0f, 750.0f, 0.0f, 4.6f, 9.3f, +350, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "all_conyard"},
        {"all_refinery", "GAREFN", "Ore Refinery", Faction::Allies, UnitCategory::Building,
         2000, 6.5f, 1000.0f, 0.0f, 7.2f, 10.2f, -50, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "all_power_plant"},
        {"all_barracks", "GAPILE", "Allied Barracks", Faction::Allies, UnitCategory::Building,
         500, 4.0f, 650.0f, 0.0f, 5.4f, 8.6f, -20, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "all_power_plant"},
        {"all_war_factory", "GAWEAP", "Allied War Factory", Faction::Allies, UnitCategory::Building,
         2000, 6.5f, 1100.0f, 0.0f, 8.4f, 10.7f, -50, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "all_refinery"},
        {"all_air_command", "GAAIRC", "Air Command HQ", Faction::Allies, UnitCategory::Building,
         1000, 5.5f, 900.0f, 0.0f, 7.8f, 11.8f, -50, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "all_refinery"},
        {"all_service_depot", "GADEPT", "Service Depot", Faction::Allies, UnitCategory::Building,
         800, 5.5f, 850.0f, 0.0f, 6.6f, 6.0f, -25, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "all_war_factory"},
        {"all_chronosphere", "GACSPH", "Chronosphere", Faction::Allies, UnitCategory::Building,
         2500, 10.0f, 1000.0f, 0.0f, 6.8f, 8.7f, -100, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, true, false, 0.0f, "all_war_factory"},
        {"all_weather_control", "GAWEAT", "Weather Control", Faction::Allies, UnitCategory::Building,
         5000, 12.0f, 1200.0f, 0.0f, 5.4f, 13.5f, -120, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, true, false, 0.0f, "all_war_factory"},

        // ---- ALLIED DEFENSES ----
        {"all_pillbox", "GAPILL", "Pillbox", Faction::Allies, UnitCategory::Defense,
         500, 3.5f, 450.0f, 0.0f, 2.5f, 2.0f, 0, WeaponKind::Bullet, 28.0f, 22.0f, 0.45f, false, true, true, false, false, false, 0.0f, "all_barracks"},
        {"all_patriot", "NASAM", "Patriot Missile", Faction::Allies, UnitCategory::Defense,
         1000, 4.5f, 650.0f, 0.0f, 2.5f, 5.4f, -35, WeaponKind::Rocket, 68.0f, 34.0f, 1.25f, true, true, true, false, false, false, 0.0f, "all_barracks"},
        {"all_prism_tower", "ATESLA", "Prism Tower", Faction::Allies, UnitCategory::Defense,
         1500, 5.5f, 650.0f, 0.0f, 2.6f, 7.8f, -75, WeaponKind::PrismBeam, 120.0f, 30.0f, 2.1f, false, true, false, false, false, false, 0.0f, "all_war_factory"},
        {"all_grand_cannon", "GTGCAN", "Grand Cannon", Faction::Allies, UnitCategory::Defense,
         2000, 6.5f, 950.0f, 0.0f, 4.8f, 5.4f, -100, WeaponKind::Cannon, 165.0f, 40.0f, 2.6f, false, true, true, false, false, false, 0.0f, "all_war_factory"},
        {"all_gap_generator", "GAGAP", "Gap Generator", Faction::Allies, UnitCategory::Defense,
         1000, 6.0f, 600.0f, 0.0f, 2.5f, 12.1f, -100, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "all_air_command"},

        // ---- ALLIED INFANTRY ----
        {"all_gi", "E1", "GI", Faction::Allies, UnitCategory::Infantry,
         200, 2.0f, 140.0f, 4.8f, 0.75f, 1.9f, 0, WeaponKind::Bullet, 18.0f, 16.0f, 0.55f, false, true, false, false, false, true, 0.0f, "all_barracks"},
        {"all_engineer", "E6", "Engineer", Faction::Allies, UnitCategory::Infantry,
         500, 2.5f, 100.0f, 4.2f, 0.75f, 1.9f, 0, WeaponKind::None, 0.0f, 0.0f, 1.0f, false, false, false, false, false, false, 0.0f, "all_barracks"},
        {"all_spy", "SPY", "Allied Spy", Faction::Allies, UnitCategory::Infantry,
         1000, 3.5f, 100.0f, 4.6f, 0.75f, 1.9f, 0, WeaponKind::None, 0.0f, 0.0f, 1.0f, false, false, false, false, false, false, 0.0f, "all_barracks"},

        // ---- ALLIED VEHICLES & AIR ----
        {"all_mcv", "AMCV", "Allied MCV", Faction::Allies, UnitCategory::Vehicle,
         3000, 9.0f, 1000.0f, 4.6f, 3.4f, 4.9f, 0, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, true, 0.0f, "all_war_factory"},
        {"all_chrono_miner", "CMIN", "Chrono Miner", Faction::Allies, UnitCategory::Vehicle,
         1400, 5.5f, 1000.0f, 5.8f, 2.6f, 4.6f, 0, WeaponKind::None, 0, 0, 1.0f, false, false, false, true, false, false, 0.0f, "all_war_factory"},
        {"all_grizzly", "MTNK", "Grizzly Battle Tank", Faction::Allies, UnitCategory::Vehicle,
         700, 4.0f, 380.0f, 7.6f, 2.4f, 3.9f, 0, WeaponKind::Cannon, 58.0f, 22.0f, 1.45f, false, true, true, false, false, false, 0.0f, "all_war_factory"},
        {"all_prism_tank", "SREF", "Prism Tank", Faction::Allies, UnitCategory::Vehicle,
         1200, 5.5f, 260.0f, 6.4f, 2.3f, 4.4f, 0, WeaponKind::PrismBeam, 95.0f, 28.0f, 2.2f, false, true, true, false, false, false, 0.0f, "all_war_factory"},
        {"all_mirage", "MGTK", "Mirage Tank", Faction::Allies, UnitCategory::Vehicle,
         1000, 5.0f, 300.0f, 7.2f, 2.4f, 4.4f, 0, WeaponKind::Cannon, 82.0f, 24.0f, 1.65f, false, true, true, false, false, false, 0.0f, "all_war_factory"},
        {"all_harrier", "ORCA", "Harrier Jet", Faction::Allies, UnitCategory::Aircraft,
         1200, 6.0f, 260.0f, 16.5f, 3.2f, 3.7f, 0, WeaponKind::Rocket, 85.0f, 26.0f, 1.8f, true, true, false, false, false, false, 13.5f, "all_air_command"},

        // ---- SOVIET BUILDINGS ----
        {"sov_conyard", "NACNST", "Soviet Construction Yard", Faction::Soviet, UnitCategory::Building,
         3000, 10.0f, 1600.0f, 0.0f, 6.8f, 9.5f, +100, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, true, 0.0f, ""},
        {"sov_tesla_reactor", "NAPOWR", "Tesla Reactor", Faction::Soviet, UnitCategory::Building,
         600, 4.0f, 800.0f, 0.0f, 5.4f, 6.4f, +350, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "sov_conyard"},
        {"sov_nuclear_reactor", "NANRCT", "Nuclear Reactor", Faction::Soviet, UnitCategory::Building,
         1000, 7.0f, 1000.0f, 0.0f, 9.6f, 16.5f, +2000, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "sov_war_factory"},
        {"sov_refinery", "NAREFN", "Soviet Ore Refinery", Faction::Soviet, UnitCategory::Building,
         2000, 6.5f, 1050.0f, 0.0f, 7.2f, 8.8f, -50, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "sov_tesla_reactor"},
        {"sov_barracks", "NAHAND", "Soviet Barracks", Faction::Soviet, UnitCategory::Building,
         500, 4.0f, 650.0f, 0.0f, 5.2f, 12.0f, -20, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "sov_tesla_reactor"},
        {"sov_war_factory", "NAWEAP", "Soviet War Factory", Faction::Soviet, UnitCategory::Building,
         2000, 6.5f, 1150.0f, 0.0f, 8.4f, 12.2f, -50, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "sov_refinery"},
        {"sov_service_depot", "NADEPT", "Soviet Service Depot", Faction::Soviet, UnitCategory::Building,
         800, 5.0f, 950.0f, 0.0f, 7.6f, 12.4f, -25, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "sov_war_factory"},
        {"sov_cloning_vats", "NACLON", "Cloning Vats", Faction::Soviet, UnitCategory::Building,
         2500, 8.0f, 1000.0f, 0.0f, 5.0f, 12.5f, -200, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, false, 0.0f, "sov_barracks"},
        {"sov_iron_curtain", "NAIRON", "Iron Curtain", Faction::Soviet, UnitCategory::Building,
         2500, 10.0f, 1100.0f, 0.0f, 5.6f, 10.8f, -100, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, true, false, 0.0f, "sov_war_factory"},
        {"sov_nuke_silo", "NAMISL", "Nuclear Silo", Faction::Soviet, UnitCategory::Building,
         5000, 12.0f, 1300.0f, 0.0f, 5.4f, 17.4f, -120, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, true, false, 0.0f, "sov_war_factory"},

        // ---- SOVIET DEFENSES ----
        {"sov_sentry_gun", "NALASR", "Sentry Gun", Faction::Soviet, UnitCategory::Defense,
         500, 3.5f, 450.0f, 0.0f, 2.5f, 3.1f, 0, WeaponKind::Bullet, 32.0f, 22.0f, 0.36f, false, true, true, false, false, false, 0.0f, "sov_barracks"},
        {"sov_flak_cannon", "NAFLAK", "Flak Cannon", Faction::Soviet, UnitCategory::Defense,
         1000, 4.5f, 450.0f, 0.0f, 2.5f, 4.8f, -35, WeaponKind::FlakAA, 48.0f, 34.0f, 0.58f, true, false, true, false, false, false, 0.0f, "sov_barracks"},
        {"sov_tesla_coil", "TESLA", "Tesla Coil", Faction::Soviet, UnitCategory::Defense,
         1500, 5.5f, 700.0f, 0.0f, 2.5f, 9.9f, -75, WeaponKind::TeslaArc, 135.0f, 28.0f, 2.0f, false, true, false, false, false, false, 0.0f, "sov_war_factory"},

        // ---- SOVIET INFANTRY ----
        {"sov_conscript", "E2", "Conscript", Faction::Soviet, UnitCategory::Infantry,
         100, 1.6f, 125.0f, 5.0f, 0.75f, 1.9f, 0, WeaponKind::Bullet, 15.0f, 15.0f, 0.50f, false, true, false, false, false, false, 0.0f, "sov_barracks"},
        {"sov_engineer", "ENGINEER", "Engineer", Faction::Soviet, UnitCategory::Infantry,
         500, 2.5f, 100.0f, 4.2f, 0.75f, 1.9f, 0, WeaponKind::None, 0.0f, 0.0f, 1.0f, false, false, false, false, false, false, 0.0f, "sov_barracks"},
        {"sov_tesla_trooper", "SHK", "Tesla Trooper", Faction::Soviet, UnitCategory::Infantry,
         500, 3.2f, 130.0f, 3.6f, 0.85f, 2.0f, 0, WeaponKind::TeslaArc, 42.0f, 16.0f, 1.35f, false, true, false, false, false, false, 0.0f, "sov_barracks"},

        // ---- SOVIET VEHICLES & AIR ----
        {"sov_mcv", "SMCV", "Soviet MCV", Faction::Soviet, UnitCategory::Vehicle,
         3000, 9.0f, 1000.0f, 4.8f, 3.4f, 4.9f, 0, WeaponKind::None, 0, 0, 1.0f, false, false, false, false, false, true, 0.0f, "sov_war_factory"},
        {"sov_war_miner", "HARV", "War Miner", Faction::Soviet, UnitCategory::Vehicle,
         1400, 5.5f, 1150.0f, 5.2f, 2.8f, 4.1f, 0, WeaponKind::Bullet, 18.0f, 14.0f, 0.7f, false, true, true, true, false, false, 0.0f, "sov_war_factory"},
        {"sov_terror_drone", "DRON", "Terror Drone", Faction::Soviet, UnitCategory::Vehicle,
         500, 3.2f, 120.0f, 11.5f, 1.45f, 2.15f, 0, WeaponKind::Parasite, 110.0f, 7.5f, 0.65f, false, true, false, false, false, false, 0.0f, "sov_war_factory"},
        {"sov_demo_truck", "DTRUCK", "Demolition Truck", Faction::Soviet, UnitCategory::Vehicle,
         1500, 6.5f, 180.0f, 7.4f, 2.5f, 3.1f, 0, WeaponKind::Demolition, 1200.0f, 5.5f, 1.0f, false, true, false, false, false, true, 0.0f, "sov_war_factory"},
        {"sov_rhino", "HTNK", "Rhino Heavy Tank", Faction::Soviet, UnitCategory::Vehicle,
         900, 4.5f, 480.0f, 6.6f, 2.6f, 4.4f, 0, WeaponKind::Cannon, 74.0f, 23.0f, 1.60f, false, true, true, false, false, false, 0.0f, "sov_war_factory"},
        {"sov_tesla_tank", "TTNK", "Tesla Tank", Faction::Soviet, UnitCategory::Vehicle,
         1200, 5.0f, 420.0f, 7.0f, 2.4f, 3.2f, 0, WeaponKind::TeslaArc, 92.0f, 22.0f, 1.85f, false, true, true, false, false, false, 0.0f, "sov_war_factory"},
        {"sov_apocalypse", "APOC", "Apocalypse Tank", Faction::Soviet, UnitCategory::Vehicle,
         1750, 7.0f, 920.0f, 5.0f, 3.0f, 4.5f, 0, WeaponKind::DualCannon, 130.0f, 26.0f, 1.95f, true, true, true, false, false, false, 0.0f, "sov_war_factory"},
        {"sov_v3", "V3", "V3 Rocket Launcher", Faction::Soviet, UnitCategory::Vehicle,
         800, 5.0f, 240.0f, 5.4f, 2.8f, 6.5f, 0, WeaponKind::Rocket, 115.0f, 36.0f, 3.4f, false, true, false, false, false, false, 0.0f, "sov_war_factory"},
        {"sov_kirov", "ZEP", "Kirov Airship", Faction::Soviet, UnitCategory::Aircraft,
         2000, 8.5f, 1800.0f, 4.4f, 4.2f, 5.5f, 0, WeaponKind::Bomb, 160.0f, 12.0f, 2.4f, false, true, false, false, false, false, 15.0f, "sov_war_factory"},
        {"sov_typhoon", "SUB", "Typhoon Sub", Faction::Soviet, UnitCategory::Naval,
         1000, 6.5f, 600.0f, 5.0f, 3.2f, 4.2f, 0, WeaponKind::Torpedo, 110.0f, 28.0f, 2.3f, false, true, false, false, false, false, 0.0f, "sov_war_factory", MoveDomain::Naval},
        {"sov_dreadnought", "DRED", "Dreadnought", Faction::Soviet, UnitCategory::Naval,
         2000, 9.0f, 800.0f, 3.4f, 4.6f, 6.8f, 0, WeaponKind::DreadMissile, 195.0f, 60.0f, 4.8f, false, true, false, false, false, false, 0.0f, "sov_war_factory", MoveDomain::Naval},
    };

    // Enrich costs & HP from extracted RA2 rules.ini catalog when available
    if (!catalogJsonPath.empty() && std::filesystem::exists(catalogJsonPath)) {
        try {
            std::ifstream f(catalogJsonPath);
            nlohmann::json j;
            f >> j;
            if (j.contains("entries") && j["entries"].is_object()) {
                const auto& entries = j["entries"];
                int matched = 0;
                for (auto& d : defs_) {
                    if (entries.contains(d.ra2Id)) {
                        const auto& e = entries[d.ra2Id];
                        if (e.contains("cost") && e["cost"].is_number() && e["cost"].get<int>() > 0)
                            d.cost = e["cost"].get<int>();
                        if (e.contains("strength") && e["strength"].is_number() && e["strength"].get<float>() > 0.0f)
                            d.maxHp = e["strength"].get<float>();
                        matched++;
                    }
                }
                RA2R_INFO("RulesLoader: synced %d/%zu RA2 definitions with %s",
                          matched, defs_.size(), catalogJsonPath.c_str());
            }
        } catch (const std::exception& e) {
            RA2R_WARN("RulesLoader: catalog sync skipped (%s), using built-in RA2 rules", e.what());
        }
    }

    for (size_t i = 0; i < defs_.size(); ++i) {
        if (defs_[i].flyAltitude > 0.1f) defs_[i].moveDomain = MoveDomain::Air;
        indexById_[defs_[i].id] = i;
    }
    return true;
}

const UnitDef* RulesLoader::Find(const std::string& id) const {
    auto it = indexById_.find(id);
    return (it != indexById_.end()) ? &defs_[it->second] : nullptr;
}

std::vector<const UnitDef*> RulesLoader::DefsFor(Faction faction, UnitCategory cat) const {
    std::vector<const UnitDef*> out;
    for (const auto& d : defs_) {
        if (d.faction == faction && d.category == cat) {
            out.push_back(&d);
        }
    }
    return out;
}

float RulesLoader::CanonicalTargetMeters(const UnitDef& def) {
    const std::string& id = def.id;
    // Canonical 5.0m/cell RA2 scale table (faithful to 2000 RA2 proportions & bible/ASSET_CONTRACT.md)
    if (def.category == UnitCategory::Infantry) return 2.25f; // ~2.1-2.4m RTS-readable heroic soldier height
    if (def.category == UnitCategory::Defense) {
        if (id == "all_grand_cannon") return 10.0f; // 2x2 fortified artillery casemate
        return 5.0f; // 1x1 defense cell (Pillbox, Patriot, Prism Tower, Sentry Gun, Flak Cannon, Tesla Coil)
    }
    if (def.category == UnitCategory::Building) {
        if (id == "all_war_factory" || id == "sov_war_factory") return 25.0f; // 5x3
        if (id == "all_conyard" || id == "sov_conyard" || id == "sov_nuclear_reactor") return 20.0f;         // 4x4
        if (id == "all_refinery" || id == "sov_refinery" || id == "all_chronosphere" || id == "sov_service_depot") return 20.0f; // 4x3
        if (id == "all_power_plant" || id == "sov_barracks" || id == "sov_cloning_vats") return 10.0f;    // 2x2
        return 15.0f; // 3x2 / 3x3 (Tesla Reactor, Allied Barracks, Air Command, Weather Control, Iron Curtain, Nuke Silo)
    }
    if (def.category == UnitCategory::Naval) {
        if (id == "sov_dreadnought") return 18.5f; // Capital missile cruiser
        if (id == "sov_typhoon")     return 11.7f; // Stealth attack submarine
        return 16.0f;
    }
    if (def.category == UnitCategory::Aircraft) {
        if (id == "sov_kirov") return 22.0f;       // Towering rigid Zeppelin dreadnought of the skies!
        if (id == "all_harrier") return 10.2f;     // Supersonic VTOL strike jet
        return 10.0f;
    }
    // Ground Vehicles: Light (~5.4-6.2m, Terror Drone 3.2m), MBTs (~6.8-7.2m), Heavy/Miners/MCV (~8.5-10.5m)
    if (id == "sov_terror_drone") return 3.2f;
    if (id == "sov_demo_truck")   return 6.0f;
    if (id == "all_mirage")       return 6.2f;
    if (id == "all_prism_tank")   return 6.8f;
    if (id == "sov_tesla_tank")   return 6.9f;
    if (id == "all_grizzly")      return 7.0f;
    if (id == "sov_rhino")        return 7.2f;
    if (id == "sov_v3")           return 8.4f;
    if (id == "all_chrono_miner") return 8.8f;
    if (id == "sov_war_miner")    return 9.0f;
    if (id == "sov_apocalypse")   return 9.4f;
    if (id == "all_mcv" || id == "sov_mcv") return 10.4f;
    return 6.8f;
}

} // namespace ra2r
