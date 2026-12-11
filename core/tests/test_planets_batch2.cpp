// M4.6 planets batch 2 on tiny worlds: the Dreadnought launches Carriers that
// launch their own children (exact counts, release on death); the Shipyard's
// big launch replaces its budget every N waves, shows in the forecast with its
// count and drives the countdown; the Comet's orbit moves its lane only while
// a wave's spawn window runs, so the forecast bearing equals the spawn
// bearing; Siege shells home on it; the Bastion takes nothing while a moon
// stands and shells hit the nearest moon; replays reproduce the hash.
// Shipped content: m4_sector_b loads, every planet is in Siege range, and the
// older sets carry none of the new gimmicks.
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/mathx.h"
#include "sim/sim.h"
#include "systems/buildings.h"
#include "systems/combat.h"
#include "systems/enemies.h"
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

constexpr int kCarrier = 5;  // appended to tinyContent's enemies
constexpr int kDread = 6;
constexpr int kSiege = 3;  // appended to tinyContent's buildings
constexpr int kShipyard = 0, kBastion = 1, kComet = 2;  // enemy planet defs (and sector order)

// tinyContent plus a Carrier (2 reds every 3 s, 7 in all) and a Dreadnought
// (1 Carrier every 4 s, 3 in all), both slow enough to stay in the sky.
ContentDB launcherContent() {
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
  EnemyDef d = c;
  d.id = "dreadnought";
  d.hp = d.hpPerLayer = 300.0f;
  d.speed = 3.0f;
  d.size = 40.0f;
  d.launchInto = kCarrier;
  d.launchCount = 1;
  d.launchEvery = 4.0f;
  d.launchTotal = 3;
  db.enemies.push_back(d);
  for (size_t i = 0; i < db.enemies.size(); ++i) db.enemyIds[db.enemies[i].id] = static_cast<int>(i);
  return db;
}

// launcherContent plus a siege tower and three planets on lanes A (Shipyard:
// big launch of 1 Dreadnought + 2 Carriers every 2nd wave), B (Bastion: 3 moons
// of 50 HP at 250) and C (Comet at 280 deg, orbit 10 deg/s, 2000 out). Four
// waves of 5-unit red budgets per lane; spawn windows 2, 3, 4 and 5 s.
ContentDB batch2Content() {
  ContentDB db = launcherContent();
  BuildingDef s = db.buildings[0];
  s.id = "siege";
  s.aimMount = false;
  s.siege = true;
  s.arc = 5.0f * kDeg;
  s.range = 6000.0f;
  s.fireRate = 1.0f;
  s.projectile = {ProjectileKind::Shell, 1000.0f, 30.0f, DamageType::Explosive, 0.0f};
  db.buildings.push_back(s);
  db.buildingIds["siege"] = kSiege;
  db.planets[0].lanes.push_back({"C", 280.0f * kDeg});

  EnemyPlanetDef base;
  base.hp = 100.0f;
  base.dim = 0.9f;
  base.radius = 100.0f;
  base.spawnTable = {{kRed, 1.0f}};
  EnemyPlanetDef yard = base, bastion = base, comet = base;
  yard.id = "shipyard";
  yard.bigLaunchEvery = 2;
  yard.bigLaunch = {{kDread, 1}, {kCarrier, 2}};
  bastion.id = "bastion";
  bastion.shield = 20.0f;
  bastion.moonCount = 3;
  bastion.moonHp = 50.0f;
  bastion.moonOrbit = 250.0f;
  bastion.moonRadius = 30.0f;
  comet.id = "comet";
  comet.orbitSpeed = 10.0f * kDeg;
  db.enemyPlanets = {yard, bastion, comet};
  db.enemyPlanetIds = {{"shipyard", kShipyard}, {"bastion", kBastion}, {"comet", kComet}};

  WaveSetDef ws;
  ws.id = "batch2";
  ws.planet = 0;
  ws.sun = 0;
  for (int k = 1; k <= 4; ++k) {
    WaveDef wave;
    wave.wave = k;
    wave.spawnSeconds = static_cast<float>(k + 1);
    for (int p = 0; p < 3; ++p) wave.spawns.push_back(SpawnDef{p, kNoIndex, 5, p});
    ws.waves.push_back(wave);
  }
  ws.sector = {{kShipyard, 0, 3000.0f, 0.0f}, {kBastion, 1, 3500.0f, 0.0f}, {kComet, 2, 2000.0f, 0.0f}};
  db.waveSets.push_back(ws);
  db.waveSetIds["batch2"] = 0;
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

uint32_t firstOf(const World& w, int type) {
  for (uint32_t i = 0; i < w.enemies.count; ++i)
    if (w.enemies.type[i] == type) return i;
  return kInvalidIndex;
}

// Reds launched by Carriers so far, from the ChildrenLaunched events.
int redsLaunched(const World& w) {
  int n = 0;
  for (const Event& e : w.events.items)
    if (e.type == EventType::ChildrenLaunched && e.a == kCarrier) n += static_cast<int>(e.value);
  return n;
}

void stepSeconds(Sim& sim, float seconds) {
  const int ticks = static_cast<int>(seconds * static_cast<float>(kTickRate) + 0.5f);
  for (int t = 0; t < ticks; ++t) sim.step();
}

// Clears the sky until the wave in flight ends (the home planet cannot fall).
void finishWave(Sim& sim) {
  World& w = sim.world();
  for (int t = 0; t < 30 * 60 && w.phase == Phase::Wave; ++t) {
    w.enemies.clear();
    w.planetHp = w.planetHpMax;
    sim.step();
  }
  REQUIRE(w.phase != Phase::Wave);
}

float angleOf(float x, float y) { return wrapTau(std::atan2(y, x)); }

}  // namespace

