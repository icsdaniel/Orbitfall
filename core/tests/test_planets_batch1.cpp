// M4.5 planets batch 1 on tiny worlds: the Carrier launches exactly `count`
// children every `every` seconds and releases the rest when killed (none when
// it lands); a wave's boss entry sends the lane planet's boss once; each
// planet gimmick (Hive spawn curve, Forge shell, Veil hidden lane, Garden
// regrow and its pause); the forecast still equals the spawns with every
// gimmick on; replays reproduce the hash. Shipped content: m4_sector4 loads
// and its bosses spawn as authored.
#include <map>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/combat.h"
#include "systems/enemies.h"
#include "systems/sectors.h"
#include "systems/waves.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

namespace {

constexpr int kCarrier = 5;  // appended to tinyContent's enemies
constexpr int kBoss = 6;

// tinyContent plus a Carrier (launches 2 reds every 3 s, 7 in all; slow, so
// it stays in the sky) and a boss that launches like it.
ContentDB carrierContent() {
  ContentDB db = tinyContent();
  EnemyDef c = db.enemies[kRed];
  c.id = "carrier";
  c.shape = Shape::Hexagon;
  c.hp = c.hpPerLayer = 100.0f;
  c.speed = 5.0f;
  c.size = 26.0f;
  c.flatLandDamage = true;
  c.landDamage = 6.0f;
  c.shadowCaster = true;
  c.hpBar = true;
  c.launchInto = kRed;
  c.launchCount = 2;
  c.launchEvery = 3.0f;
  c.launchTotal = 7;
  c.traits = kTraitCarrier;
  db.enemies.push_back(c);
  EnemyDef b = c;
  b.id = "boss";
  b.shape = Shape::Star;
  b.boss = true;
  b.name = "Big One";
  b.hp = b.hpPerLayer = 300.0f;
  db.enemies.push_back(b);
  for (size_t i = 0; i < db.enemies.size(); ++i) db.enemyIds[db.enemies[i].id] = static_cast<int>(i);
  return db;
}

// carrierContent plus four enemy planets, one per gimmick, each on its own
// lane (the tiny planet gets lanes C and D), all sending reds from their
// tables: 0 hive (spawn curve) on A, 1 forge (shell) on B, 2 veil on C,
// 3 garden (regrow) on D. Three waves of 10-unit budgets per planet; wave 2
// also sends the Hive's boss.
ContentDB gimmickContent() {
  ContentDB db = carrierContent();
  db.planets[0].lanes.push_back({"C", 260.0f * kDeg});
  db.planets[0].lanes.push_back({"D", 330.0f * kDeg});
  EnemyPlanetDef base;
  base.hp = 100.0f;
  base.dim = 0.9f;
  base.radius = 100.0f;
  base.spawnTable = {{kRed, 1.0f}};
  EnemyPlanetDef hive = base, forge = base, veil = base, garden = base;
  hive.id = "hive";
  hive.spawnCurve = {{0.0f, 2.0f}, {0.5f, 1.5f}, {1.0f, 1.0f}};
  hive.boss = kBoss;
  forge.id = "forge";
  forge.shield = 40.0f;
  forge.shellAbove = 0.5f;
  forge.shellMult = 0.5f;
  veil.id = "veil";
  veil.veiled = true;
  veil.spawnTable = {{kRed, 1.0f}, {kDart, 1.0f}};
  garden.id = "garden";
  garden.regrowPerSec = 10.0f;
  garden.regrowPause = 2.0f;
  db.enemyPlanets = {hive, forge, veil, garden};
  db.enemyPlanetIds = {{"hive", 0}, {"forge", 1}, {"veil", 2}, {"garden", 3}};
  db.rules.scoutCost = 10.0f;
  db.rules.scoutWaves = 3;

  WaveSetDef ws;
  ws.id = "gimmicks";
  ws.planet = 0;
  ws.sun = 0;
  for (int k = 1; k <= 3; ++k) {
    WaveDef wave;
    wave.wave = k;
    wave.spawnSeconds = 2.0f;
    for (int p = 0; p < 4; ++p) wave.spawns.push_back(SpawnDef{p, kNoIndex, 10, p});
    if (k == 2) wave.spawns.push_back(SpawnDef{0, kBoss, 1, kNoIndex});  // {"lane": "A", "boss": true}
    ws.waves.push_back(wave);
  }
  ws.sector = {{0, 0, 3000.0f, 0.0f}, {1, 1, 3200.0f, 0.0f}, {2, 2, 3400.0f, 0.0f}, {3, 3, 3600.0f, 0.0f}};
  db.waveSets.push_back(ws);
  db.waveSetIds["gimmicks"] = 0;
  return db;
}

SimConfig config(const ContentDB& db, int waveSet, uint32_t seed = 1) {
  SimConfig cfg;
  cfg.seed = seed;
  cfg.content = &db;
  cfg.waveSet = waveSet;
  cfg.enemyCapacity = 1024;
  cfg.projectileCapacity = 256;
  return cfg;
}

uint32_t countType(const World& w, int type) {
  uint32_t n = 0;
  for (uint32_t i = 0; i < w.enemies.count; ++i)
    n += (w.enemies.type[i] == type && !(w.enemies.flags[i] & kEnemyDead)) ? 1u : 0u;
  return n;
}

// Children launched (or released) according to the events emitted so far.
int launchedByEvents(const World& w, int* releases = nullptr) {
  int n = 0;
  for (const Event& e : w.events.items) {
    if (e.type != EventType::ChildrenLaunched) continue;
    n += static_cast<int>(e.value);
    if (releases != nullptr && e.b == 1) *releases += static_cast<int>(e.value);
  }
  return n;
}

void stepSeconds(Sim& sim, float seconds) {
  const int ticks = static_cast<int>(seconds * static_cast<float>(kTickRate) + 0.5f);
  for (int t = 0; t < ticks; ++t) sim.step();
}

uint32_t carrierIndex(const World& w) {
  for (uint32_t i = 0; i < w.enemies.count; ++i)
    if (w.enemies.type[i] == kCarrier) return i;
  return kInvalidIndex;
}

}  // namespace

