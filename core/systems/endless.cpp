#include "systems/endless.h"

#include "sim/world.h"

namespace orbitfall {
namespace {

// base^n by repeated multiplication (no pow: same result on every platform).
float powLoop(float base, uint32_t n) {
  float m = 1.0f;
  for (uint32_t i = 0; i < n && i < 256u; ++i) m *= base;
  return m;
}

}  // namespace

float loopCountMult(const RulesDef& rules, uint32_t loop) { return powLoop(rules.endless.countMultPerLoop, loop); }
float loopHpMult(const RulesDef& rules, uint32_t loop) { return powLoop(rules.endless.hpMultPerLoop, loop); }

int loopSpawnCount(const RulesDef& rules, int count, uint32_t loop) {
  if (loop == 0 || count <= 0) return count;
  const float scaled = static_cast<float>(count) * loopCountMult(rules, loop) + 0.5f;
  if (!(scaled < 65535.0f)) return 65535;
  const int n = static_cast<int>(scaled);
  return n < 1 ? 1 : n;
}

int spawnCountNow(const World& world, int count) {
  if (world.waveLoop == 0 || world.content == nullptr) return count;
  return loopSpawnCount(world.content->rules, count, world.waveLoop);
}

bool wavesLoop(const World& world) { return world.endless || world.enemyPlanetCount > 0; }

void nextLoop(World& world) {
  // M4.3 scouting is kept in wave indices: shift it into the new loop.
  const int waves = world.waveSet != nullptr ? static_cast<int>(world.waveSet->waves.size()) : 0;
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    int16_t& through = world.enemyPlanets[i].scoutedThrough;
    through = static_cast<int16_t>(through - waves < -1 ? -1 : through - waves);
  }
  world.waveIndex = 0;
  ++world.waveLoop;
  world.enemyToughness = world.content != nullptr ? loopHpMult(world.content->rules, world.waveLoop) : 1.0f;
}

void checkSectorVictory(World& world) {
  if (world.enemyPlanetCount == 0 || world.endless) return;
  if (world.phase != Phase::Wave && world.phase != Phase::Intermission) return;
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i)
    if (world.enemyPlanets[i].alive) return;
  world.phase = Phase::Won;
  world.emit(EventType::Victory, static_cast<int32_t>(world.waveIndex));
}

bool continueEndless(World& world) {
  if (world.phase != Phase::Won || world.waveSet == nullptr || world.waveSet->waves.empty()) return false;
  world.enemies.clear();
  world.projectiles.clear();
  world.falling.clear();
  for (SiegeShell& shell : world.siegeShells) shell.active = false;
  for (uint16_t& n : world.spawned) n = 0;
  for (uint16_t& n : world.volleysSpawned) n = 0;
  world.endless = true;
  nextLoop(world);
  world.phase = Phase::Intermission;
  world.waveTime = 0.0f;
  world.intermissionTime = 0.0f;
  world.lightMult = world.waveSet->waves[0].lightMult;
  return true;
}

}  // namespace orbitfall
