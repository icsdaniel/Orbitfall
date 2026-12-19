#pragma once
// World: all simulation state. Systems are free functions over World.
// Anything that affects future ticks must be included in hashWorld().
#include <cstdint>
#include <vector>

#include "content/content.h"
#include "sim/commands.h"
#include "sim/entity_pools.h"
#include "sim/events.h"
#include "sim/rng.h"
#include "spatial/grid.h"
#include "systems/shadows.h"
#include "systems/planet_abilities.h"
#include "systems/weapons.h"

namespace orbitfall {

constexpr int kTickRate = 30;
constexpr float kFixedDt = 1.0f / static_cast<float>(kTickRate);
constexpr float kMaxTimeScale = 8.0f;

// Load-time settings. Capacities are reserved once in initWorld.
struct SimConfig {
  uint32_t seed = 1;
  uint32_t commandCapacity = 1024;  // pending commands before the queue grows
  uint32_t eventCapacity = 1024;    // undrained events before the queue grows
  uint32_t commandLogCapacity = 16384;  // logged commands before the replay log grows
  uint32_t enemyCapacity = 16384;       // fixed; spawns beyond it are refused
  uint32_t projectileCapacity = 32768;  // fixed; shots beyond it are refused
  uint32_t fallingCapacity = 4096;      // M2.10: fixed; falling objects beyond it are refused
  // Loaded content; must outlive the world. nullptr gives the bare M0 sim.
  const ContentDB* content = nullptr;
  // Wave set to play (index into content->waveSets); it names the planet and
  // the sun. kNoIndex (or no wave sets) gives a sandbox run on `planet`/`sun`.
  int waveSet = 0;
  int planet = 0;
  int sun = 0;
  // M2.8 home planets: with a wave set, play it on this planet instead of the
  // wave set's own (kNoIndex = the wave set's planet). Ignored unless
  // ContentDB::planet_fits_wave_set says the planet has the wave set's lanes.
  int planetOverride = kNoIndex;
};

// Run phase; the values are the binding's get_phase().
enum class Phase : uint8_t { Intermission = 0, Wave = 1, Won = 2, Lost = 3 };

// Slot flag bits (BuildingSlot::flags), also the binding's get_slot_flags().
enum SlotFlag : uint8_t {
  kSlotLit = 1u << 0,        // inside the sun beam
  kSlotShaded = 1u << 1,     // inside the beam but in an enemy's shadow
  kSlotHasTarget = 1u << 2,  // a tower with an enemy in arc and range
  kSlotShieldOffline = 1u << 3,  // M2.10: a shield at 0 energy, recharging
  kSlotLensMerged = 1u << 4,     // M2.11: a Lens whose beam merged at a focus point this tick
};

// One entry per slot of the planet's ring. Buildings are few, so this is a
// plain array indexed by slot (BRIEF §5.3), in planet-local order: slot i sits
// at local angle 2*pi*i/N.
//
// M2.1: a building of footprint w anchored on slot i covers slots i..i+w-1
// (wrapping). Only the anchor holds `type`; every covered slot holds `anchor`.
// A "site" index addresses both rings: site = slot + layer * ringSlots, so the
// ground ring keeps its M1 indices and elevated slot i is site N + i.
struct BuildingSlot {
  int16_t type = -1;       // index into ContentDB::buildings, -1 = empty or not the anchor
  uint8_t mode = 0;        // TargetingMode
  uint8_t flags = 0;       // SlotFlag bits, refreshed every tick
  float aimOffset = 0.0f;  // rad, added to the slot normal to get the aim axis
  float cooldown = 0.0f;   // seconds until the next shot
  int16_t anchor = -1;     // site of the building covering this slot, -1 = free
  uint8_t width = 0;       // anchors only: the building's footprint
  // Derived by recomputeLayout whenever the layout changes (not hashed):
  // elevated bonus and adjacency auras, as multipliers on the definition.
  float rangeMult = 1.0f;
  float fireRateMult = 1.0f;
  float damageMult = 1.0f;
  float incomeMult = 1.0f;
  uint8_t tiers[kUpgradePaths] = {0, 0};  // M2.2: bought tiers per upgrade path (anchors)
  // M2.10 shields: energy left, and recharge progress (seconds at 1x) while offline.
  float energy = 0.0f;
  float charge = 0.0f;
  // M2.7 drills (anchors): heat 0..1 (overheats at 1) and the seconds left of
  // an overheat shutdown (0 = running). Never damage: only uptime.
  float heat = 0.0f;
  float overheat = 0.0f;
  // --- M2.6 ---
  // Derived by recomputeLayout (not hashed): camo detection (0..1) and the
  // multiplier on damage dealt to shields, from adjacency auras.
  float detect = 0.0f;
  float shieldDamageMult = 1.0f;
  float litDamageMult = 1.0f;  // M5.7 cards: damage while the site is lit and unshaded (derived)
  // State (hashed): camo miss accumulator (every 1/missChance-th undetected
  // shot misses, deterministic), beam ramp time on `beamTarget`, active
  // ability cooldown and time left.
  float missAcc = 0.5f;
  float ramp = 0.0f;
  uint32_t beamTarget = 0xFFFFFFFFu;
  float activeCooldown = 0.0f;
  float activeTime = 0.0f;
};

// M2.6: one Sun Lens beam drawn this tick (derived, not hashed).
struct BeamShot {
  uint16_t site = 0;
  float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;  // tower -> target, world space
  float power = 0.0f;       // ramp x channel factor x active multiplier
  bool overcharged = false;
  // M2.11: a merged Lens beam (from a focus point outward, summed power of
  // every feeding Lens; `site` is the first feeder).
  bool merged = false;
};

// M2.11 focus point: where the aim axes of two or more aim-mounted towers
// cross within their ranges (BRIEF §6). Planet-local, so it turns with the
// planet; derived by solveFocus whenever the layout or an aim changes (not
// hashed: a pure function of hashed state).
inline constexpr int kMaxFocusFeeders = 8;
inline constexpr uint32_t kMaxFocusPoints = 64;
struct FocusPoint {
  float x = 0.0f, y = 0.0f;  // planet-local centre
  float radius = 0.0f;       // zone radius
  uint8_t feeders = 0;       // towers whose axis feeds this zone
  uint8_t lenses = 0;        // of which beam towers (Sun Lens)
  uint16_t pairs = 0;        // axis crossings merged into this point
  uint16_t sites[kMaxFocusFeeders] = {};
};

// One adjacency link (M2.1), for the Build view: `source` buffs `target`.
struct AuraLink {
  uint16_t source = 0;  // site of the aura building
  uint16_t target = 0;  // site of the building it affects
  uint8_t stat = 0;     // AuraStat
  float amount = 0.0f;
};

// M4.2: one enemy planet of the run's sector (World::enemyPlanets). Fixed on
// its lane's bearing; damaged shield first, then HP (damageEnemyPlanet).
struct EnemyPlanetState {
  int16_t def = -1;   // index into ContentDB::enemyPlanets
  int16_t lane = -1;  // index into the home planet's lanes
  float x = 0.0f, y = 0.0f;  // world position (home planet at the origin)
  float hp = 0.0f;
  float shield = 0.0f;
  bool alive = false;
  int16_t scoutedThrough = -1;  // M4.3: 0-based index of the last wave whose counts scouting shows
  // M4.5 gimmicks: seconds since it last took damage (Garden regrow), and the
  // count multiplier on its budget entries, fixed when a wave starts (Hive).
  float calm = 0.0f;
  float spawnMult = 1.0f;
  // M4.6: centre distance from home (after the layout jitter; a Comet keeps it
  // as it circles), and the HP of each Bastion moon (<= 0 = fallen).
  float distance = 0.0f;
  float moonHp[kMaxMoons] = {};
};

// M4.3: a wave's spawn entries as the run plays them (World::rolledSpawns).
struct SpawnSpan {
  const SpawnDef* first = nullptr;
  size_t count = 0;
  const SpawnDef* begin() const { return first; }
  const SpawnDef* end() const { return first + count; }
  size_t size() const { return count; }
  const SpawnDef& operator[](size_t i) const { return first[i]; }
};

// M4.4: one Siege Cannon shell in flight to an enemy planet (World::siegeShells).
// Few and slow, so a fixed array, not a pool; it flies straight at the planet's
// centre and hits on reaching its disc.
inline constexpr uint32_t kMaxSiegeShells = 32;
struct SiegeShell {
  float x = 0.0f, y = 0.0f;    // world position
  float vx = 0.0f, vy = 0.0f;  // world units per second
  float damage = 0.0f;
  int16_t planet = -1;  // index into World::enemyPlanets
  int16_t site = -1;    // firing site
  bool active = false;
};

// Light motes (systems/motes.h): sparks in the sun beam a tap collects.
inline constexpr uint32_t kMaxMotes = 8;
struct Mote {
  float x = 0.0f, y = 0.0f;  // world position
  float ttl = 0.0f;          // seconds left
  float life = 0.0f;         // seconds it lives in all
  float value = 0.0f;        // stardust when collected
  uint32_t id = 0;           // unique in the run (CollectMote names it)
  bool active = false;
};

// M6.1 space layer: one slot of the orbit ring (World::orbit). Satellites are
// few, so a fixed array indexed by orbit slot; slot k sits at planet-local
// angle 2*pi*(k + 0.5)/N, `orbitAltitude` above the surface, and turns with
// the planet. Satellites are never destroyed (DESIGN Q32).
inline constexpr uint32_t kMaxOrbitSlots = 8;
struct OrbitSlot {
  int16_t type = -1;      // index into ContentDB::satellites, -1 = empty
  float cooldown = 0.0f;  // Laser: seconds to the next shot (at full light)
  // Derived each tick by the satellites system (not hashed):
  bool lit = false;       // pointLit at its position
  float flash = 0.0f;     // Laser: seconds left of the last shot's flash (drawing)
  float shotX = 0.0f, shotY = 0.0f;  // Laser: where the last shot hit
};

struct SunPath;

struct World {
  // --- clock ---
  uint32_t seed = 0;
  uint32_t tick = 0;     // ticks completed; a command stamped with this tick applies in the next step
  double simTime = 0.0;  // scaled seconds simulated so far
  float dt = 0.0f;       // scaled dt of the current tick, set by applyCommands

