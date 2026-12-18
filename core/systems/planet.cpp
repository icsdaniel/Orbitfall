// M1.1 planet rotation (BRIEF §4.1): the input in [-1, 1] accelerates the spin
// toward input * rotMaxSpeed with rotAccel; with no input the spin decays with
// rotDamping. All numbers come from the planet's content file.
#include "sim/mathx.h"
#include "sim/world.h"
#include "systems/cards.h"
#include "systems/systems.h"

namespace orbitfall {

void planetRotation(World& world, float dt) {
  const PlanetDef* planet = world.planet;
  if (planet == nullptr) return;
  if (world.phase == Phase::Won || world.phase == Phase::Lost) return;  // the run is over
  // Between waves the sim clock is frozen but the player still turns the
  // planet to build, at real speed whatever the time scale.
  if (world.phase == Phase::Intermission) dt = kFixedDt;
  if (dt <= 0.0f) return;

  const float maxSpeed = planetRotMaxSpeed(world);
  float vel = world.planetAngVel;
  const float input = world.rotateInput;
  if (input != 0.0f) {
    const float target = input * maxSpeed;
    const float step = planetRotAccel(world) * dt;  // M5.7 rotationSpeed cards
    if (vel < target) {
      vel = vel + step > target ? target : vel + step;
    } else {
      vel = vel - step < target ? target : vel - step;
    }
  } else {
    // Released: exponential decay, in its exact-arithmetic linear form.
    const float keep = 1.0f - planet->rotDamping * dt;
    vel *= keep > 0.0f ? keep : 0.0f;
  }
  // M5.5: above the top speed (a Spin Overdrive just ended) the spin bleeds
  // off at the acceleration instead of stopping dead.
  if (vel > maxSpeed || vel < -maxSpeed) {
    const float over = (vel > 0.0f ? vel : -vel) - planetRotAccel(world) * dt;
    const float mag = over > maxSpeed ? over : maxSpeed;
    vel = vel > 0.0f ? mag : -mag;
  }
  world.planetAngVel = vel;
  world.planetRotation = wrapTau(world.planetRotation + vel * dt);
}

}  // namespace orbitfall
