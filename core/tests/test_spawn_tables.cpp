// M4.3 weighted spawn tables and scouting on tiny worlds: rolls match the
// weights over 10k samples, the same seed rolls the same waves, the spawner
// sends exactly what the forecast shows, scouting reveals counts only for its
// planet and window, the scout command replays, and wave sets without
// "fromPlanet" budgets are untouched.
#include <cmath>
#include <map>
#include <vector>

#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/endless.h"
#include "systems/sectors.h"
#include "systems/waves.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

namespace {

// tinyContent plus two enemy planets with spawn tables (alpha: red 50, blue
// 30, green 20 on lane A; beta: dart 1, green 1 on lane B) and a four-wave set
// whose waves are budgets: wave k sends 4k units from each planet.
ContentDB tableContent() {
  ContentDB db = tinyContent();
  EnemyPlanetDef a;
  a.id = "alpha";
  a.name = "Alpha";
  a.hp = 100.0f;
  a.dim = 0.9f;
  a.radius = 100.0f;
  a.spawnTable = {{kRed, 50.0f}, {kBlue, 30.0f}, {kGreen, 20.0f}};
  EnemyPlanetDef b = a;
  b.id = "beta";
  b.spawnTable = {{kDart, 1.0f}, {kGreen, 1.0f}};
  db.enemyPlanets = {a, b};
  db.enemyPlanetIds = {{"alpha", 0}, {"beta", 1}};
  db.rules.scoutCost = 20.0f;
  db.rules.scoutWaves = 2;

  WaveSetDef ws;
  ws.id = "tables";
  ws.planet = 0;
  ws.sun = 0;
  for (int k = 1; k <= 4; ++k) {
    WaveDef wave;
    wave.wave = k;
    wave.spawnSeconds = 2.0f;
    SpawnDef fromA{0, kNoIndex, 4 * k, 0};
    SpawnDef fromB{1, kNoIndex, 4 * k, 1};
    wave.spawns = {fromA, fromB};
    ws.waves.push_back(wave);
  }
  ws.sector = {{0, 0, 3000.0f, 0.0f}, {1, 1, 3500.0f, 0.0f}};
  db.waveSets.push_back(ws);
  db.waveSetIds["tables"] = 0;
  return db;
}

SimConfig runConfig(const ContentDB& db, uint32_t seed = 1) {
  SimConfig cfg;
  cfg.seed = seed;
  cfg.content = &db;
  cfg.waveSet = 0;
  cfg.enemyCapacity = 1024;
  cfg.projectileCapacity = 256;
  return cfg;
}

// Pearson chi-square of `observed` against `weights` (n draws in all).
double chiSquare(const std::vector<int>& observed, const std::vector<float>& weights, int n) {
  double total = 0.0;
  for (float w : weights) total += w;
  double chi = 0.0;
  for (size_t i = 0; i < weights.size(); ++i) {
    const double expected = n * weights[i] / total;
    const double d = observed[i] - expected;
    chi += d * d / expected;
  }
  return chi;
}

}  // namespace

// 10k draws from a 3-row table (2 degrees of freedom) and a 2-row one (1).
// The run is seeded, so the result is fixed; the bounds say why it is fine:
// chi-square below the p = 0.001 critical value (13.82 for 2 dof, 10.83 for 1)
// and every bucket's share within 4 standard deviations of its weight
// (sigma = sqrt(p(1-p)/n) <= 0.005 at n = 10k, so at most 0.02 off).
TEST_CASE("M4.3 spawn table: 10k rolls match the weights") {
  const ContentDB db = tableContent();
  const int n = 10000;
  const double critical[] = {0.0, 10.83, 13.82};
  for (const EnemyPlanetDef& def : db.enemyPlanets) {
    for (uint32_t seed : {1u, 2u, 3u}) {
      Rng rng;
      rng.seed(seed);
      std::vector<int> observed(def.spawnTable.size(), 0);
      for (int i = 0; i < n; ++i) {
        const int row = rollSpawnTable(def, rng);
        REQUIRE(row >= 0);
        REQUIRE(row < static_cast<int>(def.spawnTable.size()));
        ++observed[static_cast<size_t>(row)];
      }
      std::vector<float> weights;
      float total = 0.0f;
      for (const auto& r : def.spawnTable) {
        weights.push_back(r.weight);
        total += r.weight;
      }
      CHECK(chiSquare(observed, weights, n) < critical[def.spawnTable.size() - 1]);
      for (size_t i = 0; i < weights.size(); ++i) {
        const double p = weights[i] / total;
        const double sigma = std::sqrt(p * (1.0 - p) / n);
        CHECK(std::fabs(observed[i] / static_cast<double>(n) - p) < 4.0 * sigma);
      }
    }
  }
}