// --- Dreadnought -----------------------------------------------------------------

TEST_CASE("M4.6 Dreadnought: launches Carriers that launch their own children, counts exact") {
  const ContentDB db = launcherContent();
  Sim sim(config(db, kNoIndex));
  World& w = sim.world();
  REQUIRE(spawnEnemy(w, kDread, 0) != kInvalidIndex);
  stepSeconds(sim, 3.9f);
  CHECK(countType(w, kCarrier) == 0);  // nothing before the first period
  stepSeconds(sim, 0.2f);
  CHECK(countType(w, kCarrier) == 1);  // at 4 s
  stepSeconds(sim, 4.0f);
  CHECK(countType(w, kCarrier) == 2);  // at 8 s
  CHECK(countType(w, kRed) == 2);      // the first Carrier's first launch (at 7 s)
  stepSeconds(sim, 4.0f);
  CHECK(countType(w, kCarrier) == 3);  // at 12 s: all three
  stepSeconds(sim, 20.0f);
  CHECK(countType(w, kCarrier) == 3);  // total reached
  CHECK(redsLaunched(w) == 21);        // 3 Carriers x 7, exactly (some have landed by now)
  const uint32_t d = firstOf(w, kDread);
  REQUIRE(d != kInvalidIndex);
  CHECK(childrenLeft(db.enemies[kDread], w.enemies.flags[d]) == 0);
}

TEST_CASE("M4.6 Dreadnought: killed, it releases the Carriers still aboard; they launch on") {
  const ContentDB db = launcherContent();
  Sim sim(config(db, kNoIndex));
  World& w = sim.world();
  REQUIRE(spawnEnemy(w, kDread, 1) != kInvalidIndex);
  stepSeconds(sim, 5.0f);
  REQUIRE(countType(w, kCarrier) == 1);
  const uint32_t d = firstOf(w, kDread);
  REQUIRE(d != kInvalidIndex);
  CHECK(damageEnemy(w, d, 1000.0f, DamageType::Kinetic));
  sim.step();
  CHECK(firstOf(w, kDread) == kInvalidIndex);
  CHECK(countType(w, kCarrier) == 3);  // 1 launched + 2 released
  for (uint32_t i = 0; i < w.enemies.count; ++i) CHECK(w.enemies.lane[i] == 1);
  stepSeconds(sim, 15.0f);
  CHECK(redsLaunched(w) == 21);  // every Carrier still launches all 7
  // Deterministic.
  Sim a(config(db, kNoIndex, 4)), b(config(db, kNoIndex, 4));
  for (Sim* s : {&a, &b}) {
    spawnEnemy(s->world(), kDread, 0);
    stepSeconds(*s, 14.0f);
  }
  CHECK(a.hash() == b.hash());
}

// --- Shipyard --------------------------------------------------------------------