  // --- time scale (0 = paused). Eases from `From` to `Target` over easeTicksTotal ticks. ---
  float timeScale = 1.0f;
  float timeScaleFrom = 1.0f;
  float timeScaleTarget = 1.0f;
  uint32_t easeTicksLeft = 0;
  uint32_t easeTicksTotal = 0;

  // --- latest player input ---
  float rotateInput = 0.0f;  // [-1, 1], consumed by planet rotation (M1.1)

  // --- content (not hashed: fixed for the run) ---
  const ContentDB* content = nullptr;
  const PlanetDef* planet = nullptr;
  const SunDef* sun = nullptr;
  const SunPath* sunPath = nullptr;  // how the bearing moves (systems/sun.h)
  const WaveSetDef* waveSet = nullptr;  // nullptr = sandbox: always in Phase::Wave, no spawner

  // --- sun ---
  float sunBearing = 0.0f;       // rad in [0, 2*pi), world angle the light comes from
  float lightMult = 1.0f;        // the wave's light level
  float beamStrength = 0.0f;     // sun baseStrength * lightMult * beamDimming, set by sunlight
  float beamDimming = 1.0f;      // M4.2: product of the living enemy planets' dim (floored), set by sunlight
  float incomePerSecond = 0.0f;  // stardust/s from lit unshaded panels right now
  float drillIncomePerSecond = 0.0f;  // M2.7: stardust/s from running drills right now

