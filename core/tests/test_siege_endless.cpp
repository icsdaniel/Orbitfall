// M4.4 Siege Cannon, win condition and endless on tiny worlds: the cannon
// fires only with a living planet in its arc and never at enemies, its shells
// hit shield then HP, a kill pays the planet's reward, the last kill wins mid
// wave, runs without a sector keep the M1 rule, ContinueEndless only from Won,
// loop scaling numbers, the forecast in endless matches what spawns, replays
// with the new command hash equal; and on shipped content the sensible family
// wins m4_sector by destroying both planets.
#include <cmath>
#include <string>
#include <vector>

#include "bots/bots.h"
#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/buildings.h"
#include "systems/combat.h"
#include "systems/endless.h"
#include "systems/sectors.h"
#include "systems/siege.h"
#include "systems/waves.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

namespace {

constexpr int kSiege = 3;  // index of the siege tower in siegeContent()

// tinyContent plus a siege tower (1 slot, +-5 deg, 1 shot/s of 30, shells at
// 1000), two enemy planets on the lanes (A at 30 deg: shield 40, HP 100,
// reward 75; B at 170 deg: HP 100, reward 50) and a two-wave set: 4 reds on A
// and 3 blues on B per wave. `sector` false gives the same set without planets.
ContentDB siegeContent(bool sector = true) {
  ContentDB db = tinyContent();
  BuildingDef s = db.buildings[0];
  s.id = "siege";
  s.cost = 10.0f;
  s.aimMount = false;
  s.siege = true;
  s.arc = 5.0f * kDeg;
  s.range = 6000.0f;
  s.fireRate = 1.0f;
  s.projectile = {ProjectileKind::Shell, 1000.0f, 30.0f, DamageType::Explosive, 0.0f};
  db.buildings.push_back(s);
  db.buildingIds["siege"] = kSiege;

  EnemyPlanetDef a;
  a.id = "alpha";
  a.hp = 100.0f;
  a.shield = 40.0f;
  a.dim = 0.8f;
  a.radius = 120.0f;
  a.reward = 75.0f;
  EnemyPlanetDef b = a;
  b.id = "beta";
  b.shield = 0.0f;
  b.reward = 50.0f;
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
  ws.waves[1].spawns = {{0, kRed, 10}, {1, kBlue, 7}};
  if (sector) ws.sector = {{0, 0, 3000.0f, 0.0f}, {1, 1, 3500.0f, 0.0f}};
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

// Steps until the phase leaves Wave (or `ticks` run out); the planet cannot fall.
void playOut(Sim& sim, int ticks = 30 * 120) {
  World& w = sim.world();
  for (int t = 0; t < ticks && w.phase == Phase::Wave; ++t) {
    w.planetHp = 1.0e6f;
    sim.step();
  }
}

}  // namespace

TEST_CASE("M4.4 siege: fires only with a living planet in its arc, never at enemies") {
  const ContentDB db = siegeContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  // Slot 3 sits at 30 deg, right under lane A's planet; slot 9 (90 deg) faces none.
  REQUIRE(placeBuilding(w, 9, kSiege, 0.0f));
  REQUIRE(startWave(w));
  for (int t = 0; t < 30 * 3; ++t) sim.step();
  CHECK(w.siegeShellsFired == 0);
  CHECK((w.site(9).flags & kSlotHasTarget) == 0);
  SiegeHint hint;
  REQUIRE(siegeHint(w, hint));
  CHECK(hint.slot == 9);
  CHECK(hint.planet == 0);  // alpha at 30 deg is the nearer turn (-60 deg)
  CHECK(hint.turn == doctest::Approx(-60.0f * kDeg).epsilon(0.03));
  CHECK_FALSE(hint.locked);

  REQUIRE(placeBuilding(w, 3, kSiege, 0.0f));
  sim.step();
  CHECK((w.site(3).flags & kSlotHasTarget) != 0);  // LOCKED
  CHECK(w.siegeShellsFired == 1);
  REQUIRE(siegeHint(w, hint));
  CHECK(hint.slot == 3);
  CHECK(hint.locked);
  // Lane A's reds walk straight at it: no target, no projectile, no damage.
  for (int t = 0; t < 30 * 6; ++t) {
    w.planetHp = 1000.0f;
    sim.step();
    CHECK(w.slotTargets[3] == kInvalidIndex);
    CHECK(w.projectiles.count == 0);
  }
  CHECK(countEvents(w, EventType::EnemyKilled) == 0);
  CHECK(w.siegeShellsFired >= 6);
  CHECK(w.enemyPlanets[0].shield < 40.0f);  // shells landed on alpha
  CHECK(w.enemyPlanets[1].hp == 100.0f);    // and never on beta
}

TEST_CASE("M4.4 siege: shells fly the distance, then shield first, then HP; a kill pays the reward") {
  const ContentDB db = siegeContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  REQUIRE(placeBuilding(w, 3, kSiege, 0.0f));
  REQUIRE(startWave(w));
  sim.step();
  REQUIRE(w.siegeShellsFired == 1);
  // 3000 - 100 to the surface, minus 120 of planet radius, at 1000/s: about 2.8 s.
  for (int t = 0; t < 30 * 2; ++t) sim.step();
  CHECK(w.enemyPlanets[0].shield == 40.0f);
  for (int t = 0; t < 30; ++t) sim.step();  // first shell in, second still in flight
  CHECK(w.enemyPlanets[0].shield == doctest::Approx(10.0f));
  CHECK(w.enemyPlanets[0].hp == 100.0f);
  for (int t = 0; t < 30 && w.enemyPlanets[0].shield > 0.0f; ++t) sim.step();
  CHECK(w.enemyPlanets[0].shield == 0.0f);
  CHECK(w.enemyPlanets[0].hp == doctest::Approx(80.0f));  // 10 on the shield, 20 through

  // Reward on the kill (the event carries it as its value).
  w.events.clear();
  const float before = w.stardust;
  damageEnemyPlanet(w, 0, 1000.0f);
  CHECK(w.stardust == doctest::Approx(before + 75.0f));
  bool seen = false;
  for (const Event& e : w.events.items)
    if (e.type == EventType::EnemyPlanetDestroyed) seen = e.value == doctest::Approx(75.0f);
  CHECK(seen);
  CHECK(w.phase == Phase::Wave);  // beta still lives
}

TEST_CASE("M4.4 win: the last planet's death wins mid-wave; runs without a sector keep the M1 rule") {
  const ContentDB db = siegeContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  REQUIRE(startWave(w));
  for (int t = 0; t < 30; ++t) sim.step();
  REQUIRE(w.enemies.count > 0);
  sim.push(cmd::debugDamageEnemyPlanet(sim.tick(), 0, 1000.0f));
  sim.push(cmd::debugDamageEnemyPlanet(sim.tick(), 1, 1000.0f));
  sim.step();
  CHECK(w.phase == Phase::Won);
  CHECK(w.waveIndex == 0);  // in the first wave, enemies still out
  CHECK(countEvents(w, EventType::Victory) == 1);
  CHECK(w.stardust >= 150.0f + 125.0f);

  // A sector run whose planets outlive the last wave loops instead of winning.
  Sim looping(runConfig(db));
  World& lw = looping.world();
  for (int wave = 0; wave < 2; ++wave) {
    REQUIRE(startWave(lw));
    playOut(looping);
  }
  CHECK(lw.phase == Phase::Intermission);
  CHECK(lw.waveLoop == 1);
  CHECK(lw.waveIndex == 0);
  CHECK_FALSE(lw.endless);

  // Without a sector: survive the last wave, win, no loop.
  const ContentDB plain = siegeContent(false);
  Sim m1(runConfig(plain));
  World& pw = m1.world();
  CHECK_FALSE(wavesLoop(pw));
  for (int wave = 0; wave < 2; ++wave) {
    REQUIRE(startWave(pw));
    playOut(m1);
  }
  CHECK(pw.phase == Phase::Won);
  CHECK(pw.waveLoop == 0);
}

TEST_CASE("M4.4 endless: ContinueEndless only from Won, then loop 1 with every lane open") {
  const ContentDB db = siegeContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  sim.push(cmd::continueEndless(0));  // intermission: refused
  sim.step();
  CHECK_FALSE(w.endless);
  bool refused = false;
  for (const Event& e : w.events.items)
    refused = refused || (e.type == EventType::CommandRejected && e.b == static_cast<int32_t>(RejectReason::WrongPhase));
  CHECK(refused);
  CHECK_FALSE(continueEndless(w));

  REQUIRE(startWave(w));
  for (int t = 0; t < 30; ++t) sim.step();
  CHECK_FALSE(continueEndless(w));  // mid-wave: refused
  damageEnemyPlanet(w, 0, 1000.0f);
  damageEnemyPlanet(w, 1, 1000.0f);
  REQUIRE(w.phase == Phase::Won);
  sim.push(cmd::continueEndless(sim.tick()));
  sim.step();
  CHECK(w.endless);
  CHECK(w.phase == Phase::Intermission);
  CHECK(w.waveLoop == 1);
  CHECK(w.waveIndex == 0);
  CHECK(w.enemies.count == 0);  // the sky is cleared
  CHECK(laneOpen(w, 0));
  CHECK(laneOpen(w, 1));
  CHECK(sectorDimming(w) == 1.0f);  // planets stay dead: full sun
  CHECK(w.enemyToughness == doctest::Approx(1.25f));

  // A loss in endless is a normal loss; nothing continues from it.
  w.phase = Phase::Lost;
  CHECK_FALSE(continueEndless(w));
}

TEST_CASE("M4.4 endless: loop scaling numbers") {
  ContentDB db = siegeContent();
  CHECK(db.rules.endless.hpMultPerLoop == doctest::Approx(1.25f));
  CHECK(db.rules.endless.countMultPerLoop == doctest::Approx(1.15f));
  const RulesDef& r = db.rules;
  CHECK(loopSpawnCount(r, 10, 0) == 10);
  CHECK(loopSpawnCount(r, 10, 1) == 12);  // 11.5 rounds up
  CHECK(loopSpawnCount(r, 10, 2) == 13);  // 13.2
  CHECK(loopSpawnCount(r, 1, 3) == 2);    // 1.52
  CHECK(loopSpawnCount(r, 0, 3) == 0);
  CHECK(loopHpMult(r, 0) == 1.0f);
  CHECK(loopHpMult(r, 2) == doctest::Approx(1.5625f));
  CHECK(loopCountMult(r, 3) == doctest::Approx(1.520875f));

  // Toughness divides the damage taken: a 1 HP red survives a 1-damage hit in loop 1.
  Sim sim(runConfig(db));
  World& w = sim.world();
  damageEnemyPlanet(w, 0, 1000.0f);
  damageEnemyPlanet(w, 1, 1000.0f);
  REQUIRE(continueEndless(w));
  REQUIRE(startWave(w));
  for (int t = 0; t < 30 && w.enemies.count == 0; ++t) sim.step();
  REQUIRE(w.enemies.count > 0);
  const uint32_t i = 0;
  REQUIRE(w.enemies.type[i] == kRed);
  CHECK_FALSE(damageEnemy(w, i, 1.0f));
  CHECK(w.enemies.hp[i] == doctest::Approx(0.2f));
  CHECK(damageEnemy(w, i, 0.25f));
}

TEST_CASE("M4.4 endless: the forecast shows what spawns, into the next loop") {
  const ContentDB db = siegeContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  damageEnemyPlanet(w, 0, 1000.0f);
  damageEnemyPlanet(w, 1, 1000.0f);
  REQUIRE(continueEndless(w));
  for (int k = 0; k < 4; ++k) {  // two loops of the two-wave set
    CAPTURE(k);
    REQUIRE(w.phase == Phase::Intermission);
    const std::vector<WaveForecast> f = forecast(w, 3);
    REQUIRE(f.size() == 3);  // endless never runs out of waves
    CHECK(f[0].loop == static_cast<int>(w.waveLoop));
    CHECK(f[1].loop == static_cast<int>(w.waveLoop + (w.waveIndex + 1) / 2));
    REQUIRE(f[0].exact);
    int promised = 0;
    for (const ForecastEntry& e : f[0].entries) promised += e.count;
    CHECK(f[0].entries.size() == 2);  // both lanes again
    const uint32_t before = w.enemiesSpawned;
    REQUIRE(startWave(w));
    playOut(sim);
    CHECK(static_cast<int>(w.enemiesSpawned - before) == promised);
  }
  CHECK(w.waveLoop == 3);
  // Loop 1 wave 2 sent 12 + 8; loop 2 wave 1 sends round(4 x 1.3225) + round(3 x 1.3225) = 5 + 4.
  CHECK(loopSpawnCount(db.rules, 10, 1) + loopSpawnCount(db.rules, 7, 1) == 20);
  CHECK(loopSpawnCount(db.rules, 4, 2) + loopSpawnCount(db.rules, 3, 2) == 9);
}

TEST_CASE("M4.4 replay: siege shells, the win and ContinueEndless reproduce the hash") {
  const ContentDB db = siegeContent();
  const SimConfig cfg = runConfig(db, 7);
  Sim pure(cfg);
  pure.push(cmd::placeBuilding(0, 3, kSiege, 0.0f));
  pure.push(cmd::startWave(2));
  pure.push(cmd::debugDamageEnemyPlanet(40, 1, 1000.0f));
  pure.push(cmd::debugDamageEnemyPlanet(60, 0, 1000.0f));
  pure.push(cmd::continueEndless(70));
  pure.push(cmd::startWave(80));
  for (int t = 0; t < 300; ++t) pure.step();
  CHECK(pure.world().endless);
  CHECK(pure.world().siegeShellsFired > 0);
  CHECK(replayHash(cfg, pure.world().commandLog, 300) == pure.hash());
}

// --- Shipped content: the sensible family wins m4_sector by destroying both planets ---

TEST_CASE("M4.4 m4_sector: sensible and balance build a Siege Cannon and win by destroying both planets") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  const int set = db.wave_set_index("m4_sector");
  REQUIRE(set != kNoIndex);
  orbitfall_bots::RunOptions options;
  options.waveSet = set;
  for (const orbitfall_bots::Strategy s : {orbitfall_bots::Strategy::Sensible, orbitfall_bots::Strategy::Balance}) {
    for (uint32_t seed = 1; seed <= 3; ++seed) {
      options.seed = seed;
      CAPTURE(seed);
      const orbitfall_bots::RunResult r = orbitfall_bots::play(db, s, options);
      MESSAGE(std::string(orbitfall_bots::strategyId(s)) << " seed " << seed << ": " << std::string(r.phase == Phase::Won ? "won" : "lost")
                                            << " after " << r.waveSeconds << " s of waves, loop " << r.waveLoop
                                            << ", planets destroyed " << r.planetsDestroyed << ", HP " << r.hp);
      CHECK(r.phase == Phase::Won);
      CHECK(r.planetsDestroyed == 2);
    }
  }
  // never-build still loses before anything else happens.
  options.seed = 1;
  CHECK(orbitfall_bots::play(db, orbitfall_bots::Strategy::Never, options).phase == Phase::Lost);
}
