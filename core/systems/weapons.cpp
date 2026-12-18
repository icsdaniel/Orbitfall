// M5.1 active weapon framework (see weapons.h).
#include "systems/weapons.h"

#include <cmath>

#include "sim/hash.h"
#include "sim/mathx.h"
#include "sim/world.h"
#include "systems/cards.h"
#include "systems/combat.h"
#include "systems/enemies.h"
#include "systems/shadows.h"
#include "systems/sun.h"

namespace orbitfall {
namespace {

void reject(World& world, CommandType type, RejectReason reason, int32_t a = -1, float value = 0.0f) {
  world.emit(EventType::CommandRejected, a, static_cast<int32_t>(reason),
             static_cast<float>(static_cast<int>(type)), 0.0f, value);
}

bool runEnded(const World& world) { return world.phase == Phase::Won || world.phase == Phase::Lost; }

const WeaponDef* pickedDef(const World& world) {
  if (world.content == nullptr || world.weapon.def < 0 ||
      static_cast<size_t>(world.weapon.def) >= world.content->weapons.size())
    return nullptr;
  return &world.content->weapons[static_cast<size_t>(world.weapon.def)];
}

// First contact of the segment A->B with a circle as a fraction in [0, 1];
// negative when they do not touch (0 when A starts inside).
float segmentCircle(float ax, float ay, float bx, float by, float cx, float cy, float r) {
  const float dx = bx - ax, dy = by - ay;
  const float fx = ax - cx, fy = ay - cy;
  const float c = fx * fx + fy * fy - r * r;
  if (c <= 0.0f) return 0.0f;
  const float a = dx * dx + dy * dy;
  if (a <= 0.0f) return -1.0f;
  const float b = fx * dx + fy * dy;
  if (b >= 0.0f) return -1.0f;
  const float disc = b * b - a * c;
  if (disc < 0.0f) return -1.0f;
  const float t = (-b - std::sqrt(disc)) / a;
  return t <= 1.0f ? t : -1.0f;
}

// The generic fire path: an instant radial shot from the surface.
void resolveShot(World& world, const WeaponDef& def, const WeaponStats& stats, float bearing) {
  const ContentDB& db = *world.content;
  EnemyPool& e = world.enemies;
  const float r0 = world.planet != nullptr ? world.planet->radius : 0.0f;
  const float ux = std::cos(bearing), uy = std::sin(bearing);
  const float ax = ux * r0, ay = uy * r0;
  const float range = stats[WeaponStat::Range];
  const float bx = ax + ux * range, by = ay + uy * range;
  const float pad = world.maxEnemyRadius;
  uint32_t hit = kInvalidIndex;
  float hitT = 2.0f;
  world.grid.query((ax < bx ? ax : bx) - pad, (ay < by ? ay : by) - pad, (ax > bx ? ax : bx) + pad,
                   (ay > by ? ay : by) + pad, [&](uint32_t k) {
                     if (e.flags[k] & kEnemyDead) return;
                     const float t = segmentCircle(ax, ay, bx, by, e.posX[k], e.posY[k], db.enemies[e.type[k]].size);
                     if (t < 0.0f) return;
                     if (t < hitT || (t == hitT && k < hit)) {
                       hitT = t;
                       hit = k;
                     }
                   });
  float endX = bx, endY = by, dealt = 0.0f;
  int32_t hitType = -1;
  const float damage = stats[WeaponStat::Damage];
  const float splash = stats[WeaponStat::Splash];
  auto strike = [&](uint32_t k) {
    const float d = damage * typeMultiplier(db, db.enemies[e.type[k]], def.damageType);
    dealt += d;
    damageEnemy(world, k, d, def.damageType);
  };
  if (hit != kInvalidIndex) {
    endX = ax + (bx - ax) * hitT;
    endY = ay + (by - ay) * hitT;
    hitType = e.type[hit];
    if (splash > 0.0f) {
      const float reach = splash + pad;
      world.grid.query(endX - reach, endY - reach, endX + reach, endY + reach, [&](uint32_t k) {
        if (e.flags[k] & kEnemyDead) return;
        const float dx = e.posX[k] - endX, dy = e.posY[k] - endY;
        const float rr = splash + db.enemies[e.type[k]].size;
        if (dx * dx + dy * dy <= rr * rr) strike(k);
      });
    } else {
      strike(hit);
    }
  }
  world.emit(EventType::WeaponFired, world.weapon.def, hitType, endX, endY, dealt);
}

// M5.2: a projectile weapon's volley: `shots` stones from the mount, fanned
// def.spread apart around `bearing`, into the shared projectile pool.
void launchVolley(World& world, const WeaponDef& def, const WeaponStats& stats, float bearing, float power) {
  ProjectilePool& p = world.projectiles;
  const float r0 = world.planet != nullptr ? world.planet->radius : 0.0f;
  const WeaponLaunch launch = weaponLaunch(def, stats, power);
  const int shots = static_cast<int>(stats[WeaponStat::Shots]);
  const float ox = std::cos(bearing) * r0, oy = std::sin(bearing) * r0;
  const uint16_t pierce = static_cast<uint16_t>(stats[WeaponStat::Pierce]);
  for (int j = 0; j < shots; ++j) {
    const uint32_t k = p.add();
    if (k == kInvalidIndex) break;  // pool full: the rest of the volley is lost
    const float a = bearing + (static_cast<float>(j) - 0.5f * static_cast<float>(shots - 1)) * def.spread;
    p.posX[k] = ox;
    p.posY[k] = oy;
    p.velX[k] = std::cos(a) * launch.speed;
    p.velY[k] = std::sin(a) * launch.speed;
    p.damage[k] = stats[WeaponStat::Damage];
    p.life[k] = launch.range / launch.speed;
    p.range[k] = launch.range;
    p.splash[k] = stats[WeaponStat::Splash];
    p.slow[k] = 0.0f;
    p.shieldMult[k] = 1.0f;
    p.lastHit[k] = kInvalidIndex;
    p.pierce[k] = pierce;
    p.origin[k] = bearing;
    p.type[k] = static_cast<uint16_t>(world.weapon.def);
    p.site[k] = 0;
    p.flags[k] = kProjectileWeapon;
  }
  world.emit(EventType::WeaponFired, world.weapon.def, -1, ox + std::cos(bearing) * launch.range,
             oy + std::sin(bearing) * launch.range, 0.0f);
}

}  // namespace

WeaponLaunch weaponLaunch(const WeaponDef& def, const WeaponStats& stats, float power) {
  WeaponLaunch out;
  out.range = stats[WeaponStat::Range];
  out.speed = stats[WeaponStat::Speed];
  if (!def.hasPower) return out;
  const float t = power > 0.0f ? (power < 1.0f ? power : 1.0f) : 0.0f;  // NaN -> 0
  out.range *= def.minRange + (1.0f - def.minRange) * t;
  out.speed *= def.minSpeed + (1.0f - def.minSpeed) * t;
  return out;
}

WeaponStats weaponStats(const WeaponDef& def, const uint8_t* nodes, float minCooldown) {
  WeaponStats add, mul;
  for (int s = 0; s < kWeaponStatCount; ++s) mul.v[s] = 1.0f;
  for (size_t b = 0; b < def.branches.size() && b < static_cast<size_t>(kWeaponBranches); ++b) {
    const WeaponBranchDef& branch = def.branches[b];
    for (size_t n = 0; n < branch.nodes.size() && n < nodes[b]; ++n) {
      for (const WeaponModifier& m : branch.nodes[n].mods) {
        if (m.op == ModOp::Add) add[m.stat] += m.value;
        else mul[m.stat] *= m.value;
      }
    }
  }
  WeaponStats out;
  for (int s = 0; s < kWeaponStatCount; ++s) {
    const float v = (def.base.v[s] + add.v[s]) * mul.v[s];
    out.v[s] = v > 0.0f ? v : 0.0f;
  }
  out[WeaponStat::Charges] = std::floor(out[WeaponStat::Charges] + 0.5f);
  if (out[WeaponStat::Charges] < 1.0f) out[WeaponStat::Charges] = 1.0f;
  if (out[WeaponStat::Charges] > 255.0f) out[WeaponStat::Charges] = 255.0f;
  if (out[WeaponStat::Cooldown] < minCooldown) out[WeaponStat::Cooldown] = minCooldown;
  out[WeaponStat::Pierce] = std::floor(out[WeaponStat::Pierce] + 0.5f);  // M5.2
  if (out[WeaponStat::Pierce] > 1000.0f) out[WeaponStat::Pierce] = 1000.0f;
  out[WeaponStat::Shots] = std::floor(out[WeaponStat::Shots] + 0.5f);
  if (out[WeaponStat::Shots] < 1.0f) out[WeaponStat::Shots] = 1.0f;
  if (out[WeaponStat::Shots] > static_cast<float>(kMaxWeaponVolley)) out[WeaponStat::Shots] = static_cast<float>(kMaxWeaponVolley);
  return out;
}

WeaponStats weaponStats(const World& world) {
  const WeaponDef* def = pickedDef(world);
  if (def == nullptr) return WeaponStats();
  WeaponStats s = weaponStats(*def, world.weapon.nodes, world.content->rules.weapons.minCooldown);
  // M5.7 cards: damage and cooldown multiply, charges add (whole, at least 1).
  const World::CardMods& m = world.cardMods;
  s[WeaponStat::Damage] *= m.weaponDamageMult;
  const float minCooldown = world.content->rules.weapons.minCooldown;
  s[WeaponStat::Cooldown] *= m.weaponCooldownMult;
  if (s[WeaponStat::Cooldown] < minCooldown) s[WeaponStat::Cooldown] = minCooldown;
  s[WeaponStat::Charges] = std::floor(s[WeaponStat::Charges] + m.weaponChargesAdd + 0.5f);
  if (s[WeaponStat::Charges] < 1.0f) s[WeaponStat::Charges] = 1.0f;
  if (s[WeaponStat::Charges] > 255.0f) s[WeaponStat::Charges] = 255.0f;
  return s;
}

float weaponMountAngle(const World& world) {
  const float mount = world.content != nullptr ? world.content->rules.weapons.mount : 0.0f;
  return wrapTau(mount + world.planetRotation);
}

bool weaponMountLit(const World& world) {
  if (world.planet == nullptr || world.sun == nullptr) return false;
  const float radius = world.planet->radius;
  const float angle = weaponMountAngle(world);
  if (!inBeam(radius, world.beamWidth(), world.sunBearing, angle)) return false;
  return !isShaded(world.shade.data(), world.shadeCount, radius * std::sin(angle - world.sunBearing));
}

bool selectWeapon(World& world, int32_t weapon) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::SelectWeapon;
  if (weapon < 0 || static_cast<size_t>(weapon) >= world.content->weapons.size()) {
    reject(world, type, RejectReason::InvalidBuilding, weapon);
    return false;
  }
  if (world.weapon.locked || runEnded(world)) {
    reject(world, type, RejectReason::WrongPhase, weapon);
    return false;
  }
  WeaponState& w = world.weapon;
  w.def = static_cast<int16_t>(weapon);
  for (uint8_t& n : w.nodes) n = 0;
  // Points spent on another weapon's tree come back with the switch.
  w.skillPoints = w.pointsGranted;
  w.charges = static_cast<uint8_t>(weaponStats(world)[WeaponStat::Charges]);
  w.recharge = 0.0f;
  w.pending = 0;
  world.emit(EventType::WeaponSelected, weapon);
  return true;
}

