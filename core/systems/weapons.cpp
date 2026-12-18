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

// An instant beam from (ax, ay) along unit (ux, uy) out to `length`: the
// first enemy disc on it is hit for `damage` (soft counters apply), with
// `splash` > 0 every disc within it of the impact. Emits WeaponFired.
void fireBeam(World& world, const WeaponDef& def, float ax, float ay, float ux, float uy, float length,
              float damage, float splash) {
  const ContentDB& db = *world.content;
  EnemyPool& e = world.enemies;
  const float bx = ax + ux * length, by = ay + uy * length;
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

// The generic fire path: an instant radial shot from the surface.
void resolveShot(World& world, const WeaponDef& def, const WeaponStats& stats, float bearing) {
  const float r0 = world.planet != nullptr ? world.planet->radius : 0.0f;
  const float ux = std::cos(bearing), uy = std::sin(bearing);
  fireBeam(world, def, ux * r0, uy * r0, ux, uy, stats[WeaponStat::Range], stats[WeaponStat::Damage],
           stats[WeaponStat::Splash]);
}

// --- M5.9 orbit weapons ---

// The orbit gun fires one beam from the satellite along its barrel now.
void fireOrbital(World& world, const WeaponDef& def, const WeaponStats& stats, const OrbitalState& o) {
  const float a = o.normal + world.weapon.aim;
  fireBeam(world, def, o.x, o.y, std::cos(a), std::sin(a), o.reach, o.damage, stats[WeaponStat::Splash]);
}

// Barrel offset (from the normal, clamped into the arc) that points at (x, y).
float orbitalOffset(const OrbitalState& o, float x, float y) {
  return clampf(wrapPi(std::atan2(y - o.y, x - o.x) - o.normal), -o.halfArc, o.halfArc);
}

void dropOrbitShot(WeaponState& w) {
  for (uint8_t k = 0; k + 1 < w.orbitCount; ++k) {
    w.orbitX[k] = w.orbitX[k + 1];
    w.orbitY[k] = w.orbitY[k + 1];
    w.orbitEnemy[k] = w.orbitEnemy[k + 1];
  }
  --w.orbitCount;
}

// Waiting shots follow their enemies; the barrel slews toward the first at
// the sweep speed and fires each one it reaches (several per tick if the
// slew budget allows).
void slewOrbital(World& world, const WeaponDef& def, const WeaponStats& stats, float dt) {
  WeaponState& w = world.weapon;
  const EnemyPool& e = world.enemies;
  for (uint8_t m = 0; m < w.orbitCount; ++m) {
    const uint32_t k = w.orbitEnemy[m];
    if (k == kInvalidIndex) continue;
    if (k >= e.count || (e.flags[k] & kEnemyDead)) {
      w.orbitEnemy[m] = kInvalidIndex;  // gone: the shot goes to where it was
      continue;
    }
    w.orbitX[m] = e.posX[k];
    w.orbitY[m] = e.posY[k];
  }
  const OrbitalState o = orbitalState(world);
  float budget = o.sweep * dt;
  while (w.orbitCount > 0) {
    const float want = orbitalOffset(o, w.orbitX[0], w.orbitY[0]);
    const float diff = want - w.aim;
    if (std::fabs(diff) > budget) {
      w.aim += diff > 0.0f ? budget : -budget;
      break;
    }
    budget -= std::fabs(diff);
    w.aim = want;
    fireOrbital(world, def, stats, o);
    ++w.shotsFired;
    dropOrbitShot(w);
  }
}

// --- M5.8 marking weapons ---

// Drops the waiting marks, giving their charges back (wave over, weapon switched).
void clearMarks(World& world, uint8_t maxCharges) {
  WeaponState& w = world.weapon;
  const uint32_t back = w.charges + w.markCount;
  w.charges = static_cast<uint8_t>(back < maxCharges ? back : maxCharges);
  w.markCount = 0;
  w.salvoTimer = 0.0f;
  w.launchNow = false;
}

void dropMark(WeaponState& w, uint8_t m) {
  for (uint8_t k = m; k + 1 < w.markCount; ++k) {
    w.markX[k] = w.markX[k + 1];
    w.markY[k] = w.markY[k + 1];
    w.markEnemy[k] = w.markEnemy[k + 1];
  }
  --w.markCount;
}

// Marks follow their enemies; one whose enemy died drops and refunds its charge.
void trackMarks(World& world, uint8_t maxCharges) {
  WeaponState& w = world.weapon;
  const EnemyPool& e = world.enemies;
  for (uint8_t m = 0; m < w.markCount;) {
    const uint32_t k = w.markEnemy[m];
    if (k == kInvalidIndex) {
      ++m;
      continue;
    }
    if (k >= e.count || (e.flags[k] & kEnemyDead)) {
      dropMark(w, m);
      if (w.charges < maxCharges) ++w.charges;
      continue;
    }
    w.markX[m] = e.posX[k];
    w.markY[m] = e.posY[k];
    ++m;
  }
  if (w.markCount == 0) w.salvoTimer = 0.0f;
}

void launchSalvo(World& world, const WeaponDef& def, const WeaponStats& stats) {
  WeaponState& w = world.weapon;
  ProjectilePool& p = world.projectiles;
  const float r0 = world.planet != nullptr ? world.planet->radius : 0.0f;
  const int salvo = static_cast<int>(stats[WeaponStat::Salvo]);
  const float speed = def.missileSpeed;
  // Fuel: enough to reach the far edge of the range and chase a while.
  const float life = 2.0f * (r0 + stats[WeaponStat::Range]) / speed;
  uint32_t launched = 0;
  for (uint8_t m = 0; m < w.markCount; ++m) {
    const float base = std::atan2(w.markY[m], w.markX[m]);
    for (int j = 0; j < salvo; ++j) {
      const uint32_t k = p.add();
      if (k == kInvalidIndex) break;  // pool full: the missile is lost
      const float a = base + (static_cast<float>(j) - 0.5f * static_cast<float>(salvo - 1)) * def.salvoSpread;
      const float ux = std::cos(a), uy = std::sin(a);
      p.posX[k] = ux * r0;
      p.posY[k] = uy * r0;
      p.velX[k] = ux * speed;
      p.velY[k] = uy * speed;
      p.damage[k] = stats[WeaponStat::Damage];
      p.splash[k] = stats[WeaponStat::Splash];
      p.life[k] = life;
      p.range[k] = w.markX[m];
      p.origin[k] = w.markY[m];
      p.lastHit[k] = w.markEnemy[m];
      p.type[k] = static_cast<uint16_t>(w.def);
      p.flags[k] = kProjectileMissile;
      ++launched;
    }
  }
  w.missilesLaunched += launched;
  world.emit(EventType::SalvoLaunched, w.def, static_cast<int32_t>(launched), 0.0f, 0.0f,
             static_cast<float>(w.markCount));
  w.markCount = 0;
  w.salvoTimer = 0.0f;
  w.launchNow = false;
}

void detonate(World& world, const WeaponDef& def, uint32_t i) {
  const ContentDB& db = *world.content;
  EnemyPool& e = world.enemies;
  const ProjectilePool& p = world.projectiles;
  const float x = p.posX[i], y = p.posY[i];
  const float damage = p.damage[i], splash = p.splash[i];
  const uint32_t target = p.lastHit[i];
  float dealt = 0.0f;
  int32_t hitType = -1;
  auto strike = [&](uint32_t k) {
    const float d = damage * typeMultiplier(db, db.enemies[e.type[k]], def.damageType);
    dealt += d;
    damageEnemy(world, k, d, def.damageType);
  };
  if (target != kInvalidIndex && target < e.count && !(e.flags[target] & kEnemyDead)) hitType = e.type[target];
  if (splash > 0.0f) {
    const float reach = splash + world.maxEnemyRadius;
    world.grid.query(x - reach, y - reach, x + reach, y + reach, [&](uint32_t k) {
      if (e.flags[k] & kEnemyDead) return;
      const float dx = e.posX[k] - x, dy = e.posY[k] - y;
      const float rr = splash + db.enemies[e.type[k]].size;
      if (dx * dx + dy * dy <= rr * rr) strike(k);
    });
  } else if (hitType >= 0) {
    strike(target);
  }
  world.emit(EventType::WeaponFired, world.weapon.def, hitType, x, y, dealt);
}

// Steers every missile toward its mark and blows up the ones that arrived.
// Runs before projectileMovement, which then flies them along the new velocity.
void steerMissiles(World& world, float dt) {
  ProjectilePool& p = world.projectiles;
  const EnemyPool& e = world.enemies;
  const ContentDB& db = *world.content;
  for (uint32_t i = 0; i < p.count;) {
    if (!(p.flags[i] & kProjectileMissile) || p.type[i] >= db.weapons.size()) {
      ++i;
      continue;
    }
    const WeaponDef& def = db.weapons[p.type[i]];
    uint32_t& target = p.lastHit[i];
    float hitRadius = 4.0f;
    if (target != kInvalidIndex) {
      if (target >= e.count || (e.flags[target] & kEnemyDead)) {
        target = kInvalidIndex;  // lost: fly on to where it was
      } else {
        p.range[i] = e.posX[target];
        p.origin[i] = e.posY[target];
        hitRadius = db.enemies[e.type[target]].size;
      }
    }
    const float dx = p.range[i] - p.posX[i], dy = p.origin[i] - p.posY[i];
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist <= hitRadius || p.life[i] <= 0.0f) {
      detonate(world, def, i);
      p.remove(i);
      continue;
    }
    const float speed = def.missileSpeed;
    const float step = speed * dt;
    if (dist <= step) {  // arrives this tick
      p.velX[i] = dx / dt;
      p.velY[i] = dy / dt;
    } else {
      // Turn toward the mark at most missileTurn x dt; inside the turning
      // circle (it would orbit) point straight at it.
      const float cur = std::atan2(p.velY[i], p.velX[i]);
      const float want = std::atan2(dy, dx);
      float diff = want - cur;
      while (diff > kPi) diff -= kTau;
      while (diff < -kPi) diff += kTau;
      const float maxTurn = def.missileTurn * dt;
      float heading = want;
      if (dist > 1.5f * speed / def.missileTurn && std::fabs(diff) > maxTurn)
        heading = cur + (diff > 0.0f ? maxTurn : -maxTurn);
      p.velX[i] = std::cos(heading) * speed;
      p.velY[i] = std::sin(heading) * speed;
    }
    ++i;
  }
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
  out[WeaponStat::Salvo] = std::floor(out[WeaponStat::Salvo] + 0.5f);  // M5.8
  if (out[WeaponStat::Salvo] < 1.0f) out[WeaponStat::Salvo] = 1.0f;
  if (out[WeaponStat::Salvo] > 16.0f) out[WeaponStat::Salvo] = 16.0f;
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
  if (!litAt(world, angle)) return false;  // M5.5: the beam, plus a running LightArc
  return !isShaded(world.shade.data(), world.shadeCount, radius * std::sin(angle - world.sunBearing));
}