  // --- M2.7 instability (derived every tick by the drills system, not hashed) ---
  float instability = 0.0f;      // global level, max(0, curve(load) - cooling)
  float instabilityLoad = 0.0f;  // summed instability weight of the running drills
  float cooling = 0.0f;          // summed cooling of the coolers right now
  // M2.6: lit, unshaded fraction of the solar panel capacity (0..1), set by
  // sunlight every tick; the Sun Lens channels it.
  float channel = 0.0f;

  // --- planet ---
  float planetRotation = 0.0f;  // rad in [0, 2*pi); world angle = local + this
  float planetAngVel = 0.0f;    // rad/s

  float planetHp = 0.0f;
  float planetHpMax = 0.0f;

  // --- run flow ---
  Phase phase = Phase::Wave;
  uint32_t waveIndex = 0;       // 0-based: the wave being played, or the next one
  uint32_t enemiesSpawned = 0;  // total over the run
  // M2.4 weak points: hits on enemies that have one, over the run (debug overlay).
  uint32_t weakPointHits = 0;  // within the window: weakPoint.mult
  uint32_t bodyHits = 0;       // outside it: weakPoint.bodyMult
  float waveTime = 0.0f;          // sim seconds since the wave started
  float intermissionTime = 0.0f;  // real seconds in this intermission (auto-start)
  std::vector<uint16_t> spawned;  // per spawn entry of the current wave: units out so far
  std::vector<uint16_t> volleysSpawned;  // M2.10: per volley of the current wave: objects out so far

  uint32_t waveCount() const { return waveSet ? static_cast<uint32_t>(waveSet->waves.size()) : 0u; }