TEST_CASE("M4.3 a 10k budget rolls into counts that match the weights") {
  ContentDB db = tableContent();
  db.waveSets[0].waves[0].spawns[0].count = 10000;
  Sim sim(runConfig(db, 5));
  const SpawnSpan spawns = sim.world().waveSpawns(0);
  std::map<int, int> byEnemy;
  int total = 0;
  for (const SpawnDef& sp : spawns) {
    if (sp.lane != 0) continue;
    byEnemy[sp.enemy] += sp.count;
    total += sp.count;
  }
  CHECK(total == 10000);
  const std::vector<int> observed = {byEnemy[kRed], byEnemy[kBlue], byEnemy[kGreen]};
  CHECK(chiSquare(observed, {50.0f, 30.0f, 20.0f}, total) < 13.82);
}

TEST_CASE("M4.3 the same seed rolls the same waves; budgets are filled exactly") {
  const ContentDB db = tableContent();
  Sim a(runConfig(db, 11)), b(runConfig(db, 11));
  const World& wa = a.world();
  const World& wb = b.world();
  CHECK(wa.rolledFromTables);
  REQUIRE(wa.rolledSpawns.size() == wb.rolledSpawns.size());
  for (size_t i = 0; i < wa.rolledSpawns.size(); ++i) {
    CHECK(wa.rolledSpawns[i].lane == wb.rolledSpawns[i].lane);
    CHECK(wa.rolledSpawns[i].enemy == wb.rolledSpawns[i].enemy);
    CHECK(wa.rolledSpawns[i].count == wb.rolledSpawns[i].count);
  }
  CHECK(a.hash() == b.hash());
  for (size_t w = 0; w < 4; ++w) {
    int perLane[2] = {0, 0};
    for (const SpawnDef& sp : wa.waveSpawns(w)) {
      CHECK(sp.enemy != kNoIndex);
      CHECK(sp.count > 0);
      perLane[sp.lane] += sp.count;
    }
    CHECK(perLane[0] == 4 * static_cast<int>(w + 1));
    CHECK(perLane[1] == 4 * static_cast<int>(w + 1));
  }
  // Another seed rolls differently somewhere over the run.
  bool differs = false;
  for (uint32_t seed = 12; seed < 20 && !differs; ++seed) {
    Sim c(runConfig(db, seed));
    differs = c.world().rolledSpawns.size() != wa.rolledSpawns.size();
    for (size_t i = 0; !differs && i < wa.rolledSpawns.size(); ++i)
      differs = c.world().rolledSpawns[i].count != wa.rolledSpawns[i].count ||
                c.world().rolledSpawns[i].enemy != wa.rolledSpawns[i].enemy;
  }
  CHECK(differs);
}

TEST_CASE("M4.3 the spawner sends exactly what the forecast showed") {
  const ContentDB db = tableContent();
  for (uint32_t seed : {1u, 2u, 3u}) {
    Sim sim(runConfig(db, seed));
    World& w = sim.world();
    for (int wave = 0; wave < 4; ++wave) {
      const std::vector<WaveForecast> f = forecast(w, 1);
      REQUIRE(f.size() == 1);
      REQUIRE(f[0].exact);
      std::map<std::pair<int, int>, int> shown;  // (lane, enemy) -> count
      for (const ForecastEntry& e : f[0].entries) {
        CHECK(e.source == e.lane);  // alpha owns lane A (index 0), beta lane B
        shown[{e.lane, e.enemy}] += e.count;
      }
      sim.push(cmd::startWave(sim.tick()));
      std::map<std::pair<int, int>, int> sent;
      for (int t = 0; t < 120 && (t == 0 || w.phase == Phase::Wave); ++t) {
        const uint32_t before = w.enemies.count;
        sim.step();
        for (uint32_t i = before; i < w.enemies.count; ++i) ++sent[{w.enemies.lane[i], w.enemies.type[i]}];
      }
      CHECK(sent == shown);
      // Clear the wave by hand (no towers in this world).
      for (int t = 0; t < 400 && w.phase == Phase::Wave; ++t) {
        w.enemies.clear();
        sim.step();
      }
      REQUIRE(w.phase != Phase::Wave);
    }
  }
}

