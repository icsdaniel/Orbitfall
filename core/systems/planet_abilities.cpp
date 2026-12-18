// M5.4 planet ability framework (see planet_abilities.h).
#include "systems/planet_abilities.h"

#include <cmath>

#include "sim/hash.h"
#include "sim/world.h"
#include "systems/cards.h"
#include "systems/combat.h"
#include "systems/enemies.h"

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

// While running: Ring sweeps and Slow fields.
void runningEffects(World& world, const AbilityDef& def, float prevElapsed, float dt) {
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
    }
  }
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

bool activateAbility(World& world) {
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

void planetAbilities(World& world, float dt) {
  if (world.content == nullptr) return;
  AbilityState& s = world.ability;
  s.fallingSlow = 0.0f;
  s.fallingReach = 0.0f;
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
    world.emit(EventType::AbilityActivated, s.def, 0, 0.0f, 0.0f, def->cooldown);
  }
  if (s.active > 0.0f) {
    const float step = dt < s.active ? dt : s.active;
    const float prev = s.elapsed;
    runningEffects(world, *def, prev, step);
    s.elapsed += step;
    s.active -= step;
    if (!(s.active > 0.0f)) {
      s.active = 0.0f;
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
}

}  // namespace orbitfall