  // M4.3: every wave's spawn entries, with each "fromPlanet" budget replaced
  // by the counts rolled from its planet's spawn table at run start (one
  // entry per enemy that came up, in table order). The spawner, the forecast
  // and the bots read these, so the forecast never lies. Wave sets without
  // budgets get a plain copy of their spawns. Hashed only when rolled.
  std::vector<SpawnDef> rolledSpawns;
  std::vector<uint32_t> rolledWaveStart;  // per wave + 1: offsets into rolledSpawns
  bool rolledFromTables = false;
  SpawnSpan waveSpawns(size_t wave) const {
    if (wave + 1 >= rolledWaveStart.size()) return SpawnSpan();
    return SpawnSpan{rolledSpawns.data() + rolledWaveStart[wave], rolledWaveStart[wave + 1] - rolledWaveStart[wave]};
  }

  // True while the wave clock runs: enemies, shots, sun and income advance.
  bool running() const { return content != nullptr && planet != nullptr && phase == Phase::Wave; }

  // --- M4.2 sector: enemy planets, in the wave set's sector order (hashed) ---
  EnemyPlanetState enemyPlanets[kMaxEnemyPlanets];
  uint32_t enemyPlanetCount = 0;
  // --- M4.4 Siege Cannon shells and endless (hashed once used) ---
  SiegeShell siegeShells[kMaxSiegeShells];
  uint32_t siegeShellsFired = 0;  // over the run
  // Times the wave set has looped: after the last wave of a sector run whose
  // planets still live, or in endless after victory (systems/endless.h).
  uint32_t waveLoop = 0;
  bool endless = false;            // the player chose to continue after winning
  // M4.6 Comet orbit clock: orbit seconds when the current (or last started)
  // wave began, and that wave's spawnSeconds. Orbiting planets move only
  // while a wave's spawn window runs, so where any later wave starts is known
  // ahead (sectors.h orbitTime). Hashed with a sector.
  float orbitClock = 0.0f;
  float orbitSpan = 0.0f;
  float enemyToughness = 1.0f;     // derived from waveLoop (not hashed): damage taken is divided by it

  // --- M5.1 the player's active weapon and skill points (systems/weapons.h) ---
  WeaponState weapon;
  // --- M5.4 the run's planet ability (systems/planet_abilities.h) ---
  AbilityState ability;
  // --- M5.6 XP, level-ups and cards (systems/cards.h; hashed) ---
  float xp = 0.0f;             // XP toward the next level (the excess carries over)
  uint32_t level = 1;
  uint32_t pendingLevels = 0;  // level-ups not offered yet (offers are drawn between waves)
  int16_t cardOffer[kCardOfferSize] = {-1, -1, -1};  // card indices on offer
  uint8_t cardOfferCount = 0;  // 0 = no offer open
  std::vector<uint8_t> cardStacks;    // per card: times picked
  std::vector<uint8_t> cardUnlocked;  // per card: prerequisites met at some point (sticky)
  Rng cardRng;                        // its own stream: offers never shift world.rng
  // --- light motes (systems/motes.h); hashed once one was collected ---
  Mote motes[kMaxMotes];
  float moteTimer = 0.0f;      // seconds to the next spawn (0 = roll a new interval)
  uint32_t moteSerial = 0;     // ids handed out so far
  uint32_t motesCollected = 0;
  Rng moteRng;                 // its own stream: motes never shift world.rng
  // Derived from cardStacks by recomputeCardMods (not hashed).
  struct CardMods {
    float beamWidthMult = 1.0f;
    // M5.7 world stats (each read by the system owning the number, cards.h).
    float rotSpeedMult = 1.0f;
    float shieldWidthMult = 1.0f;
    float shieldEnergyMult = 1.0f;
    float drillHeatMult = 1.0f;
    float coolingMult = 1.0f;
    float activeCooldownMult = 1.0f;
    float lightChargeMult = 1.0f;
    float weaponDamageMult = 1.0f;
    float weaponCooldownMult = 1.0f;
    float weaponChargesAdd = 0.0f;
    float planetRegen = 0.0f;  // HP per second while a wave runs
    float scoutCostMult = 1.0f;
    float xpGainMult = 1.0f;
    float interest = 0.0f;     // share of the bank paid on WaveCleared
  } cardMods;
  // The sun beam's width with card modifiers (every reader goes through this).
  float beamWidth() const { return sun != nullptr ? sun->beamWidth * cardMods.beamWidthMult : 0.0f; }

  // --- economy and buildings ---
  float stardust = 0.0f;
  std::vector<BuildingSlot> slots;  // ground ring, sized to the planet's slot count in initWorld
  std::vector<BuildingSlot> elevated;  // M2.1 elevated ring: same size, or empty without that layer
  std::vector<AuraLink> auraLinks;     // derived by recomputeLayout (not hashed)

