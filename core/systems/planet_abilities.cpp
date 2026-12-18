// M5.4 planet ability framework (see planet_abilities.h).
#include "systems/planet_abilities.h"

#include <cmath>

#include "sim/hash.h"
#include "sim/mathx.h"
#include "sim/world.h"
#include "systems/cards.h"
#include "systems/combat.h"
#include "systems/enemies.h"
#include "systems/sun.h"

namespace orbitfall {
namespace {

void reject(World& world, CommandType type, RejectReason reason, int32_t a = -1, float value = 0.0f) {
  world.emit(EventType::CommandRejected, a, static_cast<int32_t>(reason),
             static_cast<float>(static_cast<int>(type)), 0.0f, value);
}

const AbilityDef* pickedDef(const World& world) {
  if (world.content == nullptr || world.ability.def < 0 ||
      static_cast<size_t>(world.ability.def) >= world.content->abilities.size())
    return nullptr;
  return &world.content->abilities[static_cast<size_t>(world.ability.def)];
}

// Enemy `i` is within `reach` altitude of the surface (0 = everywhere).
bool withinReach(const World& world, uint32_t i, float reach, float d) {
  if (!(reach > 0.0f)) return true;
  const float size = world.content->enemies[world.enemies.type[i]].size;
  return d - size - world.planet->radius <= reach;
}

float ringRadius(const World& world, const AbilityDef& def, const AbilityEffectDef& fx, float elapsed) {
  const float t = def.duration > 0.0f ? elapsed / def.duration : 1.0f;
  return world.planet->radius + fx.reach * (t < 1.0f ? t : 1.0f);
}

// At activation: Push and StripShields.
void instantEffects(World& world, const AbilityDef& def) {
  EnemyPool& e = world.enemies;
  bool moved = false;
  for (const AbilityEffectDef& fx : def.effects) {
    if (fx.kind != AbilityEffectKind::Push && fx.kind != AbilityEffectKind::StripShields) continue;
    for (uint32_t i = 0; i < e.count; ++i) {
      if (e.flags[i] & kEnemyDead) continue;
      const float d = std::sqrt(e.posX[i] * e.posX[i] + e.posY[i] * e.posY[i]);
      if (!withinReach(world, i, fx.reach, d)) continue;
      if (fx.kind == AbilityEffectKind::Push) {
        if (!(d > 0.0f)) continue;
        e.posX[i] += e.posX[i] / d * fx.amount;
        e.posY[i] += e.posY[i] / d * fx.amount;
        moved = true;
      } else if (e.shield[i] > 0.0f) {
        e.shield[i] = 0.0f;
        e.traits[i] &= ~static_cast<uint32_t>(kTraitShielded);
      }
    }
  }
  if (moved) world.grid.rebuild(e.posX, e.posY, e.count);  // later systems this tick see the new places
}

// M5.5: meteor `k` of `fx` lands: damage to every enemy disc within its blast.
void strikeMeteor(World& world, const AbilityEffectDef& fx, int k) {
  const ContentDB& db = *world.content;
  EnemyPool& e = world.enemies;
  float px = 0.0f, py = 0.0f;
  abilityMeteorPoint(fx, k, world.ability.targetX, world.ability.targetY, px, py);
  int hits = 0;
  float dealt = 0.0f;
  for (uint32_t i = 0; i < e.count; ++i) {
    if (e.flags[i] & kEnemyDead) continue;
    const EnemyDef& ed = db.enemies[e.type[i]];
    const float dx = e.posX[i] - px, dy = e.posY[i] - py, reachR = fx.radius + ed.size;
    if (dx * dx + dy * dy > reachR * reachR) continue;
    const float dmg = fx.damage * typeMultiplier(db, ed, fx.damageType);
    damageEnemy(world, i, dmg, fx.damageType);
    ++hits;
    dealt += dmg;
  }
  world.emit(EventType::MeteorStruck, world.ability.def, hits, px, py, dealt);
}

// While running: Ring sweeps, Slow fields and (M5.5) meteors. `ending`: the
// effect's last tick (every meteor still in the air lands).
void runningEffects(World& world, const AbilityDef& def, float prevElapsed, float dt, bool ending) {
  const ContentDB& db = *world.content;
  EnemyPool& e = world.enemies;
  AbilityState& s = world.ability;
  for (const AbilityEffectDef& fx : def.effects) {
    if (fx.kind == AbilityEffectKind::Slow) {
      for (uint32_t i = 0; i < e.count; ++i) {
        if (e.flags[i] & kEnemyDead) continue;
        const float d = std::sqrt(e.posX[i] * e.posX[i] + e.posY[i] * e.posY[i]);
        if (withinReach(world, i, fx.reach, d)) applySlow(e, i, fx.amount, s.active);
      }
      if (fx.falling && fx.amount > s.fallingSlow) {
        s.fallingSlow = fx.amount;
        s.fallingReach = fx.reach > 0.0f ? world.planet->radius + fx.reach : 0.0f;
      }
    } else if (fx.kind == AbilityEffectKind::Ring) {
      // The ring's front moves from r0 to r1 this tick; an enemy is hit when
      // its near edge crossed the front: beyond r0 a step ago, within r1 now.
      const float r0 = ringRadius(world, def, fx, prevElapsed);
      const float r1 = ringRadius(world, def, fx, prevElapsed + dt);
      if (!(r1 > r0)) continue;
      for (uint32_t i = 0; i < e.count; ++i) {
        if (e.flags[i] & kEnemyDead) continue;
        const float d = std::sqrt(e.posX[i] * e.posX[i] + e.posY[i] * e.posY[i]);
        const EnemyDef& ed = db.enemies[e.type[i]];
        const float edge = d - ed.size;
        if (edge > r1) continue;
        const float inward =
            d > 0.0f ? -(e.velX[i] * e.posX[i] + e.velY[i] * e.posY[i]) / d * dt * speedFactor(e, i) : 0.0f;
        if (edge + (inward > 0.0f ? inward : 0.0f) <= r0) continue;
        damageEnemy(world, i, fx.damage * typeMultiplier(db, ed, fx.damageType), fx.damageType);
      }
    } else if (fx.kind == AbilityEffectKind::Meteor) {  // M5.5
      const int from = abilityMeteorsStruck(fx, def.duration, prevElapsed);
      const int to = ending ? fx.count : abilityMeteorsStruck(fx, def.duration, prevElapsed + dt);
      for (int k = from; k < to; ++k) strikeMeteor(world, fx, k);
    } else if (fx.kind == AbilityEffectKind::Spin) {  // M5.5: read by planetRotation next tick
      s.spinSpeedMult *= fx.amount;
      s.spinAccelMult *= fx.accel;
    } else if (fx.kind == AbilityEffectKind::LightArc) {  // M5.5: read by sunlight next tick
      s.litArcBonus += fx.amount;
    }
  }
}

// M5.5: the farthest target altitude of the picked ability's meteors (0 = no limit).
float meteorReach(const AbilityDef& def) {
  float reach = 0.0f;
  for (const AbilityEffectDef& fx : def.effects)
    if (fx.kind == AbilityEffectKind::Meteor && fx.reach > reach) reach = fx.reach;
  return reach;
}

}  // namespace

bool selectAbility(World& world, int32_t ability) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::SelectAbility;
  if (ability < 0 || static_cast<size_t>(ability) >= world.content->abilities.size()) {
    reject(world, type, RejectReason::InvalidChoice, ability);
    return false;
  }
  if (world.ability.locked || world.phase == Phase::Won || world.phase == Phase::Lost) {
    reject(world, type, RejectReason::WrongPhase, ability);
    return false;
  }
  AbilityState& s = world.ability;
  s.def = static_cast<int16_t>(ability);
  s.cooldown = 0.0f;
  s.active = 0.0f;
  s.elapsed = 0.0f;
  s.pending = false;
  world.emit(EventType::AbilitySelected, ability);
  return true;
}

