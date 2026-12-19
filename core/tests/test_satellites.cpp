// M6.1 space layer on tiny worlds: orbit slots turn with the planet, place /
// sell pay and refund like buildings, and every satellite kind works at full
// strength in the sun beam and at darkMult out of it (chase the light).
#include <cmath>

#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/enemies.h"
#include "systems/satellites.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

namespace {

struct Ids {
  int laser = -1, field = -1, sail = -1, dummy = -1;
};

Ids addSatellites(ContentDB& db) {
  db.planets[0].orbitSlots = 4;
  db.planets[0].orbitAltitude = 55.0f;
  Ids ids;
  SatelliteDef laser;
  laser.id = "laser";
  laser.kind = SatelliteKind::Laser;
  laser.cost = 100.0f;
  laser.range = 200.0f;
  laser.damage = 2.0f;
  laser.fireRate = 2.0f;
  laser.darkMult = 0.5f;
  SatelliteDef field;
  field.id = "field";
  field.kind = SatelliteKind::Field;
  field.cost = 80.0f;
  field.range = 120.0f;
  field.slow = 0.4f;
  field.darkMult = 0.5f;
  SatelliteDef sail;
  sail.id = "sail";
  sail.kind = SatelliteKind::Sail;
  sail.cost = 110.0f;
  sail.income = 5.0f;
  sail.darkMult = 0.0f;
  for (const SatelliteDef& s : {laser, field, sail}) {
    db.satelliteIds[s.id] = static_cast<int>(db.satellites.size());
    db.satellites.push_back(s);
  }
  ids.laser = 0;
  ids.field = 1;
  ids.sail = 2;
  EnemyDef dummy = db.enemies[0];
  dummy.id = "dummy";
  dummy.speed = 0.0f;
  dummy.hpPerLayer = 1.0e6f;
  dummy.hp = 1.0e6f;
  ids.dummy = static_cast<int>(db.enemies.size());
  db.enemyIds[dummy.id] = ids.dummy;
  db.enemies.push_back(dummy);
  return ids;
}

// Turns the planet so orbit slot 0 sits on the sun line (lit) or opposite it (dark).
void faceSlot0(World& w, bool towardSun) {
  const float want = w.sunBearing + (towardSun ? 0.0f : kPi);
  float r = want - w.orbitAngle(0);
  while (r < 0.0f) r += 2.0f * kPi;
  while (r >= 2.0f * kPi) r -= 2.0f * kPi;
  w.planetRotation = r;
  w.planetAngVel = 0.0f;
}

void place(Sim& sim, int slot, int satellite) {
  sim.world().stardust = 1000.0f;
  sim.push(cmd::placeSatellite(sim.world().tick, slot, satellite));
  sim.step();
}

uint32_t countEvents(const World& w, EventType type) {
  uint32_t n = 0;
  for (const Event& e : w.events.items) n += e.type == type ? 1u : 0u;
  return n;
}

}  // namespace