OrbitalState orbitalStatsAt(const WeaponDef& def, const WeaponStats& stats, float altitude) {
  OrbitalState o;
  const float top = stats[WeaponStat::Altitude] > def.minAltitude ? stats[WeaponStat::Altitude] : def.minAltitude;
  o.altitude = clampf(altitude, def.minAltitude, top);
  o.halfArc = 0.5f * stats[WeaponStat::Arc] * (kPi / 180.0f);
  if (o.halfArc > kPi) o.halfArc = kPi;
  o.sweep = curveValue(def.sweepCurve, o.altitude) * stats[WeaponStat::Sweep];
  o.reach = curveValue(def.reachCurve, o.altitude) * stats[WeaponStat::Range];
  o.damage = curveValue(def.damageCurve, o.altitude) * stats[WeaponStat::Damage];
  return o;
}

OrbitalState orbitalState(const World& world) {
  const WeaponDef* def = pickedDef(world);
  if (def == nullptr || !def->orbit) return OrbitalState();
  OrbitalState o = orbitalStatsAt(*def, weaponStats(world), world.weapon.altitude);
  o.normal = weaponMountAngle(world);
  const float r = (world.planet != nullptr ? world.planet->radius : 0.0f) + o.altitude;
  o.x = std::cos(o.normal) * r;
  o.y = std::sin(o.normal) * r;
  return o;
}