bool activateAbility(World& world, bool hasTarget, float x, float y) {
  if (world.content == nullptr) return false;
  const CommandType type = CommandType::ActivateAbility;
  const AbilityDef* def = pickedDef(world);
  AbilityState& s = world.ability;
  if (def == nullptr) {
    reject(world, type, RejectReason::NoAbility);
    return false;
  }
  if (!world.running()) {
    reject(world, type, RejectReason::WrongPhase, s.def);
    return false;
  }
  if (s.cooldown > 0.0f || s.pending) {
    reject(world, type, RejectReason::ActiveNotReady, s.def, s.cooldown);
    return false;
  }
  if (def->targeted) {  // M5.5: the target rides on the command
    if (!hasTarget || world.planet == nullptr) {
      reject(world, type, RejectReason::NoTarget, s.def);
      return false;
    }
    const float radius = world.planet->radius, reach = meteorReach(*def);
    float d = std::sqrt(x * x + y * y);
    if (!(d > 0.0f)) {
      x = 1.0f;
      y = 0.0f;
      d = 1.0f;
    }
    float r = d < radius ? radius : d;
    if (reach > 0.0f && r > radius + reach) r = radius + reach;
    s.targetX = x / d * r;
    s.targetY = y / d * r;
  }
  s.pending = true;
  s.cooldown = def->cooldown;
  ++s.activations;
  return true;
}

