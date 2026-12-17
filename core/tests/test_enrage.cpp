// M4.7 enrage (run pacing) on tiny worlds: the steps follow the run's wave
// number across loops, only in a sector run (never in endless, never with
// afterWaves 0), a sector may set its own start; enraged budgets grow and
// enemies get tougher, authored entries keep their counts, and the forecast
// promises exactly what spawns and the toughness the wave gets. On shipped
// content: every sector set is won by the sensible bot inside the pacing
// target, while never-build and never-rotate lose, the latter by the enrage.
#include <string>
#include <vector>

#include "bots/bots.h"
#include "content/content_loader.h"

#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/combat.h"
#include "systems/endless.h"
#include "systems/sectors.h"
#include "systems/waves.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

namespace {

// tinyContent plus two enemy planets (A at 30 deg, B at 170 deg; tables of
// reds only, so budgets roll the same every time) and a two-wave set: wave 1
// a budget of 10 on A and 3 authored blues on B, wave 2 a budget of 4 on A.
// Enrage after 3 waves, x1.5 count and x2 toughness per step; no loop scaling.
ContentDB enrageContent(bool sector = true) {
  ContentDB db = tinyContent();
  db.rules.endless.countMultPerLoop = 1.0f;
  db.rules.endless.hpMultPerLoop = 1.0f;
  db.rules.enrage.afterWaves = 3;
  db.rules.enrage.countMultPerWave = 1.5f;
  db.rules.enrage.toughnessMultPerWave = 2.0f;

  EnemyPlanetDef a;
  a.id = "alpha";
  a.hp = 100.0f;
  a.dim = 0.9f;
  a.radius = 100.0f;
  a.spawnTable = {{kRed, 1.0f}};
  EnemyPlanetDef b = a;
  b.id = "beta";
  db.enemyPlanets = {a, b};
  db.enemyPlanetIds = {{"alpha", 0}, {"beta", 1}};

  WaveSetDef ws;
  ws.id = "pace";
  ws.planet = 0;
  ws.sun = 0;
  WaveDef wave;
  wave.wave = 1;
  wave.spawnSeconds = 2.0f;
  wave.spawns = {{0, kNoIndex, 10, 0}, {1, kBlue, 3}};
  ws.waves = {wave, wave};
  ws.waves[1].wave = 2;
  ws.waves[1].spawns = {{0, kNoIndex, 4, 0}};
  if (sector) ws.sector = {{0, 0, 3000.0f, 0.0f}, {1, 1, 3500.0f, 0.0f}};
  db.waveSets.push_back(ws);
  db.waveSetIds["pace"] = 0;
  return db;
}

SimConfig runConfig(const ContentDB& db) {
  SimConfig cfg;
  cfg.seed = 3;
  cfg.content = &db;
  cfg.waveSet = 0;
  cfg.enemyCapacity = 512;
  cfg.projectileCapacity = 512;
  return cfg;
}

// Steps until the phase leaves Wave; the planet cannot fall.
void playOut(Sim& sim, int ticks = 30 * 120) {
  World& w = sim.world();
  for (int t = 0; t < ticks && w.phase == Phase::Wave; ++t) {
    w.planetHp = 1.0e6f;
    sim.step();
  }
}

}  // namespace

TEST_CASE("M4.7 enrage: steps follow the run's wave number, only in a sector run") {
  const ContentDB db = enrageContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  CHECK(enrageAfterWaves(w) == 3);
  // Loop 0: waves 1, 2; loop 1: waves 3, 4; loop 2: waves 5, 6.
  CHECK(runWaveNumber(w, 0) == 1);
  CHECK(runWaveNumber(w, 1, 2) == 6);
  CHECK(enrageSteps(w, 0) == 0);
  CHECK(enrageSteps(w, 1) == 0);
  CHECK(enrageSteps(w, 0, 1) == 0);  // wave 3: the last calm one
  CHECK(enrageSteps(w, 1, 1) == 1);  // wave 4
  CHECK(enrageSteps(w, 1, 2) == 3);  // wave 6
  CHECK(enrageCountMult(db.rules, 2) == doctest::Approx(2.25f));
  CHECK(enrageToughnessMult(db.rules, 3) == doctest::Approx(8.0f));
  CHECK(enrageToughnessMult(db.rules, 0) == 1.0f);

  // In endless (after victory) nothing enrages.
  damageEnemyPlanet(w, 0, 1000.0f);
  damageEnemyPlanet(w, 1, 1000.0f);
  REQUIRE(continueEndless(w));
  CHECK(enrageAfterWaves(w) == 0);
  CHECK(enrageSteps(w, 1, 5) == 0);

  // Without a sector, or with afterWaves 0, never.
  const ContentDB plain = enrageContent(false);
  Sim plainSim(runConfig(plain));
  CHECK(enrageSteps(plainSim.world(), 1, 5) == 0);
  ContentDB off = enrageContent();
  off.rules.enrage.afterWaves = 0;
  Sim offSim(runConfig(off));
  CHECK(enrageSteps(offSim.world(), 1, 5) == 0);

  // A sector's own enrageAfterWaves wins over the rules.
  ContentDB own = enrageContent();
  own.waveSets[0].enrageAfterWaves = 1;
  Sim ownSim(runConfig(own));
  CHECK(enrageAfterWaves(ownSim.world()) == 1);
  CHECK(enrageSteps(ownSim.world(), 1) == 1);
}

