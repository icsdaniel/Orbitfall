#include "systems/sectors.h"
#include "systems/cards.h"

#include <cmath>

#include "sim/mathx.h"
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
    p.distance = distance;  // M4.6
    for (int k = 0; k < kMaxMoons; ++k) p.moonHp[k] = k < def.moonCount ? def.moonHp : 0.0f;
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

float damageEnemyPlanet(World& world, uint32_t index, float amount, float fromX, float fromY) {
  if (index >= world.enemyPlanetCount || !(amount > 0.0f)) return 0.0f;
  EnemyPlanetState& p = world.enemyPlanets[index];
  if (!p.alive) return 0.0f;
  p.calm = 0.0f;  // M4.5 Garden: any hit pauses the regrow
  if (livingMoons(world, static_cast<int>(index)) > 0) {  // M4.6 Bastion: moons first
    const int moonCount = world.content->enemyPlanets[static_cast<size_t>(p.def)].moonCount;
    int best = -1;
    float bestD = 0.0f, bx = 0.0f, by = 0.0f;
    for (int k = 0; k < moonCount; ++k) {
      float mx = 0.0f, my = 0.0f;
      if (!(p.moonHp[k] > 0.0f) || !moonPosition(world, static_cast<int>(index), k, mx, my)) continue;
      const float d = (mx - fromX) * (mx - fromX) + (my - fromY) * (my - fromY);
      if (best < 0 || d < bestD) {
        best = k;
        bestD = d;
        bx = mx;
        by = my;
      }
    }
    const float taken = amount < p.moonHp[best] ? amount : p.moonHp[best];
    p.moonHp[best] -= taken;
    if (p.moonHp[best] <= 0.0f) {
      p.moonHp[best] = 0.0f;
      world.emit(EventType::EnemyMoonDestroyed, static_cast<int32_t>(index), best, bx, by,
                 static_cast<float>(livingMoons(world, static_cast<int>(index))));
    }
    return taken;
  }
  if (planetShelled(world, static_cast<int>(index)))  // M4.5 Forge: the shell takes the edge off every hit
    amount *= world.content->enemyPlanets[static_cast<size_t>(p.def)].shellMult;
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
    if (world.content != nullptr) gainXp(world, world.content->rules.xp.planetKill);  // M5.6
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

namespace orbitfall {

float planetSpawnMult(const World& world, int index) {
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return 1.0f;
  const EnemyPlanetState& p = world.enemyPlanets[index];
  const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(p.def)];
  const std::vector<CurvePoint>& c = def.spawnCurve;
  if (!p.alive || c.empty() || !(def.hp > 0.0f)) return 1.0f;
  const float f = p.hp / def.hp;
  if (f <= c.front().x) return c.front().y;
  for (size_t i = 1; i < c.size(); ++i) {
    if (f <= c[i].x) {
      const float span = c[i].x - c[i - 1].x;
      const float t = span > 0.0f ? (f - c[i - 1].x) / span : 1.0f;
      return c[i - 1].y + t * (c[i].y - c[i - 1].y);
    }
  }
  return c.back().y;
}

void freezePlanetSpawnMults(World& world) {
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i)
    world.enemyPlanets[i].spawnMult = planetSpawnMult(world, static_cast<int>(i));
}

bool planetShelled(const World& world, int index) {
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return false;
  const EnemyPlanetState& p = world.enemyPlanets[index];
  const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(p.def)];
  return p.alive && def.shellMult < 1.0f && p.hp > def.shellAbove * def.hp;
}

bool planetVeiled(const World& world, int index, size_t wave) {
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return false;
  const EnemyPlanetState& p = world.enemyPlanets[index];
  return p.alive && world.content->enemyPlanets[static_cast<size_t>(p.def)].veiled && !planetScouted(world, index, wave);
}

bool planetRegrowing(const World& world, int index) {
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return false;
  const EnemyPlanetState& p = world.enemyPlanets[index];
  const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(p.def)];
  return p.alive && def.regrowPerSec > 0.0f && p.hp < def.hp && p.calm >= def.regrowPause;
}

void enemyPlanetGimmicks(World& world, float dt) {
  if (world.enemyPlanetCount > 0) placeOrbiters(world);  // M4.6 Comet (every phase: cheap and idempotent)
  if (!world.running() || world.enemyPlanetCount == 0 || !(dt > 0.0f)) return;
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    EnemyPlanetState& p = world.enemyPlanets[i];
    if (!p.alive) continue;
    p.calm += dt;
    const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(p.def)];
    if (!planetRegrowing(world, static_cast<int>(i))) continue;
    p.hp += def.regrowPerSec * dt;
    if (p.hp > def.hp) p.hp = def.hp;
  }
}

}  // namespace orbitfall

