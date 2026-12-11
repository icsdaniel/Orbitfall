// M4.2 sector and enemy planets on tiny worlds: deterministic layout on the
// lanes, shield-then-HP damage and the EnemyPlanetDestroyed event, beam
// dimming per living planet (restored on a kill, floored), spawns only on the
// lanes of living planets (forecast included), and a shadow wedge on the home
// planet while an enemy planet stands between it and the sun.
#include <cmath>
#include <string>
#include <vector>

#include "bots/bots.h"
#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/sectors.h"
#include "systems/waves.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

namespace {

// tinyContent plus two enemy planets (dim 0.8 on lane A, 0.5 on lane B) and a
// one-wave set on that sector: 4 reds on A, 3 blues on B.
ContentDB sectorContent(float jitter = 200.0f) {
  ContentDB db = tinyContent();
  EnemyPlanetDef a;
  a.id = "alpha";
  a.name = "Alpha";
  a.hp = 100.0f;
  a.shield = 40.0f;
  a.dim = 0.8f;
  a.radius = 120.0f;
  a.favors = {kRed};
  EnemyPlanetDef b = a;
  b.id = "beta";
  b.shield = 0.0f;
  b.dim = 0.5f;
  db.enemyPlanets = {a, b};
  db.enemyPlanetIds = {{"alpha", 0}, {"beta", 1}};

  WaveSetDef ws;
  ws.id = "sector";
  ws.planet = 0;
  ws.sun = 0;
  WaveDef wave;
  wave.wave = 1;
  wave.spawnSeconds = 2.0f;
  wave.spawns = {{0, kRed, 4}, {1, kBlue, 3}};
  ws.waves = {wave, wave};
  ws.waves[1].wave = 2;
  ws.sector = {{0, 0, 3000.0f, jitter}, {1, 1, 3500.0f, jitter}};
  db.waveSets.push_back(ws);
  db.waveSetIds["sector"] = 0;
  return db;
}

SimConfig runConfig(const ContentDB& db, uint32_t seed = 1) {
  SimConfig cfg;
  cfg.seed = seed;
  cfg.content = &db;
  cfg.waveSet = 0;
  cfg.enemyCapacity = 512;
  cfg.projectileCapacity = 512;
  return cfg;
}

uint32_t countEvents(const World& w, EventType type) {
  uint32_t n = 0;
  for (const Event& e : w.events.items) n += e.type == type ? 1u : 0u;
  return n;
}

}  // namespace

TEST_CASE("M4.2 sector: layout sits on the lane bearings and is deterministic") {
  const ContentDB db = sectorContent();
  Sim a(runConfig(db, 7)), b(runConfig(db, 7)), c(runConfig(db, 8));
  const World& w = a.world();
  REQUIRE(w.enemyPlanetCount == 2);
  for (uint32_t i = 0; i < 2; ++i) {
    const EnemyPlanetState& p = w.enemyPlanets[i];
    const float bearing = w.planet->lanes[static_cast<size_t>(p.lane)].bearing;
    const float dist = std::hypot(p.x, p.y);
    const float centre = i == 0 ? 3000.0f : 3500.0f;
    CHECK(p.lane == static_cast<int>(i));
    CHECK(p.alive);
    CHECK(std::atan2(p.y, p.x) == doctest::Approx(bearing).epsilon(1e-4));
    CHECK(dist >= centre - 200.0f);
    CHECK(dist <= centre + 200.0f);
    CHECK(p.x == b.world().enemyPlanets[i].x);  // same seed, same layout
    CHECK(p.y == b.world().enemyPlanets[i].y);
  }
  CHECK(a.hash() == b.hash());
  CHECK(w.enemyPlanets[0].x != c.world().enemyPlanets[0].x);  // the jitter is seeded
  CHECK(sectorRadius(w) == doctest::Approx(std::hypot(w.enemyPlanets[1].x, w.enemyPlanets[1].y) + 120.0f));
  for (int t = 0; t < 60; ++t) {
    a.step();
    b.step();
  }
  CHECK(a.hash() == b.hash());
}