// --- Carrier ------------------------------------------------------------------

TEST_CASE("M4.5 Carrier: launches exactly `count` children every `every` seconds, up to `total`") {
  const ContentDB db = carrierContent();
  Sim sim(config(db, kNoIndex));
  World& w = sim.world();
  REQUIRE(spawnEnemy(w, kCarrier, 0) != kInvalidIndex);
  stepSeconds(sim, 2.9f);
  CHECK(countType(w, kRed) == 0);  // nothing before the first period
  stepSeconds(sim, 0.2f);
  CHECK(countType(w, kRed) == 2);  // at 3 s
  stepSeconds(sim, 3.0f);
  CHECK(countType(w, kRed) == 4);  // at 6 s
  stepSeconds(sim, 3.0f);
  CHECK(countType(w, kRed) == 6);  // at 9 s
  stepSeconds(sim, 3.0f);
  CHECK(countType(w, kRed) == 7);  // at 12 s only the last one is left: total 7
  stepSeconds(sim, 9.0f);
  CHECK(countType(w, kRed) == 7);  // and nothing more after that
  CHECK(launchedByEvents(w) == 7);
  const uint32_t c = carrierIndex(w);
  REQUIRE(c != kInvalidIndex);
  CHECK(childrenLeft(db.enemies[kCarrier], w.enemies.flags[c]) == 0);
  // Killed with nothing aboard: no release.
  CHECK(damageEnemy(w, c, 1000.0f, DamageType::Kinetic));
  sim.step();
  CHECK(countType(w, kRed) == 7);
  CHECK(launchedByEvents(w) == 7);
}

TEST_CASE("M4.5 Carrier: killed, it releases exactly the children it still holds") {
  const ContentDB db = carrierContent();
  for (float killAt : {1.0f, 4.0f, 7.0f}) {
    CAPTURE(killAt);
    Sim sim(config(db, kNoIndex));
    World& w = sim.world();
    REQUIRE(spawnEnemy(w, kCarrier, 1) != kInvalidIndex);
    stepSeconds(sim, killAt);
    const int launched = static_cast<int>(countType(w, kRed));
    CHECK(launched == 2 * static_cast<int>(killAt / 3.0f));
    const uint32_t c = carrierIndex(w);
    REQUIRE(c != kInvalidIndex);
    CHECK(damageEnemy(w, c, 1000.0f, DamageType::Kinetic));
    sim.step();
    int releases = 0;
    CHECK(countType(w, kRed) == 7);  // launched + released = total, exactly
    CHECK(launchedByEvents(w, &releases) == 7);
    CHECK(releases == 7 - launched);
    CHECK(carrierIndex(w) == kInvalidIndex);
    // Children come out on its lane, around where it died.
    for (uint32_t i = 0; i < w.enemies.count; ++i) CHECK(w.enemies.lane[i] == 1);
  }
}

