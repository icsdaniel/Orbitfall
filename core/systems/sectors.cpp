#include "systems/sectors.h"

#include <cmath>

#include "sim/world.h"
#include "systems/buildings.h"
#include "systems/endless.h"

namespace orbitfall {

void initSector(World& world) {
  world.enemyPlanetCount = 0;
  for (EnemyPlanetState& p : world.enemyPlanets) p = EnemyPlanetState();
  world.beamDimming = 1.0f;
  if (world.waveSet == nullptr || world.planet == nullptr || world.content == nullptr) return;
  for (const SectorPlanetDef& sp : world.waveSet->sector) {
    if (world.enemyPlanetCount >= static_cast<uint32_t>(kMaxEnemyPlanets)) break;
    if (sp.planet < 0 || sp.lane < 0 || sp.lane >= static_cast<int>(world.planet->lanes.size())) continue;
    const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(sp.planet)];
    float distance = sp.distance;
    if (sp.distanceJitter > 0.0f) distance += world.rng.range(-sp.distanceJitter, sp.distanceJitter);
    const float bearing = world.planet->lanes[static_cast<size_t>(sp.lane)].bearing;
    EnemyPlanetState& p = world.enemyPlanets[world.enemyPlanetCount++];
    p.def = static_cast<int16_t>(sp.planet);
    p.lane = static_cast<int16_t>(sp.lane);
    p.x = std::cos(bearing) * distance;
    p.y = std::sin(bearing) * distance;
    p.hp = def.hp;
    p.shield = def.shield;
    p.alive = true;
  }
  world.beamDimming = sectorDimming(world);
}

float sectorDimming(const World& world) {
  if (world.enemyPlanetCount == 0 || world.content == nullptr) return 1.0f;
  float m = 1.0f;
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    const EnemyPlanetState& p = world.enemyPlanets[i];
    if (p.alive) m *= world.content->enemyPlanets[static_cast<size_t>(p.def)].dim;
  }
  const float floor = world.content->rules.beamDimFloor;
  return m > floor ? m : floor;
}

bool laneOpen(const World& world, int lane) {
  if (world.enemyPlanetCount == 0 || world.endless) return true;  // M4.4: endless opens every lane again
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    if (world.enemyPlanets[i].lane == lane && world.enemyPlanets[i].alive) return true;
  }
  return false;
}

float sectorRadius(const World& world) {
  float r = 0.0f;
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    const EnemyPlanetState& p = world.enemyPlanets[i];
    const float d = std::sqrt(p.x * p.x + p.y * p.y) + world.content->enemyPlanets[static_cast<size_t>(p.def)].radius;
    if (d > r) r = d;
  }
  return r;
}

float damageEnemyPlanet(World& world, uint32_t index, float amount) {
  if (index >= world.enemyPlanetCount || !(amount > 0.0f)) return 0.0f;
  EnemyPlanetState& p = world.enemyPlanets[index];
  if (!p.alive) return 0.0f;
  const float absorbed = amount < p.shield ? amount : p.shield;
  p.shield -= absorbed;
  const float rest = amount - absorbed;
  const float taken = rest < p.hp ? rest : p.hp;
  p.hp -= taken;
  if (p.hp <= 0.0f) {
    p.hp = 0.0f;
    p.alive = false;
    world.beamDimming = sectorDimming(world);  // restored at once; sunlight applies it next tick
    // M4.4: the planet's reward (event value), and the win once it was the last.
    const float reward = world.content != nullptr ? world.content->enemyPlanets[static_cast<size_t>(p.def)].reward : 0.0f;
    world.emit(EventType::EnemyPlanetDestroyed, static_cast<int32_t>(index), p.def, p.x, p.y, reward);
    if (reward > 0.0f) addStardust(world, reward);
    checkSectorVictory(world);
  }
  return absorbed + taken;
}

}  // namespace orbitfall

namespace orbitfall {

int lanePlanet(const World& world, int lane) {
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i)
    if (world.enemyPlanets[i].lane == lane) return static_cast<int>(i);
  return kNoIndex;
}

bool planetScouted(const World& world, int index, size_t wave) {
  if (index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return false;
  return static_cast<int>(wave) <= world.enemyPlanets[index].scoutedThrough;
}

bool scoutEnemyPlanet(World& world, int32_t index) {
  RejectReason why = RejectReason::None;
  const bool over = world.phase == Phase::Won || world.phase == Phase::Lost;
  const uint32_t next = world.waveIndex + (world.phase == Phase::Wave ? 1u : 0u);
  const int through = world.content ? static_cast<int>(next) + world.content->rules.scoutWaves - 1 : -1;
  const float cost = world.content ? world.content->rules.scoutCost : 0.0f;
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount)
    why = RejectReason::InvalidSlot;
  else if (over)
    why = RejectReason::WrongPhase;
  else if (!world.enemyPlanets[index].alive || world.enemyPlanets[index].scoutedThrough >= through ||
           next >= world.waveCount())
    why = RejectReason::NotAllowed;
  else if (world.stardust < cost)
    why = RejectReason::Unaffordable;
  if (why != RejectReason::None) {
    world.emit(EventType::CommandRejected, index, static_cast<int32_t>(why),
               static_cast<float>(static_cast<int>(CommandType::ScoutEnemyPlanet)), 0.0f, cost);
    return false;
  }
  if (cost > 0.0f) addStardust(world, -cost);
  world.enemyPlanets[index].scoutedThrough = static_cast<int16_t>(through);
  world.emit(EventType::EnemyPlanetScouted, index, through);
  return true;
}

}  // namespace orbitfall