TEST_CASE("M4.2 sector: a wave set without one has no enemy planets and open lanes") {
  ContentDB db = sectorContent();
  db.waveSets[0].sector.clear();
  Sim sim(runConfig(db));
  CHECK(sim.world().enemyPlanetCount == 0);
  CHECK(sectorDimming(sim.world()) == 1.0f);
  CHECK(sectorRadius(sim.world()) == 0.0f);
  CHECK(laneOpen(sim.world(), 0));
  CHECK(laneOpen(sim.world(), 1));
  sim.step();
  CHECK(sim.world().beamStrength == doctest::Approx(1.0f));
}

TEST_CASE("M4.2 enemy planet damage: shield first, then HP, then destroyed once") {
  const ContentDB db = sectorContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  CHECK(damageEnemyPlanet(w, 0, 30.0f) == doctest::Approx(30.0f));
  CHECK(w.enemyPlanets[0].shield == doctest::Approx(10.0f));
  CHECK(w.enemyPlanets[0].hp == doctest::Approx(100.0f));
  CHECK(damageEnemyPlanet(w, 0, 50.0f) == doctest::Approx(50.0f));  // 10 shield + 40 HP
  CHECK(w.enemyPlanets[0].shield == 0.0f);
  CHECK(w.enemyPlanets[0].hp == doctest::Approx(60.0f));
  CHECK(countEvents(w, EventType::EnemyPlanetDestroyed) == 0);
  CHECK(damageEnemyPlanet(w, 0, 500.0f) == doctest::Approx(60.0f));
  CHECK_FALSE(w.enemyPlanets[0].alive);
  CHECK(countEvents(w, EventType::EnemyPlanetDestroyed) == 1);
  CHECK(damageEnemyPlanet(w, 0, 10.0f) == 0.0f);  // dead stays dead, no second event
  CHECK(damageEnemyPlanet(w, 5, 10.0f) == 0.0f);  // unknown index
  CHECK(damageEnemyPlanet(w, 1, -3.0f) == 0.0f);
  CHECK(countEvents(w, EventType::EnemyPlanetDestroyed) == 1);
  CHECK(w.phase == Phase::Intermission);  // destroying planets does not win yet (M4.4)
}

TEST_CASE("M4.2 debug command damages a planet and replays to the same hash") {
  const ContentDB db = sectorContent();
  const SimConfig cfg = runConfig(db, 3);
  Sim sim(cfg);
  sim.push(cmd::debugDamageEnemyPlanet(0, 1, 1000.0f));
  sim.push(cmd::startWave(5));
  for (int t = 0; t < 200; ++t) sim.step();
  CHECK_FALSE(sim.world().enemyPlanets[1].alive);
  CHECK(sim.world().enemyPlanets[0].alive);
  CHECK(replayHash(cfg, sim.world().commandLog, 200) == sim.hash());
}

TEST_CASE("M4.2 beam strength falls with each living planet and recovers on a kill") {
  ContentDB db = sectorContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  sim.step();
  CHECK(w.beamDimming == doctest::Approx(0.4f));  // 0.8 x 0.5
  CHECK(w.beamStrength == doctest::Approx(0.4f));
  damageEnemyPlanet(w, 1, 1000.0f);
  sim.step();
  CHECK(w.beamStrength == doctest::Approx(0.8f));
  damageEnemyPlanet(w, 0, 1000.0f);
  sim.step();
  CHECK(w.beamStrength == doctest::Approx(1.0f));

  db.rules.beamDimFloor = 0.6f;  // the product never goes below the floor
  Sim floored(runConfig(db));
  floored.step();
  CHECK(floored.world().beamStrength == doctest::Approx(0.6f));
}

