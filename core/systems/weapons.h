#pragma once
// M5.1 active weapon framework (PLAN M5, DECISIONS Q2, Q9, Q25-Q27).
//
// One player weapon per run, picked before the first wave with the
// SelectWeapon command; the pick is locked once the first wave runs. A weapon
// NEVER fires on its own: only the FireWeapon command fires it (no
// Autopilot, Q2). Each shot spends a charge; spent charges come back one at a
// time after the cooldown, rules.lightChargeMult times faster while the
// weapon's mount is lit and unshaded (Q25, like the Sun Lens' Overcharge).
//
// The mount sits at planet-local angle rules.weapons.mount (the planet's "up"
// at rotation 0), so its world angle turns with the planet: a "mount" weapon
// (the Slingshot, Q9) fires along it and rotation aims it; a "free" weapon
// fires at the bearing the command names.
//
// The generic fire path (until M5.2/M5.8/M5.9 give each archetype its own
// behaviour): an instant radial shot from the surface at the bearing out to
// `range`; the first enemy disc on it is hit for `damage` (soft-counter
// multipliers apply), with `splash` > 0 every enemy disc within that radius
// of the impact point.
//
// Skill points (Q27): grantSkillPoints is the hook the level system (M5.6)
// calls; weaponLevelUp grants one every rules.weapons.skillPointEveryLevels
// level-ups. Each weapon has a tree of kWeaponBranches x kWeaponNodes nodes,
// unlocked in order within a branch, each costing its `cost` in points.
#include <cstdint>

#include "content/content.h"