float abilityChargeRate(const World& world) {
  const AbilityDef* def = pickedDef(world);
  if (def == nullptr || !def->lightCharged) return 1.0f;
  const float channel = world.channel < 0.0f ? 0.0f : (world.channel > 1.0f ? 1.0f : world.channel);
  return 1.0f + (lightChargeMult(world) - 1.0f) * channel;  // M5.7 lightCharge cards included
}

float abilityRingRadius(const World& world, int effect) {
  const AbilityDef* def = pickedDef(world);
  if (def == nullptr || world.planet == nullptr || !(world.ability.active > 0.0f) || effect < 0 ||
      static_cast<size_t>(effect) >= def->effects.size())
    return 0.0f;
  const AbilityEffectDef& fx = def->effects[static_cast<size_t>(effect)];
  if (fx.kind != AbilityEffectKind::Ring) return 0.0f;
  return ringRadius(world, *def, fx, world.ability.elapsed);
}

void abilityMeteorPoint(const AbilityEffectDef& fx, int k, float tx, float ty, float& outX, float& outY) {
  constexpr float kGoldenAngle = 2.39996322972865332f;
  const float n = static_cast<float>(fx.count > 0 ? fx.count : 1);
  const float r = fx.spread * std::sqrt(static_cast<float>(k) / n);
  const float a = kGoldenAngle * static_cast<float>(k);
  outX = tx + r * std::cos(a);
  outY = ty + r * std::sin(a);
}

int abilityMeteorsStruck(const AbilityEffectDef& fx, float duration, float elapsed) {
  if (!(duration > 0.0f)) return fx.count;
  const int n = static_cast<int>(std::floor(elapsed / duration * static_cast<float>(fx.count) + 1e-4f));
  return n < 0 ? 0 : (n > fx.count ? fx.count : n);
}

bool litAt(const World& world, float worldAngle) {
  if (world.planet == nullptr || world.sun == nullptr) return false;
  const float radius = world.planet->radius, width = world.beamWidth();
  if (inBeam(radius, width, world.sunBearing, worldAngle)) return true;
  const float bonus = world.ability.litArcBonus;
  if (!(bonus > 0.0f)) return false;
  const float off = std::fabs(wrapPi(worldAngle - world.sunBearing));
  return off <= 0.5f * litArc(radius, width) + bonus;
}

void planetAbilities(World& world, float dt) {
  if (world.content == nullptr) return;
  AbilityState& s = world.ability;
  s.fallingSlow = 0.0f;
  s.fallingReach = 0.0f;
  s.spinSpeedMult = 1.0f;  // M5.5: set again below while a Spin / LightArc effect runs
  s.spinAccelMult = 1.0f;
  s.litArcBonus = 0.0f;
  s.rate = abilityChargeRate(world);
  if (!world.running()) return;
  s.locked = true;  // the first wave runs: the pick is fixed for the run
  const AbilityDef* def = pickedDef(world);
  if (def == nullptr) return;
  if (s.pending) {
    s.pending = false;
    s.active = def->duration;
    s.elapsed = 0.0f;
    instantEffects(world, *def);
    world.emit(EventType::AbilityActivated, s.def, 0, def->targeted ? s.targetX : 0.0f,
               def->targeted ? s.targetY : 0.0f, def->cooldown);
  }
  if (s.active > 0.0f) {
    const float step = dt < s.active ? dt : s.active;
    const float prev = s.elapsed;
    const bool ending = !(s.active - step > 0.0f);
    runningEffects(world, *def, prev, step, ending);
    s.elapsed += step;
    s.active -= step;
    if (ending) {
      s.active = 0.0f;
      s.spinSpeedMult = 1.0f;  // M5.5: the boosts end with the effect
      s.spinAccelMult = 1.0f;
      s.litArcBonus = 0.0f;
      world.emit(EventType::AbilityEnded, s.def);
    }
  }
  if (s.cooldown > 0.0f) {
    s.cooldown -= dt * s.rate;
    if (!(s.cooldown > 0.0f)) {
      s.cooldown = 0.0f;
      world.emit(EventType::AbilityReady, s.def);
    }
  }
}

void hashAbility(const World& world, Hasher& h) {
  const AbilityState& s = world.ability;
  if (s.def < 0 && s.activations == 0) return;
  h.add(s.def);
  h.add(s.locked);
  h.add(s.pending);
  h.add(s.cooldown);
  h.add(s.active);
  h.add(s.elapsed);
  h.add(s.activations);
  h.add(s.targetX);  // M5.5
  h.add(s.targetY);
}

}  // namespace orbitfall