bool pointLit(const World& world, float x, float y) {
  if (world.planet == nullptr || world.sun == nullptr) return false;
  const float sx = std::cos(world.sunBearing), sy = std::sin(world.sunBearing);
  const float along = x * sx + y * sy;  // toward the sun
  const float across = sx * y - sy * x;  // beam space (shadows.h)
  if (std::fabs(across) > 0.5f * world.beamWidth()) return false;
  if (along <= 0.0f && std::fabs(across) < world.planet->radius) return false;  // the planet's own shadow
  // Casters between the point and the sun (enemies flagged shadowCaster,
  // living enemy planets) shade it.
  if (world.content != nullptr) {
    const EnemyPool& e = world.enemies;
    for (uint32_t i = 0; i < e.count; ++i) {
      const EnemyDef& d = world.content->enemies[e.type[i]];
      if (!d.shadowCaster || (e.flags[i] & kEnemyDead)) continue;
      if (e.posX[i] * sx + e.posY[i] * sy <= along) continue;
      if (std::fabs(sx * e.posY[i] - sy * e.posX[i] - across) <= d.size) return false;
    }
    for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
      const EnemyPlanetState& p = world.enemyPlanets[i];
      if (!p.alive || p.x * sx + p.y * sy <= along) continue;
      const float r = world.content->enemyPlanets[static_cast<size_t>(p.def)].radius;
      if (std::fabs(sx * p.y - sy * p.x - across) <= r) return false;
    }
  }
  return true;
}