namespace orbitfall {

struct World;
struct Hasher;

inline constexpr uint32_t kMaxWeaponShots = 8;  // FireWeapon commands resolved in one tick
inline constexpr int kMaxWeaponVolley = 9;       // M5.2: projectiles per FireWeapon at most
inline constexpr uint32_t kMaxWeaponMarks = 16;  // M5.8: marks waiting for a salvo at most

struct WeaponState {
  int16_t def = -1;     // index into ContentDB::weapons, -1 = none picked
  bool locked = false;  // the first wave ran: the pick lasts the run
  uint8_t nodes[kWeaponBranches] = {};  // unlocked nodes per branch (in order)
  uint32_t skillPoints = 0;    // unspent
  uint32_t pointsGranted = 0;  // over the run
  uint8_t charges = 0;         // shots ready
  float recharge = 0.0f;       // seconds at 1x until the next charge; 0 while full
  uint32_t shotsFired = 0;     // over the run
  // Shots accepted this tick, resolved by the weapons system after the grid
  // is rebuilt (world bearings).
  uint8_t pending = 0;
  float pendingBearing[kMaxWeaponShots] = {};
  float pendingPower[kMaxWeaponShots] = {};  // M5.2: pull power in [0, 1]
  uint32_t hits = 0;  // M5.2: enemies struck by the weapon's projectiles over the run
  bool lit = false;  // derived each tick (not hashed): mount lit and unshaded
  // M5.8 marking weapons: marks placed and not launched yet. markEnemy is the
  // marked enemy's pool index (kept current through enemy removals,
  // weaponEnemyRemoved) or kInvalidIndex for a point mark; markX/Y follow it.
  uint8_t markCount = 0;
  float markX[kMaxWeaponMarks] = {};
  float markY[kMaxWeaponMarks] = {};
  uint32_t markEnemy[kMaxWeaponMarks] = {};
  float salvoTimer = 0.0f;   // seconds to the automatic launch while marks wait
  bool launchNow = false;    // FireWeapon (LAUNCH) asked for the salvo this tick
  uint32_t marksPlaced = 0;  // over the run
  uint32_t missilesLaunched = 0;
  // M5.9 orbit weapons (the Orbital Gun): the satellite's altitude above the
  // surface (player-set), the barrel's offset from the satellite's outward
  // normal (rad, within the arc), and the shots waiting for the barrel to
  // slew onto their target (spent charges). orbitEnemy is the tracked enemy
  // (kInvalidIndex = a point; kept current through removals); orbitX/Y follow it.
  float altitude = 0.0f;
  float aim = 0.0f;
  uint8_t orbitCount = 0;
  float orbitX[kMaxWeaponShots] = {};
  float orbitY[kMaxWeaponShots] = {};
  uint32_t orbitEnemy[kMaxWeaponShots] = {};
};

// M5.9 orbit weapons: the satellite and its altitude-dependent stats now.
struct OrbitalState {
  float altitude = 0.0f;  // clamped to [def.minAltitude, stats.altitude]
  float x = 0.0f, y = 0.0f;  // world position of the satellite
  float normal = 0.0f;       // world angle of its outward normal (= mount angle)
  float halfArc = 0.0f;      // rad either side of the normal
  float sweep = 0.0f;        // barrel slew speed, rad / s
  float reach = 0.0f;        // beam length from the satellite
  float damage = 0.0f;       // per hit
};
// The curves of `def` at `altitude` (clamped) applied to `stats` (position left 0).
OrbitalState orbitalStatsAt(const WeaponDef& def, const WeaponStats& stats, float altitude);
// The run's orbit weapon now (zeros without one).
OrbitalState orbitalState(const World& world);
// The point (x, y) lies inside the sun beam, off the planet's own shadow and
// under no shadow caster nearer the sun (enemies, enemy planets).
bool pointLit(const World& world, float x, float y);

// M5.2 projectile weapons (stats.speed > 0, the Slingshot): FireWeapon
// launches `shots` projectiles from the mount into World::projectiles
// (flag kProjectileWeapon, type = weapon index), fanned def.spread apart around
// the aim bearing. Each flies straight at the power-scaled speed out to the
// power-scaled range and pierces: it hits up to 1 + `pierce` enemies, each
// for `damage` x the soft-counter multiplier (no falloff, no focus), counted in
// WeaponState::hits. `splash` > 0 turns the first hit into a blast that ends
// the shot. WeaponFired {x/y: where the centre shot's flight ends, value: 0}.
// Weapon projectiles skip the towers' `collisions`; weaponProjectiles hits
// and expires them.
struct WeaponLaunch {
  float range = 0.0f;
  float speed = 0.0f;
};
// Range and speed of one shot at pull `power` (clamped to [0, 1]): linear from
// def.minRange / def.minSpeed x the stat at 0 to the full stat at 1; a weapon
// without a power block always gets the full stats.
WeaponLaunch weaponLaunch(const WeaponDef& def, const WeaponStats& stats, float power);

// Effective stats of `def` with `nodes` unlocked per branch:
// (base + adds) x muls; charges rounded and >= 1; cooldown >= minCooldown;
// pierce rounded, shots rounded in [1, kMaxWeaponVolley] (M5.2).
WeaponStats weaponStats(const WeaponDef& def, const uint8_t* nodes, float minCooldown);
// The run's weapon now (zeros without a pick).
WeaponStats weaponStats(const World& world);
// World angle of the weapon mount (turns with the planet).
float weaponMountAngle(const World& world);
// The mount is inside the sun beam and not in an enemy's shadow.
bool weaponMountLit(const World& world);

// Commands (all emit CommandRejected on refusal; x = CommandType).
// SelectWeapon: before the first wave only (WrongPhase after); InvalidBuilding
// for an unknown index. Emits WeaponSelected {a: weapon}. Charges start full.
bool selectWeapon(World& world, int32_t weapon);
// FireWeapon: during a wave only; NoWeapon without a pick; ActiveNotReady with
// no charge left (value = seconds to the next). `bearing` (world rad) is used
// by free-aim weapons only; `power` in [0, 1] (M5.2, the pull) only by
// weapons with a power block. The shot resolves later in the same tick and
// emits WeaponFired {a: weapon, b: enemy type hit or -1, x/y: end point,
// value: damage dealt}. M5.8: a marking weapon does not shoot: FireWeapon is
// its LAUNCH (the waiting marks' salvo goes this tick; NotAllowed with none).
bool fireWeapon(World& world, float bearing, float power = 1.0f);
// UnlockWeaponNode: `node` must be the next locked node of `branch`
// (NotAllowed otherwise); Unaffordable (value = cost) without the points.
// Emits WeaponNodeUnlocked {a: branch, b: node, x: weapon, value: points left}.
bool unlockWeaponNode(World& world, int32_t branch, int32_t node);

// M5.9 orbit weapons. SetWeaponAltitude: any phase before the run ends;
// NoWeapon; NotAllowed for a weapon without an orbit block; the altitude is
// clamped to [minAltitude, stats.altitude]. Takes effect at once.
bool setWeaponAltitude(World& world, float altitude);
// FireWeaponAt: the nearest living enemy whose disc is within `tolerance` of
// (x, y) is the target (tracked as it moves), else the point. During a wave
// (WrongPhase); NoWeapon; NotAllowed without an orbit block; OutOfArc (value =
// angle off the normal, rad) outside the firing arc; OutOfRange (value =
// distance) beyond the reach from the satellite; ActiveNotReady with no charge
// (or kMaxWeaponShots waiting). A charge is spent now; the barrel slews toward
// each waiting target in order at the sweep speed (the target clamped into the
// arc) and fires when on it: an instant beam from the satellite along the
// barrel out to the reach, first enemy disc hit for the altitude's damage
// (splash and soft counters as the generic path). FireWeapon on an orbit
// weapon fires along the barrel as it points now. Emits WeaponFired as M5.1.
// Recharge is light-charged by the SATELLITE's light (pointLit), not the rim.
bool fireWeaponAt(World& world, float x, float y, float tolerance);

// M5.8 marking weapons (WeaponDef::marks, Target Missiles). No auto-targeting
// (Q2): every mark comes from a MarkTarget command.
// MarkTarget at world point (x, y): the nearest living enemy whose disc is
// within `tolerance` of the point is marked (the mark follows it), else the
// point itself. During a wave only (WrongPhase); NoWeapon; NotAllowed for a
// weapon without marks or with kMaxWeaponMarks waiting; OutOfRange (value =
// distance) beyond planet radius + range; ActiveNotReady (value = seconds to
// the next) with no charge left: each mark spends one charge, so the charge
// count is the mark cap and marks regenerate with the light-charged recharge.
// The first mark of a batch starts the `delay` countdown; at 0 (or after
// FireWeapon, the LAUNCH button) every waiting mark gets `salvo` missiles.
// Emits MarkPlaced {a: mark slot, b: enemy type or -1, x/y, value: marks waiting}.
bool markTarget(World& world, float x, float y, float tolerance);
// A marked enemy that dies before the launch drops its mark and gives the
// charge back. Missiles fly from the surface under their mark (fanned
// salvoSpread apart), turn toward it at missileTurn and blow up on reaching
// it: every enemy disc within `splash` takes `damage` x the soft-counter
// multiplier (WeaponFired {b: enemy type at the centre or -1, x/y, value:
// damage dealt}). A missile whose enemy died flies on to where it was.
// Emits SalvoLaunched {a: weapon, b: missiles, value: marks}.
// Cleanup hook: enemy `removed` leaves the pool and enemy `moved` (the last
// one) takes its index. Fixes the marks and missiles that point at them.
void weaponEnemyRemoved(World& world, uint32_t removed, uint32_t moved);

// Level-system hooks (M5.6). Adds `count` skill points; emits
// SkillPointsGranted {a: unspent, b: granted over the run, value: count}.
void grantSkillPoints(World& world, uint32_t count);
// Call once per level-up with the number of level-ups so far (this one
// included, so the first level-up passes 1): grants one point on every
// rules.weapons.skillPointEveryLevels-th. Returns true when it granted one.
bool weaponLevelUp(World& world, uint32_t levelUps);

// Pipeline system, after spatialRebuild: light state, recharge, pick lock,
// and the shots fired this tick.
void weapons(World& world, float dt);

// M5.2 pipeline system, after collisions: weapon projectiles (flag
// kProjectileWeapon) hit enemies along the path flown this tick, pierce, and
// expire at their range.
void weaponProjectiles(World& world, float dt);

// Feeds the weapon state into the world hash (only once a weapon or a skill
// point exists, so older runs keep their hashes).
void hashWeapon(const World& world, Hasher& h);

}  // namespace orbitfall