TEST_CASE("M4.6 Shipyard: every 2nd wave its budget is one big launch, shown ahead with counts") {
  const ContentDB db = batch2Content();
  Sim sim(config(db, 0));
  World& w = sim.world();
  for (size_t wave = 0; wave < 4; ++wave) {
    CAPTURE(wave);
    int big = 0, budget = 0;
    for (const SpawnDef& sp : w.waveSpawns(wave)) {
      if (sp.lane != 0) continue;
      if (sp.bigLaunch) {
        ++big;
        CHECK((sp.enemy == kDread ? sp.count == 1 : (sp.enemy == kCarrier && sp.count == 2)));
      } else {
        budget += sp.count;
        CHECK(sp.enemy == kRed);
      }
    }
    CHECK(big == (wave % 2 == 1 ? 2 : 0));       // waves 2 and 4
    CHECK(budget == (wave % 2 == 1 ? 0 : 5));    // the rest are quiet budgets
  }
  // Countdown: from the start, wave 2 (one wave after the next) is the first.
  CHECK(wavesToBigLaunch(w, 0) == 1);
  CHECK(wavesToBigLaunch(w, 1) == -1);  // the Bastion has none
  // Wave 2 is beyond the exact range but within icon reach: its big launch
  // shows with its counts anyway (not rolled), the quiet budgets of others as icons.
  const std::vector<WaveForecast> f = forecast(w, 3);
  REQUIRE(f.size() == 3);
  CHECK_FALSE(f[1].exact);
  int shown = 0;
  for (const ForecastEntry& e : f[1].entries) {
    if (e.lane != 0) {
      CHECK(e.count == -1);
      CHECK_FALSE(e.bigLaunch);
      continue;
    }
    CHECK(e.bigLaunch);
    CHECK(e.source == 0);
    shown += e.count;
  }
  CHECK(shown == 3);
  for (const ForecastEntry& e : f[0].entries) CHECK_FALSE(e.bigLaunch);

  REQUIRE(startWave(w));
  CHECK(wavesToBigLaunch(w, 0) == 0);  // "next wave"
  CHECK_FALSE(bigLaunchLive(w, 0));
  finishWave(sim);
  REQUIRE(startWave(w));
  CHECK(bigLaunchLive(w, 0));
  CHECK(wavesToBigLaunch(w, 0) == 1);  // wave 4
  finishWave(sim);
  REQUIRE(startWave(w));
  finishWave(sim);
  CHECK(wavesToBigLaunch(w, 0) == 0);
  REQUIRE(startWave(w));
  finishWave(sim);
  // The set loops (the planets live): the cadence goes on in the next loop.
  CHECK(w.waveLoop == 1);
  CHECK(wavesToBigLaunch(w, 0) == 1);
  damageEnemyPlanet(w, 0, 1000.0f);
  CHECK(wavesToBigLaunch(w, 0) == -1);  // dead: no more launches
}

TEST_CASE("M4.6 the spawner sends exactly what the forecast showed (big launches, Comet lane)") {
  ContentDB db = batch2Content();
  db.enemies[kCarrier].launchTotal = 0;  // only spawn entries come out (children are tested above)
  db.enemies[kCarrier].traits = 0;
  db.enemies[kDread].launchTotal = 0;
  db.enemies[kDread].traits = 0;
  for (uint32_t seed : {1u, 2u, 3u}) {
    CAPTURE(seed);
    Sim sim(config(db, 0, seed));
    World& w = sim.world();
    for (int wave = 0; wave < 4; ++wave) {
      const std::vector<WaveForecast> f = forecast(w, 1);
      REQUIRE(f.size() == 1);
      std::map<std::pair<int, int>, int> shown;  // (lane, enemy) -> count
      for (const ForecastEntry& e : f[0].entries) shown[{e.lane, e.enemy}] += e.count;
      sim.push(cmd::startWave(sim.tick()));
      std::map<std::pair<int, int>, int> sent;
      for (int t = 0; t < 200 && (t == 0 || w.phase == Phase::Wave); ++t) {
        const uint32_t before = w.enemies.count;
        sim.step();
        for (uint32_t i = before; i < w.enemies.count; ++i) ++sent[{w.enemies.lane[i], w.enemies.type[i]}];
        w.planetHp = w.planetHpMax;
      }
      CHECK(sent == shown);
      finishWave(sim);
    }
  }
}

// --- Comet -----------------------------------------------------------------------

