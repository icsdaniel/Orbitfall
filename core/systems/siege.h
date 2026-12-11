#pragma once
// M4.4 Siege Cannon (PLAN §9 M4.4): the one weapon that damages enemy planets.
// A tower with `siege: true` in its JSON never targets enemies. While a living
// enemy planet lies within its arc around its world aim axis (the planet's
// rotation is the aiming, like the Lance's), it fires a heavy shell at that
// planet every 1/fireRate seconds; the reload runs rules.lightChargeMult
// times faster while its slot is lit and unshaded (light-charged, PLAN §5.4).
// Shells fly straight to the planet at projectile.speed (World::siegeShells)
// and on reaching its disc deal their damage through damageEnemyPlanet:
// shield first, then HP. A shell whose planet died on the way fizzles there.
#include <cstdint>

namespace orbitfall {

struct World;

// System: reloads and fires the siege towers, then moves the shells and
// applies their hits. Runs only while the wave clock runs. Sets kSlotHasTarget
// on a siege tower that has a planet in its arc ("LOCKED").
void siege(World& world, float dt);

// Aim help for the client and the bots: the (siege tower, living planet) pair
// with the smallest turn. `turn` is the signed planet turn (rad, + = increasing
// rotation) that puts the planet on the tower's axis; `locked` = it is within
// the tower's arc now. False without a siege tower or a living planet.
struct SiegeHint {
  int32_t slot = -1;    // site of the siege tower
  int32_t planet = -1;  // index into World::enemyPlanets
  float turn = 0.0f;
  float bearing = 0.0f;  // world angle of the planet from the tower
  float arc = 0.0f;      // the tower's (upgraded) half-arc, rad
  float distance = 0.0f;
  bool locked = false;
};
bool siegeHint(const World& world, SiegeHint& out);

}  // namespace orbitfall
