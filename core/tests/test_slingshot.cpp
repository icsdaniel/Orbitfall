// M5.2 the Slingshot on tiny worlds: a projectile weapon (stats.speed > 0)
// launches real projectiles into the projectile pool from the mount; the pull
// power maps to speed and range; stones pierce `pierce` extra enemies; the
// cooldown and charges come from the M5.1 framework (light-charged); multi-shot
// volleys fan out; runs stay deterministic.
#include <cmath>
#include <memory>

#include "doctest/doctest.h"
#include "sim/mathx.h"
#include "sim/sim.h"
#include "systems/enemies.h"
#include "systems/weapons.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

namespace {

constexpr float kHuge = 1000.0f;

WeaponModifier mod(WeaponStat stat, ModOp op, float value) {
  WeaponModifier m;
  m.stat = stat;
  m.op = op;
  m.value = value;
  return m;
}

// "stone": mount aim, 5 damage, 3 s, 1 charge, range 400, pierce 1, speed
// 300, power block (25% range, 50% speed at no pull), 0.1 rad spread. Tree:
// branch 0 adds pierce, branch 1 adds shots, branch 2 cuts the cooldown.
// Plus a target that never moves or dies; returns its enemy index.
int addStone(ContentDB& db) {
  WeaponDef w;
  w.id = "stone";
  w.aim = WeaponAim::Mount;
  w.damageType = DamageType::Kinetic;
  w.base[WeaponStat::Damage] = 5.0f;
  w.base[WeaponStat::Cooldown] = 3.0f;
  w.base[WeaponStat::Charges] = 1.0f;
  w.base[WeaponStat::Range] = 400.0f;
  w.base[WeaponStat::Pierce] = 1.0f;
  w.base[WeaponStat::Shots] = 1.0f;
  w.base[WeaponStat::Speed] = 300.0f;
  w.hasPower = true;
  w.minRange = 0.25f;
  w.minSpeed = 0.5f;
  w.spread = 0.1f;
  const WeaponStat stats[kWeaponBranches] = {WeaponStat::Pierce, WeaponStat::Shots, WeaponStat::Cooldown};
  for (int b = 0; b < kWeaponBranches; ++b) {
    WeaponBranchDef branch;
    branch.id = "b" + std::to_string(b);
    for (int n = 0; n < kWeaponNodes; ++n) {
      WeaponNodeDef node;
      node.id = branch.id + "n" + std::to_string(n);
      node.mods.push_back(b == 2 ? mod(stats[b], ModOp::Mul, 0.5f) : mod(stats[b], ModOp::Add, b == 0 ? 2.0f : 1.0f));
      branch.nodes.push_back(node);
    }
    w.branches.push_back(branch);
  }
  db.weapons.push_back(w);
  for (size_t i = 0; i < db.weapons.size(); ++i) db.weaponIds[db.weapons[i].id] = static_cast<int>(i);
  db.rules.weapons.mount = 0.0f;  // world angle 0 at rotation 0, under the sun

  EnemyDef t = db.enemies[kRed];
  t.id = "target";
  t.hp = t.hpPerLayer = kHuge;
  t.speed = 0.0f;
  t.bounty = 0.0f;
  t.xp = 0.0f;
  db.enemies.push_back(t);
  db.enemyIds[t.id] = static_cast<int>(db.enemies.size() - 1);
  return static_cast<int>(db.enemies.size() - 1);
}

uint32_t putAt(World& w, int type, float angle, float dist) {
  const uint32_t i = spawnEnemy(w, type, 0);
  REQUIRE(i != kInvalidIndex);
  const float r = w.planet->radius + dist;
  w.enemies.posX[i] = r * std::cos(angle);
  w.enemies.posY[i] = r * std::sin(angle);
  w.enemies.velX[i] = w.enemies.velY[i] = 0.0f;
  return i;
}

int count(const World& w, EventType type, RejectReason reason = RejectReason::None) {
  int n = 0;
  for (const Event& e : w.events.items)
    if (e.type == type && (reason == RejectReason::None || e.b == static_cast<int32_t>(reason))) ++n;
  return n;
}

void stepN(Sim& sim, int n) {
  for (int k = 0; k < n; ++k) sim.step();
}

uint32_t weaponShots(const World& w) {
  uint32_t n = 0;
  for (uint32_t i = 0; i < w.projectiles.count; ++i) n += (w.projectiles.flags[i] & kProjectileWeapon) ? 1u : 0u;
  return n;
}

// A sandbox with the stone picked and `points` skill points.
std::unique_ptr<Sim> makeSim(const ContentDB& db, int points = 0) {
  auto sim = std::make_unique<Sim>(sandboxConfig(db));
  sim->push(cmd::selectWeapon(0, db.weapon_index("stone")));
  if (points > 0) sim->push(cmd::debugGrantSkillPoints(0, points));
  sim->step();
  REQUIRE(sim->world().weapon.def == db.weapon_index("stone"));
  return sim;
}

}  // namespace