TEST_CASE("M4.5 Carrier: landing releases nothing; it is deterministic") {
  ContentDB db = carrierContent();
  db.enemies[kCarrier].speed = 200.0f;  // reaches the planet (800 away) in 4 s
  Sim sim(config(db, kNoIndex));
  World& w = sim.world();
  REQUIRE(spawnEnemy(w, kCarrier, 0) != kInvalidIndex);
  stepSeconds(sim, 5.0f);
  CHECK(carrierIndex(w) == kInvalidIndex);
  CHECK(countType(w, kRed) == 2);  // the one launch at 3 s, nothing on landing
  CHECK(w.planetHp == doctest::Approx(db.planets[0].hp - 6.0f));

  Sim a(config(db, kNoIndex, 9)), b(config(db, kNoIndex, 9));
  for (Sim* s : {&a, &b}) {
    spawnEnemy(s->world(), kCarrier, 0);
    spawnEnemy(s->world(), kBoss, 1);
    stepSeconds(*s, 6.0f);
  }
  CHECK(a.hash() == b.hash());
}

// --- Boss and gimmicks ----------------------------------------------------------

TEST_CASE("M4.5 boss: the wave's boss entry sends the planet's boss once, marked in the forecast") {
  const ContentDB db = gimmickContent();
  Sim sim(config(db, 0));
  World& w = sim.world();
  // Wave 2 (index 1) carries the boss: the forecast of wave 2 seen from wave 1's intermission.
  const WaveForecast f2 = forecastWave(w, 1, true, true, false);
  int bosses = 0;
  for (const ForecastEntry& e : f2.entries) {
    if (!e.boss) continue;
    ++bosses;
    CHECK(e.enemy == kBoss);
    CHECK(e.count == 1);
    CHECK(e.source == 0);
  }
  CHECK(bosses == 1);
  for (int wave = 0; wave < 2; ++wave) {
    sim.push(cmd::startWave(sim.tick()));
    int seen = 0;
    for (int t = 0; t < 90; ++t) {
      const uint32_t before = w.enemies.count;
      sim.step();
      for (uint32_t i = before; i < w.enemies.count; ++i) seen += w.enemies.type[i] == kBoss ? 1 : 0;
    }
    CHECK(seen == (wave == 1 ? 1 : 0));
    for (int t = 0; t < 400 && w.phase == Phase::Wave; ++t) {
      w.enemies.clear();
      sim.step();
    }
  }
}

TEST_CASE("M4.5 Hive: its budgets grow along the spawn curve as it is damaged; fixed while the wave plays") {
  const ContentDB db = gimmickContent();
  Sim sim(config(db, 0));
  World& w = sim.world();
  CHECK(planetSpawnMult(w, 0) == doctest::Approx(1.0f));
  damageEnemyPlanet(w, 0, 50.0f);  // HP 50%: x1.5
  CHECK(planetSpawnMult(w, 0) == doctest::Approx(1.5f));
  damageEnemyPlanet(w, 0, 25.0f);  // 25%: halfway from 1.5 to 2
  CHECK(planetSpawnMult(w, 0) == doctest::Approx(1.75f));
  // The forecast shows the grown count as soon as it is known.
  const std::vector<WaveForecast> f = forecast(w, 1);
  REQUIRE(f.size() == 1);
  int hiveShown = 0;
  for (const ForecastEntry& e : f[0].entries) hiveShown += e.source == 0 ? e.count : 0;
  CHECK(hiveShown == 18);  // 10 x 1.75 rounded
  sim.push(cmd::startWave(sim.tick()));
  sim.step();
  CHECK(w.enemyPlanets[0].spawnMult == doctest::Approx(1.75f));
  damageEnemyPlanet(w, 0, 20.0f);  // mid-wave: this wave's counts stay as they started
  stepSeconds(sim, 3.0f);
  CHECK(w.spawned[0] == 18);  // the Hive's budget entry (its table is all reds)
  // A planet without a curve keeps x1 whatever its HP.
  damageEnemyPlanet(w, 3, 60.0f);
  CHECK(planetSpawnMult(w, 3) == doctest::Approx(1.0f));
}