  // Slots per ring.
  uint32_t slotCount() const { return static_cast<uint32_t>(slots.size()); }
  // Local angle of a slot's centre.
  float slotAngle(uint32_t slot) const {
    return 6.28318530717958647692f * static_cast<float>(slot) / static_cast<float>(slots.size());
  }

  // Sites: both rings in one index space (ground first).
  uint32_t siteCount() const { return static_cast<uint32_t>(slots.size() + elevated.size()); }
  bool siteElevated(uint32_t site) const { return site >= slots.size(); }
  BuildingSlot& site(uint32_t i) { return i < slots.size() ? slots[i] : elevated[i - slots.size()]; }
  const BuildingSlot& site(uint32_t i) const {
    return i < slots.size() ? slots[i] : elevated[i - slots.size()];
  }
  // Local angle of a site: the centre of the footprint for an anchor, else the
  // centre of the slot.
  float siteAngle(uint32_t i) const {
    const uint32_t n = slotCount();
    const uint8_t width = site(i).width;
    const float extra = width > 1 ? 0.5f * static_cast<float>(width - 1) : 0.0f;
    return 6.28318530717958647692f * (static_cast<float>(i % n) + extra) / static_cast<float>(n);
  }
  // Distance of a site from the planet's centre.
  float siteRadius(uint32_t i) const {
    return planet->radius + (siteElevated(i) ? planet->elevatedHeight : 0.0f);
  }

  // --- M6.1 space layer (systems/satellites.h); hashed once one was placed ---
  OrbitSlot orbit[kMaxOrbitSlots];
  uint32_t orbitSlotCount = 0;      // the planet's orbitSlots (<= kMaxOrbitSlots)
  uint32_t satellitesPlaced = 0;    // over the run
  float satelliteIncomePerSecond = 0.0f;  // derived: lit Solar Sails right now
  // Local angle and distance from the centre of orbit slot k.
  float orbitAngle(uint32_t k) const {
    return orbitSlotCount > 0 ? 6.28318530717958647692f * (static_cast<float>(k) + 0.5f) /
                                    static_cast<float>(orbitSlotCount)
                              : 0.0f;
  }
  float orbitRadius() const { return planet != nullptr ? planet->radius + planet->orbitAltitude : 0.0f; }

  // --- determinism bookkeeping ---
  Rng rng;
  uint64_t commandsApplied = 0;
  uint64_t commandDigest = 0;  // running hash of every applied command

  // --- entity pools (fixed capacity from SimConfig, reserved in initWorld) ---
  EnemyPool enemies;
  ProjectilePool projectiles;
  FallingPool falling;  // M2.10

  // --- derived each tick (not hashed) ---
  SpatialGrid grid;              // enemies by position, rebuilt by spatialRebuild
  float maxEnemyRadius = 0.0f;   // largest EnemyDef::size, pads grid queries
  std::vector<ShadeInterval> shade;   // merged shadows in beam space, sorted
  uint32_t shadeCount = 0;
  std::vector<uint32_t> slotTargets;  // per slot: enemy index picked by towerTargeting
  std::vector<BeamShot> beams;        // M2.6: beams fired this tick (reserved per site)
  // M2.11: focus points, recomputed by solveFocus on layout / aim changes only.
  std::vector<FocusPoint> focus;

  // --- replay log (not hashed): every applied command, stamped with the tick
  // it applied on. seed + this log reproduces the run (systems/waves.h). ---
  bool recordCommands = true;
  std::vector<Command> commandLog;

  // --- queues (not hashed: pending input and undrained output) ---
  CommandQueue commands;
  EventQueue events;

  // Emits an event stamped with the current tick.
  void emit(EventType type, int32_t a = 0, int32_t b = 0, float x = 0.0f, float y = 0.0f,
            float value = 0.0f);
};

// Resets `world` to the start state for `config` and reserves all storage.
void initWorld(World& world, const SimConfig& config);

// Content-aware start of a run (what the binding's new_run calls): a world on
// wave set `waveSet` of `content` with default capacities. `content` must
// outlive the world. The 64-bit seed is folded to the sim's 32 bits.
// `planet` (M2.8) picks a home planet other than the wave set's (kNoIndex = its own).
void initWorld(World& world, const ContentDB& content, uint32_t waveSet, uint64_t seed,
               int planet = kNoIndex);

// 64-bit hash of the deterministic state. Equal seed + command log => equal hash.
uint64_t hashWorld(const World& world);

}  // namespace orbitfall