bool fireWeapon(World& world, float bearing, float power) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::FireWeapon;
  const WeaponDef* def = pickedDef(world);
  WeaponState& w = world.weapon;
  if (def == nullptr) {
    reject(world, type, RejectReason::NoWeapon);
    return false;
  }
  if (!world.running()) {
    reject(world, type, RejectReason::WrongPhase, w.def);
    return false;
  }
  if (w.charges == 0 || w.pending >= kMaxWeaponShots) {
    reject(world, type, RejectReason::ActiveNotReady, w.def, w.recharge);
    return false;
  }
  const WeaponStats stats = weaponStats(world);
  const bool free = def->aim == WeaponAim::Free && bearing - bearing == 0.0f;  // finite
  --w.charges;
  if (w.recharge <= 0.0f) w.recharge = stats[WeaponStat::Cooldown];
  w.pendingPower[w.pending] = !def->hasPower ? 1.0f : power > 0.0f ? (power < 1.0f ? power : 1.0f) : 0.0f;
  w.pendingBearing[w.pending++] = free ? wrapTau(bearing) : weaponMountAngle(world);
  ++w.shotsFired;
  return true;
}

bool unlockWeaponNode(World& world, int32_t branch, int32_t node) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::UnlockWeaponNode;
  const WeaponDef* def = pickedDef(world);
  WeaponState& w = world.weapon;
  if (def == nullptr) {
    reject(world, type, RejectReason::NoWeapon, branch);
    return false;
  }
  if (branch < 0 || static_cast<size_t>(branch) >= def->branches.size() || branch >= kWeaponBranches ||
      node != static_cast<int32_t>(w.nodes[branch]) ||
      static_cast<size_t>(node) >= def->branches[static_cast<size_t>(branch)].nodes.size()) {
    reject(world, type, RejectReason::NotAllowed, branch);
    return false;
  }
  const int cost = def->branches[static_cast<size_t>(branch)].nodes[static_cast<size_t>(node)].cost;
  if (w.skillPoints < static_cast<uint32_t>(cost)) {
    reject(world, type, RejectReason::Unaffordable, branch, static_cast<float>(cost));
    return false;
  }
  w.skillPoints -= static_cast<uint32_t>(cost);
  ++w.nodes[branch];
  world.emit(EventType::WeaponNodeUnlocked, branch, node, static_cast<float>(w.def), 0.0f,
             static_cast<float>(w.skillPoints));
  return true;
}