TEST_CASE("M4.5 Forge: the shell halves every hit while HP is above half, then drops") {
  const ContentDB db = gimmickContent();
  Sim sim(config(db, 0));
  World& w = sim.world();
  CHECK(planetShelled(w, 1));
  CHECK(damageEnemyPlanet(w, 1, 20.0f) == doctest::Approx(10.0f));  // shield 40 -> 30
  CHECK(w.enemyPlanets[1].shield == doctest::Approx(30.0f));
  CHECK(damageEnemyPlanet(w, 1, 100.0f) == doctest::Approx(50.0f));  // 30 shield + 20 HP
  CHECK(w.enemyPlanets[1].hp == doctest::Approx(80.0f));
  CHECK(damageEnemyPlanet(w, 1, 60.0f) == doctest::Approx(30.0f));  // HP 80 -> 50: still shelled at the hit
  CHECK(w.enemyPlanets[1].hp == doctest::Approx(50.0f));
  CHECK_FALSE(planetShelled(w, 1));  // at half: the shell is down
  CHECK(damageEnemyPlanet(w, 1, 20.0f) == doctest::Approx(20.0f));
  CHECK(w.enemyPlanets[1].hp == doctest::Approx(30.0f));
  // Planets without a shell take every hit in full.
  CHECK_FALSE(planetShelled(w, 0));
  CHECK(damageEnemyPlanet(w, 0, 20.0f) == doctest::Approx(20.0f));
}

TEST_CASE("M4.5 Veil: its lane is one hidden '?' entry until scouted, then shows counts") {
  const ContentDB db = gimmickContent();
  Sim sim(config(db, 0));
  World& w = sim.world();
  w.stardust = 100.0f;
  for (const WaveForecast& f : forecast(w, 3)) {
    int hidden = 0;
    for (const ForecastEntry& e : f.entries) {
      if (e.source != 2) continue;
      ++hidden;
      CHECK(e.hidden);
      CHECK(e.enemy == kNoIndex);
      CHECK(e.count == -1);
      CHECK(e.lane == 2);
    }
    CHECK(hidden == 1);  // reds and darts collapse into one entry
  }
  CHECK(planetVeiled(w, 2, 0));
  REQUIRE(scoutEnemyPlanet(w, 2));
  for (const WaveForecast& f : forecast(w, 3)) {
    int units = 0;
    for (const ForecastEntry& e : f.entries) {
      if (e.source != 2) continue;
      CHECK_FALSE(e.hidden);
      CHECK(e.enemy >= 0);
      CHECK(e.count > 0);
      units += e.count;
    }
    CHECK(units == 10);
  }
  CHECK_FALSE(planetVeiled(w, 2, 0));
  CHECK(planetVeiled(w, 2, 3));  // beyond the scouted window it is hidden again
}

TEST_CASE("M4.5 Garden: regrows its HP while a wave runs, paused after each hit") {
  const ContentDB db = gimmickContent();
  Sim sim(config(db, 0));
  World& w = sim.world();
  damageEnemyPlanet(w, 3, 50.0f);
  stepSeconds(sim, 5.0f);  // intermission: no wave clock, no regrow
  CHECK(w.enemyPlanets[3].hp == doctest::Approx(50.0f));
  sim.push(cmd::startWave(sim.tick()));
  sim.step();
  damageEnemyPlanet(w, 3, 1.0f);  // HP 49, calm 0
  stepSeconds(sim, 1.5f);
  CHECK(w.enemyPlanets[3].hp == doctest::Approx(49.0f));  // still paused
  CHECK_FALSE(planetRegrowing(w, 3));
  stepSeconds(sim, 1.5f);  // calm 3 s: regrowing for about 1 s at 10/s
  CHECK(planetRegrowing(w, 3));
  CHECK(w.enemyPlanets[3].hp == doctest::Approx(59.0f).epsilon(0.03));
  damageEnemyPlanet(w, 3, 1.0f);  // a hit pauses it again
  const float after = w.enemyPlanets[3].hp;
  stepSeconds(sim, 1.0f);
  CHECK(w.enemyPlanets[3].hp == doctest::Approx(after));
  stepSeconds(sim, 10.0f);  // never above full HP
  CHECK(w.enemyPlanets[3].hp == doctest::Approx(100.0f));
  CHECK_FALSE(planetRegrowing(w, 3));
  // The other planets never regrow.
  damageEnemyPlanet(w, 0, 10.0f);
  stepSeconds(sim, 5.0f);
  CHECK(w.enemyPlanets[0].hp == doctest::Approx(90.0f));
}

