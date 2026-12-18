#include "systems/waves.h"

#include <cmath>

#include "sim/mathx.h"
#include "sim/sim.h"
#include "systems/cards.h"
#include "systems/endless.h"
#include "systems/enemies.h"
#include "systems/falling.h"
#include "systems/sectors.h"
#include "systems/shadows.h"
#include "systems/sun.h"
#include "systems/systems.h"

namespace orbitfall {
namespace {

const WaveDef* currentWave(const World& world) {
  if (world.waveSet == nullptr || world.waveIndex >= world.waveSet->waves.size()) return nullptr;
  return &world.waveSet->waves[world.waveIndex];
}

}  // namespace

bool startWave(World& world) {
  const WaveDef* wave = currentWave(world);
  if (wave == nullptr || world.phase != Phase::Intermission) return false;
  world.phase = Phase::Wave;
  world.waveTime = 0.0f;
  world.intermissionTime = 0.0f;
  world.lightMult = wave->lightMult;
  world.enemyToughness = waveToughness(world, world.waveIndex);  // M4.4 loop x M4.7 enrage
  freezePlanetSpawnMults(world);  // M4.5 Hive: this wave's counts follow the HP it starts at
  advanceOrbitClock(world, *wave);  // M4.6 Comet: this wave's spawn window runs the orbit
  for (uint16_t& n : world.spawned) n = 0;
  for (uint16_t& n : world.volleysSpawned) n = 0;  // M2.10
  world.emit(EventType::WaveStarted, static_cast<int32_t>(world.waveIndex), wave->wave, 0.0f, 0.0f,
             wave->lightMult);
  return true;
}

void spawners(World& world, float dt) {
  if (!world.running()) return;
  const WaveDef* wave = currentWave(world);
  if (wave == nullptr) return;
  const SpawnSpan spawns = world.waveSpawns(world.waveIndex);  // M4.3: as rolled at run start
  for (size_t s = 0; s < spawns.size(); ++s) {
    const SpawnDef& spawn = spawns[s];
    uint16_t& done = world.spawned[s];
    const int count = entryCount(world, spawn, world.waveIndex, 0, true);  // M4.4 per loop, M4.5 Hive, M4.7 enrage
    if (!laneOpen(world, spawn.lane)) {  // M4.2: a destroyed planet's lane sends nothing more
      done = static_cast<uint16_t>(count);
      continue;
    }
    while (done < count && world.waveTime >= spawnTime(*wave, count, done)) {
      spawnEnemy(world, spawn.enemy, spawn.lane);  // a full pool drops the unit (overflowCount)
      ++done;
    }
  }
  // M2.10: volleys of falling objects, each on its bearing +- a seeded spread.
  for (size_t v = 0; v < wave->volleys.size() && v < world.volleysSpawned.size(); ++v) {
    const VolleyDef& volley = wave->volleys[v];
    uint16_t& done = world.volleysSpawned[v];
    while (done < volley.count && world.waveTime >= volleyTime(volley, done)) {
      float bearing = volley.bearing;
      if (volley.spread > 0.0f) bearing += world.rng.range(-volley.spread, volley.spread);
      const float dist = world.content->falling[static_cast<size_t>(volley.falling)].spawnRadius;
      spawnFalling(world, volley.falling, bearing, dist);  // a full pool drops it (overflowCount)
      ++done;
    }
  }
  world.waveTime += dt;
}

void waveFlow(World& world, float /*dt*/) {
  if (world.content == nullptr || world.waveSet == nullptr) return;
  if (world.phase == Phase::Intermission) {
    // Optional auto-start (off when autoStartSeconds is 0), in real ticks.
    if (world.waveSet->autoStartSeconds > 0.0f) {
      world.intermissionTime += kFixedDt;
      if (world.intermissionTime >= world.waveSet->autoStartSeconds) startWave(world);
    }
    return;
  }
  if (world.phase != Phase::Wave) return;
  const WaveDef* wave = currentWave(world);
  if (wave == nullptr || world.enemies.count > 0 || world.falling.count > 0) return;
  const SpawnSpan spawns = world.waveSpawns(world.waveIndex);  // M4.3
  for (size_t s = 0; s < spawns.size(); ++s) {
    if (world.spawned[s] < entryCount(world, spawns[s], world.waveIndex, 0, true)) return;  // M4.4 / M4.5 / M4.7 scaled
  }
  for (size_t v = 0; v < wave->volleys.size(); ++v) {  // M2.10
    if (world.volleysSpawned[v] < wave->volleys[v].count) return;
  }

  world.emit(EventType::WaveCleared, static_cast<int32_t>(world.waveIndex), wave->wave);
  payInterest(world);  // M5.7 interest card stat
  world.projectiles.clear();
  ++world.waveIndex;
  if (world.waveIndex >= world.waveSet->waves.size() && wavesLoop(world)) nextLoop(world);  // M4.4
  if (world.waveIndex >= world.waveSet->waves.size()) {
    world.phase = Phase::Won;
    world.emit(EventType::Victory, static_cast<int32_t>(world.waveIndex));
  } else {
    world.phase = Phase::Intermission;
    world.intermissionTime = 0.0f;
    world.lightMult = world.waveSet->waves[world.waveIndex].lightMult;  // preview the next light level
  }
  placeOrbiters(world);  // M4.6: a Comet rests where the next wave starts
}

WaveForecast forecastWave(const World& world, size_t index, bool exact, bool icons, bool ghosts,
                          uint32_t loopsAhead) {
  WaveForecast f;
  if (world.content == nullptr || world.waveSet == nullptr || world.planet == nullptr ||
      index >= world.waveSet->waves.size()) {
    return f;
  }
  const WaveDef& wave = world.waveSet->waves[index];
  const float radius = world.planet->radius;
  f.wave = wave.wave;
  f.loop = static_cast<int>(world.waveLoop + loopsAhead);  // M4.4
  f.lightMult = wave.lightMult;
  f.exact = exact;
  // M4.7: enrage steps and the toughness the wave's enemies will have.
  f.enrage = static_cast<int>(enrageSteps(world, index, loopsAhead));
  if (world.content != nullptr) {
    f.toughness = loopHpMult(world.content->rules, world.waveLoop + loopsAhead) *
                  enrageToughnessMult(world.content->rules, static_cast<uint32_t>(f.enrage));
  }
  if (!icons && !exact) return f;
  // M4.4: scouting counts waves on from the current loop (see nextLoop).
  const size_t scoutWave = index + static_cast<size_t>(loopsAhead) * world.waveSet->waves.size();
  // M4.5: the wave in flight keeps the Hive multiplier fixed at its start.
  const bool live = loopsAhead == 0 && world.phase == Phase::Wave && index == world.waveIndex;
  // M4.6 Comet: an upcoming wave shows where its lane starts; the wave in
  // flight shows where it points now and the turn left in its spawn window.
  const float orbitStart = live ? orbitTime(world) : orbitTimeAtWave(world, index, loopsAhead);
  const float sweepSeconds =
      live ? wave.spawnSeconds - (world.waveTime < wave.spawnSeconds ? world.waveTime : wave.spawnSeconds)
           : wave.spawnSeconds;
  for (const SpawnDef& spawn : world.waveSpawns(index)) {
    if (!laneOpen(world, spawn.lane)) continue;  // M4.2: its planet is destroyed
    const EnemyDef& def = world.content->enemies[static_cast<size_t>(spawn.enemy)];
    ForecastEntry e;
    e.lane = spawn.lane;
    e.source = lanePlanet(world, spawn.lane);  // M4.3
    // M4.6 Comet: where its lane points when the wave starts, and how far it turns.
    e.laneBearing = laneBearingAt(world, spawn.lane, orbitStart);
    if (laneMoves(world, spawn.lane) && world.enemyPlanets[e.source].alive) {
      e.laneSweep = world.content->enemyPlanets[static_cast<size_t>(world.enemyPlanets[e.source].def)].orbitSpeed *
                    sweepSeconds;
    }
    if (!world.endless && planetVeiled(world, e.source, scoutWave)) {
      // M4.5 Veil: one "?" entry for the whole lane, nothing about what comes.
      bool seen = false;
      for (const ForecastEntry& prev : f.entries) seen = seen || (prev.hidden && prev.lane == e.lane);
      if (seen) continue;
      e.hidden = true;
      e.count = -1;
      f.entries.push_back(e);
      continue;
    }
    e.enemy = spawn.enemy;
    e.boss = def.boss;
    const int units = entryCount(world, spawn, index, loopsAhead, live);  // M4.4 loops, M4.5 Hive, M4.7 enrage
    e.bigLaunch = spawn.bigLaunch;  // M4.6: fixed by data, so its count always shows
    e.count = exact || spawn.bigLaunch || planetScouted(world, e.source, scoutWave) ? units : -1;
    e.shadowCaster = def.shadowCaster;
    e.drops = def.hasBomber ? def.bomber.bomb : kNoIndex;  // M2.10
    f.entries.push_back(e);

    if (!exact || !ghosts || !def.shadowCaster || !def.hasHover || world.sun == nullptr) continue;
    // Ghost arc per unit: the sun where its path puts it when the unit
    // reaches its hover point, and the shadow it would park there.
    const float half = 0.5f * world.beamWidth() < radius ? 0.5f * world.beamWidth() : radius;
    for (int unit = 0; unit < units; ++unit) {
      const float travel = def.speed > 0.0f
                               ? (def.hover.spawnRadius - def.hover.hoverRadius) / def.speed
                               : 0.0f;
      const float arrival = spawnTime(wave, units, unit) + travel;
      float sigma = world.sunBearing;
      if (world.sunPath != nullptr) sigma = world.sunPath->advance(*world.sun, sigma, arrival);
      const float o = eclipserOffsetAt(world, def.size, sigma);
      const float lo = clampf(o - def.size, -half, half), hi = clampf(o + def.size, -half, half);
      f.eclipserGhostArcs.push_back(sigma + std::asin(lo / radius));
      f.eclipserGhostArcs.push_back(sigma + std::asin(hi / radius));
    }
  }
  appendVolleyEntries(wave, exact, f.entries);  // M2.10
  return f;
}

std::vector<WaveForecast> forecast(const World& world, int count) {
  std::vector<WaveForecast> out;
  if (world.content == nullptr || world.waveSet == nullptr || world.planet == nullptr || count <= 0) {
    return out;
  }
  const std::vector<WaveDef>& waves = world.waveSet->waves;
  const size_t first = world.waveIndex + (world.phase == Phase::Wave ? 1u : 0u);
  // M4.4: looping runs read on into the next loop, with its scaled counts.
  const bool loops = wavesLoop(world) && !waves.empty();
  if ((first >= waves.size() && !loops) || world.phase == Phase::Won || world.phase == Phase::Lost) return out;
  const ForecastDef& view = waves[first % waves.size()].forecast;
  for (size_t k = 0; k < static_cast<size_t>(count) && (loops || first + k < waves.size()); ++k) {
    const bool exact = static_cast<int>(k) < view.exactAhead;
    const uint32_t ahead = static_cast<uint32_t>((first + k) / waves.size());
    out.push_back(forecastWave(world, (first + k) % waves.size(), exact, static_cast<int>(k) < view.iconsAhead,
                               true, ahead));
  }
  return out;
}

int entryCount(const World& world, const SpawnDef& spawn, size_t index, uint32_t loopsAhead, bool live) {
  if (world.content == nullptr) return spawn.count;
  const int n = loopSpawnCount(world.content->rules, spawn.count, world.waveLoop + loopsAhead);
  if (spawn.planet == kNoIndex || n <= 0) return n;  // authored entries (and bosses) are never scaled
  const int owner = lanePlanet(world, spawn.lane);
  if (owner == kNoIndex || !world.enemyPlanets[owner].alive) return n;
  float mult = live ? world.enemyPlanets[owner].spawnMult : planetSpawnMult(world, owner);
  // M4.7: an enraged wave's budgets grow with every step.
  const uint32_t steps = enrageSteps(world, index, loopsAhead);
  if (steps > 0) mult *= enrageCountMult(world.content->rules, steps);
  if (mult == 1.0f) return n;
  const float scaled = static_cast<float>(n) * mult + 0.5f;
  if (!(scaled < 65535.0f)) return 65535;
  const int m = static_cast<int>(scaled);
  return m < 1 ? 1 : m;
}

int rollSpawnTable(const EnemyPlanetDef& def, Rng& rng) {
  if (def.spawnTable.empty()) return -1;
  float total = 0.0f;
  for (const EnemyPlanetDef::SpawnWeight& row : def.spawnTable) total += row.weight;
  const float r = rng.nextFloat() * total;
  float acc = 0.0f;
  for (size_t i = 0; i < def.spawnTable.size(); ++i) {
    acc += def.spawnTable[i].weight;
    if (r < acc) return static_cast<int>(i);
  }
  return static_cast<int>(def.spawnTable.size()) - 1;  // rounding at the top end
}

void rollWaveSpawns(World& world, uint32_t seed) {
  world.rolledSpawns.clear();
  world.rolledWaveStart.clear();
  world.rolledFromTables = false;
  world.rolledWaveStart.push_back(0);
  if (world.waveSet == nullptr || world.content == nullptr) return;
  Rng rng;
  rng.seed(seed ^ 0x5CA77E12u);  // a stream of its own: world.rng is not drawn from
  int counts[kMaxSpawnTable];
  for (const WaveDef& wave : world.waveSet->waves) {
    std::vector<int> launchedBy;  // M4.6: Shipyards whose big launch this wave already holds (run start only)
    for (const SpawnDef& spawn : wave.spawns) {
      if (spawn.planet == kNoIndex) {
        world.rolledSpawns.push_back(spawn);
        continue;
      }
      world.rolledFromTables = true;
      const EnemyPlanetDef& def = world.content->enemyPlanets[static_cast<size_t>(spawn.planet)];
      // M4.6 Shipyard: every bigLaunchEvery-th wave its budgets give way to
      // one big launch (fixed by data: nothing is drawn for it).
      if (def.bigLaunchEvery > 0 && !def.bigLaunch.empty() && wave.wave % def.bigLaunchEvery == 0) {
        bool done = false;
        for (int q : launchedBy) done = done || q == spawn.planet;
        if (done) continue;
        launchedBy.push_back(spawn.planet);
        for (const EnemyPlanetDef::LaunchRow& row : def.bigLaunch) {
          SpawnDef big = spawn;
          big.enemy = row.enemy;
          big.count = row.count;
          big.planet = kNoIndex;  // not a budget: never scaled like one
          big.bigLaunch = true;
          world.rolledSpawns.push_back(big);
        }
        continue;
      }
      const size_t rows = def.spawnTable.size() < kMaxSpawnTable ? def.spawnTable.size() : kMaxSpawnTable;
      for (size_t j = 0; j < rows; ++j) counts[j] = 0;
      for (int u = 0; u < spawn.count; ++u) {
        const int j = rollSpawnTable(def, rng);
        if (j >= 0 && static_cast<size_t>(j) < rows) ++counts[j];
      }
      for (size_t j = 0; j < rows; ++j) {
        if (counts[j] == 0) continue;
        SpawnDef rolled = spawn;
        rolled.enemy = def.spawnTable[j].enemy;
        rolled.count = counts[j];
        world.rolledSpawns.push_back(rolled);
      }
    }
    world.rolledWaveStart.push_back(static_cast<uint32_t>(world.rolledSpawns.size()));
  }
}

void appendVolleyEntries(const WaveDef& wave, bool exact, std::vector<ForecastEntry>& out) {
  for (const VolleyDef& v : wave.volleys) {
    ForecastEntry e;
    e.laneBearing = v.bearing;
    e.falling = v.falling;
    e.spread = v.spread;
    e.count = exact ? v.count : -1;
    out.push_back(e);
  }
}

uint64_t replayHash(const SimConfig& config, const std::vector<Command>& log, uint32_t ticks) {
  Sim sim(config);
  for (const Command& c : log) sim.push(c);
  for (uint32_t i = 0; i < ticks; ++i) sim.step();
  return sim.hash();
}

}  // namespace orbitfall
