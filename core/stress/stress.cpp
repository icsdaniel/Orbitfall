#include "stress/stress.h"

#include <cmath>

#include "sim/sim.h"
#include "sim/world.h"
#include "systems/buildings.h"
#include "systems/enemies.h"
#include "systems/falling.h"

namespace orbitfall {

// Sized from what the shipped wave sets really reach (bots over every wave
// set, 2026-12-10: at most 319 enemies, 26 shots and 23 falling objects alive
// at once, on m2_swarm and m2_storm), with headroom for later content.
const StressSpec kStressSpecs[] = {
    {"late-wave", "1,000 mixed enemies (+ Eclipsers, Bombers), 40 falling, every site built", 1000, 0, 40, 6, true,
     true},
    {"big-swarm", "3,000 drifters (10x today's biggest swarm), every site built", 3000, 0, 0, 0, true, false},
};
const uint32_t kStressSpecCount = sizeof(kStressSpecs) / sizeof(kStressSpecs[0]);

const StressSpec* findStressSpec(const char* name) {
  if (name == nullptr) return nullptr;
  for (uint32_t i = 0; i < kStressSpecCount; ++i) {
    const char* a = kStressSpecs[i].name;
    const char* b = name;
    while (*a != '\0' && *a == *b) {
      ++a;
      ++b;
    }
    if (*a == '\0' && *b == '\0') return &kStressSpecs[i];
  }
  return nullptr;
}

namespace {

constexpr float kTau = 6.28318530717958647692f;
constexpr float kInjectedDamage = 0.02f;
constexpr float kStressPlanetHp = 1e9f;  // landings never end the run (and the HUD can print it)

uint32_t capacityFor(uint32_t n, uint32_t floor) {
  uint32_t c = floor;
  while (c < n + n / 4) c *= 2;  // room for tower shots, splits and the top-up margin
  return c;
}

void pickContent(StressState& s) {
  const ContentDB& db = *s.db;
  s.laneTypeCount = s.hoverTypeCount = s.shotTypeCount = s.fallingTypeCount = s.specialTypeCount = 0;
  int cheapest = -1;
  for (size_t i = 0; i < db.enemies.size(); ++i) {
    const EnemyDef& def = db.enemies[i];
    if (def.behavior == EnemyBehavior::Lane && (def.launchInto != kNoIndex || def.boss)) {
      if (s.specialTypeCount < 16) s.specialTypes[s.specialTypeCount++] = static_cast<int>(i);
    } else if (def.behavior == EnemyBehavior::Lane) {
      if (s.laneTypeCount < 64) s.laneTypes[s.laneTypeCount++] = static_cast<int>(i);
      if (cheapest < 0 || layerHp(def) < layerHp(db.enemies[static_cast<size_t>(cheapest)])) {
        cheapest = static_cast<int>(i);
      }
    } else if (s.hoverTypeCount < 8) {
      s.hoverTypes[s.hoverTypeCount++] = static_cast<int>(i);
    }
  }
  if (!s.spec->laneMix && cheapest >= 0) {
    s.laneTypes[0] = cheapest;
    s.laneTypeCount = 1;
  }
  for (size_t i = 0; i < db.buildings.size() && s.shotTypeCount < 16; ++i) {
    const BuildingDef& def = db.buildings[i];
    if (def.kind == BuildingKind::Tower && def.projectile.kind != ProjectileKind::Beam && def.projectile.speed > 0.0f) {
      s.shotTypes[s.shotTypeCount++] = static_cast<int>(i);
    }
  }
  for (size_t i = 0; i < db.falling.size() && s.fallingTypeCount < 8; ++i) {
    s.fallingTypes[s.fallingTypeCount++] = static_cast<int>(i);
  }
}

// Every site gets a building, cycling through the shipped ones; aim-mounted
// towers alternate +-30 deg so focus points exist.
void build(World& w, StressState& s) {
  const ContentDB& db = *s.db;
  const uint32_t kinds = static_cast<uint32_t>(db.buildings.size());
  if (kinds == 0) return;
  uint32_t next = 0;
  const uint32_t sites = w.siteCount();
  for (uint32_t site = 0; site < sites; ++site) {
    if (w.site(site).anchor >= 0) continue;  // covered by a wider building
    for (uint32_t tries = 0; tries < kinds; ++tries) {
      const int32_t b = static_cast<int32_t>((next + tries) % kinds);
      const float aim = (site % 2 == 0 ? 1.0f : -1.0f) * 0.5235988f;
      if (placeBuilding(w, static_cast<int32_t>(site), b, aim) ||
          placeBuilding(w, static_cast<int32_t>(site), b, 0.0f)) {
        next = (next + tries + 1) % kinds;
        break;
      }
    }
  }
}

void spawnLaneEnemy(World& w, StressState& s, bool anywhere) {
  if (s.laneTypeCount == 0) return;
  const float outer = s.db->rules.spawnRadius;
  const float inner = w.planet->radius + 20.0f;
  const float r = anywhere ? s.rng.range(inner, outer) : s.rng.range(outer * 0.9f, outer);
  const float a = s.rng.range(0.0f, kTau);
  const int type = s.laneTypes[s.rng.nextBelow(s.laneTypeCount)];
  const int lane = static_cast<int>(s.rng.nextBelow(static_cast<uint32_t>(w.planet->lanes.size())));
  spawnEnemyAt(w, type, lane, std::cos(a) * r, std::sin(a) * r);
}

void spawnShot(World& w, StressState& s) {
  ProjectilePool& p = w.projectiles;
  if (s.shotTypeCount == 0) return;
  const uint32_t k = p.add();
  if (k == kInvalidIndex) return;
  const int type = s.shotTypes[s.rng.nextBelow(s.shotTypeCount)];
  const BuildingDef& def = s.db->buildings[static_cast<size_t>(type)];
  const float outer = s.db->rules.spawnRadius;
  const float r = s.rng.range(w.planet->radius, outer), a = s.rng.range(0.0f, kTau);
  const float d = s.rng.range(0.0f, kTau);
  const float speed = def.projectile.speed;
  p.posX[k] = std::cos(a) * r;
  p.posY[k] = std::sin(a) * r;
  p.velX[k] = std::cos(d) * speed;
  p.velY[k] = std::sin(d) * speed;
  // A small fraction of the real damage: shots still hit, splash and pierce
  // (the collision work), but the population is not wiped out every tick.
  p.damage[k] = def.projectile.damage * kInjectedDamage;
  p.range[k] = def.range;
  p.life[k] = s.rng.range(0.5f, 1.0f) * def.range / speed;
  p.splash[k] = def.projectile.splash;
  p.slow[k] = def.projectile.slow;
  p.shieldMult[k] = 1.0f;
  p.lastHit[k] = kInvalidIndex;
  p.pierce[k] = static_cast<uint16_t>(def.projectile.pierce > 0 ? def.projectile.pierce : 0);
  p.origin[k] = a;
  p.type[k] = static_cast<uint16_t>(type);
  p.site[k] = 0;
  p.flags[k] = 0;
}

void spawnFallingObject(World& w, StressState& s) {
  if (s.fallingTypeCount == 0) return;
  const int type = s.fallingTypes[s.rng.nextBelow(s.fallingTypeCount)];
  const FallingDef& def = s.db->falling[static_cast<size_t>(type)];
  const float dist = def.spawnRadius > 0.0f ? def.spawnRadius : s.db->rules.spawnRadius;
  spawnFalling(w, type, s.rng.range(0.0f, kTau), s.rng.range(w.planet->radius * 1.5f, dist));
}

}  // namespace

SimConfig stressConfig(const StressSpec& spec, const ContentDB& db, uint32_t seed) {
  SimConfig config;
  config.seed = seed;
  config.content = &db;
  config.waveSet = kNoIndex;  // sandbox: always in a wave, no spawner
  config.enemyCapacity = capacityFor(spec.enemies, 16384);
  config.projectileCapacity = capacityFor(spec.projectiles, 32768);
  config.fallingCapacity = capacityFor(spec.falling, 4096);
  config.eventCapacity = 1u << 16;
  return config;
}

void stressSetup(World& w, StressState& s, const StressSpec& spec, const ContentDB& db, uint32_t seed) {
  s.spec = &spec;
  s.db = &db;
  s.rng.seed(seed ^ 0x9e3779b9u);
  w.recordCommands = false;
  w.planetHp = w.planetHpMax = kStressPlanetHp;
  pickContent(s);
  if (spec.buildings) {
    w.stardust = 1e12f;
    build(w, s);
    w.stardust = 0.0f;
  }
  for (uint32_t i = 0; i < spec.hoverEnemies && s.hoverTypeCount > 0; ++i) {
    const int lane = static_cast<int>(i % w.planet->lanes.size());
    spawnEnemy(w, s.hoverTypes[i % s.hoverTypeCount], lane);
  }
  if (spec.hoverEnemies > 0) {  // one of each launcher / boss with the hover enemies
    for (uint32_t i = 0; i < s.specialTypeCount; ++i) {
      spawnEnemy(w, s.specialTypes[i], static_cast<int>(i % w.planet->lanes.size()));
    }
  }
  while (w.enemies.count < spec.enemies && w.enemies.count < w.enemies.capacity) spawnLaneEnemy(w, s, true);
  while (w.projectiles.count < spec.projectiles && w.projectiles.count < w.projectiles.capacity) spawnShot(w, s);
  while (w.falling.count < spec.falling && w.falling.count < w.falling.capacity) spawnFallingObject(w, s);
  w.events.clear();
}

void stressTopUp(World& w, StressState& s) {
  if (s.spec == nullptr || w.planet == nullptr) return;
  w.planetHp = w.planetHpMax;
  uint32_t guard = 0;
  while (w.enemies.count < s.spec->enemies && guard++ < s.spec->enemies) spawnLaneEnemy(w, s, false);
  // Injected shots on top of whatever the towers fired.
  guard = 0;
  while (w.projectiles.count < s.spec->projectiles && guard++ < s.spec->projectiles) spawnShot(w, s);
  guard = 0;
  while (w.falling.count < s.spec->falling && guard++ < s.spec->falling) spawnFallingObject(w, s);
  w.events.clear();
}

}  // namespace orbitfall