TEST_CASE("M5.2 slingshot: a shot is a real projectile from the mount, not an instant hit") {
  ContentDB db = tinyContent();
  const int target = addStone(db);
  auto sim = makeSim(db);
  World& w = sim->world();
  const uint32_t t = putAt(w, target, 0.0f, 150.0f);
  stepN(*sim, 30);
  CHECK(weaponShots(w) == 0);  // no command, no shot (Q2)
  sim->push(cmd::fireWeapon(sim->tick(), 0.0f, 1.0f));
  sim->step();
  CHECK(count(w, EventType::WeaponFired) == 1);
  REQUIRE(weaponShots(w) == 1);
  CHECK(w.projectiles.type[0] == static_cast<uint16_t>(db.weapon_index("stone")));
  CHECK(w.enemies.hp[t] == doctest::Approx(kHuge));  // still in flight
  // 150 px (minus the disc) at 300 px/s: about half a second.
  int ticks = 0;
  while (w.enemies.hp[t] == kHuge && ticks < 60) {
    sim->step();
    ++ticks;
  }
  CHECK(ticks >= 12);
  CHECK(ticks <= 16);
  CHECK(w.enemies.hp[t] == doctest::Approx(kHuge - 5.0f));
  CHECK(w.weapon.hits == 1);
}

TEST_CASE("M5.2 slingshot: cooldown and charges come from the framework, light-charged") {
  ContentDB db = tinyContent();
  addStone(db);
  const auto ticksToReload = [&](float mount) {
    db.rules.weapons.mount = mount;
    auto sim = makeSim(db);
    World& w = sim->world();
    sim->push(cmd::fireWeapon(sim->tick(), 0.0f, 1.0f));
    sim->push(cmd::fireWeapon(sim->tick(), 0.0f, 1.0f));  // one charge only
    sim->step();
    CHECK(count(w, EventType::WeaponFired) == 1);
    CHECK(count(w, EventType::CommandRejected, RejectReason::ActiveNotReady) == 1);
    CHECK(weaponShots(w) == 1);
    int ticks = 0;
    while (w.weapon.charges < 1 && ticks < 30 * 60) {
      sim->step();
      ++ticks;
    }
    sim->push(cmd::fireWeapon(sim->tick(), 0.0f, 1.0f));  // reloaded: fires again
    sim->step();
    CHECK(count(w, EventType::WeaponFired) == 2);  // events pile up in the sandbox
    return ticks;
  };
  const int dark = ticksToReload(kPi);
  const int lit = ticksToReload(0.0f);
  CHECK(dark == doctest::Approx(3.0f * 30.0f).epsilon(0.05));
  CHECK(static_cast<float>(dark) / static_cast<float>(lit) == doctest::Approx(db.rules.lightChargeMult).epsilon(0.05));
  // The tree's cooldown branch shortens it.
  db.rules.weapons.mount = kPi;
  auto sim = makeSim(db, 1);
  sim->push(cmd::unlockWeaponNode(sim->tick(), 2, 0));
  sim->step();
  CHECK(weaponStats(sim->world())[WeaponStat::Cooldown] == doctest::Approx(1.5f));
}

