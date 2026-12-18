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
// M5.5 kinds: Spin (while it runs, the planet's top spin speed x `amount` and
// its acceleration x `accel`; read through planetRotMaxSpeed / planetRotAccel,
// so it stacks with the rotationSpeed cards), Meteor (targeted: `count`
// meteors strike one after another over the duration around the target point
// the ActivateAbility command carries, each dealing `damage` to every enemy
// whose disc is within `radius`; deterministic golden-angle scatter within
// `spread`, no RNG) and LightArc (Terraform: while it runs the lit arc reaches
// `amount` rad further on each side of the beam; sites there count lit, so
// panels earn, towers get the lit bonus and the ability recharges faster;
// shadows still shade them).
#include <cstdint>

namespace orbitfall {

struct World;
struct Hasher;
struct AbilityEffectDef;

struct AbilityState {
  int16_t def = -1;     // index into ContentDB::abilities, -1 = none picked
  bool locked = false;  // the first wave ran: the pick lasts the run
  bool pending = false; // ActivateAbility accepted this tick; resolved by the system
  float cooldown = 0.0f;  // seconds at 1x until it can fire again; 0 = ready
  float active = 0.0f;    // seconds its effects still run; 0 = idle
  float elapsed = 0.0f;   // seconds since the last activation, while active
  uint32_t activations = 0;  // over the run
  float targetX = 0.0f;      // M5.5: target point of the last activation (targeted abilities)
  float targetY = 0.0f;
  // Derived each tick (not hashed):
  float rate = 1.0f;         // cooldown speed (1 .. lightChargeMult)
  float fallingSlow = 0.0f;  // speed fraction taken off falling objects
  float fallingReach = 0.0f; // ... below this distance from the planet centre
  // M5.5, set at the end of the system for the next tick's planetRotation and
  // sunlight (1 / 0 while no such effect runs):
  float spinSpeedMult = 1.0f;  // planet top spin speed multiplier
  float spinAccelMult = 1.0f;  // planet spin acceleration multiplier
  float litArcBonus = 0.0f;    // extra lit arc on each side of the beam (rad)
};

// Commands (all emit CommandRejected on refusal; x = CommandType).
// SelectAbility: before the first wave only (WrongPhase after); InvalidChoice
// for an unknown index. Emits AbilitySelected {a: ability}. Starts ready.
bool selectAbility(World& world, int32_t ability);
// ActivateAbility: during a wave only (WrongPhase); NoAbility without a pick;
// ActiveNotReady while cooling down (value = seconds left at 1x). The effects
// start later in the same tick: AbilityActivated {a: ability, value: cooldown}.
// M5.5: a targeted ability (AbilityDef::targeted) needs `hasTarget` (NoTarget
// without); the point is moved along its bearing into [surface, surface +
// the meteor reach] and emitted as the event's x/y.
bool activateAbility(World& world, bool hasTarget = false, float x = 0.0f, float y = 0.0f);

// Cooldown speed right now: 1 + (lightChargeMult - 1) x channel for a
// light-charged ability, else 1.
float abilityChargeRate(const World& world);
// Radius of the Ring effect `effect` of the picked ability right now (0 when
// idle or not a ring).
float abilityRingRadius(const World& world, int effect);
// M5.5: impact point of meteor `k` of Meteor effect `effect` around the
// target (tx, ty): golden-angle scatter, meteor 0 on the target.
void abilityMeteorPoint(const AbilityEffectDef& fx, int k, float tx, float ty, float& outX, float& outY);
// M5.5: meteors of a Meteor effect struck after `elapsed` of `duration` s.
int abilityMeteorsStruck(const AbilityEffectDef& fx, float duration, float elapsed);
// M5.5: the world angle is in the planet's light: in the beam, or within the
// running LightArc bonus of its edge (shadows not considered).
bool litAt(const World& world, float worldAngle);

// Pipeline system, after spatialRebuild (and before fallingObjects): pick
// lock, activation, running effects, light-charged cooldown.
void planetAbilities(World& world, float dt);

// Feeds the ability state into the world hash (only once one was picked, so
// older runs keep their hashes).
void hashAbility(const World& world, Hasher& h);

}  // namespace orbitfall