TEST_CASE("M4.5 the spawner sends exactly what the forecast showed, every gimmick on") {
  ContentDB db = gimmickContent();
  db.enemies[kBoss].launchTotal = 0;  // only spawn entries come out (children are tested above)
  db.enemies[kBoss].traits = 0;
  for (uint32_t seed : {1u, 2u, 3u}) {
    CAPTURE(seed);
    Sim sim(config(db, 0, seed));
    World& w = sim.world();
    w.stardust = 100.0f;
    REQUIRE(scoutEnemyPlanet(w, 2));  // the Veil's lane shows once scouted
    for (int wave = 0; wave < 3; ++wave) {
      // Hurt the Hive (curve) and the Garden (regrow pauses) between waves.
      damageEnemyPlanet(w, 0, 15.0f);
      damageEnemyPlanet(w, 3, 15.0f);
      const std::vector<WaveForecast> f = forecast(w, 1);
      REQUIRE(f.size() == 1);
      std::map<std::pair<int, int>, int> shown;  // (lane, enemy) -> count
      for (const ForecastEntry& e : f[0].entries) {
        CHECK_FALSE(e.hidden);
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
      for (int t = 0; t < 400 && w.phase == Phase::Wave; ++t) {
        w.enemies.clear();
        sim.step();
      }
      REQUIRE(w.phase != Phase::Wave);
    }
  }
}

TEST_CASE("M4.5 replay: Hive multipliers, Garden regrow and calm timers reproduce the hash") {
  const ContentDB db = gimmickContent();
  const SimConfig cfg = config(db, 0, 5);
  Sim sim(cfg);
  World& w = sim.world();
  sim.push(cmd::debugDamageEnemyPlanet(sim.tick(), 0, 60.0f));
  sim.push(cmd::debugDamageEnemyPlanet(sim.tick(), 3, 30.0f));
  sim.push(cmd::startWave(sim.tick()));
  for (int t = 0; t < 200; ++t) sim.step();
  CHECK(w.phase == Phase::Wave);
  CHECK(w.enemyPlanets[0].spawnMult > 1.0f);
  CHECK(replayHash(cfg, w.commandLog, 200) == sim.hash());
}

// --- Shipped content ---------------------------------------------------------------

TEST_CASE("M4.5 m4_sector4: four planets, one boss each, spawned as authored") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  const int set = db.wave_set_index("m4_sector4");
  REQUIRE(set != kNoIndex);
  SimConfig cfg;
  cfg.seed = 3;
  cfg.content = &db;
  cfg.waveSet = set;
  Sim sim(cfg);
  World& w = sim.world();
  REQUIRE(w.planet != nullptr);
  CHECK(w.planet->lanes.size() == 4);
  CHECK(w.enemyPlanetCount == 4);
  std::map<int, int> bossesByPlanet;  // enemy planet index -> boss entries over the set
  for (size_t wave = 0; wave < w.waveCount(); ++wave) {
    for (const SpawnDef& sp : w.waveSpawns(wave)) {
      if (!db.enemies[static_cast<size_t>(sp.enemy)].boss) continue;
      const int owner = lanePlanet(w, sp.lane);
      CHECK(db.enemyPlanets[static_cast<size_t>(w.enemyPlanets[owner].def)].boss == sp.enemy);
      CHECK(sp.count == 1);
      ++bossesByPlanet[owner];
    }
  }
  CHECK(bossesByPlanet.size() == 4);
  for (const auto& kv : bossesByPlanet) CHECK(kv.second == 1);
  // The Veil's lane is hidden in the forecast until scouted.
  const int veil = lanePlanet(w, w.planet->lane_index("C"));
  REQUIRE(veil != kNoIndex);
  for (const WaveForecast& f : forecast(w, 3))
    for (const ForecastEntry& e : f.entries)
      if (e.source == veil) CHECK(e.hidden);
}