TEST_CASE("M4.3 forecast: +2 and +3 are icons only unless their planet is scouted") {
  const ContentDB db = tableContent();
  Sim sim(runConfig(db, 3));
  World& w = sim.world();
  w.stardust = 100.0f;
  std::vector<WaveForecast> f = forecast(w, 3);
  REQUIRE(f.size() == 3);
  CHECK(f[0].exact);
  for (const ForecastEntry& e : f[0].entries) CHECK(e.count > 0);
  for (size_t k = 1; k < 3; ++k) {
    CHECK_FALSE(f[k].exact);
    CHECK_FALSE(f[k].entries.empty());
    for (const ForecastEntry& e : f[k].entries) CHECK(e.count == -1);
  }

  // Scout alpha (lane A) for scoutWaves = 2: waves 1 and 2 (index 0, 1).
  sim.push(cmd::scoutEnemyPlanet(sim.tick(), 0));
  sim.step();
  CHECK(w.stardust == doctest::Approx(80.0f));
  CHECK(w.enemyPlanets[0].scoutedThrough == 1);
  CHECK(w.enemyPlanets[1].scoutedThrough == -1);
  f = forecast(w, 3);
  for (const ForecastEntry& e : f[1].entries) CHECK((e.count > 0) == (e.source == 0));  // only alpha's
  for (const ForecastEntry& e : f[2].entries) CHECK(e.count == -1);                     // outside the window
  // The counts it shows are the ones that will spawn.
  for (const ForecastEntry& e : f[1].entries) {
    if (e.source != 0) continue;
    int rolled = 0;
    for (const SpawnDef& sp : w.waveSpawns(1))
      if (sp.lane == e.lane && sp.enemy == e.enemy) rolled += sp.count;
    CHECK(e.count == rolled);
  }

  // Scouting again reveals nothing new: refused, free.
  sim.push(cmd::scoutEnemyPlanet(sim.tick(), 0));
  sim.step();
  CHECK(w.stardust == doctest::Approx(80.0f));
  bool refused = false;
  for (const Event& e : w.events.items) refused = refused || e.type == EventType::CommandRejected;
  CHECK(refused);
  // Too poor: refused.
  w.stardust = 5.0f;
  sim.push(cmd::scoutEnemyPlanet(sim.tick(), 1));
  sim.step();
  CHECK(w.enemyPlanets[1].scoutedThrough == -1);
  // A destroyed planet cannot be scouted.
  w.stardust = 100.0f;
  damageEnemyPlanet(w, 1, 1000.0f);
  CHECK_FALSE(scoutEnemyPlanet(w, 1));
}

TEST_CASE("M4.3 the scout command replays to the same hash") {
  const ContentDB db = tableContent();
  const SimConfig cfg = runConfig(db, 4);
  Sim run(cfg);
  run.push(cmd::scoutEnemyPlanet(2, 1));
  run.push(cmd::startWave(5));
  for (int t = 0; t < 300; ++t) run.step();
  CHECK(run.world().enemyPlanets[1].scoutedThrough >= 0);
  CHECK(replayHash(cfg, run.world().commandLog, 300) == run.hash());
  // Scouted and unscouted runs differ in the hash (state, not only the log).
  Sim plain(cfg);
  plain.push(cmd::startWave(5));
  for (int t = 0; t < 300; ++t) plain.step();
  CHECK(plain.hash() != run.hash());
}