TEST_CASE("M6.1 orbit slots: placed from the planet def and turning with it") {
  ContentDB db = tinyContent();
  addSatellites(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  REQUIRE(w.orbitSlotCount == 4);
  CHECK(w.orbitRadius() == doctest::Approx(155.0f));
  CHECK(w.orbitAngle(0) == doctest::Approx(kPi / 4.0f));
  float x0 = 0.0f, y0 = 0.0f;
  orbitSlotPosition(w, 0, x0, y0);
  w.planetRotation += kPi / 2.0f;
  float x1 = 0.0f, y1 = 0.0f;
  orbitSlotPosition(w, 0, x1, y1);
  CHECK(std::atan2(y1, x1) - std::atan2(y0, x0) == doctest::Approx(kPi / 2.0f));
  CHECK(std::hypot(x1, y1) == doctest::Approx(155.0f));
  // A planet without an orbit ring has no satellite slots.
  ContentDB plain = tinyContent();
  addSatellites(plain);
  plain.planets[0].orbitSlots = 0;
  Sim none(sandboxConfig(plain));
  none.world().stardust = 1000.0f;
  CHECK_FALSE(placeSatellite(none.world(), 0, 0));
}

TEST_CASE("M6.1 place and sell satellites") {
  ContentDB db = tinyContent();
  const Ids ids = addSatellites(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  w.stardust = 150.0f;
  CHECK(placeSatellite(w, 1, ids.laser));
  CHECK(w.stardust == doctest::Approx(50.0f));
  CHECK(w.orbit[1].type == ids.laser);
  CHECK_FALSE(placeSatellite(w, 1, ids.field));  // occupied
  CHECK_FALSE(placeSatellite(w, 2, ids.laser));  // unaffordable
  CHECK_FALSE(placeSatellite(w, 4, ids.field));  // no such slot
  CHECK_FALSE(placeSatellite(w, -1, ids.field));
  CHECK_FALSE(placeSatellite(w, 2, 99));         // unknown satellite
  CHECK_FALSE(sellSatellite(w, 2));              // empty
  CHECK(sellSatellite(w, 1));
  CHECK(w.stardust == doctest::Approx(50.0f + 100.0f * 0.7f));
  CHECK(w.orbit[1].type == -1);
  CHECK(countEvents(w, EventType::SatellitePlaced) == 1);
  CHECK(countEvents(w, EventType::SatelliteSold) == 1);
}

TEST_CASE("M6.1 Laser Sat: shoots the nearest enemy in reach, twice as fast in the light") {
  auto shots = [](bool lit) {
    ContentDB db = tinyContent();
    const Ids ids = addSatellites(db);
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    faceSlot0(w, lit);
    place(sim, 0, ids.laser);
    REQUIRE(w.orbit[0].lit == lit);
    float x = 0.0f, y = 0.0f;
    orbitSlotPosition(w, 0, x, y);
    const float d = std::hypot(x, y);
    const uint32_t near = spawnEnemyAt(w, ids.dummy, 0, x * (d + 100.0f) / d, y * (d + 100.0f) / d);
    spawnEnemyAt(w, ids.dummy, 0, x * (d + 180.0f) / d, y * (d + 180.0f) / d);  // also in reach, farther
    spawnEnemyAt(w, ids.dummy, 0, -x * 3.0f, -y * 3.0f);  // out of reach
    REQUIRE(near != kInvalidIndex);
    uint32_t fired = 0;
    float onNear = 0.0f;
    for (int t = 0; t < 30 * 10; ++t) {
      faceSlot0(w, lit);  // hold the light state against the sun's drift
      w.events.clear();
      sim.step();
      for (const Event& e : w.events.items) {
        if (e.type != EventType::SatelliteFired) continue;
        ++fired;
        if (std::hypot(e.x - w.enemies.posX[0], e.y - w.enemies.posY[0]) < 1.0f) onNear += 1.0f;
      }
    }
    CHECK(onNear == doctest::Approx(static_cast<float>(fired)));  // always the nearest
    return fired;
  };
  const uint32_t litShots = shots(true);
  const uint32_t darkShots = shots(false);
  CHECK(litShots == doctest::Approx(20.0f).epsilon(0.1));  // 2 / s for 10 s
  CHECK(darkShots == doctest::Approx(10.0f).epsilon(0.15));
}

TEST_CASE("M6.1 Slow Field: slows enemies inside, half strength in the dark") {
  auto slowAt = [](bool lit, float extra) {
    ContentDB db = tinyContent();
    const Ids ids = addSatellites(db);
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    faceSlot0(w, lit);
    place(sim, 0, ids.field);
    float x = 0.0f, y = 0.0f;
    orbitSlotPosition(w, 0, x, y);
    const float d = std::hypot(x, y);
    spawnEnemyAt(w, ids.dummy, 0, x * (d + extra) / d, y * (d + extra) / d);
    faceSlot0(w, lit);
    sim.step();
    return w.enemies.slowTime[0] > 0.0f ? w.enemies.slow[0] : 0.0f;
  };
  CHECK(slowAt(true, 60.0f) == doctest::Approx(0.4f));
  CHECK(slowAt(false, 60.0f) == doctest::Approx(0.2f));
  CHECK(slowAt(true, 200.0f) == doctest::Approx(0.0f));  // outside the field
}

TEST_CASE("M6.1 Solar Sail: earns only in the sun beam") {
  auto income = [](bool lit) {
    ContentDB db = tinyContent();
    const Ids ids = addSatellites(db);
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    faceSlot0(w, lit);
    place(sim, 0, ids.sail);
    faceSlot0(w, lit);
    const float before = w.stardust;
    for (int t = 0; t < 30 * 4; ++t) {
      faceSlot0(w, lit);
      sim.step();
    }
    return w.stardust - before;
  };
  CHECK(income(true) == doctest::Approx(20.0f).epsilon(0.05));  // 5 / s x beam 1 for 4 s
  CHECK(income(false) == doctest::Approx(0.0f));
}

TEST_CASE("M6.1 satellites replay: equal seed and commands give equal hashes") {
  ContentDB db = tinyContent();
  const Ids ids = addSatellites(db);
  auto run = [&](bool withSatellite) {
    Sim sim(sandboxConfig(db, 3));
    World& w = sim.world();
    w.stardust = 1000.0f;
    if (withSatellite) sim.push(cmd::placeSatellite(0, 0, ids.laser));
    for (int t = 0; t < 30 * 20; ++t) {
      if (t % 45 == 0) spawnEnemy(w, 0, t % 2);
      sim.step();
    }
    return hashWorld(w);
  };
  CHECK(run(true) == run(true));
  CHECK(run(true) != run(false));
}