TEST_CASE("M5.2 slingshot: a stone pierces `pierce` extra enemies, in order along its path") {
  ContentDB db = tinyContent();
  const int target = addStone(db);
  const auto hitsWith = [&](int pierceNodes) {
    auto sim = makeSim(db, pierceNodes);
    World& w = sim->world();
    for (int n = 0; n < pierceNodes; ++n) sim->push(cmd::unlockWeaponNode(sim->tick(), 0, n));
    sim->step();
    uint32_t ids[6];
    for (int k = 0; k < 6; ++k) ids[k] = putAt(w, target, 0.0f, 40.0f + 40.0f * static_cast<float>(k));
    sim->push(cmd::fireWeapon(sim->tick(), 0.0f, 1.0f));
    stepN(*sim, 60);
    int hit = 0;
    bool inOrder = true;
    for (int k = 0; k < 6; ++k) {
      const bool struck = w.enemies.hp[ids[k]] < kHuge;
      if (struck && k > hit) inOrder = false;  // a gap: a nearer one was skipped
      hit += struck ? 1 : 0;
    }
    CHECK(inOrder);
    CHECK(w.weapon.hits == static_cast<uint32_t>(hit));
    CHECK(weaponShots(w) == 0);  // spent on its last hit
    return hit;
  };
  CHECK(hitsWith(0) == 2);  // pierce 1: two enemies
  CHECK(hitsWith(1) == 4);  // +2 pierce: four
  CHECK(hitsWith(2) == 6);  // +4: all six (pierce left over)
}

TEST_CASE("M5.2 slingshot: the pull power maps to speed and range") {
  ContentDB db = tinyContent();
  const int target = addStone(db);
  const WeaponDef& def = db.weapons[static_cast<size_t>(db.weapon_index("stone"))];
  uint8_t none[kWeaponBranches] = {};
  const WeaponStats stats = weaponStats(def, none, 0.1f);
  const WeaponLaunch at0 = weaponLaunch(def, stats, 0.0f);
  const WeaponLaunch half = weaponLaunch(def, stats, 0.5f);
  const WeaponLaunch full = weaponLaunch(def, stats, 1.0f);
  CHECK(at0.range == doctest::Approx(100.0f));
  CHECK(at0.speed == doctest::Approx(150.0f));
  CHECK(half.range == doctest::Approx(250.0f));
  CHECK(half.speed == doctest::Approx(225.0f));
  CHECK(full.range == doctest::Approx(400.0f));
  CHECK(full.speed == doctest::Approx(300.0f));
  CHECK(weaponLaunch(def, stats, 7.0f).range == doctest::Approx(400.0f));  // clamped
  CHECK(weaponLaunch(def, stats, -1.0f).range == doctest::Approx(100.0f));
  WeaponDef plain = def;
  plain.hasPower = false;  // no power block: always full
  CHECK(weaponLaunch(plain, stats, 0.0f).range == doctest::Approx(400.0f));

  // In the sim: a target 200 px out is out of reach of a light pull and hit by
  // a full one.
  for (const float power : {0.0f, 1.0f}) {
    auto sim = makeSim(db);
    World& w = sim->world();
    const uint32_t t = putAt(w, target, 0.0f, 200.0f);
    sim->push(cmd::fireWeapon(sim->tick(), 0.0f, power));
    sim->step();
    REQUIRE(weaponShots(w) == 1);
    CHECK(w.projectiles.life[0] == doctest::Approx(power > 0.5f ? 400.0f / 300.0f : 100.0f / 150.0f).epsilon(0.05));
    stepN(*sim, 90);
    CHECK((w.enemies.hp[t] < kHuge) == (power > 0.5f));
    CHECK(weaponShots(w) == 0);  // expired at its range
  }
}

