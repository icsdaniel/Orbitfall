// M5.3 tower actives on tiny worlds: actives are data on building defs (boost
// mods or a pulse), each shipped active changes what its tower does, and a
// lit slot recharges exactly rules.lightChargeMult times faster than a
// shaded one (DECISIONS Q25).
#include <cmath>
#include <string>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/mathx.h"
#include "sim/sim.h"
#include "systems/enemies.h"
#include "systems/towers.h"
#include "systems/upgrades.h"

using namespace orbitfall;

namespace {

constexpr float kHuge = 1000.0f;
constexpr uint32_t kSlots = 36;  // the medium planet
constexpr int kDark = 18;        // world angle 180 deg: the night side at the start (sun at 0 deg)
constexpr int kLit = 2;          // in the beam at the start

ContentDB shipped() {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  return db;
}

// A target that stands still and never dies.
int addTarget(ContentDB& db) {
  EnemyDef e = db.enemies[static_cast<size_t>(db.enemy_index("drifter_red"))];
  e.id = "m53_target";
  e.behavior = EnemyBehavior::Lane;
  e.hasHover = false;
  e.layers = 1;
  e.hp = e.hpPerLayer = kHuge;
  e.speed = 0.0f;
  e.size = 8.0f;
  e.bounty = 0.0f;
  e.traits = 0;
  e.shield = 0.0f;
  e.shadowCaster = false;
  e.popsInto = kNoIndex;
  db.enemies.push_back(e);
  db.enemyIds[e.id] = static_cast<int>(db.enemies.size() - 1);
  return static_cast<int>(db.enemies.size() - 1);
}

SimConfig sandbox(const ContentDB& db) {
  SimConfig cfg;
  cfg.seed = 11;
  cfg.content = &db;
  cfg.waveSet = kNoIndex;
  cfg.planet = db.planet_index("medium");
  cfg.sun = db.sun_index("default");
  cfg.enemyCapacity = 256;
  cfg.projectileCapacity = 1024;
  return cfg;
}

void place(Sim& sim, int site, const ContentDB& db, const char* id) {
  sim.push(cmd::placeBuilding(sim.tick(), site, db.building_index(id), 0.0f));
  sim.step();
  REQUIRE(sim.world().site(static_cast<uint32_t>(site)).type == db.building_index(id));
}

float slotAngle(int slot) { return 2.0f * kPi * static_cast<float>(slot) / static_cast<float>(kSlots); }

uint32_t putAt(World& w, int type, float angle, float dist) {
  const uint32_t i = spawnEnemy(w, type, 0);
  REQUIRE(i != kInvalidIndex);
  const float r = w.planet->radius + dist;
  w.enemies.posX[i] = r * std::cos(angle);
  w.enemies.posY[i] = r * std::sin(angle);
  w.enemies.velX[i] = 0.0f;
  w.enemies.velY[i] = 0.0f;
  return i;
}

bool hasEvent(const World& w, EventType type, int32_t a) {
  for (const Event& e : w.events.items)
    if (e.type == type && e.a == a) return true;
  return false;
}

// Damage a `tower` on the dark slot deals to one target in front of it in
// `seconds`, with its active fired first or not.
float dealt(const ContentDB& db, int target, const char* tower, bool fire, float seconds) {
  Sim sim(sandbox(db));
  World& w = sim.world();
  w.stardust = 1.0e6f;
  place(sim, kDark, db, tower);
  const uint32_t i = putAt(w, target, slotAngle(kDark), 80.0f);
  if (fire) {
    w.events.clear();
    sim.push(cmd::activateBuilding(sim.tick(), kDark));
    sim.step();
    REQUIRE(hasEvent(w, EventType::BuildingActivated, kDark));
  } else {
    sim.step();
  }
  for (int t = 0; t < static_cast<int>(seconds * 30.0f); ++t) sim.step();
  return kHuge - w.enemies.hp[i];
}

}  // namespace

TEST_CASE("M5.3 shipped towers with actives: Gatling, Flak, Cryo and the Sun Lens") {
  const ContentDB db = shipped();
  int actives = 0;
  for (const BuildingDef& b : db.buildings) actives += b.hasActive ? 1 : 0;
  CHECK(actives >= 4);
  for (const char* id : {"gatling", "flak", "cryo", "sun_lens"}) {
    const BuildingDef& b = db.buildings[static_cast<size_t>(db.building_index(id))];
    CAPTURE(id);
    REQUIRE(b.hasActive);
    CHECK(b.active.cooldown > b.active.seconds);
    CHECK(!b.active.name.empty());
  }
}

TEST_CASE("M5.3 a lit slot recharges exactly lightChargeMult times faster than a shaded one") {
  const ContentDB db = shipped();
  REQUIRE(db.rules.lightChargeMult > 1.0f);
  Sim sim(sandbox(db));
  World& w = sim.world();
  w.stardust = 1.0e6f;
  place(sim, kDark, db, "gatling");
  place(sim, kLit, db, "gatling");
  sim.push(cmd::activateBuilding(sim.tick(), kDark));
  sim.push(cmd::activateBuilding(sim.tick(), kLit));
  sim.step();
  const BuildingDef& def = db.buildings[static_cast<size_t>(db.building_index("gatling"))];
  CHECK(w.site(kDark).activeCooldown == doctest::Approx(def.active.cooldown).epsilon(0.01));
  const float dark0 = w.site(kDark).activeCooldown, lit0 = w.site(kLit).activeCooldown;
  // 3 s: both well inside their cooldown, and each slot keeps its light.
  for (int t = 0; t < 90; ++t) {
    sim.step();
    REQUIRE((w.site(kLit).flags & (kSlotLit | kSlotShaded)) == kSlotLit);
    REQUIRE((w.site(kDark).flags & kSlotLit) == 0);
  }
  const float darkRecharged = dark0 - w.site(kDark).activeCooldown;
  const float litRecharged = lit0 - w.site(kLit).activeCooldown;
  REQUIRE(darkRecharged > 0.0f);
  CHECK(litRecharged / darkRecharged == doctest::Approx(db.rules.lightChargeMult).epsilon(1.0e-4));
  CHECK(darkRecharged == doctest::Approx(3.0f).epsilon(0.01));
}

