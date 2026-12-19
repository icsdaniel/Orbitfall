#include "systems/satellites.h"

#include <cmath>

#include "sim/world.h"
#include "systems/buildings.h"
#include "systems/combat.h"
#include "systems/enemies.h"
#include "systems/weapons.h"

namespace orbitfall {
namespace {

bool reject(World& world, CommandType type, int32_t slot, RejectReason reason, float cost = 0.0f) {
  world.emit(EventType::CommandRejected, slot, static_cast<int32_t>(reason),
             static_cast<float>(static_cast<int>(type)), 0.0f, cost);
  return false;
}

// Seconds a Field's slow lingers on an enemy that leaves it (re-applied every tick inside).
constexpr float kFieldLinger = 0.25f;

void fireLaser(World& world, uint32_t k, const SatelliteDef& def, float x, float y) {
  const ContentDB& db = *world.content;
  EnemyPool& e = world.enemies;
  const float reach = def.range + world.maxEnemyRadius;
  uint32_t best = kInvalidIndex;
  float bestD = 0.0f;
  world.grid.query(x - reach, y - reach, x + reach, y + reach, [&](uint32_t i) {
    if (e.flags[i] & kEnemyDead) return;
    const float dx = e.posX[i] - x, dy = e.posY[i] - y;
    const float r = def.range + db.enemies[e.type[i]].size;
    const float d = dx * dx + dy * dy;
    if (d > r * r) return;
    if (best == kInvalidIndex || d < bestD || (d == bestD && i < best)) {
      best = i;
      bestD = d;
    }
  });
  if (best == kInvalidIndex) return;  // holds its charge until something comes in reach
  OrbitSlot& o = world.orbit[k];
  const int32_t type = e.type[best];
  const float hx = e.posX[best], hy = e.posY[best];
  const float dealt = def.damage * typeMultiplier(db, db.enemies[static_cast<size_t>(type)], def.damageType);
  damageEnemy(world, best, dealt, def.damageType);
  o.cooldown = 1.0f / def.fireRate;
  o.flash = 0.12f;
  o.shotX = hx;
  o.shotY = hy;
  world.emit(EventType::SatelliteFired, static_cast<int32_t>(k), type, hx, hy, dealt);
}

void applyField(World& world, const SatelliteDef& def, float x, float y, float strength) {
  const ContentDB& db = *world.content;
  EnemyPool& e = world.enemies;
  const float slow = def.slow * strength;
  if (!(slow > 0.0f)) return;
  const float reach = def.range + world.maxEnemyRadius;
  world.grid.query(x - reach, y - reach, x + reach, y + reach, [&](uint32_t i) {
    if (e.flags[i] & kEnemyDead) return;
    const float dx = e.posX[i] - x, dy = e.posY[i] - y;
    const float r = def.range + db.enemies[e.type[i]].size;
    if (dx * dx + dy * dy <= r * r) applySlow(e, i, slow, kFieldLinger);
  });
}

}  // namespace

void orbitSlotPosition(const World& world, uint32_t k, float& x, float& y) {
  const float a = world.orbitAngle(k) + world.planetRotation;
  const float r = world.orbitRadius();
  x = std::cos(a) * r;
  y = std::sin(a) * r;
}

bool orbitSlotLit(const World& world, uint32_t k) {
  float x = 0.0f, y = 0.0f;
  orbitSlotPosition(world, k, x, y);
  return pointLit(world, x, y);
}

bool placeSatellite(World& world, int32_t orbitSlot, int32_t satellite) {
  if (world.content == nullptr || world.planet == nullptr) return false;
  const CommandType type = CommandType::PlaceSatellite;
  if (orbitSlot < 0 || orbitSlot >= static_cast<int32_t>(world.orbitSlotCount)) {
    return reject(world, type, orbitSlot, RejectReason::InvalidSlot);
  }
  if (satellite < 0 || satellite >= static_cast<int32_t>(world.content->satellites.size())) {
    return reject(world, type, orbitSlot, RejectReason::InvalidBuilding);
  }
  OrbitSlot& o = world.orbit[orbitSlot];
  if (o.type >= 0) return reject(world, type, orbitSlot, RejectReason::Occupied);
  const SatelliteDef& def = world.content->satellites[static_cast<size_t>(satellite)];
  if (world.stardust < def.cost) return reject(world, type, orbitSlot, RejectReason::Unaffordable, def.cost);
  o = OrbitSlot();
  o.type = static_cast<int16_t>(satellite);
  o.lit = orbitSlotLit(world, static_cast<uint32_t>(orbitSlot));
  ++world.satellitesPlaced;
  addStardust(world, -def.cost);
  world.emit(EventType::SatellitePlaced, orbitSlot, satellite, 0.0f, 0.0f, def.cost);
  return true;
}

bool sellSatellite(World& world, int32_t orbitSlot) {
  if (world.content == nullptr || world.planet == nullptr) return false;
  const CommandType type = CommandType::SellSatellite;
  if (orbitSlot < 0 || orbitSlot >= static_cast<int32_t>(world.orbitSlotCount)) {
    return reject(world, type, orbitSlot, RejectReason::InvalidSlot);
  }
  OrbitSlot& o = world.orbit[orbitSlot];
  if (o.type < 0) return reject(world, type, orbitSlot, RejectReason::EmptySlot);
  const int32_t satellite = o.type;
  const float refund = world.content->satellites[static_cast<size_t>(satellite)].cost * world.planet->sellRefund;
  o = OrbitSlot();
  addStardust(world, refund);
  world.emit(EventType::SatelliteSold, orbitSlot, satellite, 0.0f, 0.0f, refund);
  return true;
}

void satellites(World& world, float dt) {
  world.satelliteIncomePerSecond = 0.0f;
  if (world.content == nullptr || world.planet == nullptr || world.satellitesPlaced == 0) return;
  const bool running = world.running() && dt > 0.0f;
  for (uint32_t k = 0; k < world.orbitSlotCount; ++k) {
    OrbitSlot& o = world.orbit[k];
    if (o.type < 0) continue;
    const SatelliteDef& def = world.content->satellites[static_cast<size_t>(o.type)];
    float x = 0.0f, y = 0.0f;
    orbitSlotPosition(world, k, x, y);
    o.lit = pointLit(world, x, y);
    const float strength = o.lit ? 1.0f : def.darkMult;
    if (o.flash > 0.0f) o.flash = dt > 0.0f ? (o.flash > dt ? o.flash - dt : 0.0f) : o.flash;
    switch (def.kind) {
      case SatelliteKind::Sail:
        world.satelliteIncomePerSecond += def.income * strength * world.beamStrength;
        break;
      case SatelliteKind::Field:
        if (running) applyField(world, def, x, y, strength);
        break;
      case SatelliteKind::Laser:
        if (!running) break;
        if (o.cooldown > 0.0f) o.cooldown -= dt * strength;
        if (o.cooldown <= 0.0f) {
          o.cooldown = 0.0f;
          fireLaser(world, k, def, x, y);
        }
        break;
    }
  }
}

}  // namespace orbitfall