TEST_CASE("M4.6 Comet: orbits only while a spawn window runs; forecast bearing = spawn bearing") {
  const ContentDB db = batch2Content();
  Sim sim(config(db, 0));
  World& w = sim.world();
  const float start = 280.0f * kDeg, speed = 10.0f * kDeg;
  const EnemyPlanetState& comet = w.enemyPlanets[kComet];
  CHECK(angleOf(comet.x, comet.y) == doctest::Approx(start).epsilon(1e-4));
  CHECK(std::sqrt(comet.x * comet.x + comet.y * comet.y) == doctest::Approx(2000.0f));
  // From the start: wave k begins after the windows of the waves before it (2, 3, 4 s).
  const std::vector<WaveForecast> f = forecast(w, 3);
  REQUIRE(f.size() == 3);
  const float starts[3] = {0.0f, 2.0f, 5.0f};
  for (int k = 0; k < 3; ++k) {
    CAPTURE(k);
    bool seen = false;
    for (const ForecastEntry& e : f[k].entries) {
      if (e.lane != 2) {
        CHECK(e.laneSweep == 0.0f);  // fixed lanes do not turn
        continue;
      }
      seen = true;
      CHECK(e.laneBearing == doctest::Approx(wrapTau(start + speed * starts[k])).epsilon(1e-4));
      CHECK(e.laneSweep == doctest::Approx(speed * static_cast<float>(k + 2)));
    }
    CHECK(seen);
  }
  for (int wave = 0; wave < 3; ++wave) {
    CAPTURE(wave);
    const float forecastBearing = [&] {
      for (const ForecastEntry& e : forecast(w, 1)[0].entries)
        if (e.lane == 2) return e.laneBearing;
      return -1.0f;
    }();
    // Between waves the Comet rests where the next wave starts.
    CHECK(angleOf(comet.x, comet.y) == doctest::Approx(forecastBearing).epsilon(1e-4));
    sim.push(cmd::startWave(sim.tick()));
    std::vector<float> bearings;  // of the Comet's units as they appear
    for (int t = 0; (t < 30 * 6 && w.phase == Phase::Wave) || t == 0; ++t) {
      const uint32_t before = w.enemies.count;
      sim.step();
      for (uint32_t i = before; i < w.enemies.count; ++i)
        if (w.enemies.lane[i] == 2) bearings.push_back(angleOf(w.enemies.posX[i], w.enemies.posY[i]));
      w.planetHp = w.planetHpMax;
    }
    REQUIRE(bearings.size() == 5);
    CHECK(bearings[0] == doctest::Approx(forecastBearing).epsilon(1e-4));  // the first unit, at t = 0
    for (size_t k = 1; k < bearings.size(); ++k) CHECK(wrapPi(bearings[k] - bearings[k - 1]) > 0.0f);  // it turns
    // After its window it rests: the next wave starts exactly where the forecast says.
    finishWave(sim);
  }
  // Deterministic and replayable.
  Sim a(config(db, 0, 7)), b(config(db, 0, 7));
  for (Sim* s : {&a, &b}) {
    s->push(cmd::startWave(s->tick()));
    stepSeconds(*s, 3.0f);
  }
  CHECK(a.hash() == b.hash());
  CHECK(a.world().enemyPlanets[kComet].x == b.world().enemyPlanets[kComet].x);
  CHECK(replayHash(config(db, 0, 7), a.world().commandLog, a.tick()) == a.hash());
}

TEST_CASE("M4.6 Comet: its shadow moves with it and Siege shells home on it") {
  const ContentDB db = batch2Content();
  Sim sim(config(db, 0));
  World& w = sim.world();
  REQUIRE(startWave(w));
  const float x0 = w.enemyPlanets[kComet].x, y0 = w.enemyPlanets[kComet].y;
  // A shell from home aimed where it is now; the Comet moves on while it flies.
  SiegeShell& shell = w.siegeShells[0];
  shell = SiegeShell();
  const float len = std::sqrt(x0 * x0 + y0 * y0);
  shell.vx = x0 / len * 400.0f;
  shell.vy = y0 / len * 400.0f;
  shell.damage = 25.0f;
  shell.planet = kComet;
  shell.active = true;
  w.siegeShellsFired = 1;
  for (int t = 0; t < 30 * 8 && shell.active; ++t) {
    w.planetHp = w.planetHpMax;
    sim.step();
  }
  CHECK_FALSE(shell.active);
  CHECK(w.enemyPlanets[kComet].hp == doctest::Approx(75.0f));  // a hit, not a miss
  CHECK(std::fabs(w.enemyPlanets[kComet].x - x0) > 50.0f);   // it had moved on
}

