#include "systems/sun.h"

#include <cmath>

#include "sim/mathx.h"
#include "sim/world.h"
#include "systems/enemies.h"
#include "systems/sectors.h"
#include "systems/shadows.h"
#include "systems/systems.h"
#include "systems/towers.h"
#include "systems/upgrades.h"

namespace orbitfall {
namespace {

float constantDrift(const SunDef& def, float bearing, float dt) {
  return wrapTau(bearing + def.speed * dt);
}

float fixedSun(const SunDef& def, float /*bearing*/, float /*dt*/) { return wrapTau(def.start); }

// Indexed by SunPathType.
constexpr SunPath kSunPaths[] = {
    {"constant_drift", constantDrift},
    {"fixed", fixedSun},
};

}  // namespace

const SunPath& sunPathFor(SunPathType type) {
  const size_t i = static_cast<size_t>(type);
  return kSunPaths[i < sizeof(kSunPaths) / sizeof(kSunPaths[0]) ? i : 0];
}

bool inBeam(float planetRadius, float beamWidth, float sunBearing, float worldAngle) {
  const float d = worldAngle - sunBearing;
  return std::cos(d) > 0.0f && std::fabs(planetRadius * std::sin(d)) <= 0.5f * beamWidth;
}

float litArc(float planetRadius, float beamWidth) {
  if (!(planetRadius > 0.0f)) return 0.0f;
  return 2.0f * std::asin(clampf(beamWidth / (2.0f * planetRadius), 0.0f, 1.0f));
}

void sunlight(World& world, float dt) {
  if (world.planet == nullptr || world.sun == nullptr) return;
  if (world.running() && world.sunPath != nullptr) {
    world.sunBearing = world.sunPath->advance(*world.sun, world.sunBearing, dt);
  }
  world.beamDimming = sectorDimming(world);  // M4.2: each living enemy planet dims the sun
  world.beamStrength = world.sun->baseStrength * world.lightMult * world.beamDimming;

  const float radius = world.planet->radius;
  const float sx = std::cos(world.sunBearing), sy = std::sin(world.sunBearing);

  // Shadows (M1.8): one interval per shadow caster, merged.
  uint32_t count = 0;
  if (world.content != nullptr) {
    const EnemyPool& e = world.enemies;
    const uint32_t capacity = static_cast<uint32_t>(world.shade.size());
    for (uint32_t i = 0; i < e.count && count < capacity; ++i) {
      const EnemyDef& def = world.content->enemies[e.type[i]];
      if (!def.shadowCaster || (e.flags[i] & kEnemyDead)) continue;
      if (casterInterval(e.posX[i], e.posY[i], def.size, sx, sy, radius, world.shade[count])) ++count;
    }
  }
  // M4.2: enemy planets between the sun and the home planet shade it too.
  for (uint32_t i = 0; i < world.enemyPlanetCount && count < static_cast<uint32_t>(world.shade.size()); ++i) {
    const EnemyPlanetState& p = world.enemyPlanets[i];
    if (!p.alive) continue;
    const float r = world.content->enemyPlanets[static_cast<size_t>(p.def)].radius;
    if (casterInterval(p.x, p.y, r, sx, sy, radius, world.shade[count])) ++count;
  }
  world.shadeCount = mergeIntervals(world.shade.data(), count);

  // Lit and shaded flags are refreshed in every phase: the planet also turns
  // between waves.
  const uint32_t n = world.siteCount();  // both rings (M2.1)
  uint32_t shadedSlots = 0;
  bool changed = false;
  for (uint32_t s = 0; s < n; ++s) {
    BuildingSlot& b = world.site(s);
    const uint8_t before = b.flags;
    b.flags &= static_cast<uint8_t>(~(kSlotLit | kSlotShaded));
    const float angle = world.siteAngle(s) + world.planetRotation;
    if (litAt(world, angle)) {  // M5.5: the beam, plus a running LightArc (Terraform)
      b.flags |= kSlotLit;
      if (isShaded(world.shade.data(), world.shadeCount, radius * std::sin(angle - world.sunBearing))) {
        b.flags |= kSlotShaded;
        if (!world.siteElevated(s)) ++shadedSlots;  // the event counts ring slots
      }
    }
    changed = changed || ((before ^ b.flags) & kSlotShaded) != 0;
  }
  world.channel = panelChannel(world);  // M2.6: what the Sun Lens channels this tick
  if (changed) {
    world.emit(EventType::ShadowChanged, static_cast<int32_t>(shadedSlots),
               static_cast<int32_t>(world.shadeCount));
  }
}

void income(World& world, float dt) {
  if (world.content == nullptr || world.planet == nullptr) return;
  float rate = 0.0f, drillRate = 0.0f;
  const uint32_t n = world.siteCount();
  for (uint32_t s = 0; s < n; ++s) {
    const BuildingSlot& b = world.site(s);
    if (b.type < 0) continue;
    const BuildingDef& def = world.content->buildings[static_cast<size_t>(b.type)];
    // M2.7: a running drill earns whatever the light (overheated ones do not).
    if (def.kind == BuildingKind::Drill) {
      if (b.overheat <= 0.0f) drillRate += effectiveStats(def, b.tiers).income * b.incomeMult;
      continue;
    }
    if ((b.flags & (kSlotLit | kSlotShaded)) != kSlotLit) continue;
    // M2.2 upgrades, then M2.1 elevated/aura multiplier.
    if (def.kind == BuildingKind::Panel)
      rate += effectiveStats(def, b.tiers).income * world.beamStrength * b.incomeMult;
  }
  rate += world.satelliteIncomePerSecond;  // M6.1: lit Solar Sails (satellites system)
  world.incomePerSecond = rate;
  world.drillIncomePerSecond = drillRate;
  const float total = rate + drillRate;
  if (!world.running() || !(total > 0.0f) || !(dt > 0.0f)) return;
  const float before = world.stardust;
  world.stardust += total * dt;
  // The HUD shows whole stardust: one event per unit earned, not one per tick.
  if (std::floor(world.stardust) != std::floor(before)) {
    world.emit(EventType::StardustChanged, 0, 0, world.stardust - before, 0.0f, world.stardust);
  }
}

}  // namespace orbitfall