TEST_CASE("M4.7 enrage: the forecast promises what spawns and how tough it is") {
  const ContentDB db = enrageContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  // Budget A per run wave (1..6): 10, 4, 10, 4 x 1.5 = 6, 10 x 2.25 = 22.5 -> 23, 4 x 3.375 = 13.5 -> 14.
  const int budgetA[] = {10, 4, 10, 6, 23, 14};
  const int enrage[] = {0, 0, 0, 1, 2, 3};
  const float tough[] = {1.0f, 1.0f, 1.0f, 2.0f, 4.0f, 8.0f};
  for (int n = 0; n < 6; ++n) {
    CAPTURE(n);
    REQUIRE(w.phase == Phase::Intermission);
    const std::vector<WaveForecast> f = forecast(w, 3);
    REQUIRE(f.size() == 3);
    REQUIRE(f[0].exact);
    CHECK(f[0].enrage == enrage[n]);
    CHECK(f[0].toughness == doctest::Approx(tough[n]));
    if (n < 5) CHECK(f[1].enrage == enrage[n + 1]);  // seen a wave ahead, never a surprise
    int promised = 0, reds = 0, blues = 0;
    for (const ForecastEntry& e : f[0].entries) {
      promised += e.count;
      if (e.enemy == kRed) reds += e.count;
      if (e.enemy == kBlue) blues += e.count;
    }
    CHECK(reds == budgetA[n]);
    CHECK(blues == (n % 2 == 0 ? 3 : 0));  // the authored entry is never scaled
    const uint32_t before = w.enemiesSpawned;
    REQUIRE(startWave(w));
    CHECK(w.enemyToughness == doctest::Approx(tough[n]));
    playOut(sim);
    CHECK(static_cast<int>(w.enemiesSpawned - before) == promised);
  }
  CHECK(w.waveLoop == 3);
}

TEST_CASE("M4.7 enrage: an enraged wave's enemies take less damage") {
  const ContentDB db = enrageContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  for (int n = 0; n < 3; ++n) {  // waves 1-3 are calm
    REQUIRE(startWave(w));
    CHECK(w.enemyToughness == 1.0f);
    playOut(sim);
  }
  REQUIRE(startWave(w));  // wave 4: one step, toughness 2
  for (int t = 0; t < 30 && w.enemies.count == 0; ++t) sim.step();
  REQUIRE(w.enemies.count > 0);
  REQUIRE(w.enemies.type[0] == kRed);
  const float hp = w.enemies.hp[0];
  CHECK_FALSE(damageEnemy(w, 0, 0.5f * hp));
  CHECK(w.enemies.hp[0] == doctest::Approx(0.75f * hp));
}

TEST_CASE("M4.7 sector sets: sensible wins inside the pacing target, the controls lose") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  using orbitfall_bots::Strategy;
  for (const char* id : {"m4_sector", "m4_sector4", "m4_sector_b"}) {
    CAPTURE(std::string(id));
    orbitfall_bots::RunOptions options;
    options.waveSet = db.wave_set_index(id);
    REQUIRE(options.waveSet != kNoIndex);
    for (uint32_t seed = 1; seed <= 2; ++seed) {
      options.seed = seed;
      CAPTURE(seed);
      const orbitfall_bots::RunResult r = orbitfall_bots::play(db, Strategy::Sensible, options);
      CHECK(r.phase == Phase::Won);
      CHECK(r.hp >= 10.0f);  // some margin
      CHECK(r.wavesPlayed <= static_cast<uint32_t>(db.rules.enrage.afterWaves));  // won before the enrage
    }
    options.seed = 1;
    CHECK(orbitfall_bots::play(db, Strategy::Never, options).phase == Phase::Lost);
    const orbitfall_bots::RunResult still = orbitfall_bots::play(db, Strategy::NeverRotate, options);
    CHECK(still.phase == Phase::Lost);
    // Never sieging, it falls within a few waves of the enrage, not dozens
    // later (M5.6: level-up cards hold it a wave or two longer: +10, was +8).
    CHECK(still.wavesPlayed <= static_cast<uint32_t>(db.rules.enrage.afterWaves) + 10u);
  }
}