void grantSkillPoints(World& world, uint32_t count) {
  if (count == 0) return;
  world.weapon.skillPoints += count;
  world.weapon.pointsGranted += count;
  world.emit(EventType::SkillPointsGranted, static_cast<int32_t>(world.weapon.skillPoints),
             static_cast<int32_t>(world.weapon.pointsGranted), 0.0f, 0.0f, static_cast<float>(count));
}

bool weaponLevelUp(World& world, uint32_t levelUps) {
  const int every = world.content != nullptr ? world.content->rules.weapons.skillPointEveryLevels : 2;
  if (levelUps == 0 || every <= 0 || levelUps % static_cast<uint32_t>(every) != 0) return false;
  grantSkillPoints(world, 1);
  return true;
}

void weapons(World& world, float dt) {
  if (world.content == nullptr) return;
  WeaponState& w = world.weapon;
  w.lit = weaponMountLit(world);
  if (!world.running()) return;
  w.locked = true;  // the first wave runs: the pick is fixed for the run
  const WeaponDef* def = pickedDef(world);
  if (def == nullptr) return;
  const WeaponStats stats = weaponStats(world);
  const bool launches = stats[WeaponStat::Speed] > 0.0f;  // M5.2: real projectiles
  for (uint8_t i = 0; i < w.pending; ++i) {
    if (launches) launchVolley(world, *def, stats, w.pendingBearing[i], w.pendingPower[i]);
    else resolveShot(world, *def, stats, w.pendingBearing[i]);
  }
  w.pending = 0;
  // Recharge: one charge at a time, light-charged (Q25).
  const uint8_t maxCharges = static_cast<uint8_t>(stats[WeaponStat::Charges]);
  if (w.charges > maxCharges) w.charges = maxCharges;
  if (w.charges < maxCharges) {
    if (w.recharge <= 0.0f) w.recharge = stats[WeaponStat::Cooldown];  // e.g. a new charge slot
    w.recharge -= dt * (w.lit ? lightChargeMult(world) : 1.0f);
    if (w.recharge <= 0.0f) {
      ++w.charges;
      w.recharge = w.charges < maxCharges ? w.recharge + stats[WeaponStat::Cooldown] : 0.0f;
    }
  } else {
    w.recharge = 0.0f;
  }
}

