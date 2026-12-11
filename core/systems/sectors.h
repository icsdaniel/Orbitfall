#pragma once
// M4.2 sector: the enemy planets of a run (PLAN §5.8). Each sits on its lane's
// bearing far out and owns that lane: the wave set's spawns on the lane come
// from it, and once it is destroyed the lane sends nothing more. While alive it
// dims the sun (World::beamDimming) and, when it lies between the sun and the
// home planet, shades the planet like any shadow caster. Phases and gimmicks
// come later (M4.5); weapons damage planets with the Siege Cannon (systems/siege.h).
#include <cstdint>

namespace orbitfall {

struct World;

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
float damageEnemyPlanet(World& world, uint32_t index, float amount);

}  // namespace orbitfall
