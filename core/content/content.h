#pragma once
// Content definitions and database (BRIEF §5.4). Plain data, no Godot includes.
//
// Content is authored as JSON under content/ (degrees in JSON) and loaded once
// into a ContentDB (radians in memory). Engine code refers to content by INDEX
// into the ContentDB vectors, never by literal id; ids exist only for lookups
// at the edges (UI, commands from GDScript, cross-references inside JSON).
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace orbitfall {

inline constexpr int kNoIndex = -1;
// BRIEF §3 "No hard counters": no damage multiplier may ever be below this,
// whatever content/rules.json says.
inline constexpr float kHardMinDamageMult = 0.25f;
// BRIEF §4.4: bent aim is limited to +-60 degrees.
inline constexpr float kMaxAimOffsetDeg = 60.0f;
// M2.6: a slow never takes more than this fraction of an enemy's speed.
inline constexpr float kMaxSlow = 0.9f;
// M4.2: enemy planets per sector (World keeps them in a fixed array).
inline constexpr int kMaxEnemyPlanets = 8;
inline constexpr size_t kMaxSpawnTable = 16;  // M4.3: rows in an enemy planet's spawn table
inline constexpr int kMaxMoons = 4;           // M4.6: moons per enemy planet (Bastion)
inline constexpr size_t kMaxBigLaunch = 4;    // M4.6: rows in a Shipyard's big launch

enum class Shape : uint8_t { Circle, Triangle, Square, Hexagon, Star, Diamond, Disc };
// Support (M2.1): a building that neither shoots nor earns, e.g. an aura source.
// Shield (M2.10): protects an arc of sky from falling objects.
// Drill, Cooler (M2.7): light-independent income and its instability relief.
enum class BuildingKind : uint8_t { Tower, Panel, Support, Shield, Drill, Cooler, Count };
// Where a building may stand (M2.1): the ground ring only, the elevated ring
// only, or either.
enum class BuildingLayer : uint8_t { Ground, Elevated, Any };
// Stats an adjacency aura can change (M2.1).
// M2.6 appends Detect (reveals camo: removes that fraction of camo misses) and
// ShieldDamage (+x% damage dealt to enemy shields).
enum class AuraStat : uint8_t { Range, FireRate, Damage, Income, Detect, ShieldDamage, Count };
// M2.6: Beam = no projectile entity, a continuous beam on the target (Sun Lens).
enum class ProjectileKind : uint8_t { Dot, Shell, Beam };
enum class DamageType : uint8_t { Kinetic, Explosive, Energy, Cryo, Emp, Pierce, Count };
enum class TargetingMode : uint8_t { First, Strong, Close };
enum class SunPathType : uint8_t { ConstantDrift, Fixed };
enum class EnemyBehavior : uint8_t { Lane, Eclipser, Bomber };  // Bomber: M2.10

inline constexpr int kDamageTypeCount = static_cast<int>(DamageType::Count);
// M2.3: the JSON name of a damage type ("kinetic"), for the codex and UI.
const char* damage_type_name(DamageType type);

// Trait bits (BRIEF §4.6). EnemyDef::traits is an OR of these.
enum Trait : uint32_t {
  kTraitCamo = 1u << 0,
  kTraitArmored = 1u << 1,
  kTraitShielded = 1u << 2,
  kTraitFast = 1u << 3,
  kTraitRegrow = 1u << 4,
  kTraitSplitter = 1u << 5,
  kTraitHeatResistant = 1u << 6,
  kTraitBurrower = 1u << 7,
  kTraitOrbiter = 1u << 8,
  kTraitHealer = 1u << 9,
  kTraitBulwark = 1u << 10,
  kTraitCarrier = 1u << 11,
  // M2.3. Set by the loader on every enemy with more than one layer; appended
  // so the M1 bit values (and the shader's bit tests) stay as they were.
  kTraitLayered = 1u << 12,
};
inline constexpr int kTraitCount = 13;

// M2.3 soft-counter matrix (content/damage.json, PLAN §5.5). One row per trait
// bit: the damage-type multipliers an enemy with that trait takes, plus the
// texts the codex shows. Every multiplier is >= kHardMinDamageMult.
struct TraitDef {
  std::string id;          // JSON name of the bit ("armored")
  std::string name;        // display name
  std::string cue;         // how it is drawn
  std::string effect;      // what it does
  std::string easierWith;  // what answers it
  float mult[kDamageTypeCount] = {1, 1, 1, 1, 1, 1};
  // M2.6: fraction of the shots of a tower that does not detect it that miss
  // (camo: "about half of undetected shots miss"); 0 for every other trait.
  float missChance = 0.0f;
};

struct DamageRulesDef {
  TraitDef traits[kTraitCount];  // index = trait bit number
  // Multiplier on damage dealt to a shield (the Shielded "first X absorbed").
  float shieldMult[kDamageTypeCount] = {1, 1, 1, 1, 1, 1};
};

struct VisualDef {
  Shape shape = Shape::Circle;
  std::string color;  // palette key, e.g. "tower.cannon", "tier.red"
  // Health colour tier for "tier.<name>" keys (0 red, 1 blue, 2 green, 3 yellow,
  // 4 pink, 5 black, 6 white, 7 ceramic; BRIEF §4.6), -1 for any other key.
  int colorTier = -1;
  bool trail = false;
};

struct LaneDef {
  std::string id;
  float bearing = 0.0f;  // radians, world angle the lane comes in from
};

struct PlanetDef {
  std::string id;
  std::string name;  // M2.8: display name for the planet picker (defaults to the id)
  float radius = 0.0f;
  int slots = 0;
  float hp = 0.0f;
  float rotMaxSpeed = 0.0f;  // rad/s
  float rotAccel = 0.0f;     // rad/s^2
  float rotDamping = 0.0f;   // 1/s
  float startStardust = 0.0f;
  std::vector<LaneDef> lanes;
  float surfaceTimeScale = 1.0f;
  float sellRefund = 0.0f;  // fraction of cost refunded
  // M2.1: a second ring of slots above the ground ring. Elevated slot i needs
  // a building on ground slot i; buildings there stand `elevatedHeight` above
  // the surface.
  bool elevatedLayer = true;
  float elevatedHeight = 10.0f;
  // M6.1 space layer: a ring of `orbitSlots` satellite slots `orbitAltitude`
  // above the surface (0 = no space layer). They turn with the planet.
  int orbitSlots = 0;
  float orbitAltitude = 0.0f;
  VisualDef visual;

  int lane_index(const std::string& laneId) const {
    for (size_t i = 0; i < lanes.size(); ++i)
      if (lanes[i].id == laneId) return static_cast<int>(i);
    return kNoIndex;
  }
};

struct SunDef {
  std::string id;
  SunPathType type = SunPathType::ConstantDrift;
  float start = 0.0f;  // rad
  float speed = 0.0f;  // rad/s (sim time)
  float beamWidth = 0.0f;  // world units
  float baseStrength = 1.0f;
};

struct ProjectileDef {
  ProjectileKind kind = ProjectileKind::Dot;
  float speed = 0.0f;
  float damage = 0.0f;
  DamageType type = DamageType::Kinetic;
  float splash = 0.0f;  // radius, 0 = none
  // M2.6 (optional, default off):
  int pierce = 0;            // extra enemies a shot passes through (Railgun)
  float slow = 0.0f;         // speed taken off what it hits, 0..0.9 (Cryo)
  float slowSeconds = 0.0f;  // how long the slow lasts
};

// M2.6 Sun Lens beam (ProjectileKind::Beam): damage per second
// = projectile.damage x ramp x (channelFloor + (1 - channelFloor) x channel),
// where the ramp climbs from rampStart to 1 over rampSeconds on one target and
// channel is the lit, unshaded fraction of panel capacity (World::channel).
struct BeamDef {
  float rampSeconds = 1.5f;
  float rampStart = 0.3f;
  float channelFloor = 0.2f;
};


struct FalloffPoint {
  float t = 0.0f;     // distance as a fraction of range, 0..1
  float mult = 1.0f;  // damage multiplier at t (>= minDamageMult)
};

// Adjacency aura (M2.1): every other building whose footprint is within
// `radius` slots along the ring (either layer) and whose kind is in `kinds`
// gets `stat` multiplied by 1 + the sum of the amounts reaching it.
struct AuraDef {
  AuraStat stat = AuraStat::Range;
  float amount = 0.0f;  // +0.2 = +20%; may be negative
  int radius = 1;       // k: reach in slots from the edge of the footprint
  uint32_t kinds = ~0u;  // bit per BuildingKind it affects
};

// --- M2.2 upgrade paths -------------------------------------------------------
// A building may declare up to kUpgradePaths paths of up to kMaxUpgradeTiers
// tiers. Each tier lists stat modifiers and a stardust cost. With every bought
// tier of both paths taken together:
//   effective stat = (base + sum of "add" values) * product of "mul" values
// so the order tiers were bought in never matters (systems/upgrades.h).
inline constexpr int kUpgradePaths = 2;
inline constexpr int kMaxUpgradeTiers = 4;

// M2.6 appends: Slow (projectile slow), Pierce (extra enemies), AuraAmount
// (multiplier on every aura amount, base 1), AuraRadius (slots added to every
// aura radius, base 0), ActiveCooldown (seconds), ActivePower (active damageMult).
// M2.7 appends: Instability (drill weight in the instability curve) and Cooling
// (Cooler); Income is panelRate on panels and drillRate on drills.
enum class UpgradeStat : uint8_t {
  Damage, FireRate, Range, Arc, Splash, Income,
  Slow, Pierce, AuraAmount, AuraRadius, ActiveCooldown, ActivePower,
  Instability, Cooling, Count
};
inline constexpr int kUpgradeStatCount = static_cast<int>(UpgradeStat::Count);
enum class ModOp : uint8_t { Add, Mul };

struct StatModifier {
  UpgradeStat stat = UpgradeStat::Damage;
  ModOp op = ModOp::Mul;
  float value = 1.0f;  // Arc + Add is in radians in memory (degrees in JSON)
};

// M2.6: an active ability fired by the ActivateBuilding command. It lasts
// `seconds` and multiplies damage by `damageMult`; it then needs `cooldown`
// seconds, counted rules.lightChargeMult times faster while the site is lit
// and unshaded (light-charged actives, PLAN 5.4).
//
// M5.3 generalises it (tower actives): `kind` Boost (default) applies
// `damageMult` and `mods` (damage, fireRate, splash, slow, pierce; same maths
// as upgrade tiers, on top of them) for `seconds`; kind Pulse also hits every
// living enemy within the tower's range once, when fired, for `pulseDamage`
// (the tower's damage type) and slows it by `pulseSlow` for `seconds`.
enum class ActiveKind : uint8_t { Boost, Pulse };
struct ActiveDef {
  std::string id;  // "overcharge"
  std::string name;
  ActiveKind kind = ActiveKind::Boost;
  float cooldown = 0.0f;
  float seconds = 0.0f;
  float damageMult = 1.0f;
  std::vector<StatModifier> mods;  // M5.3: while active
  float pulseDamage = 0.0f;        // M5.3: Pulse only
  float pulseSlow = 0.0f;
};

struct UpgradeTierDef {
  std::string name;
  float cost = 0.0f;  // stardust
  std::vector<StatModifier> mods;
};

struct UpgradePathDef {
  std::string id;
  std::string name;
  std::vector<UpgradeTierDef> tiers;  // tiers[0] is tier 1
};

// M2.10 Shield building (PLAN §5.4b): a barrier over an arc of the sky above
// its slot. Falling objects that come down inside the arc and under the dome
// are absorbed and drain `energy`; at 0 the shield goes offline for
// `rechargeSeconds` (charged lightChargeMult times faster while the slot is lit
// and unshaded), then comes back full.
struct ShieldDef {
  float width = 0.0f;            // rad, FULL width of the protected arc (centred on the slot)
  float height = 0.0f;           // world units above the surface: the dome radius is R + height
  float energy = 0.0f;           // energy when full; an absorbed object costs its damage
  float rechargeSeconds = 0.0f;  // offline time at 1x charge rate
  float regenPerSec = 0.0f;      // energy back per second while online (also light-charged)
  float upkeepPerSec = 0.0f;     // stardust per second while online (DESIGN Q23; default 0 = off)
};

struct BuildingDef {
  std::string id;
  BuildingKind kind = BuildingKind::Tower;
  int footprint = 1;  // slots covered (1..3): the anchor slot and the next ones
  BuildingLayer layer = BuildingLayer::Ground;  // where it may be built
  std::vector<AuraDef> auras;
  float cost = 0.0f;
  bool aimMount = false;
  float aimOffset = 0.0f;  // rad, default mount offset from the slot normal
  // Towers only.
  float arc = 0.0f;  // rad, half-angle around the aim axis
  float range = 0.0f;
  float fireRate = 0.0f;  // shots per second
  bool hasProjectile = false;
  ProjectileDef projectile;
  std::vector<FalloffPoint> falloff;
  std::vector<TargetingMode> targeting;  // first entry is the default mode
  // M2.4: a precision tower (the Lance) is the one the weak-point aim assist
  // and the rotate-to-weak-point bot line up. Data only; the weak-point rule
  // itself applies to every shot.
  bool precision = false;
  // M4.4 Siege Cannon: fires only at enemy planets (never at enemies), and only
  // while a living planet lies within `arc` of its world aim axis; its shells
  // fly to the planet (World::siegeShells) and hit shield, then HP.
  bool siege = false;
  // Panels only.
  float panelRate = 0.0f;  // stardust per second at beamStrength 1
  // M2.7 drills: stardust per second whatever the light, and the drill's weight
  // in the instability curve (RulesDef::instability).
  float drillRate = 0.0f;
  float instability = 1.0f;
  // M2.7 coolers: instability removed from the global level; times
  // litCoolingMult while the cooler's slot is lit and unshaded (a radiator
  // works best on the night side).
  float cooling = 0.0f;
  float litCoolingMult = 1.0f;
  std::vector<UpgradePathDef> paths;  // M2.2: empty = not upgradable
  // Shields only (M2.10).
  ShieldDef shield;
  // M2.6 (optional): beam numbers (projectile.kind == Beam) and an active.
  BeamDef beam;
  bool hasActive = false;
  ActiveDef active;
  std::string name;  // display name; the id capitalised when absent
  VisualDef visual;
};

// M2.10 falling object (content/falling/*.json): meteor, bomb. Falls straight
// down a fixed world bearing at `speed`; on reaching the surface it subtracts
// `damage` planet HP (buildings are never damaged).
struct FallingDef {
  std::string id;
  float damage = 0.0f;
  float speed = 0.0f;        // world units per second, radial
  float size = 0.0f;         // radius
  float spawnRadius = 0.0f;  // distance wave volleys appear at (0: only dropped, e.g. bombs)
  VisualDef visual;
};

struct BomberDef {  // EnemyBehavior::Bomber parameters (M2.10)
  float orbitRadius = 0.0f;  // it stops its approach here and circles the planet
  float orbitSpeed = 0.0f;   // rad/s around the planet (sign = direction)
  float dropSeconds = 0.0f;  // one bomb every this many seconds while circling
  int bombs = 0;             // then it dives at the planet
  int bomb = kNoIndex;       // index into ContentDB::falling
};

struct HoverDef {  // EnemyBehavior::Eclipser parameters
  float hoverRadius = 0.0f;
  float hoverSeconds = 0.0f;
  float descendSpeed = 0.0f;
  float spawnRadius = 0.0f;
  float spawnJitter = 0.0f;  // rad, +- around the lane bearing
};

// M2.4 weak point (PLAN §5.5, DECISIONS Q1). A hit is a weak-point hit when
// the firing tower's world angle at launch is within +-window of the enemy's
// bearing from the planet centre (the tower sits directly under it).
struct WeakPointDef {
  float window = 0.0f;    // rad; from rules.weakWindowDeg unless the enemy overrides it
  float mult = 3.5f;      // damage multiplier of a weak-point hit (3 to 4)
  float bodyMult = 0.25f; // damage multiplier of every other hit (floored at minDamageMult)
};

struct EnemyDef {
  std::string id;
  EnemyBehavior behavior = EnemyBehavior::Lane;
  Shape shape = Shape::Circle;
  int layers = 1;
  float hpPerLayer = 1.0f;
  float hp = 1.0f;  // total; layers * hpPerLayer unless "hp" is given
  float speed = 0.0f;
  float size = 0.0f;  // radius
  float landDamagePerLayer = 0.0f;
  float landDamage = 0.0f;       // flat value for non-layered units
  bool flatLandDamage = false;   // true: use landDamage, else per layer
  float bounty = 0.0f;
  float xp = 0.0f;  // M5.6: XP paid when killed by damage ("xp"; defaults to the bounty)
  uint32_t traits = 0;
  bool shadowCaster = false;
  bool hpBar = false;
  int hpBarSegments = 1;  // M2.3: segments of the HP bar of a large unit
  float shield = 0.0f;    // M2.3: Shielded, damage absorbed before any HP is lost
  int popsInto = kNoIndex;  // enemy index this becomes when a layer pops
  // M2.4: +- spread around the lane bearing for a lane enemy, rad; < 0 uses
  // rules.spawnJitter. Bulwarks come in spread wide so a Lance fixed under the
  // lane catches only some of them: lining up is a rotation decision.
  float laneJitter = -1.0f;
  bool hasWeakPoint = false;  // M2.4: sets kTraitBulwark
  WeakPointDef weakPoint;
  bool hasHover = false;
  HoverDef hover;
  bool hasBomber = false;  // M2.10
  BomberDef bomber;
  float damageMult[kDamageTypeCount] = {1, 1, 1, 1, 1, 1};
  VisualDef visual;
  // --- M2.5 enemies batch 1 ---
  // Regrow (Spore): after regrowSeconds without taking any damage the unit
  // regains one layer (steps back up its popsInto chain), never above the type
  // it spawned as. 0 = no regrow. JSON: "regrow": {"seconds": s}.
  float regrowSeconds = 0.0f;
  // Splitter: killed by damage (not by landing), it splits into splitCount
  // units of splitInto, spread evenly across +-splitSpread world units sideways
  // to its path. JSON: "split": {"into": id, "count": n, "spread": u}.
  int splitInto = kNoIndex;
  int splitCount = 0;
  float splitSpread = 0.0f;
  // --- M4.5 Carrier and bosses ---
  // Launches (Carrier): while alive it launches launchCount units of
  // launchInto every launchEvery seconds (the first after launchEvery), up to
  // launchTotal over its life; killed by damage it releases every child it
  // has not launched yet (landing releases none). Sets kTraitCarrier. JSON:
  // "launches": {"enemy": id, "count": n, "every": s, "total": n}.
  int launchInto = kNoIndex;
  int launchCount = 0;
  float launchEvery = 0.0f;
  int launchTotal = 0;
  // Boss (PLAN §5.5 star): one big unit per enemy planet, sent by a wave's
  // {"lane", "boss": true} entry. JSON: "boss": {"name": "Hive Queen"}; it
  // always has an HP bar. Its behaviour comes from the ordinary blocks
  // (launches, shield, regrow...).
  bool boss = false;
  std::string name;  // display name (bosses); empty = the id

  // BRIEF §6 landing damage.
  float land_damage(int remainingLayers) const {
    return flatLandDamage ? landDamage : landDamagePerLayer * static_cast<float>(remainingLayers);
  }
};

struct CurvePoint {
  float x = 0.0f;
  float y = 0.0f;
};

struct SpawnDef {
  int lane = kNoIndex;   // index into the wave set's planet lanes
  int enemy = kNoIndex;  // index into ContentDB::enemies (kNoIndex for a planet budget)
  int count = 0;
  // M4.3 "fromPlanet": a budget of `count` units filled from the spawn table of
  // this enemy planet (index into ContentDB::enemyPlanets, the lane's owner).
  // Rolled once per run (World::rolledSpawns); the spawner never sees it.
  int planet = kNoIndex;
  // M4.6 Shipyard: a row of the lane owner's big launch that replaced its
  // budget in this wave (rolledSpawns only; never scaled like a budget).
  bool bigLaunch = false;
};

// M2.10: a volley of falling objects in a wave: `count` objects released
// evenly from startSeconds over `seconds`, each on bearing +- spread (seeded).
struct VolleyDef {
  int falling = kNoIndex;  // index into ContentDB::falling
  float bearing = 0.0f;    // rad, world
  float spread = 0.0f;     // rad, +- around the bearing
  int count = 0;
  float startSeconds = 0.0f;
  float seconds = 0.0f;
};

struct ForecastDef {
  int exactAhead = 1;
  int iconsAhead = 3;
};

struct WaveDef {
  int wave = 0;  // 1-based number
  float lightMult = 1.0f;
  float spawnSeconds = 0.0f;  // spawns are spread over this long
  std::vector<SpawnDef> spawns;
  std::vector<VolleyDef> volleys;  // M2.10 ("falling" in JSON)
  ForecastDef forecast;
};

// M4.2 enemy planet (content/enemy_planets/*.json). While alive it multiplies
// the beam strength by `dim`; it is damaged shield first, then HP.
struct EnemyPlanetDef {
  std::string id;
  std::string name;  // display name (defaults to the id)
  float hp = 0.0f;
  float shield = 0.0f;   // absorbed before HP; never regenerates (M4.2)
  float dim = 1.0f;      // beam multiplier while alive, (0, 1]
  float radius = 0.0f;   // world units; also its shadow disc
  float reward = 0.0f;   // M4.4: stardust paid when it is destroyed
  std::vector<int> favors;  // enemy indices it favours (Map view icons); from spawnTable when it has one
  // M4.3 weighted spawn table: a "fromPlanet" budget draws each unit from it.
  struct SpawnWeight {
    int enemy = kNoIndex;  // index into ContentDB::enemies
    float weight = 0.0f;   // > 0
  };
  std::vector<SpawnWeight> spawnTable;
  // --- M4.5 planet gimmicks (each optional, selected by its JSON block) ---
  int boss = kNoIndex;  // enemy index of its boss ("boss": id), sent by {"lane", "boss": true} wave entries
  // Hive "spawnCurve": [[hpFraction, countMult], ...] (x ascending in 0..1,
  // clamped at the ends): the counts of its budget entries in a wave are
  // multiplied by the curve at its HP fraction when the wave starts.
  std::vector<CurvePoint> spawnCurve;
  // Forge "shell": {"aboveHp": f, "damageMult": m}: while its HP fraction is
  // above f every hit (shield and HP) is multiplied by m.
  float shellAbove = 1.0f;
  float shellMult = 1.0f;
  // Veil "veiled": true: the forecast hides its lane (no bearing, no icons)
  // for every wave it is not scouted through.
  bool veiled = false;
  // Garden "regrow": {"hpPerSecond": r, "pauseSeconds": s}: while a wave runs
  // it regains r HP per second (never above hp) once s seconds have passed
  // since it last took damage.
  float regrowPerSec = 0.0f;
  float regrowPause = 0.0f;
  // --- M4.6 planet gimmicks (each optional, selected by its JSON block) ---
  // Shipyard "bigLaunch": {"every": n, "spawns": [{"enemy": id, "count": c}]}:
  // in every wave whose number is a multiple of n its budget entries are
  // replaced by these units (rolled at run start like any budget, so the
  // forecast shows them as soon as the wave is in reach). Its enemies are
  // also favoured (after the spawn table's).
  struct LaunchRow {
    int enemy = kNoIndex;  // index into ContentDB::enemies
    int count = 0;
  };
  int bigLaunchEvery = 0;  // 0 = no big launch
  std::vector<LaunchRow> bigLaunch;
  // Comet "orbit": {"degPerSecond": w}: it circles the home planet at its
  // sector distance, starting on its lane's bearing, and its lane turns with
  // it. It moves only while a wave's spawn window runs (World::orbitClock), so
  // the bearing any future wave starts at is known (rad/s in memory).
  float orbitSpeed = 0.0f;
  // Bastion "moons": {"count": n, "hp": h, "orbitRadius": d, "radius": r}:
  // n moons at d from its centre (moon 0 faces home, the rest evenly spaced);
  // while any lives the planet takes no damage and every hit goes to the
  // living moon nearest where it lands.
  int moonCount = 0;
  float moonHp = 0.0f;
  float moonOrbit = 0.0f;
  float moonRadius = 0.0f;
  VisualDef visual;
};

// M4.2: one enemy planet of a wave set's sector. It sits on its lane's bearing
// `distance` (+- a seeded `distanceJitter`) from the home planet and owns the
// lane: the wave set's spawns on that lane come from it.
struct SectorPlanetDef {
  int planet = kNoIndex;  // index into ContentDB::enemyPlanets
  int lane = kNoIndex;    // index into the wave set's planet lanes
  float distance = 0.0f;
  float distanceJitter = 0.0f;
};

struct WaveSetDef {  // one file under content/waves/
  std::string id;
  int planet = kNoIndex;
  int sun = kNoIndex;
  float autoStartSeconds = 0.0f;  // 0 = off
  float startStardust = -1.0f;    // M2.10: < 0 = the planet's startStardust (demo sets may start richer)
  std::vector<WaveDef> waves;
  std::vector<SectorPlanetDef> sector;  // M4.2: empty = no enemy planets (every lane always sends)
  int enrageAfterWaves = -1;  // M4.7: sector "enrageAfterWaves"; < 0 = rules.enrage.afterWaves
  // M4.5 "extraLanes": lanes this wave set adds to whichever home planet plays
  // it (after the planet's own), so a four-planet sector runs on a two-lane
  // planet without changing the planet or any other wave set. hosts[p] is
  // planet p with them appended (built by the loader; empty without extras);
  // World::planet points there.
  std::vector<LaneDef> extraLanes;
  std::vector<PlanetDef> hosts;
  const PlanetDef* host(const std::vector<PlanetDef>& planets, int p) const {
    if (p < 0) return nullptr;
    if (!hosts.empty()) return static_cast<size_t>(p) < hosts.size() ? &hosts[static_cast<size_t>(p)] : nullptr;
    return static_cast<size_t>(p) < planets.size() ? &planets[static_cast<size_t>(p)] : nullptr;
  }
};

// M2.7 instability (rules.json "instability", optional; without it drills
// never overheat). Global level = max(0, curve(load) - cooling), where load is
// the sum of the instability weights of the running drills and cooling the
// sum of the coolers' cooling. While the level is above `threshold`, every
// running drill gains heat at riseBase + risePerExcess * (level - threshold)
// per second; at heat 1 it overheats and stops for overheatSeconds (heat back
// to 0 when it restarts). At or below the threshold heat falls at decayPerSec.
// Nothing is ever damaged.
struct InstabilityDef {
  std::vector<CurvePoint> curve;  // x ascending; linear between points, extended past the last
  float threshold = 1.0f;
  float riseBase = 0.1f;
  float risePerExcess = 0.5f;
  float decayPerSec = 0.1f;
  float overheatSeconds = 10.0f;
};

// M2.11 bent aim (rules.json "aim", optional; DESIGN Q33 default "re-aim
// between waves"). Aim-mounted towers fire along slot normal + offset. Without
// the block any offset within +-kMaxAimOffsetDeg is allowed and SetAim is free
// at any time (the M1 behaviour).
struct AimRulesDef {
  std::vector<float> offsets;        // rad, ascending; offsets snap to the nearest (empty = free)
  float reaimCostFrac = 0.0f;        // SetAim costs this fraction of the building's cost
  bool reaimBetweenWavesOnly = false;  // SetAim refused (WrongPhase) while a wave runs
};

// M2.11 focus fire (rules.json "focus", optional; DESIGN Q34). Where the aim
// axes of two or more aim-mounted towers cross within their ranges a focus
// point forms in the planet frame. A hit inside its zone (radius `radius`)
// from a feeding tower deals x(1 + min(bonusPerExtra x (feeders - 1), cap)).
// Two or more beam towers (Sun Lens) feeding one zone merge into one beam
// beyond it with summed power that pierces. Without the block there is no bonus
// and no merge (points are still solved, for the UI).
struct FocusRulesDef {
  float bonusPerExtra = 0.0f;  // +25% = 0.25 per feeding tower beyond the first
  float cap = 0.0f;            // total bonus cap (0.5 = +50%)
  float radius = 50.0f;        // zone radius; crossings closer than this merge into one point
  float minAltitude = 10.0f;   // crossings lower than this above the surface are ignored
  bool lensMerge = false;
  // Towers feeding a zone pick targets inside it before any other (then by
  // their targeting mode), as players expect focus fire to do (toy D7).
  bool preferZone = false;
};

// M4.4 endless (rules.json "endless", optional). Each time the wave set loops
// (endless after victory, or a sector run whose planets outlive its last wave)
// enemies are hpMultPerLoop times tougher and every spawn entry sends
// countMultPerLoop times more units, compounding per loop.
struct EndlessRulesDef {
  float hpMultPerLoop = 1.25f;
  float countMultPerLoop = 1.15f;
};

// M4.7 enrage (rules.json "enrage", optional; off when afterWaves is 0). The
// run pacing clock of a sector run: once the run has played afterWaves waves
// (every loop counted), every later wave is "enraged" by one more step while
// enemy planets live. Each step multiplies the living planets' budget counts
// by countMultPerWave and enemy toughness by toughnessMultPerWave,
// compounding, on top of the M4.4 loop scaling. Known from the wave number
// alone, so the forecast shows it ahead. A wave set's sector may set its own
// "enrageAfterWaves".
struct EnrageRulesDef {
  int afterWaves = 0;
  float countMultPerWave = 1.0f;
  float toughnessMultPerWave = 1.0f;
};

// --- M5.1 active weapons (content/weapons/*.json, DECISIONS Q26/Q27) ---------
// The player's one weapon per run, picked before the first wave. It never
// fires on its own (Q2): only the FireWeapon command fires it. Each shot uses
// a charge; spent charges come back one at a time after `cooldown` seconds,
// counted rules.lightChargeMult times faster while the weapon's mount is lit
// and unshaded (Q25). A skill tree of kWeaponBranches branches of
// kWeaponNodes nodes changes the stats: effective = (base + adds) x muls.
inline constexpr int kWeaponBranches = 3;
inline constexpr int kWeaponNodes = 4;
// Mount: fires along the weapon mount's normal, so rotation aims it (Q9,
// the Slingshot). Free: fires at any bearing the command names.
enum class WeaponAim : uint8_t { Mount, Free };
// M5.2: pierce (extra enemies a projectile passes through), shots (projectiles
// per FireWeapon, fanned spreadDeg apart) and speed (> 0: the weapon launches
// real projectiles into the projectile pool instead of the instant M5.1 shot).
// M5.8: salvo (missiles per mark, whole number >= 1) and delay (seconds from
// a batch's first mark to its automatic launch) are read by marking weapons.
// M5.9 orbit weapons: altitude (the highest altitude the player may set,
// world units above the surface), arc (full firing arc in degrees around the
// satellite's outward normal) and sweep (a multiplier on the altitude's
// sweep curve; 1 by default).
enum class WeaponStat : uint8_t {
  Damage, Cooldown, Charges, Range, Splash, Pierce, Shots, Speed, Salvo, Delay,
  Altitude, Arc, Sweep,  // M5.9
  Count
};
inline constexpr int kWeaponStatCount = static_cast<int>(WeaponStat::Count);
const char* weapon_stat_name(WeaponStat stat);  // JSON name ("cooldown")

struct WeaponStats {
  float v[kWeaponStatCount] = {};
  float operator[](WeaponStat s) const { return v[static_cast<int>(s)]; }
  float& operator[](WeaponStat s) { return v[static_cast<int>(s)]; }
};

struct WeaponModifier {
  WeaponStat stat = WeaponStat::Damage;
  ModOp op = ModOp::Mul;
  float value = 1.0f;
};

struct WeaponNodeDef {
  std::string id;
  std::string name;
  int cost = 1;  // skill points
  std::vector<WeaponModifier> mods;
};

struct WeaponBranchDef {
  std::string id;
  std::string name;
  std::vector<WeaponNodeDef> nodes;  // kWeaponNodes, unlocked in order
};

struct WeaponDef {
  std::string id;
  std::string name;
  std::string description;
  WeaponAim aim = WeaponAim::Mount;
  DamageType damageType = DamageType::Kinetic;
  WeaponStats base;  // charges is a whole number >= 1
  std::vector<WeaponBranchDef> branches;  // kWeaponBranches
  VisualDef visual;
  // M5.2 pull-to-power (the Slingshot): FireWeapon carries a power in [0, 1]
  // (how far the player pulled); range and speed scale linearly from
  // minRange / minSpeed (fractions of the stat) at power 0 to the full stat
  // at power 1. Without the block every shot is full power.
  bool hasPower = false;
  float minRange = 1.0f;
  float minSpeed = 1.0f;
  float spread = 0.0f;  // rad between neighbouring shots of one volley (shots > 1)
  // M5.8 marking weapons (Target Missiles), the "marks" block: the MarkTarget
  // command places a mark (one charge each, so `charges` is the mark cap);
  // `delay` after a batch's first mark (or at FireWeapon = LAUNCH) every mark
  // gets `salvo` homing missiles from the planet that blow up with `splash`.
  bool marks = false;
  float missileSpeed = 260.0f;  // world units / s
  float missileTurn = 4.0f;     // rad / s the missile may turn
  float salvoSpread = 0.0f;     // rad between neighbouring launch points of one mark's salvo
  // M5.9 orbit weapons (the Orbital Gun), the "orbit" block: a satellite at
  // the planet-local mount angle (it turns with the planet) at a player-set
  // altitude in [minAltitude, stats.altitude]. Curves over the altitude
  // (x ascending, linear between points, clamped past the ends): sweep = the
  // barrel's slew speed (rad/s, x stats.sweep), reach = x stats.range, damage
  // = x stats.damage. It fires only on FireWeaponAt (a tap inside its arc) or
  // FireWeapon (along the barrel).
  bool orbit = false;
  float minAltitude = 0.0f;
  float startAltitude = 0.0f;
  std::vector<CurvePoint> sweepCurve;   // rad / s
  std::vector<CurvePoint> reachCurve;   // multiplier on range
  std::vector<CurvePoint> damageCurve;  // multiplier on damage
};

// M5.9: piecewise-linear curve value at x (clamped past the ends; 1 when empty).
float curveValue(const std::vector<CurvePoint>& curve, float x);

// rules.json "weapons" (optional).
struct WeaponRulesDef {
  int skillPointEveryLevels = 2;  // Q27: one skill point every second level-up
  float mount = -1.57079632679489662f;  // rad, planet-local angle of the weapon mount ("up" at rotation 0)
  float minCooldown = 0.1f;             // seconds; upgrades never go below it
};

// M5.6 XP and level-ups (rules.json "xp", optional; without "toNext" there is
// no levelling). Kills pay EnemyDef::xp x killMult, a destroyed enemy planet
// pays planetKill. Level L -> L + 1 needs toNext[L - 1] XP; past the table
// each step needs the last one x growth (compounding). Every level-up also
// goes through weaponLevelUp (M5.1), which pays a skill point on every
// rules.weapons.skillPointEveryLevels-th one.
struct XpRulesDef {
  float killMult = 1.0f;
  float planetKill = 0.0f;
  std::vector<float> toNext;
  float growth = 1.25f;
};

struct CardRulesDef {  // M5.7 rules.json "cards"
  float interestCap = 40.0f;  // most stardust the interest stat pays per cleared wave
};

// Light motes (rules.json "motes"): sparks of light that pop up in the sun
// beam during waves; a tap collects one for a little stardust (systems/motes.h).
struct MoteRulesDef {
  bool enabled = false;
  float everyMin = 6.0f, everyMax = 12.0f;  // seconds between spawns (seeded, own stream)
  float lifetime = 5.0f;                     // seconds a mote stays before it fades
  float value = 3.0f;                        // stardust per mote
  float distMin = 60.0f, distMax = 260.0f;   // above the surface, along the beam
  int maxAlive = 3;                          // at most this many at once
};

struct RulesDef {  // content/rules.json: global tunables
  int tickRate = 30;
  float killBounty = 1.0f;  // multiplier on EnemyDef::bounty
  float minDamageMult = kHardMinDamageMult;
  float lightChargeMult = 2.0f;
  float spawnRadius = 0.0f;   // lane enemies spawn at this distance
  float spawnJitter = 0.0f;   // rad, +- around the lane bearing for lane enemies
  float surfaceTimeEaseSeconds = 0.0f;
  float elevatedRangeBonus = 0.15f;  // M2.1: +15% range on the elevated ring
  // M2.2: once any path of a building is above this tier, every other path
  // is capped at it (default 2: one path may reach the top, the other stops at 2).
  int upgradeExclusiveTier = 2;
  float fallingWarnSeconds = 3.0f;  // M2.10: falling objects are telegraphed this long before impact
  InstabilityDef instability;  // M2.7
  AimRulesDef aim;      // M2.11
  FocusRulesDef focus;  // M2.11
  float weakWindow = 8.0f * 3.14159265358979323846f / 180.0f;  // M2.4: rad, default weak-point window
  // M2.4: true = only shots from precision towers (the Lance) can hit a weak
  // point; every other tower's hits on a weak-point enemy are body hits.
  bool weakPointPrecisionOnly = true;
  // M4.2: the product of the living enemy planets' dim factors never goes below this.
  float beamDimFloor = 0.2f;
  // M4.3 scouting an enemy planet: costs scoutCost stardust and shows the
  // counts of its next scoutWaves waves (from the next one) in the forecast.
  float scoutCost = 30.0f;
  // M4.3: spawn table entries with at least this share of the weight are the
  // planet's favoured enemies (Map view icons).
  float favorShare = 0.25f;
  int scoutWaves = 3;
  EndlessRulesDef endless;  // M4.4
  EnrageRulesDef enrage;    // M4.7
  WeaponRulesDef weapons;   // M5.1
  XpRulesDef xp;            // M5.6
  CardRulesDef cards;       // M5.7
  MoteRulesDef motes;       // light motes (touch pass)
};

// --- M5.6 level-up cards (content/cards/*.json) -------------------------------
// A level-up offers kCardOfferSize cards drawn by weight from the seeded card
// stream; the player picks one (PickCard). Effects are generic stat modifiers:
// building stats multiply the slot multipliers recomputeLayout derives (only
// for buildings matching `kinds` / `building`), world stats are read by the
// systems that use them (World::cardMods), Stardust and PlanetHp apply once per
// pick. No card id appears in engine code.
//
// M5.7 adds world stats (each read by the system that owns the number):
// rotationSpeed (planet max spin and acceleration), shieldWidth / shieldEnergy
// (every Shield's arc and full energy), drillHeat (heat rise of overheating
// drills), cooling (coolers), activeCooldown (tower actives), lightCharge
// (rules.lightChargeMult, the lit recharge speed-up), litDamage (a building
// stat: damage while the site is lit and unshaded), weaponDamage / weaponCooldown /
// weaponCharges (the M5.1 weapon), planetRegen (HP/s during waves), scoutCost,
// xpGain, interest (share of the banked stardust paid when a wave is cleared,
// at most rules.cards.interestCap).
enum class CardStat : uint8_t {
  Damage, FireRate, Range, Income, BeamWidth, PlanetHp, Stardust,
  RotationSpeed, ShieldWidth, ShieldEnergy, DrillHeat, Cooling, ActiveCooldown, LightCharge, LitDamage,
  WeaponDamage, WeaponCooldown, WeaponCharges, PlanetRegen, ScoutCost, XpGain, Interest, Count
};
inline constexpr int kCardStatCount = static_cast<int>(CardStat::Count);
// Building stats multiply the slot multipliers (filter `kinds` / `building`).
inline constexpr bool cardBuildingStat(CardStat s) {
  return s == CardStat::Damage || s == CardStat::FireRate || s == CardStat::Range || s == CardStat::Income ||
         s == CardStat::LitDamage;
}
// Applied once per pick (not a lasting modifier).
inline constexpr bool cardOnPickStat(CardStat s) { return s == CardStat::PlanetHp || s == CardStat::Stardust; }
// "add" stats (per stack, summed); every other stat takes "mul" (per stack, multiplied).
inline constexpr bool cardAddStat(CardStat s) {
  return cardOnPickStat(s) || s == CardStat::WeaponCharges || s == CardStat::PlanetRegen || s == CardStat::Interest;
}
inline constexpr int kCardOfferSize = 3;
inline constexpr int kMaxCardStacks = 50;
inline constexpr uint32_t kMaxCards = 256;

struct CardEffect {
  CardStat stat = CardStat::Damage;
  ModOp op = ModOp::Mul;  // cardAddStat(stat) ? Add : Mul
  float value = 1.0f;     // per stack
  uint32_t kinds = ~0u;   // building stats: bit per BuildingKind it affects
  int building = kNoIndex;  // building stats: only this building (index), else every kind in `kinds`
};

struct CardDef {
  std::string id;
  std::string name;
  std::string text;      // what the card does, shown on the card
  float weight = 1.0f;   // draw weight while eligible
  int maxStacks = 1;     // 0 = unlimited
  bool evolution = false;  // drawn only once its prerequisites were met (sticky unlock)
  std::vector<CardEffect> effects;
  struct Need {
    int card = kNoIndex;  // index into ContentDB::cards
    int stacks = 1;       // stacks the player must hold (that card's maxStacks for "max")
  };
  std::vector<Need> requiresCards;
  std::vector<int> requiresBuildings;  // building indices that must stand on the planet
  bool hasRequirements() const { return !requiresCards.empty() || !requiresBuildings.empty(); }
};

// --- M5.4 planet abilities (content/abilities/*.json) ------------------------
// One ability per run, picked before the first wave (SelectAbility) and
// locked once a wave runs. Only the ActivateAbility command fires it (Q2).
// After activation the effects run for `duration` seconds and the ability
// recharges over `cooldown` seconds (counted from the activation), faster
// with the planet's light: rate = 1 + (lightChargeMult - 1) x World::channel
// (the lit, unshaded share of the solar panel capacity), so a planet whose
// panels sit in the beam recharges up to lightChargeMult x faster. An ability
// is a list of generic effects; the engine reads effect kinds, never ids.
enum class AbilityEffectKind : uint8_t {
  Ring,          // a damaging ring sweeping from the surface out to `reach` over the duration; hits each enemy once
  Slow,          // enemies (and with `falling`, falling objects) within `reach` slowed by `amount` while it runs
  Push,          // at activation: enemies within `reach` pushed `amount` world units outward
  StripShields,  // at activation: enemies within `reach` lose their shield
  // M5.5:
  Spin,          // while it runs: the planet's top spin speed x `amount`, its spin acceleration x `accel`
  Meteor,        // `count` meteors strike around the commanded target point over the duration (targeted)
  LightArc,      // while it runs: the lit arc reaches `amount` rad further on each side of the beam
  Count
};
const char* ability_effect_kind_name(AbilityEffectKind kind);  // JSON name ("ring")
inline constexpr int kMaxAbilityMeteors = 32;  // M5.5: meteors per Meteor effect at most

struct AbilityEffectDef {
  AbilityEffectKind kind = AbilityEffectKind::Ring;
  float reach = 0.0f;   // altitude above the surface it covers; 0 = everywhere
  float damage = 0.0f;  // Ring: per enemy hit
  DamageType damageType = DamageType::Energy;
  float amount = 0.0f;  // Slow: speed fraction taken off (0..kMaxSlow); Push: distance;
                        // Spin: top speed multiplier; LightArc: extra lit arc per side (rad)
  bool falling = false; // Slow: falling objects too
  // M5.5
  float accel = 0.0f;   // Spin: acceleration multiplier (defaults to `amount`)
  int count = 0;        // Meteor: meteors, struck one after another over the duration
  float radius = 0.0f;  // Meteor: blast radius of each meteor (reaches enemy discs)
  float spread = 0.0f;  // Meteor: meteors land within this distance of the target
};

struct AbilityDef {
  std::string id;
  std::string name;
  std::string description;
  float cooldown = 30.0f;  // seconds at 1x, from the activation
  float duration = 0.0f;   // seconds the effects run (0 = instant only)
  bool lightCharged = true;
  bool targeted = false;   // M5.5 (derived): an effect needs a target point (Meteor)
  std::vector<AbilityEffectDef> effects;
  VisualDef visual;
};

// M6.1 satellites (content/satellites/*.json). They sit on the home planet's
// orbit ring and work by kind; each runs at full strength while lit
// (pointLit at its own position) and at `darkMult` of it otherwise.
//  Laser: instant shot at the nearest enemy within `range`, `fireRate` per second.
//  Field: enemies within `range` are slowed by `slow` while inside.
//  Sail:  earns `income` stardust per second x beam strength (a panel in orbit).
enum class SatelliteKind : uint8_t { Laser, Field, Sail };
struct SatelliteDef {
  std::string id;
  std::string name;
  std::string description;
  SatelliteKind kind = SatelliteKind::Laser;
  float cost = 0.0f;
  float range = 0.0f;
  float damage = 0.0f;
  float fireRate = 0.0f;
  DamageType damageType = DamageType::Energy;
  float slow = 0.0f;
  float income = 0.0f;
  float darkMult = 0.5f;
  VisualDef visual;
};

struct ContentDB {
  RulesDef rules;
  DamageRulesDef damage;  // M2.3
  std::vector<PlanetDef> planets;
  std::vector<SunDef> suns;
  std::vector<BuildingDef> buildings;
  std::vector<EnemyDef> enemies;
  std::vector<WaveSetDef> waveSets;
  std::vector<FallingDef> falling;  // M2.10
  std::vector<EnemyPlanetDef> enemyPlanets;  // M4.2
  std::vector<WeaponDef> weapons;  // M5.1
  std::vector<CardDef> cards;                // M5.6
  std::vector<AbilityDef> abilities;         // M5.4
  std::vector<SatelliteDef> satellites;      // M6.1

  // id -> index, kNoIndex when unknown.
  int planet_index(const std::string& id) const { return lookup(planetIds, id); }
  int sun_index(const std::string& id) const { return lookup(sunIds, id); }
  int building_index(const std::string& id) const { return lookup(buildingIds, id); }
  int enemy_index(const std::string& id) const { return lookup(enemyIds, id); }
  int wave_set_index(const std::string& id) const { return lookup(waveSetIds, id); }
  int falling_index(const std::string& id) const { return lookup(fallingIds, id); }  // M2.10
  int enemy_planet_index(const std::string& id) const { return lookup(enemyPlanetIds, id); }  // M4.2
  int weapon_index(const std::string& id) const { return lookup(weaponIds, id); }  // M5.1
  int card_index(const std::string& id) const { return lookup(cardIds, id); }  // M5.6
  int ability_index(const std::string& id) const { return lookup(abilityIds, id); }  // M5.4
  int satellite_index(const std::string& id) const { return lookup(satelliteIds, id); }  // M6.1

  // Enemy indices from `enemy` down its popsInto chain, itself first
  // (drifter_green -> {green, blue, red}). Empty for an invalid index.
  std::vector<int> layer_chain(int enemy) const;

  // M2.8 home planets: true when `planet` can host wave set `waveSet` in place
  // of the wave set's own planet. Spawns hold lane INDICES resolved against the
  // wave set's planet, so the host must have the same lane ids in the same order.
  bool planet_fits_wave_set(int waveSet, int planet) const;

  std::unordered_map<std::string, int> planetIds, sunIds, buildingIds, enemyIds, waveSetIds;
  std::unordered_map<std::string, int> fallingIds;  // M2.10
  std::unordered_map<std::string, int> enemyPlanetIds;  // M4.2
  std::unordered_map<std::string, int> weaponIds;  // M5.1
  std::unordered_map<std::string, int> cardIds;         // M5.6
  std::unordered_map<std::string, int> abilityIds;      // M5.4
  std::unordered_map<std::string, int> satelliteIds;    // M6.1

 private:
  static int lookup(const std::unordered_map<std::string, int>& m, const std::string& id) {
    const auto it = m.find(id);
    return it == m.end() ? kNoIndex : it->second;
  }
};

}  // namespace orbitfall
