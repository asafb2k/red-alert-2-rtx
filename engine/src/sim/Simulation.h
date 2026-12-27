#pragma once

#include "core/Types.h"
#include "sim/RulesLoader.h"
#include "sim/Pathfinding.h"
#include "audio/AudioEngine.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ra2r {

enum class CrateKind {
    Credits        = 0, // +$1000 Credits!
    Veterancy      = 1, // Instant Veterancy Promotion (Rookie -> Veteran -> Elite)!
    RepairSquad    = 2, // Heals nearby friendly squad within 10m!
    FirepowerSpeed = 3, // +25% Firepower & Speed Boost with glowing golden aura!
    MapReveal      = 4  // Clears entire map Fog-of-War shroud for collecting player!
};

struct BonusCrate {
    uint32_t id = 0;
    glm::vec3 pos = glm::vec3(0.0f);
    float yawRad = 0.0f;
    CrateKind kind = CrateKind::Credits;
    bool collected = false;
};

struct TechPad {
    uint32_t id = 0;
    glm::vec3 pos = glm::vec3(0.0f);
    Faction owner = Faction::Neutral;           // Neutral -> Allies or Soviet
    Faction capturingFaction = Faction::Neutral;
    float captureProgress = 0.0f;               // 0..2.5s capture duration
    float incomeAccum = 0.0f;                   // +$25/s passive credit income
    float popupTimer = 0.0f;
};

enum class AirSortieState {
    Docked    = 0,
    Takeoff   = 1,
    Strike    = 2,
    Returning = 3,
    Landing   = 4
};

enum class UnitStance {
    Aggressive = 0, // actively pursues nearby threats
    Guard      = 1, // engages in range and leashes back to guard origin
    HoldFire   = 2  // suppresses auto-fire (perfect for Mirage Tank ambushes!)
};

struct Entity {
    uint32_t id = 0;
    std::string defId;
    Faction faction = Faction::Allies;
    UnitCategory category = UnitCategory::Vehicle;

    glm::vec3 pos = glm::vec3(0.0f);
    float headingRad = 0.0f;
    float turretYawRad = 0.0f;
    float barrelPitchRad = 0.0f;
    float recoilOffset = 0.0f;
    float wheelRollRad = 0.0f;
    float rotorSpinRad = 0.0f;
    float weaponGlow = 0.0f;

    float hp = 100.0f;
    float maxHp = 100.0f;
    float buildProgress = 1.0f;  // < 1.0 drives construction clip-plane reveal
    float unfoldProgress = 1.0f; // < 1.0 drives 0.85s RA2 building unfold from slab!
    UnitStance stance = UnitStance::Aggressive;
    bool  isHulk = false;
    float hulkTimer = 0.0f;
    bool  deployed = false;
    bool  selected = false;
    bool  lowPower = false;
    bool  repairing = false;
    float repairCostRemainder = 0.0f;
    bool  selling = false;         // true = reverse construction clip-plane unfold -> 50% refund + infantry spawn!
    bool  infectedByDrone = false; // true = Soviet Terror Drone burrowed inside vehicle dealing internal cutting DoT!
    float parasiteTickTimer = 0.0f;
    Faction parasiteFaction = Faction::Soviet;
    float idleTimer = 0.0f;        // tracks stationary time for Mirage Tank pine-tree disguise (>= 1.5s)
    bool  disguised = false;       // true = Mirage Tank optically cloaked as a real temperate pine tree!
    float cloakShimmerTimer = 0.0f;// > 0 = blue-gold optical cloak/ambush reveal shimmer burst!
    float ironCurtainTimer = 0.0f; // > 0 = Soviet Iron Curtain invulnerability shield active!
    float crateBuffTimer = 0.0f;   // > 0 = Bonus Crate +25% Firepower & Speed boost aura!
    float siloLaunchTimer = 0.0f;  // > 0 = sov_nuke_silo doors open + MISSILE_0 vertical launch!
    bool  demoDetonated = false;   // guards sov_demo_truck tactical-nuke single detonation!

    // Production Building Rally Point
    bool      hasRallyPoint = false;
    glm::vec2 rallyPoint = glm::vec2(0.0f);