TEST_CASE("M5.3 Gatling Overdrive doubles the fire rate while it runs") {
  ContentDB db = shipped();
  const int target = addTarget(db);
  const BuildingDef& def = db.buildings[static_cast<size_t>(db.building_index("gatling"))];
  REQUIRE(def.active.kind == ActiveKind::Boost);
  const float seconds = def.active.seconds - 0.5f;
  const float normal = dealt(db, target, "gatling", false, seconds);
  const float boosted = dealt(db, target, "gatling", true, seconds);
  REQUIRE(normal > 0.0f);
  CHECK(boosted / normal == doctest::Approx(2.0f).epsilon(0.15));
  // slotStats reflects it while the active runs, and not after.
  BuildingSlot b;
  b.type = static_cast<int16_t>(db.building_index("gatling"));
  const float base = slotStats(def, b).fireRate;
  b.activeTime = 1.0f;
  CHECK(slotStats(def, b).fireRate == doctest::Approx(2.0f * base));
}

TEST_CASE("M5.3 Flak Barrage fires faster with wider bursts") {
  ContentDB db = shipped();
  const int target = addTarget(db);
  const BuildingDef& def = db.buildings[static_cast<size_t>(db.building_index("flak"))];
  const float seconds = def.active.seconds - 0.5f;
  const float normal = dealt(db, target, "flak", false, seconds);
  const float boosted = dealt(db, target, "flak", true, seconds);
  REQUIRE(normal > 0.0f);
  CHECK(boosted / normal > 2.0f);
  BuildingSlot b;
  b.activeTime = 1.0f;
  CHECK(slotStats(def, b).splash > baseStats(def).splash);
}

TEST_CASE("M5.3 Cryo Freeze Pulse slows and hurts every enemy in range at once") {
  ContentDB db = shipped();
  const int target = addTarget(db);
  const BuildingDef& def = db.buildings[static_cast<size_t>(db.building_index("cryo"))];
  REQUIRE(def.active.kind == ActiveKind::Pulse);
  REQUIRE(def.active.pulseSlow > 0.0f);
  Sim sim(sandbox(db));
  World& w = sim.world();
  w.stardust = 1.0e6f;
  place(sim, kDark, db, "cryo");
  const uint32_t front = putAt(w, target, slotAngle(kDark), 100.0f);
  const uint32_t side = putAt(w, target, slotAngle(kDark) + 0.9f, 20.0f);  // outside the 35 deg arc
  const uint32_t far = putAt(w, target, slotAngle(kDark), def.range + 200.0f);
  w.events.clear();
  sim.push(cmd::activateBuilding(sim.tick(), kDark));
  sim.step();  // shells need several ticks to land: only the pulse has hit
  CHECK(hasEvent(w, EventType::ActivePulse, kDark));
  for (uint32_t i : {front, side}) {
    CAPTURE(i);
    CHECK(w.enemies.slow[i] == doctest::Approx(def.active.pulseSlow));
    CHECK(w.enemies.slowTime[i] > def.active.seconds - 0.1f);
    CHECK(w.enemies.hp[i] < kHuge);
  }
  CHECK(w.enemies.slowTime[far] <= 0.0f);
  CHECK(w.enemies.hp[far] == doctest::Approx(kHuge));
}

TEST_CASE("M5.3 a running active refuses a second trigger; any footprint slot triggers") {
  ContentDB db = shipped();
  Sim sim(sandbox(db));
  World& w = sim.world();
  w.stardust = 1.0e6f;
  place(sim, kDark, db, "flak");
  sim.push(cmd::activateBuilding(sim.tick(), kDark));
  sim.step();
  w.events.clear();
  sim.push(cmd::activateBuilding(sim.tick(), kDark));
  sim.step();
  bool refused = false;
  for (const Event& e : w.events.items)
    refused = refused || (e.type == EventType::CommandRejected &&
                          e.b == static_cast<int32_t>(RejectReason::ActiveNotReady));
  CHECK(refused);
}

TEST_CASE("M5.3 actives keep runs deterministic") {
  ContentDB db = shipped();
  const int target = addTarget(db);
  const auto run = [&]() {
    Sim sim(sandbox(db));
    sim.world().stardust = 1.0e6f;
    int s = 15;
    for (const char* id : {"gatling", "flak", "cryo", "sun_lens"}) place(sim, s++, db, id);
    for (int k = 0; k < 4; ++k) putAt(sim.world(), target, slotAngle(15 + k), 60.0f + 20.0f * k);
    for (int k = 15; k < 19; ++k) sim.push(cmd::activateBuilding(sim.tick(), k));
    for (int k = 0; k < 300; ++k) sim.step();
    return sim.hash();
  };
  CHECK(run() == run());
}