namespace orbitfall {

float orbitTime(const World& world) {
  if (world.phase == Phase::Wave) {
    return world.orbitClock + (world.waveTime < world.orbitSpan ? world.waveTime : world.orbitSpan);
  }
  return world.orbitClock + world.orbitSpan;
}

float orbitTimeAtWave(const World& world, size_t index, uint32_t loopsAhead) {
  if (world.waveSet == nullptr || world.waveSet->waves.empty()) return orbitTime(world);
  const std::vector<WaveDef>& waves = world.waveSet->waves;
  if (loopsAhead == 0 && world.phase == Phase::Wave && index == world.waveIndex) return world.orbitClock;
  const size_t first = world.waveIndex + (world.phase == Phase::Wave ? 1u : 0u);
  const size_t at = static_cast<size_t>(loopsAhead) * waves.size() + index;
  float t = world.orbitClock + world.orbitSpan;
  for (size_t q = first; q < at; ++q) t += waves[q % waves.size()].spawnSeconds;
  return t;
}

void advanceOrbitClock(World& world, const WaveDef& wave) {
  world.orbitClock += world.orbitSpan;
  world.orbitSpan = wave.spawnSeconds;
}

float laneBearingAt(const World& world, int lane, float t) {
  if (world.planet == nullptr || lane < 0 || lane >= static_cast<int>(world.planet->lanes.size())) return 0.0f;
  const float fixed = world.planet->lanes[static_cast<size_t>(lane)].bearing;
  const int owner = lanePlanet(world, lane);
  if (owner == kNoIndex || world.content == nullptr) return fixed;
  const EnemyPlanetState& p = world.enemyPlanets[owner];
  const float speed = world.content->enemyPlanets[static_cast<size_t>(p.def)].orbitSpeed;
  if (speed == 0.0f) return fixed;
  if (!p.alive) return wrapTau(std::atan2(p.y, p.x));  // it stopped where it died
  return wrapTau(fixed + speed * t);
}

bool laneMoves(const World& world, int lane) {
  const int owner = lanePlanet(world, lane);
  return owner != kNoIndex && world.content != nullptr &&
         world.content->enemyPlanets[static_cast<size_t>(world.enemyPlanets[owner].def)].orbitSpeed != 0.0f;
}

void placeOrbiters(World& world) {
  if (world.content == nullptr) return;
  const float t = orbitTime(world);
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    EnemyPlanetState& p = world.enemyPlanets[i];
    if (!p.alive || world.content->enemyPlanets[static_cast<size_t>(p.def)].orbitSpeed == 0.0f) continue;
    const float b = laneBearingAt(world, p.lane, t);
    p.x = std::cos(b) * p.distance;
    p.y = std::sin(b) * p.distance;
  }
}

int livingMoons(const World& world, int index) {
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return 0;
  const EnemyPlanetState& p = world.enemyPlanets[index];
  const int count = world.content->enemyPlanets[static_cast<size_t>(p.def)].moonCount;
  int n = 0;
  for (int k = 0; k < count && k < kMaxMoons; ++k) n += p.moonHp[k] > 0.0f ? 1 : 0;
  return p.alive ? n : 0;
}

bool moonPosition(const World& world, int index, int moon, float& x, float& y) {
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return false;
  const EnemyPlanetState& p = world.enemyPlanets[index];
  const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(p.def)];
  if (moon < 0 || moon >= def.moonCount) return false;
  const float a = std::atan2(-p.y, -p.x) + kTau * static_cast<float>(moon) / static_cast<float>(def.moonCount);
  x = p.x + std::cos(a) * def.moonOrbit;
  y = p.y + std::sin(a) * def.moonOrbit;
  return true;
}

float planetHitRadius(const World& world, int index) {
  if (world.content == nullptr || index < 0 || static_cast<uint32_t>(index) >= world.enemyPlanetCount) return 0.0f;
  const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(world.enemyPlanets[index].def)];
  return livingMoons(world, index) > 0 ? def.moonOrbit : def.radius;
}

namespace {
bool waveHasBigLaunch(const World& world, size_t wave, int index) {
  for (const SpawnDef& sp : world.waveSpawns(wave))
    if (sp.bigLaunch && lanePlanet(world, sp.lane) == index) return true;
  return false;
}
}  // namespace

int wavesToBigLaunch(const World& world, int index) {
  if (world.content == nullptr || world.waveSet == nullptr || index < 0 ||
      static_cast<uint32_t>(index) >= world.enemyPlanetCount)
    return -1;
  const EnemyPlanetState& p = world.enemyPlanets[index];
  if (!p.alive || world.content->enemyPlanets[static_cast<size_t>(p.def)].bigLaunch.empty()) return -1;
  if (world.phase == Phase::Won || world.phase == Phase::Lost) return -1;
  const size_t waves = world.waveSet->waves.size();
  const size_t first = world.waveIndex + (world.phase == Phase::Wave ? 1u : 0u);
  const bool loops = wavesLoop(world);
  for (size_t k = 0; k < 2 * waves; ++k) {
    if (first + k >= waves && !loops) break;
    if (waveHasBigLaunch(world, (first + k) % waves, index)) return static_cast<int>(k);
  }
  return -1;
}

bool bigLaunchLive(const World& world, int index) {
  return world.phase == Phase::Wave && world.waveSet != nullptr && world.waveIndex < world.waveCount() &&
         index >= 0 && static_cast<uint32_t>(index) < world.enemyPlanetCount && world.enemyPlanets[index].alive &&
         waveHasBigLaunch(world, world.waveIndex, index);
}

}  // namespace orbitfall