    // Movement & Orders
    std::vector<glm::vec2> path;
    std::vector<glm::vec2> waypoints; // Shift+Right-Click queued tactical waypoints!
    uint32_t targetEntityId = 0;
    float fireTimer = 0.0f;
    float rutTimer = 0.0f;
    bool  supercharged = false; // true = sov_tesla_coil supercharged by adjacent sov_tesla_trooper (overrides Low Power!)
    float vtolNozzlePitchRad = 0.0f; // Gold #45 all_harrier v1.7 Pegasus VTOL nozzle angle (pi/2 hover -> 0 cruise!)
    std::string spyDisguiseDefId;    // non-empty = Allied Spy disguised as enemy infantry defId!
    uint32_t pendingSpyTargetId = 0; // Allied Spy marching to infiltrate this enemy building!
    uint32_t pendingGrindTargetId = 0; // Friendly infantry marching into Cloning Vats for 50% refund!
    bool  guardMode = false;
    glm::vec2 guardAnchor = glm::vec2(0.0f);
    bool  attackMove = false;
    glm::vec2 attackMoveGoal = glm::vec2(0.0f);
    bool  patrolMode = false;
    glm::vec2 patrolA = glm::vec2(0.0f);
    glm::vec2 patrolB = glm::vec2(0.0f);
    bool  patrolHeadingToB = true;

    // Veterancy (0=Rookie, 1=Veteran ^, 2=Elite ***)
    int kills = 0;
    int veterancy = 0;

    // Harvester state (Ore=$700 / Gem=$1400 + smooth refinery DOCK_0 credit dump!)
    float cargoCredits = 0.0f;
    bool  cargoHasGems = false;
    bool  returningToRefinery = false;
    bool  dumpingCargo = false;
    float dumpRemainder = 0.0f;

    // Air Force Command HQ 4-Pad Harrier VTOL Sortie & Rearm State
    AirSortieState airState = AirSortieState::Strike;
    uint32_t homeAirfieldId = 0;
    int      homePadIndex = -1; // 0..3 matching all_air_command DOCK_0..3
    int      ammo = 1;
    int      maxAmmo = 1;
    float    rearmTimer = 0.0f;

    // Gold #39 Soviet Typhoon Attack Sub Stealth Dive/Surface & Anti-Sub Sonar State
    float    submergeDepth = 0.0f;       // 0.0 = surfaced, ~1.75m = submerged periscope stealth!
    float    surfaceAttackTimer = 0.0f;  // stays surfaced while engaging / firing torpedoes
    float    sonarRevealedTimer = 0.0f;  // > 0 = revealed by enemy active Sonar Ping (targetable while submerged!)
    float    sonarPingTimer = 1.5f;      // periodic active sonar pulse timer for naval/shoreline detectors

    // Gold #41 Service Depot (GADEPT) & Gold #42 Gap Generator (GAGAP) live animation state
    bool     depotRepairActive = false;  // true while welding/purging a friendly vehicle on REPAIR_PAD
    float    depotRepairSfxTimer = 0.0f; // periodic welding arc sound timer
    float    gapRotatorRad = 0.0f;       // smooth ROTATOR_0 spin angle while powered (freezes on Low Power!)

    // Urban Building Garrisoning (G.I. / Conscript fortified bunkers, up to 5 occupants!)
    bool     isGarrisonBunker = false;
    std::vector<std::string> garrisonOccupants;
    uint32_t pendingGarrisonId = 0;
    uint32_t pendingEngineerTargetId = 0;
};

struct ActiveSonarRing {
    glm::vec3 center = glm::vec3(0.0f);
    float maxRadius = 26.0f;
    float age = 0.0f;
    float duration = 1.6f;
    Faction faction = Faction::Allies;
};

struct ActiveProjectile {
    uint32_t id = 0;
    glm::vec3 pos;
    glm::vec3 vel;
    glm::vec3 targetPos;
    Faction faction;
    WeaponKind kind;
    float damage;
    float splashRadius;
    float life;
    bool  isNuke = false;
    bool  isCruiseMissile = false;
    bool  isTorpedo = false;
    bool  isInterceptor = false;
    uint32_t interceptTargetProjId = 0;
    uint32_t attackerId = 0;
};

struct FloatingPopup {
    glm::vec3 pos;
    std::string text;
    glm::vec3 color;
    float age = 0.0f;
    float duration = 1.8f;
};

struct EvaAlert {
    std::string text;
    glm::vec3 color = glm::vec3(0.45f, 0.88f, 1.0f);
    glm::vec2 worldXZ = glm::vec2(0.0f);
    bool hasLocation = false;
    float age = 0.0f;
    float duration = 4.5f;
};