bool setWeaponAltitude(World& world, float altitude) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::SetWeaponAltitude;
  const WeaponDef* def = pickedDef(world);
  if (def == nullptr) {
    reject(world, type, RejectReason::NoWeapon);
    return false;
  }
  if (!def->orbit) {
    reject(world, type, RejectReason::NotAllowed, world.weapon.def);
    return false;
  }
  world.weapon.altitude = orbitalStatsAt(*def, weaponStats(world), altitude).altitude;
  return true;
}

bool fireWeaponAt(World& world, float x, float y, float tolerance) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::FireWeaponAt;
  const WeaponDef* def = pickedDef(world);
  WeaponState& w = world.weapon;
  if (def == nullptr) {
    reject(world, type, RejectReason::NoWeapon);
    return false;
  }
  if (!def->orbit) {
    reject(world, type, RejectReason::NotAllowed, w.def);
    return false;
  }
  if (!world.running()) {
    reject(world, type, RejectReason::WrongPhase, w.def);
    return false;
  }
  const ContentDB& db = *world.content;
  const EnemyPool& e = world.enemies;
  uint32_t pick = kInvalidIndex;
  float best = tolerance;
  for (uint32_t k = 0; k < e.count; ++k) {
    if (e.flags[k] & kEnemyDead) continue;
    const float dx = e.posX[k] - x, dy = e.posY[k] - y;
    const float gap = std::sqrt(dx * dx + dy * dy) - db.enemies[e.type[k]].size;
    if (gap < best || (pick == kInvalidIndex && gap <= best)) {
      best = gap;
      pick = k;
    }
  }
  const float tx = pick != kInvalidIndex ? e.posX[pick] : x;
  const float ty = pick != kInvalidIndex ? e.posY[pick] : y;
  const float size = pick != kInvalidIndex ? db.enemies[e.type[pick]].size : 0.0f;
  const OrbitalState o = orbitalState(world);
  const float off = wrapPi(std::atan2(ty - o.y, tx - o.x) - o.normal);
  if (std::fabs(off) > o.halfArc) {
    reject(world, type, RejectReason::OutOfArc, w.def, off);
    return false;
  }
  const float dist = std::sqrt((tx - o.x) * (tx - o.x) + (ty - o.y) * (ty - o.y));
  if (dist - size > o.reach) {
    reject(world, type, RejectReason::OutOfRange, w.def, dist);
    return false;
  }
  if (w.charges == 0 || w.orbitCount >= kMaxWeaponShots) {
    reject(world, type, RejectReason::ActiveNotReady, w.def, w.recharge);
    return false;
  }
  --w.charges;
  if (w.recharge <= 0.0f) w.recharge = weaponStats(world)[WeaponStat::Cooldown];
  const uint8_t m = w.orbitCount++;
  w.orbitX[m] = tx;
  w.orbitY[m] = ty;
  w.orbitEnemy[m] = pick;
  return true;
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
  w.markCount = 0;  // M5.8
  w.salvoTimer = 0.0f;
  w.launchNow = false;
  const WeaponDef& def = world.content->weapons[static_cast<size_t>(weapon)];  // M5.9
  w.altitude = def.orbit ? def.startAltitude : 0.0f;
  w.aim = 0.0f;
  w.orbitCount = 0;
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
  if (def->marks) {  // M5.8: LAUNCH the waiting marks now
    if (w.markCount == 0) {
      reject(world, type, RejectReason::NotAllowed, w.def);
      return false;
    }
    w.launchNow = true;
    return true;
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

bool markTarget(World& world, float x, float y, float tolerance) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::MarkTarget;
  const WeaponDef* def = pickedDef(world);
  WeaponState& w = world.weapon;
  if (def == nullptr) {
    reject(world, type, RejectReason::NoWeapon);
    return false;
  }
  if (!def->marks || w.markCount >= kMaxWeaponMarks) {
    reject(world, type, RejectReason::NotAllowed, w.def);
    return false;
  }
  if (!world.running()) {
    reject(world, type, RejectReason::WrongPhase, w.def);
    return false;
  }
  // The enemy under the point: nearest disc edge within the tolerance.
  const ContentDB& db = *world.content;
  const EnemyPool& e = world.enemies;
  uint32_t pick = kInvalidIndex;
  float best = tolerance;
  for (uint32_t k = 0; k < e.count; ++k) {
    if (e.flags[k] & kEnemyDead) continue;
    const float dx = e.posX[k] - x, dy = e.posY[k] - y;
    const float gap = std::sqrt(dx * dx + dy * dy) - db.enemies[e.type[k]].size;
    if (gap < best || (pick == kInvalidIndex && gap <= best)) {
      best = gap;
      pick = k;
    }
  }
  const float mx = pick != kInvalidIndex ? e.posX[pick] : x;
  const float my = pick != kInvalidIndex ? e.posY[pick] : y;
  const float reach = (world.planet != nullptr ? world.planet->radius : 0.0f) + weaponStats(world)[WeaponStat::Range];
  const float dist = std::sqrt(mx * mx + my * my);
  if (dist > reach) {
    reject(world, type, RejectReason::OutOfRange, w.def, dist);
    return false;
  }
  if (w.charges == 0) {
    reject(world, type, RejectReason::ActiveNotReady, w.def, w.recharge);
    return false;
  }
  const WeaponStats stats = weaponStats(world);
  --w.charges;
  if (w.recharge <= 0.0f) w.recharge = stats[WeaponStat::Cooldown];
  if (w.markCount == 0) w.salvoTimer = stats[WeaponStat::Delay];
  const uint8_t m = w.markCount++;
  w.markX[m] = mx;
  w.markY[m] = my;
  w.markEnemy[m] = pick;
  ++w.marksPlaced;
  world.emit(EventType::MarkPlaced, m, pick != kInvalidIndex ? static_cast<int32_t>(e.type[pick]) : -1, mx, my,
             static_cast<float>(w.markCount));
  return true;
}

