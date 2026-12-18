#pragma once
// M5.4 planet ability framework (PLAN M5, DECISIONS Q2, Q25).
//
// One planet ability per run (content/abilities/*.json), picked before the
// first wave with SelectAbility and locked once the first wave runs. It never
// fires on its own: only the ActivateAbility command fires it (Q2). Firing
// starts its effects for `duration` seconds and its `cooldown`, counted from
// the activation. The cooldown is light-charged: it runs at
// 1 + (rules.lightChargeMult - 1) x World::channel, where channel is the lit,
// unshaded share of the planet's solar panel capacity (the Sun Lens' channel),
// so a planet whose panels sit in the beam recharges up to lightChargeMult x
// faster and one in the dark (or with no panels) at 1x.
//
// The engine reads effect kinds, never ability ids. Kinds (AbilityEffectKind):
// Ring (a damaging ring sweeping from the surface out to `reach` over the
// duration, hitting each enemy once as it crosses it), Slow (enemies, and with
// `falling` falling objects, within `reach` slowed by `amount` while it runs),
// Push (at activation, enemies within `reach` pushed `amount` outward) and
// StripShields (at activation, enemies within `reach` lose their shield).
// `reach` is altitude above the surface; 0 = everywhere.
#include <cstdint>

namespace orbitfall {

struct World;
struct Hasher;

struct AbilityState {
  int16_t def = -1;     // index into ContentDB::abilities, -1 = none picked
  bool locked = false;  // the first wave ran: the pick lasts the run
  bool pending = false; // ActivateAbility accepted this tick; resolved by the system
  float cooldown = 0.0f;  // seconds at 1x until it can fire again; 0 = ready
  float active = 0.0f;    // seconds its effects still run; 0 = idle
  float elapsed = 0.0f;   // seconds since the last activation, while active
  uint32_t activations = 0;  // over the run
  // Derived each tick (not hashed):
  float rate = 1.0f;         // cooldown speed (1 .. lightChargeMult)
  float fallingSlow = 0.0f;  // speed fraction taken off falling objects
  float fallingReach = 0.0f; // ... below this distance from the planet centre
};

// Commands (all emit CommandRejected on refusal; x = CommandType).
// SelectAbility: before the first wave only (WrongPhase after); InvalidChoice
// for an unknown index. Emits AbilitySelected {a: ability}. Starts ready.
bool selectAbility(World& world, int32_t ability);
// ActivateAbility: during a wave only (WrongPhase); NoAbility without a pick;
// ActiveNotReady while cooling down (value = seconds left at 1x). The effects
// start later in the same tick: AbilityActivated {a: ability, value: cooldown}.
bool activateAbility(World& world);

// Cooldown speed right now: 1 + (lightChargeMult - 1) x channel for a
// light-charged ability, else 1.
float abilityChargeRate(const World& world);
// Radius of the Ring effect `effect` of the picked ability right now (0 when
// idle or not a ring).
float abilityRingRadius(const World& world, int effect);

// Pipeline system, after spatialRebuild (and before fallingObjects): pick
// lock, activation, running effects, light-charged cooldown.
void planetAbilities(World& world, float dt);

// Feeds the ability state into the world hash (only once one was picked, so
// older runs keep their hashes).
void hashAbility(const World& world, Hasher& h);

}  // namespace orbitfall