struct RadarPing {
    glm::vec2 worldXZ = glm::vec2(0.0f);
    glm::vec3 color = glm::vec3(1.0f, 0.22f, 0.20f);
    float age = 0.0f;
    float duration = 4.0f;
};

struct ActiveBeam {
    glm::vec3 start;
    glm::vec3 end;
    glm::vec3 color;
    float width = 0.22f;
    float intensity = 7.0f;
    float age = 0.0f;
    float duration = 0.45f;
    bool  isLightning = false; // jagged Tesla / Weather Storm arc
};

struct ActiveExplosion {
    glm::vec3 pos;
    glm::vec3 color;
    float radius = 3.0f;
    float age = 0.0f;
    float duration = 1.2f;
    bool  isNuke = false;
    bool  isFlakAirburst = false;
};

struct BuildQueueItem {
    std::string defId;
    float progress = 0.0f; // 0..1
    float totalTime = 5.0f;
    bool  readyToPlace = false;
};

struct PlayerEconomy {
    Faction faction = Faction::Allies;
    int credits = 10000;
    int powerGenerated = 0;
    int powerConsumed = 0;
    bool lowPower = false;
    glm::vec2 rallyPoint = glm::vec2(0.0f);

    // 5 build tabs: 0=Building, 1=Defense, 2=Infantry, 3=Vehicle/Air, 4=Naval
    BuildQueueItem queues[5]{};
    bool queueActive[5]{false, false, false, false, false};
    std::vector<std::string> pendingQueues[5]{}; // Classic RA2 multi-unit queue (+1 / Shift+Click +5)!

    // Superweapon readiness (0..1) — Primary (Storm/Nuke) & Secondary (Chronosphere/Iron Curtain)!
    bool  hasSuperweapon = false;
    float superweaponCharge = 0.0f;
    float superweaponCooldown = 90.0f;
    bool  hasSecondarySuperweapon = false;
    float secondarySuperweaponCharge = 0.0f;
    float secondarySuperweaponCooldown = 75.0f;

    // Spy Sabotage & Infiltration state
    float spyBlackoutTimer = 0.0f; // > 0 = 30s total base power blackout from Spy Power Plant infiltration!
    bool  spyVetInfantry = false;  // true = newly trained infantry start Veteran (^) from Spy Barracks infiltration!
    bool  spyVetVehicles = false;  // true = newly trained vehicles start Veteran (^) from Spy War Factory infiltration!

    // Match statistics
    int totalCreditsHarvested = 0;
    int techCreditsEarned = 0;
    int unitsBuilt = 0;
    int unitsDestroyed = 0;
    int structuresDestroyed = 0;
    int unitsLost = 0;
    int cratesCollected = 0;
    int techPadsOwned = 0;
    int superweaponsFired = 0;
};

enum class SuperweaponKind {
    LightningStorm = 0, // Allied Weather Control (F7)
    Nuke           = 1, // Soviet Nuclear Silo (F8)
    Chronosphere   = 2, // Allied Chronosphere Warp (F9)
    IronCurtain    = 3  // Soviet Iron Curtain Shield (F10)
};

enum class MatchOutcome {
    Ongoing = 0,
    Victory = 1,
    Defeat  = 2
};

enum class PlacementStatus {
    Valid      = 0,
    Blocked    = 1,
    OutOfRange = 2
};

class SkirmishAI;