void weaponEnemyRemoved(World& world, uint32_t removed, uint32_t moved) {
  const WeaponDef* def = pickedDef(world);
  if (def == nullptr) return;
  WeaponState& w = world.weapon;
  for (uint8_t m = 0; m < w.orbitCount; ++m) {  // M5.9: a gone target leaves its shot on the point
    if (w.orbitEnemy[m] == removed) w.orbitEnemy[m] = kInvalidIndex;
    else if (w.orbitEnemy[m] == moved) w.orbitEnemy[m] = removed;
  }
  if (!def->marks) return;
  const uint8_t maxCharges = static_cast<uint8_t>(weaponStats(world)[WeaponStat::Charges]);
  for (uint8_t m = 0; m < w.markCount;) {
    if (w.markEnemy[m] == removed) {  // its enemy is gone: the mark drops, the charge comes back
      dropMark(w, m);
      if (w.charges < maxCharges) ++w.charges;
      continue;
    }
    if (w.markEnemy[m] == moved) w.markEnemy[m] = removed;
    ++m;
  }
  if (w.markCount == 0) w.salvoTimer = 0.0f;
  ProjectilePool& p = world.projectiles;
  for (uint32_t i = 0; i < p.count; ++i) {
    if (!(p.flags[i] & kProjectileMissile)) continue;
    if (p.lastHit[i] == removed) p.lastHit[i] = kInvalidIndex;
    else if (p.lastHit[i] == moved) p.lastHit[i] = removed;
  }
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
  const WeaponDef* picked = pickedDef(world);
  if (picked != nullptr && picked->orbit) {  // M5.9: the satellite's own light
    const OrbitalState o = orbitalState(world);
    w.lit = pointLit(world, o.x, o.y);
  } else {
    w.lit = weaponMountLit(world);
  }
  if (!world.running()) {
    // M5.8: marks do not outlive their wave; their charges come back.
    if (w.markCount > 0 || w.launchNow) clearMarks(world, static_cast<uint8_t>(weaponStats(world)[WeaponStat::Charges]));
    if (w.orbitCount > 0) {  // M5.9: neither do waiting orbit shots
      const uint32_t back = w.charges + w.orbitCount;
      const uint32_t most = static_cast<uint32_t>(weaponStats(world)[WeaponStat::Charges]);
      w.charges = static_cast<uint8_t>(back < most ? back : most);
      w.orbitCount = 0;
    }
    return;
  }
  w.locked = true;  // the first wave runs: the pick is fixed for the run
  const WeaponDef* def = pickedDef(world);
  if (def == nullptr) return;
  const WeaponStats stats = weaponStats(world);
  const bool launches = stats[WeaponStat::Speed] > 0.0f;  // M5.2: real projectiles
  if (def->orbit) {  // M5.9: FireWeapon = along the barrel now; taps slew first
    const OrbitalState o = orbitalState(world);
    for (uint8_t i = 0; i < w.pending; ++i) fireOrbital(world, *def, stats, o);
    w.pending = 0;
    slewOrbital(world, *def, stats, dt);
  }
  for (uint8_t i = 0; i < w.pending; ++i) {
    if (launches) launchVolley(world, *def, stats, w.pendingBearing[i], w.pendingPower[i]);
    else resolveShot(world, *def, stats, w.pendingBearing[i]);
  }
  w.pending = 0;
  const uint8_t maxCharges = static_cast<uint8_t>(stats[WeaponStat::Charges]);
  if (def->marks) {  // M5.8: marks follow their enemies; the salvo goes at 0 or on LAUNCH
    steerMissiles(world, dt);
    trackMarks(world, maxCharges);
    if (w.markCount > 0) {
      w.salvoTimer -= dt;
      if (w.launchNow || w.salvoTimer <= 0.0f) launchSalvo(world, *def, stats);
    }
    w.launchNow = false;
  }
  // Recharge: one charge at a time, light-charged (Q25).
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
  const WeaponDef* def = pickedDef(world);
  if (def != nullptr && def->orbit) {  // M5.9: only for orbit weapons
    h.add(w.altitude);
    h.add(w.aim);
    h.add(w.orbitCount);
    for (uint8_t m = 0; m < w.orbitCount; ++m) {
      h.add(w.orbitX[m]);
      h.add(w.orbitY[m]);
      h.add(w.orbitEnemy[m]);
    }
  }
  if (w.marksPlaced == 0) return;  // M5.8: only once a mark was placed
  h.add(w.markCount);
  for (uint8_t m = 0; m < w.markCount; ++m) {
    h.add(w.markX[m]);
    h.add(w.markY[m]);
    h.add(w.markEnemy[m]);
  }
  h.add(w.salvoTimer);
  h.add(w.marksPlaced);
  h.add(w.missilesLaunched);
}

}  // namespace orbitfall