TEST_CASE("M4.3 wave sets without budgets roll a plain copy and keep their hashes") {
  ContentDB db = tableContent();
  WaveSetDef& ws = db.waveSets[0];
  for (WaveDef& wave : ws.waves) wave.spawns = {{0, kRed, 3}, {1, kBlue, 2}};
  Sim sim(runConfig(db, 6));
  const World& w = sim.world();
  CHECK_FALSE(w.rolledFromTables);
  for (size_t k = 0; k < ws.waves.size(); ++k) {
    const SpawnSpan spawns = w.waveSpawns(k);
    REQUIRE(spawns.size() == ws.waves[k].spawns.size());
    for (size_t s = 0; s < spawns.size(); ++s) {
      CHECK(spawns[s].lane == ws.waves[k].spawns[s].lane);
      CHECK(spawns[s].enemy == ws.waves[k].spawns[s].enemy);
      CHECK(spawns[s].count == ws.waves[k].spawns[s].count);
    }
  }
  // The rolled copy is not hashed: tables on the planets change nothing.
  ContentDB noTables = db;
  for (EnemyPlanetDef& p : noTables.enemyPlanets) p.spawnTable.clear();
  Sim a(runConfig(db, 6)), b(runConfig(noTables, 6));
  a.push(cmd::startWave(1));
  b.push(cmd::startWave(1));
  for (int t = 0; t < 200; ++t) {
    a.step();
    b.step();
  }
  CHECK(a.hash() == b.hash());
}

// M4.4 x M4.3: looped waves index the rolled spawns by the wave definition and
// scale the rolled counts; the forecast still matches what spawns, and
// scouting windows carry over into the next loop.
TEST_CASE("M4.4 endless with spawn tables: rolled counts scale per loop and the forecast matches") {
  const ContentDB db = tableContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  REQUIRE(w.rolledFromTables);
  damageEnemyPlanet(w, 0, 1000.0f);
  damageEnemyPlanet(w, 1, 1000.0f);
  REQUIRE(w.phase == Phase::Won);
  REQUIRE(continueEndless(w));
  for (int k = 0; k < 5; ++k) {  // all of loop 1 and the first wave of loop 2
    CAPTURE(k);
    REQUIRE(w.phase == Phase::Intermission);
    const std::vector<WaveForecast> f = forecast(w, 2);
    REQUIRE(f.size() == 2);
    REQUIRE(f[0].exact);
    int promised = 0, rolled = 0;
    for (const ForecastEntry& e : f[0].entries) promised += e.count;
    for (const SpawnDef& sp : w.waveSpawns(w.waveIndex))
      rolled += loopSpawnCount(db.rules, sp.count, w.waveLoop);
    CHECK(promised == rolled);
    const uint32_t before = w.enemiesSpawned;
    REQUIRE(startWave(w));
    for (int t = 0; t < 30 * 300 && w.phase == Phase::Wave; ++t) {
      w.planetHp = 1.0e6f;
      sim.step();
    }
    CHECK(static_cast<int>(w.enemiesSpawned - before) == promised);
  }
  CHECK(w.waveLoop == 2);
}

TEST_CASE("M4.4 scouting carries over into the next wave-set loop") {
  const ContentDB db = tableContent();
  Sim sim(runConfig(db));
  World& w = sim.world();
  w.stardust = 100.0f;
  w.waveIndex = 3;  // the last wave, in the intermission: scouting reaches into loop 1
  REQUIRE(scoutEnemyPlanet(w, 0));
  CHECK(w.enemyPlanets[0].scoutedThrough == 4);
  auto shown = [&](size_t index, uint32_t ahead) {
    const WaveForecast f = forecastWave(w, index, false, true, false, ahead);
    for (const ForecastEntry& e : f.entries)
      if (e.source == 0) return e.count >= 0;
    return false;
  };
  CHECK(shown(3, 0));
  CHECK(shown(0, 1));   // loop 1, wave 1
  CHECK_FALSE(shown(1, 1));
  nextLoop(w);
  CHECK(w.enemyPlanets[0].scoutedThrough == 0);
  CHECK(shown(0, 0));
  CHECK_FALSE(shown(1, 0));
  CHECK(w.enemyPlanets[1].scoutedThrough == -1);
}