class Simulation {
public:
    bool Init(SpatialAudioEngine* audio = nullptr);
    void InitShowcaseBattle();
    void InitBattleReel();
    void InitTrailer32Gold();
    void InitSkirmish(Faction playerFaction, MapId mapId = MapId::RiverCrossing);
    void InitSkirmish(const SkirmishSettings& settings);
    void InitProofDemoShowcase();
    void InitSignatureMechanicsShowcase();
    void InitBridgeDestructionShowcase();
    void InitCoastalHarborShowcase();
    void InitSentryHarborShowcase();
    void InitDemoTruckShowcase();
    void InitDreadnoughtProofShowcase();
    void InitScaleLineupShowcase();
    void InitFlakProofShowcase();
    void InitAirWarProofShowcase();
    void InitArcticFjordProofShowcase();
    void InitTechCaptureProofShowcase();
    void InitRtxWipeProofShowcase();
    void InitPolishProofShowcase();
    void InitTyphoonProofShowcase();
    void InitSonarProofShowcase();
    void InitMcvProofShowcase();
    void InitDepotGapProofShowcase();
    void InitSkirmishLoopProofShowcase();
    void InitVeterancyProofShowcase();
    void InitRepairSellProofShowcase();
    void InitCenturionProofShowcase();
    void InitBaseAttackProofShowcase();
    void InitGarrisonProofShowcase();
    void InitDesertEngineerProofShowcase();
    static constexpr int MAX_GARRISON_OCCUPANTS = 5;
    uint32_t SpawnGarrisonBunker(glm::vec2 xz);
    bool OrderGarrison(const std::vector<uint32_t>& ids, uint32_t bunkerId);
    bool OrderEngineerAction(const std::vector<uint32_t>& ids, uint32_t targetId);
    bool OrderSpyAction(const std::vector<uint32_t>& ids, uint32_t targetId);
    bool OrderGrindInfantry(const std::vector<uint32_t>& ids, uint32_t vatsId);
    int  EjectGarrison(uint32_t bunkerId);
    static constexpr float GAP_SHROUD_RADIUS = 35.0f;
    glm::vec2 ServiceDepotPadPos(const Entity& depot) const;
    bool IsHiddenByGapGenerator(Faction viewerFaction, glm::vec2 worldXZ) const;
    int  EmitSonarPing(Faction emitterFaction, glm::vec2 centerXZ, float radius = 26.0f);
    const std::vector<ActiveSonarRing>& SonarRings() const { return sonarRings_; }
    UnitStance CycleStance(const std::vector<uint32_t>& ids);
    void SetStance(const std::vector<uint32_t>& ids, UnitStance stance);
    static bool IsHeavyCrusher(const std::string& defId);
    float StormWetness() const { return std::clamp(stormWeatherTimer_ / 4.0f, 0.0f, 1.0f); }
    void SetStormWeatherTimer(float sec) { stormWeatherTimer_ = std::max(0.0f, sec); }
    uint32_t SpawnCrate(glm::vec2 xz, CrateKind kind);
    const std::vector<BonusCrate>& Crates() const { return crates_; }
    uint32_t SpawnTechPad(glm::vec2 xz, Faction initialOwner = Faction::Neutral);
    const std::vector<TechPad>& TechPads() const { return techPads_; }
    int  OrderScatter(const std::vector<uint32_t>& ids, float scatterRadius = 6.5f);
    int  SelectAllCombat(Faction faction);
    int  SelectAllSameType(Faction faction);
    float MatchSeconds() const { return matchSeconds_; }
    glm::vec3 AirPadWorldPos(const Entity& airfield, int padIdx) const;
    bool AssignHarrierToPad(Entity& harrier);
    glm::vec2 FindNavalSpawnPos(Faction faction) const;
    bool DetonateDemoTruck(uint32_t entityId);
    int  InterceptedMissiles() const { return interceptedMissiles_; }
    bool RunGameplaySelfTest(std::string& outReport);

    void SetEventLog(std::vector<BattleAudioEvent>* log) { eventLog_ = log; }
    void Tick(float dt);

    // Player / AI Commands
    uint32_t SpawnEntity(const std::string& defId, Faction faction, glm::vec2 xz, float headingRad, float buildProgress = 1.0f);
    bool StartBuild(Faction faction, const std::string& defId, int count = 1);
    bool CancelBuild(Faction faction, const std::string& defId);
    int  QueuedCount(Faction faction, const std::string& defId) const;
    static constexpr float BUILD_GRID_STEP = 5.0f;
    static glm::vec2 SnapToBuildGrid(glm::vec2 xz);
    PlacementStatus CheckPlacement(Faction faction, const std::string& defId, glm::vec2 rawXZ, glm::vec2& outSnappedXZ) const;
    bool PlaceBuilding(Faction faction, const std::string& defId, glm::vec2 xz);
    void OrderMove(const std::vector<uint32_t>& ids, glm::vec2 goal);
    void OrderAppendMove(const std::vector<uint32_t>& ids, glm::vec2 goal);
    void OrderAttackMove(const std::vector<uint32_t>& ids, glm::vec2 goal);
    void OrderPatrol(const std::vector<uint32_t>& ids, glm::vec2 goal);
    void OrderAttack(const std::vector<uint32_t>& ids, uint32_t targetId);
    void OrderForceFire(const std::vector<uint32_t>& ids, glm::vec2 worldXZ);
    void OrderStop(const std::vector<uint32_t>& ids);
    void OrderGuard(const std::vector<uint32_t>& ids);
    void OrderDeploy(const std::vector<uint32_t>& ids);
    bool SetRallyPoint(uint32_t factoryId, glm::vec2 goal);
    bool HasSelectedDeployable() const;
    void ToggleRepair(uint32_t entityId);
    void SellBuilding(uint32_t entityId);
    void DamageBridge(float dmg, const glm::vec3& hitPos);
    bool RepairBridge(Faction requester);
    bool IsBridgeDestroyed() const { return bridgeDestroyed_; }
    float BridgeHp() const { return bridgeHp_; }
    float BridgeMaxHp() const { return bridgeMaxHp_; }

