#include "systems/motes.h"

#include <cmath>

#include "sim/world.h"

namespace orbitfall {

namespace {

void spawnMote(World& world, const MoteRulesDef& rules) {
  Mote* slot = nullptr;
  uint32_t alive = 0;
  for (Mote& m : world.motes) {
    if (m.active) {
      ++alive;
    } else if (slot == nullptr) {
      slot = &m;
    }
  }
  if (slot == nullptr || alive >= static_cast<uint32_t>(rules.maxAlive) || world.planet == nullptr) return;
  // Along the beam towards the sun, anywhere across its width.
  const float dist = world.planet->radius + world.moteRng.range(rules.distMin, rules.distMax);
  const float half = 0.45f * world.beamWidth();
  const float side = world.moteRng.range(-half, half);
  const float c = std::cos(world.sunBearing);
  const float s = std::sin(world.sunBearing);
  slot->x = c * dist - s * side;
  slot->y = s * dist + c * side;
  slot->life = rules.lifetime;
  slot->ttl = rules.lifetime;
  slot->value = rules.value;
  slot->id = ++world.moteSerial;
  slot->active = true;
}

}  // namespace

void motes(World& world, float dt) {
  if (world.content == nullptr) return;
  const MoteRulesDef& rules = world.content->rules.motes;
  if (!rules.enabled || world.phase != Phase::Wave) {
    for (Mote& m : world.motes) m.active = false;
    world.moteTimer = 0.0f;
    return;
  }
  for (Mote& m : world.motes) {
    if (!m.active) continue;
    m.ttl -= dt;
    if (m.ttl <= 0.0f) m.active = false;
  }
  if (world.moteTimer <= 0.0f) {  // first tick of a wave: roll the first wait
    world.moteTimer = world.moteRng.range(rules.everyMin, rules.everyMax);
    return;
  }
  world.moteTimer -= dt;
  if (world.moteTimer <= 0.0f) {
    spawnMote(world, rules);
    world.moteTimer = world.moteRng.range(rules.everyMin, rules.everyMax);
  }
}

bool collectMote(World& world, uint32_t id) {
  for (Mote& m : world.motes) {
    if (!m.active || m.id != id) continue;
    m.active = false;
    world.stardust += m.value;
    ++world.motesCollected;
    world.emit(EventType::MoteCollected, static_cast<int32_t>(id), 0, m.x, m.y, m.value);
    return true;
  }
  return false;
}

}  // namespace orbitfall