void weaponProjectiles(World& world, float dt) {
  if (!world.running() || world.content == nullptr) return;
  const WeaponDef* def = pickedDef(world);
  if (def == nullptr) return;
  const ContentDB& db = *world.content;
  ProjectilePool& p = world.projectiles;
  EnemyPool& e = world.enemies;
  const float pad = world.maxEnemyRadius;
  for (uint32_t i = 0; i < p.count;) {
    if (!(p.flags[i] & kProjectileWeapon)) {
      ++i;
      continue;
    }
    const float bx = p.posX[i], by = p.posY[i];
    const float ax = bx - p.velX[i] * dt, ay = by - p.velY[i] * dt;
    float fromT = 0.0f;
    bool spent = false;
    auto strike = [&](uint32_t k) {
      const float d = p.damage[i] * typeMultiplier(db, db.enemies[e.type[k]], def->damageType);
      ++world.weapon.hits;
      damageEnemy(world, k, d, def->damageType);
    };
    // Pierce as in M2.6: hits along the path in order; the pierced enemy is
    // skipped by the next searches (this tick and the next).
    for (;;) {
      uint32_t hit = kInvalidIndex;
      float hitT = 2.0f;
      const uint32_t skip = p.lastHit[i];
      world.grid.query((ax < bx ? ax : bx) - pad, (ay < by ? ay : by) - pad, (ax > bx ? ax : bx) + pad,
                       (ay > by ? ay : by) + pad, [&](uint32_t k) {
                         if ((e.flags[k] & kEnemyDead) || k == skip) return;
                         const float t = segmentCircle(ax, ay, bx, by, e.posX[k], e.posY[k], db.enemies[e.type[k]].size);
                         if (t < 0.0f || t < fromT) return;
                         if (t < hitT || (t == hitT && k < hit)) {
                           hitT = t;
                           hit = k;
                         }
                       });
      if (hit == kInvalidIndex) break;
      const float splash = p.splash[i];
      if (splash > 0.0f) {
        const float hx = ax + (bx - ax) * hitT, hy = ay + (by - ay) * hitT;
        const float reach = splash + pad;
        world.grid.query(hx - reach, hy - reach, hx + reach, hy + reach, [&](uint32_t k) {
          if (e.flags[k] & kEnemyDead) return;
          const float dx = e.posX[k] - hx, dy = e.posY[k] - hy;
          const float rr = splash + db.enemies[e.type[k]].size;
          if (dx * dx + dy * dy <= rr * rr) strike(k);
        });
        spent = true;
        break;
      }
      strike(hit);
      if (p.pierce[i] == 0) {
        spent = true;
        break;
      }
      --p.pierce[i];
      p.lastHit[i] = hit;
      fromT = hitT;
    }
    if (spent || p.life[i] <= 0.0f) {
      p.remove(i);
    } else {
      ++i;
    }
  }
}

void hashWeapon(const World& world, Hasher& h) {
  const WeaponState& w = world.weapon;
  if (w.def < 0 && w.pointsGranted == 0) return;
  h.add(w.def);
  h.add(w.locked);
  for (const uint8_t n : w.nodes) h.add(n);
  h.add(w.skillPoints);
  h.add(w.pointsGranted);
  h.add(w.charges);
  h.add(w.recharge);
  h.add(w.shotsFired);
  h.add(w.pending);
  h.add(w.hits);  // M5.2
}

}  // namespace orbitfall
