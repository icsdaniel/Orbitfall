#include "systems/siege.h"

#include <cmath>

#include "sim/mathx.h"
#include "sim/world.h"
#include "systems/cards.h"
#include "systems/combat.h"
#include "systems/sectors.h"
#include "systems/upgrades.h"

namespace orbitfall {
namespace {

const BuildingDef* siegeDef(const World& world, const BuildingSlot& b) {
  if (b.type < 0) return nullptr;
  const BuildingDef& def = world.content->buildings[static_cast<size_t>(b.type)];
  return def.siege && def.hasProjectile ? &def : nullptr;
}

// The living planet nearest the axis of the tower at `site` (smallest angle),
// with that signed angle; -1 when there is none.
int32_t nearestPlanet(const World& world, uint32_t site, float& turn, float& bearing, float& distance) {
  const TowerAim aim = towerAim(world, site);
  const float axis = std::atan2(aim.ay, aim.ax);
  int32_t best = -1;
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    const EnemyPlanetState& p = world.enemyPlanets[i];
    if (!p.alive) continue;
    const float dx = p.x - aim.x, dy = p.y - aim.y;
    const float b = std::atan2(dy, dx);
    const float t = wrapPi(b - axis);
    if (best < 0 || std::fabs(t) < std::fabs(turn)) {
      best = static_cast<int32_t>(i);
      turn = t;
      bearing = b;
      distance = std::sqrt(dx * dx + dy * dy);
    }
  }
  return best;
}

void fire(World& world, uint32_t site, const BuildingDef& def, const BuildingStats& stats, uint32_t planet) {
  SiegeShell* shell = nullptr;
  for (SiegeShell& s : world.siegeShells) {
    if (!s.active) {
      shell = &s;
      break;
    }
  }
  if (shell == nullptr) return;  // all in flight: the shot is lost (never with shipped numbers)
  const TowerAim aim = towerAim(world, site);
  const EnemyPlanetState& p = world.enemyPlanets[planet];
  const float dx = p.x - aim.x, dy = p.y - aim.y;
  const float len = std::sqrt(dx * dx + dy * dy);
  if (!(len > 0.0f)) return;
  shell->x = aim.x;
  shell->y = aim.y;
  shell->vx = dx / len * def.projectile.speed;
  shell->vy = dy / len * def.projectile.speed;
  shell->damage = stats.damage;
  shell->planet = static_cast<int16_t>(planet);
  shell->site = static_cast<int16_t>(site);
  shell->active = true;
  ++world.siegeShellsFired;
}

}  // namespace

void siege(World& world, float dt) {
  if (!world.running() || world.enemyPlanetCount == 0) return;
  const ContentDB& db = *world.content;
  const uint32_t n = world.siteCount();
  for (uint32_t s = 0; s < n; ++s) {
    BuildingSlot& b = world.site(s);
    const BuildingDef* def = siegeDef(world, b);
    if (def == nullptr) continue;
    const bool lit = (b.flags & (kSlotLit | kSlotShaded)) == kSlotLit;
    b.cooldown -= dt * (lit ? lightChargeMult(world) : 1.0f);
    if (b.cooldown < 0.0f) b.cooldown = 0.0f;
    float turn = 0.0f, bearing = 0.0f, distance = 0.0f;
    const int32_t planet = nearestPlanet(world, s, turn, bearing, distance);
    const BuildingStats stats = slotStats(*def, b);
    if (planet < 0 || std::fabs(turn) > stats.arc || distance > stats.range) continue;
    b.flags |= kSlotHasTarget;  // LOCKED
    if (b.cooldown > 0.0f || !(stats.fireRate > 0.0f) || !(def->projectile.speed > 0.0f)) continue;
    b.cooldown = 1.0f / stats.fireRate;
    fire(world, s, *def, stats, static_cast<uint32_t>(planet));
  }
  for (SiegeShell& shell : world.siegeShells) {
    if (!shell.active) continue;
    const EnemyPlanetState& p = world.enemyPlanets[static_cast<size_t>(shell.planet)];
    // M4.6: a shell homes on a moving (Comet) planet; it lands on a Bastion's
    // moon orbit while a moon stands.
    if (p.alive && db.enemyPlanets[static_cast<size_t>(p.def)].orbitSpeed != 0.0f) {
      const float hx = p.x - shell.x, hy = p.y - shell.y;
      const float len = std::sqrt(hx * hx + hy * hy);
      const float speed = std::sqrt(shell.vx * shell.vx + shell.vy * shell.vy);
      if (len > 0.0f) {
        shell.vx = hx / len * speed;
        shell.vy = hy / len * speed;
      }
    }
    const float r = planetHitRadius(world, shell.planet);
    shell.x += shell.vx * dt;
    shell.y += shell.vy * dt;
    const float dx = p.x - shell.x, dy = p.y - shell.y;
    const bool reached = dx * dx + dy * dy <= r * r || dx * shell.vx + dy * shell.vy <= 0.0f;
    if (!reached) continue;
    shell.active = false;
    // 0 if it died already; M4.6: the moon nearest where it lands takes it.
    damageEnemyPlanet(world, static_cast<uint32_t>(shell.planet), shell.damage, shell.x, shell.y);
    if (!world.running()) return;  // that was the last planet: the run is won
  }
}

bool siegeHint(const World& world, SiegeHint& out) {
  if (world.content == nullptr || world.planet == nullptr || world.enemyPlanetCount == 0) return false;
  bool found = false;
  const uint32_t n = world.siteCount();
  for (uint32_t s = 0; s < n; ++s) {
    const BuildingSlot& b = world.site(s);
    const BuildingDef* def = siegeDef(world, b);
    if (def == nullptr) continue;
    float turn = 0.0f, bearing = 0.0f, distance = 0.0f;
    const int32_t planet = nearestPlanet(world, s, turn, bearing, distance);
    if (planet < 0 || (found && std::fabs(turn) >= std::fabs(out.turn))) continue;
    const BuildingStats stats = slotStats(*def, b);
    found = true;
    out.slot = static_cast<int32_t>(s);
    out.planet = planet;
    out.turn = turn;
    out.bearing = bearing;
    out.arc = stats.arc;
    out.distance = distance;
    out.locked = std::fabs(turn) <= stats.arc && distance <= stats.range;
  }
  return found;
}

}  // namespace orbitfall