TEST_CASE("M4.2 spawns come only from the lanes of living planets; the forecast agrees") {
  const ContentDB db = sectorContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  std::vector<WaveForecast> f = forecast(w, 1);
  REQUIRE(f.size() == 1);
  CHECK(f[0].entries.size() == 2);

  damageEnemyPlanet(w, 1, 1000.0f);  // lane B's planet
  CHECK_FALSE(laneOpen(w, 1));
  CHECK(laneOpen(w, 0));
  f = forecast(w, 1);
  REQUIRE(f.size() == 1);
  REQUIRE(f[0].entries.size() == 1);
  CHECK(f[0].entries[0].lane == 0);

  CHECK(startWave(w));
  for (int t = 0; t < 30 * 4 && w.phase == Phase::Wave; ++t) {
    sim.step();
    for (uint32_t i = 0; i < w.enemies.count; ++i) CHECK(w.enemies.lane[i] == 0);
  }
  CHECK(w.enemiesSpawned == 4);  // the 3 blues on lane B never came
  // The wave still ends once lane A's enemies are gone.
  for (int t = 0; t < 30 * 60 && w.phase == Phase::Wave; ++t) sim.step();
  CHECK(w.phase == Phase::Intermission);
  CHECK(w.waveIndex == 1);
}

TEST_CASE("M4.2 an enemy planet between the sun and the home planet casts a shadow wedge") {
  const ContentDB db = sectorContent(0.0f);
  Sim sim(runConfig(db));
  World& w = sim.world();
  const float laneA = w.planet->lanes[0].bearing;
  // Sun 90 degrees away from both lanes' planets: no shade.
  w.sunBearing = laneA + 0.5f * kPi;
  sim.step();
  CHECK(w.shadeCount == 0);
  // Sun right behind lane A's planet (the sim is frozen between waves, so it stays there).
  w.sunBearing = laneA;
  sim.step();
  REQUIRE(w.shadeCount == 1);
  CHECK(w.shade[0].lo == doctest::Approx(-120.0f).epsilon(1e-3));
  CHECK(w.shade[0].hi == doctest::Approx(120.0f).epsilon(1e-3));
  uint32_t shaded = 0;
  for (uint32_t s = 0; s < w.slotCount(); ++s) shaded += (w.slots[s].flags & kSlotShaded) ? 1u : 0u;
  CHECK(shaded > 0);
  // Slightly off the line, the wedge only covers part of the planet.
  w.sunBearing = laneA + std::asin(150.0f / 3000.0f);
  sim.step();
  REQUIRE(w.shadeCount == 1);
  CHECK(w.shade[0].lo == doctest::Approx(-270.0f).epsilon(1e-3));  // offset -150 +- radius 120
  CHECK(w.shade[0].hi == doctest::Approx(-30.0f).epsilon(1e-2));
  // Destroying the planet lifts its shadow.
  w.sunBearing = laneA;
  damageEnemyPlanet(w, 0, 1000.0f);
  sim.step();
  CHECK(w.shadeCount == 0);
}

// --- The m4_sector demo set on shipped content ---

TEST_CASE("M4.2 m4_sector: two living planets dim the beam; the sensible bot wins it") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  const int set = db.wave_set_index("m4_sector");
  REQUIRE(set != kNoIndex);
  World w;
  initWorld(w, db, static_cast<uint32_t>(set), 1);
  REQUIRE(w.enemyPlanetCount == 2);
  CHECK(sectorDimming(w) == doctest::Approx(0.85f * 0.85f));
  orbitfall_bots::RunOptions options;
  options.waveSet = set;
  for (uint32_t seed = 1; seed <= 3; ++seed) {
    options.seed = seed;
    CAPTURE(seed);
    const orbitfall_bots::RunResult never = orbitfall_bots::play(db, orbitfall_bots::Strategy::Never, options);
    const orbitfall_bots::RunResult sensible = orbitfall_bots::play(db, orbitfall_bots::Strategy::Sensible, options);
    CHECK(never.phase == Phase::Lost);
    CHECK(sensible.phase == Phase::Won);
  }
}