// --- Bastion ---------------------------------------------------------------------

TEST_CASE("M4.6 Bastion: no damage while a moon stands; hits go to the nearest moon; then it is open") {
  const ContentDB db = batch2Content();
  Sim sim(config(db, 0));
  World& w = sim.world();
  const EnemyPlanetState& b = w.enemyPlanets[kBastion];
  CHECK(livingMoons(w, kBastion) == 3);
  CHECK(livingMoons(w, kShipyard) == 0);
  float mx = 0.0f, my = 0.0f;
  REQUIRE(moonPosition(w, kBastion, 0, mx, my));
  CHECK(std::sqrt(mx * mx + my * my) == doctest::Approx(3500.0f - 250.0f));  // moon 0 faces home
  CHECK(planetHitRadius(w, kBastion) == doctest::Approx(250.0f));
  // From home: moon 0 takes it, the planet (shield and HP) nothing.
  CHECK(damageEnemyPlanet(w, kBastion, 30.0f) == doctest::Approx(30.0f));
  CHECK(b.moonHp[0] == doctest::Approx(20.0f));
  CHECK(b.shield == 20.0f);
  CHECK(b.hp == 100.0f);
  CHECK(damageEnemyPlanet(w, kBastion, 500.0f) == doctest::Approx(20.0f));  // overkill stops at the moon
  CHECK(livingMoons(w, kBastion) == 2);
  int fallen = 0;
  for (const Event& e : w.events.items) fallen += e.type == EventType::EnemyMoonDestroyed ? 1 : 0;
  CHECK(fallen == 1);
  // From beside moon 2: moon 2 takes it.
  REQUIRE(moonPosition(w, kBastion, 2, mx, my));
  damageEnemyPlanet(w, kBastion, 10.0f, mx, my);
  CHECK(b.moonHp[2] == doctest::Approx(40.0f));
  CHECK(b.moonHp[1] == doctest::Approx(50.0f));
  damageEnemyPlanet(w, kBastion, 50.0f);
  damageEnemyPlanet(w, kBastion, 50.0f);
  CHECK(livingMoons(w, kBastion) == 0);
  CHECK(b.hp == 100.0f);
  CHECK(planetHitRadius(w, kBastion) == doctest::Approx(100.0f));
  // Moons down: shield, then HP, as any planet.
  CHECK(damageEnemyPlanet(w, kBastion, 30.0f) == doctest::Approx(30.0f));
  CHECK(b.shield == 0.0f);
  CHECK(b.hp == doctest::Approx(90.0f));
}

TEST_CASE("M4.6 Bastion: a Siege Cannon's shells land on the facing moon first") {
  const ContentDB db = batch2Content();
  Sim sim(config(db, 0));
  World& w = sim.world();
  // Slot 17 sits at 170 deg, under lane B's Bastion.
  REQUIRE(placeBuilding(w, 17, kSiege, 0.0f));
  REQUIRE(startWave(w));
  const EnemyPlanetState& b = w.enemyPlanets[kBastion];
  for (int t = 0; t < 30 * 8 && b.moonHp[0] == 50.0f; ++t) {
    w.planetHp = w.planetHpMax;
    sim.step();
  }
  CHECK(b.moonHp[0] == doctest::Approx(20.0f));  // the first shell (30) on the facing moon
  CHECK(b.moonHp[1] == 50.0f);
  CHECK(b.moonHp[2] == 50.0f);
  // The planet itself takes nothing until every moon is down.
  for (int t = 0; t < 30 * 60 && livingMoons(w, kBastion) > 0; ++t) {
    w.planetHp = w.planetHpMax;
    sim.step();
    CHECK(b.hp == 100.0f);
    CHECK(b.shield == 20.0f);
    if (w.phase != Phase::Wave) REQUIRE(startWave(w));
  }
  CHECK(livingMoons(w, kBastion) == 0);
  for (int t = 0; t < 30 * 10 && b.shield > 0.0f; ++t) {
    w.planetHp = w.planetHpMax;
    sim.step();
    if (w.phase == Phase::Intermission) REQUIRE(startWave(w));
  }
  CHECK(b.shield < 20.0f);  // then shells reach it
}