    // Atomic JSON Skirmish QuickSave (F11) / QuickLoad (F12)
    bool SaveQuickSave(const std::string& path, BiomePreset biome) const;
    bool LoadQuickSave(const std::string& path, BiomePreset& outBiome);
    bool FireSuperweapon(Faction faction, glm::vec2 targetXZ);
    bool FireSuperweaponKind(Faction faction, SuperweaponKind kind, glm::vec2 targetXZ);
    void TriggerDemoSuperweapon(Faction faction, glm::vec2 targetXZ);
    void TriggerSuperweapon(SuperweaponKind kind, glm::vec2 targetXZ);
    void InitSuperweaponClashProofShowcase();
    void InitTeslaTrooperProofShowcase();
    void InitSovDepotProofShowcase();
    void InitMirageRtSettingsProofShowcase();
    void InitHarrierSpyProofShowcase();
    void InitCratesMicroProofShowcase();
    void InitPrismChainProofShowcase();
    void InitCloningVatsProofShowcase();
    void InitNuclearReactorProofShowcase();
    struct RadiationZone {
        glm::vec2 centerXZ = glm::vec2(0.0f);
        float radius = 14.0f;
        float age = 0.0f;
        float duration = 12.0f;
        float tickAccum = 0.0f;
        float vfxAccum = 0.0f;
    };
    const std::vector<RadiationZone>& RadiationZones() const { return radiationZones_; }
    void TriggerNuclearMeltdown(const glm::vec3& epicenter);
    struct BattleReelV3ShotState {
        int shotIndex = 0;
        MapId mapId = MapId::RiverCrossing;
        BiomePreset biome = BiomePreset::Temperate;
        bool splitWipe = false;
        float splitX = 0.5f;
        bool showHud = false;
        glm::vec3 camTarget{0.0f, 2.2f, 0.0f};
        float camDist = 48.0f;
        float camPitch = 32.0f;
        float camYaw = 0.0f;
    };
    static BattleReelV3ShotState EvalBattleReelV3Shot(float tFrac);

    // Classic RA2 Control Groups (Ctrl+1..9 assign, 1..9 recall, double-tap center) & Same-Type Double-Click
    void AssignControlGroup(int slot, const std::vector<uint32_t>& ids);
    int  RecallControlGroup(int slot, Faction faction, glm::vec2* outCentroid = nullptr);
    bool HasControlGroup(int slot) const;
    struct ControlGroupSummary {
        int slot = 0;
        int count = 0;
        float avgHpFrac = 1.0f;
    };
    std::vector<ControlGroupSummary> GetControlGroupSummaries(Faction faction) const;
    int OreRegrowthTicks() const { return oreRegrowthTicks_; }
    int  SelectSameTypeVisible(const std::string& defId, Faction faction,
                               const glm::mat4& viewProj, uint32_t width, uint32_t height);
    std::string EntityDefId(uint32_t id) const;

    // Queries
    void SelectInBox(const glm::vec2& screenMin, const glm::vec2& screenMax,
                     const glm::mat4& viewProj, uint32_t width, uint32_t height, Faction playerFaction);
    uint32_t PickEntityAtRay(const glm::vec3& rayOrig, const glm::vec3& rayDir) const;
    bool RaycastTerrain(const glm::vec3& rayOrig, const glm::vec3& rayDir, glm::vec3& outHit) const;
    std::vector<uint32_t> SelectedIds() const;
    glm::vec2 HomeBasePos(Faction faction) const;

