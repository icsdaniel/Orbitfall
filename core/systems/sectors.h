#pragma once
// M4.2 sector: the enemy planets of a run (PLAN §5.8). Each sits on its lane's
// bearing far out and owns that lane: the wave set's spawns on the lane come
// from it, and once it is destroyed the lane sends nothing more. While alive it
// dims the sun (World::beamDimming) and, when it lies between the sun and the
// home planet, shades the planet like any shadow caster. Phases and gimmicks
// come later (M4.5); weapons damage planets with the Siege Cannon (systems/siege.h).
#include <cstddef>
#include <cstdint>

namespace orbitfall {

struct World;
struct WaveDef;

// Lays out the wave set's sector (no-op without one): position on the lane's
// bearing at distance +- a seeded jitter (drawn from world.rng), full HP and
// shield. Called by initWorld after the RNG is seeded.
void initSector(World& world);

// Product of the living enemy planets' dim factors, floored at
// rules.beamDimFloor; 1 without a sector.
float sectorDimming(const World& world);

// True when lane `lane` may still send enemies: always without a sector,
// otherwise only while the enemy planet that owns it is alive. M4.4: every
// lane is open again in endless.
bool laneOpen(const World& world, int lane);

// Distance from the home planet that frames every enemy planet (its centre
// distance plus its radius); 0 without a sector.
float sectorRadius(const World& world);

// Damages enemy planet `index`: the shield absorbs first, the rest comes off
// HP. At HP 0 the planet dies and EnemyPlanetDestroyed is emitted (a = index,
// b = def, x/y = position, value = reward). M4.4: the def's reward is paid and,
// when it was the last living planet, the run is won (checkSectorVictory). Returns the damage taken (shield + HP); 0 for a
// dead or unknown planet or a non-positive amount.
// M4.6 Bastion: while any of its moons lives the planet itself takes nothing:
// the hit goes to the living moon nearest (fromX, fromY), where it landed
// (home by default); a moon at 0 HP falls (EnemyMoonDestroyed).
float damageEnemyPlanet(World& world, uint32_t index, float amount, float fromX = 0.0f, float fromY = 0.0f);

}  // namespace orbitfall

namespace orbitfall {

// --- M4.3 sources and scouting ---

// Index into World::enemyPlanets of the planet that owns lane `lane`, or
// kNoIndex (no sector, or no planet on that lane).
int lanePlanet(const World& world, int lane);

// True when enemy planet `index` is scouted through 0-based wave `wave`: the
// forecast then shows the counts of its entries in that wave.
bool planetScouted(const World& world, int index, size_t wave);

// The ScoutEnemyPlanet command: for rules.scoutCost stardust the counts of
// the planet's next rules.scoutWaves waves (from the next one to start) show
// in the forecast. Refused (CommandRejected) for an unknown or destroyed
// planet, after the run, when it would reveal nothing new (NotAllowed), or
// when the stardust is short (Unaffordable). Returns true when it took.
bool scoutEnemyPlanet(World& world, int32_t index);

}  // namespace orbitfall

namespace orbitfall {

// --- M4.5 planet gimmicks (EnemyPlanetDef; each selected by its JSON block) ---

// Hive: the count multiplier its spawn curve gives at planet `index`'s HP
// fraction right now; 1 without a curve, for a dead planet or a bad index.
float planetSpawnMult(const World& world, int index);

// Fixes every living planet's spawnMult from its HP (startWave calls it), so a
// wave's counts do not change while it plays.
void freezePlanetSpawnMults(World& world);

// Forge: true while planet `index`'s shell is up (HP fraction above shellAbove).
bool planetShelled(const World& world, int index);

// Veil: true when the forecast hides planet `index`'s lane in 0-based wave
// `wave` (a veiled planet not scouted through that wave).
bool planetVeiled(const World& world, int index, size_t wave);

// Garden: true when planet `index` is regrowing right now (alive, below full
// HP, and calm for its pauseSeconds).
bool planetRegrowing(const World& world, int index);

// System: while a wave runs, every living planet counts its calm time and a
// Garden regains HP once calm long enough.
void enemyPlanetGimmicks(World& world, float dt);

}  // namespace orbitfall

namespace orbitfall {

// --- M4.6 planet gimmicks ---

// Comet orbit clock (World::orbitClock): orbit seconds right now (the spawn
// window of the wave in flight runs it; between waves it rests where the next
// wave starts).
float orbitTime(const World& world);

// Orbit seconds at which 0-based wave `index`, `loopsAhead` wave-set loops on,
// starts: the clock plus the spawn windows of every wave before it (exact:
// the same additions startWave makes). The wave in flight gives its own start.
float orbitTimeAtWave(const World& world, size_t index, uint32_t loopsAhead);

// Startwave hook: the wave that just ended its turn adds its spawn window to
// the clock and `wave` opens the next one.
void advanceOrbitClock(World& world, const WaveDef& wave);

// World bearing of lane `lane` at orbit time `t`: its fixed bearing, or the
// bearing of the Comet that owns it at that time (where it died, once dead).
float laneBearingAt(const World& world, int lane, float t);
// ... right now (what the spawner uses).
inline float laneBearing(const World& world, int lane) { return laneBearingAt(world, lane, orbitTime(world)); }

// True when lane `lane` belongs to an orbiting planet (its bearing changes).
bool laneMoves(const World& world, int lane);

// Puts every living orbiting planet where the orbit clock says (idempotent).
void placeOrbiters(World& world);

// Bastion: moons of planet `index` still standing (0 without moons).
int livingMoons(const World& world, int index);
// World position of moon `moon` of planet `index` (moon 0 faces home).
bool moonPosition(const World& world, int index, int moon, float& x, float& y);
// Distance from the planet's centre at which a Siege shell lands: the moon
// orbit while a moon stands, else the planet's radius.
float planetHitRadius(const World& world, int index);

// Shipyard: waves from the next one to start until planet `index`'s next big
// launch (0 = the next wave), read from the rolled spawns (so it never lies);
// -1 without one in reach (no big launch, dead planet, or past the run's end).
int wavesToBigLaunch(const World& world, int index);
// True while the wave in flight carries planet `index`'s big launch.
bool bigLaunchLive(const World& world, int index);

}  // namespace orbitfall