TEST_CASE("M5.2 slingshot: multi-shot volleys fan out around the mount") {
  ContentDB db = tinyContent();
  addStone(db);
  auto sim = makeSim(db, 2);
  World& w = sim->world();
  sim->push(cmd::unlockWeaponNode(sim->tick(), 1, 0));
  sim->push(cmd::unlockWeaponNode(sim->tick(), 1, 1));
  sim->step();
  CHECK(weaponStats(w)[WeaponStat::Shots] == doctest::Approx(3.0f));
  w.planetRotation = 1.0f;  // rotation aims the volley
  sim->push(cmd::fireWeapon(sim->tick(), 0.0f, 1.0f));
  sim->step();
  REQUIRE(weaponShots(w) == 3);
  float angles[3];
  for (uint32_t i = 0; i < 3; ++i) angles[i] = std::atan2(w.projectiles.velY[i], w.projectiles.velX[i]);
  const float mount = weaponMountAngle(w);
  float sum = 0.0f, lo = 10.0f, hi = -10.0f;
  for (const float a : angles) {
    const float d = wrapPi(a - mount);
    sum += d;
    lo = d < lo ? d : lo;
    hi = d > hi ? d : hi;
  }
  CHECK(sum == doctest::Approx(0.0f).epsilon(0.001));
  CHECK(hi - lo == doctest::Approx(0.2f).epsilon(0.01));
  CHECK(count(w, EventType::WeaponFired) == 1);  // one event per volley
}

TEST_CASE("M5.2 slingshot keeps runs deterministic, and the power is part of the run") {
  ContentDB db = tinyContent();
  const int target = addStone(db);
  const auto run = [&](float power) {
    auto sim = makeSim(db, 3);
    sim->push(cmd::unlockWeaponNode(sim->tick(), 0, 0));
    sim->push(cmd::unlockWeaponNode(sim->tick(), 1, 0));
    sim->step();
    for (int k = 0; k < 8; ++k) putAt(sim->world(), target, 0.05f * static_cast<float>(k), 60.0f + 25.0f * k);
    for (int k = 0; k < 300; ++k) {
      if (k % 45 == 0) sim->push(cmd::fireWeapon(sim->tick(), 0.0f, power));
      if (k % 7 == 0) sim->push(cmd::rotateInput(sim->tick(), k % 14 == 0 ? 0.2f : -0.2f));
      sim->step();
    }
    const uint64_t h = sim->hash();
    CHECK(sim->world().weapon.hits > 0);
    return h;
  };
  CHECK(run(0.7f) == run(0.7f));
  CHECK(run(0.7f) != run(0.2f));
}

TEST_CASE("M5.2 x M5.7: weapon cards (damage, cooldown, charges) apply to Slingshot stones") {
  ContentDB db = tinyContent();
  const int target = addStone(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  // As picked Honed Payload / Fast Reload / Extra Magazine cards would set them.
  w.cardMods.weaponDamageMult = 2.0f;
  w.cardMods.weaponCooldownMult = 0.5f;
  w.cardMods.weaponChargesAdd = 1.0f;
  sim.push(cmd::selectWeapon(0, db.weapon_index("stone")));
  sim.step();
  const WeaponStats s = weaponStats(w);
  CHECK(s[WeaponStat::Damage] == doctest::Approx(10.0f));
  CHECK(s[WeaponStat::Cooldown] == doctest::Approx(1.5f));
  CHECK(s[WeaponStat::Charges] == doctest::Approx(2.0f));
  const uint32_t t = putAt(w, target, 0.0f, 150.0f);
  sim.push(cmd::fireWeapon(sim.tick(), 0.0f, 1.0f));
  sim.push(cmd::fireWeapon(sim.tick(), 0.0f, 1.0f));  // the extra charge fires too
  sim.step();
  CHECK(count(w, EventType::WeaponFired) == 2);
  CHECK(weaponShots(w) == 2);
  stepN(sim, 30);
  CHECK(w.enemies.hp[t] == doctest::Approx(kHuge - 20.0f));  // two stones, 10 each
}