    const RulesLoader& Rules() const { return rules_; }
    BattlefieldMap& Map() { return map_; }
    const BattlefieldMap& Map() const { return map_; }
    const std::vector<Entity>& Entities() const { return entities_; }
    const std::vector<ActiveProjectile>& Projectiles() const { return projectiles_; }
    const std::vector<ActiveBeam>& Beams() const { return beams_; }
    const std::vector<ActiveExplosion>& Explosions() const { return explosions_; }
    const std::vector<FloatingPopup>& Popups() const { return popups_; }
    const std::vector<EvaAlert>& Alerts() const { return alerts_; }
    const std::vector<RadarPing>& RadarPings() const { return radarPings_; }
    bool HasLastAlertPos() const { return hasLastAlertPos_; }
    glm::vec2 LastAlertPos() const { return lastAlertPos_; }
    void PushAlert(const std::string& text, const glm::vec3& color, SfxType sfx,
                   bool hasLoc = false, glm::vec2 worldXZ = glm::vec2(0.0f), bool addPing = false);
    const PlayerEconomy& Economy(Faction f) const { return players_[static_cast<int>(f) % 2]; }
    PlayerEconomy& EconomyMut(Faction f) { return players_[static_cast<int>(f) % 2]; }

    // Tactical Fog-of-War / Shroud (24x24 grid: 0=Shroud, 1=Explored, 2=Visible)
    static constexpr int FOG_RES = 24;
    uint8_t FogCell(Faction f, int gx, int gz) const;
    bool IsVisibleTo(Faction f, glm::vec2 worldXZ) const;

    bool IsShowcaseMode() const { return showcaseMode_; }
    bool SuperweaponsEnabled() const { return superweaponsEnabled_; }
    float SimTime() const { return simTime_; }
    int Winner() const { return winner_; } // -1=none, 0=Allies, 1=Soviet
    MatchOutcome Outcome() const {
        if (winner_ < 0) return MatchOutcome::Ongoing;
        return (winner_ == static_cast<int>(playerFaction_)) ? MatchOutcome::Victory : MatchOutcome::Defeat;
    }

private:
    void UpdatePowerAndQueues(float dt);
    void UpdateEntities(float dt);
    void UpdateTechPads(float dt);
    void UpdateProjectiles(float dt);
    void UpdateEffects(float dt);
    void UpdateFogOfWar();
    void UpdateBattleReelDirector(float prevTime, float curTime);
    void UpdateTrailer32GoldDirector(float prevTime, float curTime);
    void LogEvent(const std::string& type, const glm::vec3& pos, float intensity = 1.0f);
    void ApplyDamage(Entity& target, float dmg, const glm::vec3& hitPos, uint32_t attackerId = 0);
    Entity* FindEntity(uint32_t id);

    RulesLoader rules_;
    BattlefieldMap map_;
    SpatialAudioEngine* audio_ = nullptr;
    std::vector<BattleAudioEvent>* eventLog_ = nullptr;

    std::vector<Entity> entities_;
    std::vector<ActiveProjectile> projectiles_;
    std::vector<ActiveBeam> beams_;
    std::vector<ActiveExplosion> explosions_;
    std::vector<FloatingPopup> popups_;
    std::vector<EvaAlert> alerts_;
    std::vector<RadarPing> radarPings_;
    std::vector<ActiveSonarRing> sonarRings_;
    std::vector<RadiationZone> radiationZones_;
    std::vector<BonusCrate> crates_;
    uint32_t nextCrateId_ = 1;
    float crateRespawnTimer_ = 26.0f;
    float oreRegrowthTimer_ = 0.0f;
    int   oreRegrowthTicks_ = 0;
    std::vector<TechPad> techPads_;
    uint32_t nextTechPadId_ = 1;
    float matchSeconds_ = 0.0f;
    float stormWeatherTimer_ = 0.0f;
    glm::vec2 lastAlertPos_ = glm::vec2(0.0f);
    bool hasLastAlertPos_ = false;
    float underAttackCooldown_ = 0.0f;
    PlayerEconomy players_[2]{};
    uint8_t fogGrid_[2][FOG_RES * FOG_RES]{};
    float fogUpdateTimer_ = 0.0f;
    std::vector<uint32_t> controlGroups_[10]{};
    bool superweaponsEnabled_ = true;
    bool cratesEnabled_ = true;
    float bridgeHp_ = 1500.0f;
    float bridgeMaxHp_ = 1500.0f;
    bool bridgeDestroyed_ = false;

    uint32_t nextEntityId_ = 1;
    uint32_t nextProjId_ = 1;
    int interceptedMissiles_ = 0;
    float simTime_ = 0.0f;
    float showcaseWaveTimer_ = 0.0f;
    float showcaseSuperTimer_ = 14.0f;
    bool showcaseMode_ = true;
    bool battleReelMode_ = false;
    bool trailer32Mode_ = false;
    Faction playerFaction_ = Faction::Allies;
    int winner_ = -1;
};

} // namespace ra2r