TEST_CASE("M4.6 replay: big launches, the Comet orbit and moon hits reproduce the hash") {
  const ContentDB db = batch2Content();
  const SimConfig cfg = config(db, 0, 5);
  Sim sim(cfg);
  World& w = sim.world();
  sim.push(cmd::debugDamageEnemyPlanet(sim.tick(), kBastion, 70.0f));
  sim.push(cmd::startWave(sim.tick()));
  for (int t = 0; t < 2400; ++t) {
    sim.step();
    if (w.phase == Phase::Intermission) sim.push(cmd::startWave(sim.tick()));
  }
  CHECK(w.waveIndex == 1);  // wave 2: its big launch is in the sky
  CHECK(countType(w, kDread) == 1);
  CHECK(livingMoons(w, kBastion) == 2);
  CHECK(replayHash(cfg, w.commandLog, 2400) == sim.hash());
  // A different moon hit changes the hash.
  Sim other(cfg);
  other.push(cmd::debugDamageEnemyPlanet(other.tick(), kBastion, 60.0f));
  other.step();
  Sim same(cfg);
  same.push(cmd::debugDamageEnemyPlanet(same.tick(), kBastion, 70.0f));
  same.step();
  CHECK(other.hash() != same.hash());
}

// --- Shipped content ---------------------------------------------------------------

TEST_CASE("M4.6 m4_sector_b: three planets in Siege range, bosses, a moving lane, a big launch") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  const int set = db.wave_set_index("m4_sector_b");
  REQUIRE(set != kNoIndex);
  float siegeRange = 0.0f;
  for (const BuildingDef& b : db.buildings)
    if (b.siege) siegeRange = b.range;
  REQUIRE(siegeRange > 0.0f);
  for (uint32_t seed : {1u, 2u, 3u}) {
    CAPTURE(seed);
    SimConfig cfg;
    cfg.seed = seed;
    cfg.content = &db;
    cfg.waveSet = set;
    Sim sim(cfg);
    World& w = sim.world();
    REQUIRE(w.planet != nullptr);
    CHECK(w.planet->lanes.size() == 3);
    REQUIRE(w.enemyPlanetCount == 3);
    std::map<int, int> bosses;
    int big = 0;
    for (size_t wave = 0; wave < w.waveCount(); ++wave) {
      for (const SpawnDef& sp : w.waveSpawns(wave)) {
        if (db.enemies[static_cast<size_t>(sp.enemy)].boss) ++bosses[lanePlanet(w, sp.lane)];
        big += sp.bigLaunch ? 1 : 0;
      }
    }
    CHECK(bosses.size() == 3);
    CHECK(big > 0);
    bool moving = false, moons = false;
    for (uint32_t i = 0; i < w.enemyPlanetCount; ++i) {
      const EnemyPlanetState& p = w.enemyPlanets[i];
      const EnemyPlanetDef& def = db.enemyPlanets[static_cast<size_t>(p.def)];
      // Reachable from the surface (a Comet keeps its distance as it circles).
      CHECK(std::sqrt(p.x * p.x + p.y * p.y) + w.planet->radius < siegeRange);
      moving = moving || laneMoves(w, p.lane);
      moons = moons || def.moonCount > 0;
    }
    CHECK(moving);
    CHECK(moons);
  }
}

TEST_CASE("M4.6 older wave sets carry none of the batch 2 gimmicks") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  for (size_t s = 0; s < db.waveSets.size(); ++s) {
    const WaveSetDef& ws = db.waveSets[s];
    if (ws.id == "m4_sector_b") continue;
    CAPTURE(ws.id);
    for (const SectorPlanetDef& sp : ws.sector) {
      const EnemyPlanetDef& def = db.enemyPlanets[static_cast<size_t>(sp.planet)];
      CHECK(def.bigLaunch.empty());
      CHECK(def.orbitSpeed == 0.0f);
      CHECK(def.moonCount == 0);
    }
    SimConfig cfg;
    cfg.seed = 2;
    cfg.content = &db;
    cfg.waveSet = static_cast<int>(s);
    Sim sim(cfg);
    const World& w = sim.world();
    for (size_t wave = 0; wave < w.waveCount(); ++wave)
      for (const SpawnDef& sp : w.waveSpawns(wave)) CHECK_FALSE(sp.bigLaunch);
    for (size_t l = 0; l < w.planet->lanes.size(); ++l) {
      CHECK_FALSE(laneMoves(w, static_cast<int>(l)));
      CHECK(laneBearing(w, static_cast<int>(l)) == w.planet->lanes[l].bearing);
    }
  }
}
