// M5.1 active weapon framework on tiny worlds: the pick (once, before the
// first wave), the manual-fire rule (no command, no shot), the generic fire
// path, charges and the light-charged cooldown, mount aim through rotation,
// the skill tree (nodes unlock in order and change stats) and the skill
// point hooks for the level system.
#include <cmath>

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

// Tiny content plus two weapons: "sling" (mount aim, 2 charges, 3 s) and
// "gun" (free aim), each with a 3 x 4 tree, and a target that never moves
// or dies. Returns the target's enemy index.
int addWeapons(ContentDB& db) {
  WeaponDef w;
  w.id = "sling";
  w.aim = WeaponAim::Mount;
  w.damageType = DamageType::Kinetic;
  w.base[WeaponStat::Damage] = 5.0f;
  w.base[WeaponStat::Cooldown] = 3.0f;
  w.base[WeaponStat::Charges] = 2.0f;
  w.base[WeaponStat::Range] = 400.0f;
  const WeaponModifier mods[kWeaponBranches][kWeaponNodes] = {
      {mod(WeaponStat::Damage, ModOp::Add, 1.0f), mod(WeaponStat::Damage, ModOp::Mul, 2.0f),
       mod(WeaponStat::Splash, ModOp::Add, 20.0f), mod(WeaponStat::Damage, ModOp::Mul, 1.5f)},
      {mod(WeaponStat::Cooldown, ModOp::Mul, 0.5f), mod(WeaponStat::Charges, ModOp::Add, 1.0f),
       mod(WeaponStat::Cooldown, ModOp::Mul, 0.01f), mod(WeaponStat::Charges, ModOp::Add, 1.0f)},
      {mod(WeaponStat::Range, ModOp::Mul, 1.5f), mod(WeaponStat::Range, ModOp::Add, 50.0f),
       mod(WeaponStat::Splash, ModOp::Add, 5.0f), mod(WeaponStat::Range, ModOp::Mul, 1.2f)}};
  for (int b = 0; b < kWeaponBranches; ++b) {
    WeaponBranchDef branch;
    branch.id = "b" + std::to_string(b);
    for (int n = 0; n < kWeaponNodes; ++n) {
      WeaponNodeDef node;
      node.id = branch.id + "n" + std::to_string(n);
      node.cost = n == 3 ? 2 : 1;
      node.mods.push_back(mods[b][n]);
      branch.nodes.push_back(node);
    }
    w.branches.push_back(branch);
  }
  db.weapons.push_back(w);
  w.id = "gun";
  w.aim = WeaponAim::Free;
  db.weapons.push_back(w);
  for (size_t i = 0; i < db.weapons.size(); ++i) db.weaponIds[db.weapons[i].id] = static_cast<int>(i);

  EnemyDef t = db.enemies[kRed];
  t.id = "target";
  t.hp = t.hpPerLayer = kHuge;
  t.speed = 0.0f;
  t.bounty = 0.0f;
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

}  // namespace

TEST_CASE("M5.1 weapons: no weapon fires without a player command") {
  ContentDB db = tinyContent();
  const int target = addWeapons(db);
  db.rules.weapons.mount = 0.0f;
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, db.weapon_index("sling")));
  sim.step();
  REQUIRE(w.weapon.def == db.weapon_index("sling"));
  const uint32_t t = putAt(w, target, 0.0f, 100.0f);  // right on the mount's line
  stepN(sim, 30 * 20);
  CHECK(count(w, EventType::WeaponFired) == 0);
  CHECK(w.enemies.hp[t] == doctest::Approx(kHuge));
  CHECK(w.weapon.charges == 2);
  CHECK(w.weapon.shotsFired == 0);

  // One command, one shot.
  sim.push(cmd::fireWeapon(sim.tick()));
  sim.step();
  CHECK(count(w, EventType::WeaponFired) == 1);
  CHECK(w.enemies.hp[t] == doctest::Approx(kHuge - 5.0f));
  stepN(sim, 30 * 10);
  CHECK(count(w, EventType::WeaponFired) == 1);
}

TEST_CASE("M5.1 weapons: the pick is made before the first wave and persists for the run") {
  ContentDB db = tinyContent();
  addWeapons(db);
  WaveSetDef ws;  // one tiny wave of two reds
  ws.id = "tiny";
  ws.planet = 0;
  ws.sun = 0;
  WaveDef wave;
  wave.spawnSeconds = 1.0f;
  SpawnDef sp;
  sp.lane = 0;
  sp.enemy = kRed;
  sp.count = 2;
  wave.spawns.push_back(sp);
  ws.waves.push_back(wave);
  ws.waves.push_back(wave);
  db.waveSets.push_back(ws);
  db.waveSetIds["tiny"] = 0;
  SimConfig cfg = sandboxConfig(db);
  cfg.waveSet = 0;
  Sim sim(cfg);
  World& w = sim.world();
  REQUIRE(w.phase == Phase::Intermission);

  // Firing between waves (or with no pick) is refused.
  sim.push(cmd::fireWeapon(0));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::NoWeapon) == 1);
  // Free to change the mind before the first wave.
  sim.push(cmd::selectWeapon(sim.tick(), 0));
  sim.push(cmd::selectWeapon(sim.tick(), 1));
  sim.push(cmd::selectWeapon(sim.tick(), 7));  // unknown
  sim.step();
  CHECK(w.weapon.def == 1);
  CHECK(count(w, EventType::WeaponSelected) == 2);
  CHECK(count(w, EventType::CommandRejected, RejectReason::InvalidBuilding) == 1);

  sim.push(cmd::startWave(sim.tick()));
  sim.step();
  REQUIRE(w.phase == Phase::Wave);
  CHECK(w.weapon.locked);
  w.events.clear();
  sim.push(cmd::selectWeapon(sim.tick(), 0));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::WrongPhase) == 1);
  CHECK(w.weapon.def == 1);
  // Still the same weapon after the wave, in the next intermission.
  for (int k = 0; k < 30 * 120 && w.phase == Phase::Wave; ++k) sim.step();
  REQUIRE(w.phase == Phase::Intermission);
  sim.push(cmd::selectWeapon(sim.tick(), 0));
  sim.step();
  CHECK(w.weapon.def == 1);
}

TEST_CASE("M5.1 weapons: charges, cooldown and the light-charged recharge") {
  ContentDB db = tinyContent();
  addWeapons(db);
  const auto ticksToRecharge = [&](float mount) {
    db.rules.weapons.mount = mount;
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    sim.push(cmd::selectWeapon(0, 0));
    sim.step();
    sim.push(cmd::fireWeapon(sim.tick()));
    sim.push(cmd::fireWeapon(sim.tick()));
    sim.push(cmd::fireWeapon(sim.tick()));  // no third charge
    sim.step();
    CHECK(count(w, EventType::WeaponFired) == 2);
    CHECK(count(w, EventType::CommandRejected, RejectReason::ActiveNotReady) == 1);
    CHECK(w.weapon.charges == 0);
    int ticks = 0;
    while (w.weapon.charges < 1 && ticks < 30 * 60) {
      sim.step();
      ++ticks;
    }
    return ticks;
  };
  const int dark = ticksToRecharge(kPi);  // the night side (sun at 0)
  const int lit = ticksToRecharge(0.0f);  // under the sun
  CHECK(dark == doctest::Approx(3.0f * 30.0f).epsilon(0.05));
  CHECK(static_cast<float>(dark) / static_cast<float>(lit) == doctest::Approx(db.rules.lightChargeMult).epsilon(0.05));
}

TEST_CASE("M5.1 weapons: a mount weapon aims with the planet's rotation, a free one at the bearing") {
  ContentDB db = tinyContent();
  const int target = addWeapons(db);
  db.rules.weapons.mount = 0.0f;
  for (const int weapon : {0, 1}) {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    sim.push(cmd::selectWeapon(0, weapon));
    sim.step();
    const uint32_t t = putAt(w, target, 0.5f * kPi, 150.0f);  // 90 deg
    sim.push(cmd::fireWeapon(sim.tick(), 0.5f * kPi));  // aimed at it
    sim.step();
    const float first = kHuge - w.enemies.hp[t];
    w.planetRotation = 0.5f * kPi;  // the mount now points at it
    sim.push(cmd::fireWeapon(sim.tick(), kPi));  // aimed away
    sim.step();
    const float second = kHuge - w.enemies.hp[t] - first;
    if (weapon == 0) {  // mount: the bearing is ignored
      CHECK(first == doctest::Approx(0.0f));
      CHECK(second == doctest::Approx(5.0f));
    } else {  // free: only the bearing counts
      CHECK(first == doctest::Approx(5.0f));
      CHECK(second == doctest::Approx(0.0f));
    }
  }
}

TEST_CASE("M5.1 weapons: skill tree nodes unlock in order, cost points and change stats") {
  ContentDB db = tinyContent();
  const int target = addWeapons(db);
  db.rules.weapons.mount = 0.0f;
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, 0));
  sim.step();
  WeaponStats s = weaponStats(w);
  CHECK(s[WeaponStat::Damage] == doctest::Approx(5.0f));
  CHECK(s[WeaponStat::Charges] == doctest::Approx(2.0f));

  // No points yet.
  sim.push(cmd::unlockWeaponNode(sim.tick(), 0, 0));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::Unaffordable) == 1);
  sim.push(cmd::debugGrantSkillPoints(sim.tick(), 4));
  sim.push(cmd::unlockWeaponNode(sim.tick(), 0, 1));  // out of order
  sim.push(cmd::unlockWeaponNode(sim.tick(), 0, 0));
  sim.push(cmd::unlockWeaponNode(sim.tick(), 0, 1));
  sim.push(cmd::unlockWeaponNode(sim.tick(), 1, 0));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::NotAllowed) == 1);
  CHECK(count(w, EventType::WeaponNodeUnlocked) == 3);
  CHECK(w.weapon.nodes[0] == 2);
  CHECK(w.weapon.nodes[1] == 1);
  CHECK(w.weapon.skillPoints == 1);
  s = weaponStats(w);
  CHECK(s[WeaponStat::Damage] == doctest::Approx((5.0f + 1.0f) * 2.0f));
  CHECK(s[WeaponStat::Cooldown] == doctest::Approx(1.5f));
  CHECK(s[WeaponStat::Range] == doctest::Approx(400.0f));

  // The shot deals the new damage.
  const uint32_t t = putAt(w, target, 0.0f, 100.0f);
  sim.push(cmd::fireWeapon(sim.tick()));
  sim.step();
  CHECK(kHuge - w.enemies.hp[t] == doctest::Approx(12.0f));

  // A charges node adds a charge, which then recharges.
  sim.push(cmd::unlockWeaponNode(sim.tick(), 1, 1));
  sim.step();
  CHECK(weaponStats(w)[WeaponStat::Charges] == doctest::Approx(3.0f));
  stepN(sim, 30 * 4);
  CHECK(w.weapon.charges == 3);
  // The 2-point node is unaffordable with 0 left; cooldown never drops under the floor.
  CHECK(w.weapon.skillPoints == 0);
  uint8_t all[kWeaponBranches] = {4, 4, 4};
  const WeaponStats top = weaponStats(db.weapons[0], all, db.rules.weapons.minCooldown);
  CHECK(top[WeaponStat::Cooldown] == doctest::Approx(db.rules.weapons.minCooldown));
  CHECK(top[WeaponStat::Charges] == doctest::Approx(4.0f));
  CHECK(top[WeaponStat::Range] == doctest::Approx((400.0f + 50.0f) * 1.5f * 1.2f));
  CHECK(top[WeaponStat::Splash] == doctest::Approx(25.0f));
}

TEST_CASE("M5.1 weapons: splash hits every disc near the impact") {
  ContentDB db = tinyContent();
  const int target = addWeapons(db);
  db.rules.weapons.mount = 0.0f;
  db.weapons[0].base[WeaponStat::Splash] = 30.0f;
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, 0));
  sim.step();
  const uint32_t a = putAt(w, target, 0.0f, 100.0f);
  const uint32_t b = putAt(w, target, 0.12f, 110.0f);  // about 25 off the line
  const uint32_t c = putAt(w, target, 0.6f, 100.0f);   // far away
  sim.push(cmd::fireWeapon(sim.tick()));
  sim.step();
  CHECK(kHuge - w.enemies.hp[a] == doctest::Approx(5.0f));
  CHECK(kHuge - w.enemies.hp[b] == doctest::Approx(5.0f));
  CHECK(w.enemies.hp[c] == doctest::Approx(kHuge));
}

TEST_CASE("M5.1 weapons: skill point hooks for the level system") {
  ContentDB db = tinyContent();
  addWeapons(db);
  db.rules.weapons.skillPointEveryLevels = 2;
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  int granted = 0;
  for (uint32_t levelUps = 1; levelUps <= 6; ++levelUps) granted += weaponLevelUp(w, levelUps) ? 1 : 0;
  CHECK(granted == 3);  // level-ups 2, 4 and 6
  CHECK(w.weapon.skillPoints == 3);
  grantSkillPoints(w, 2);
  CHECK(w.weapon.skillPoints == 5);
  CHECK(w.weapon.pointsGranted == 5);
  CHECK(count(w, EventType::SkillPointsGranted) == 4);
  // Points earned before the pick are kept; switching weapons refunds the tree.
  sim.push(cmd::selectWeapon(0, 0));
  sim.push(cmd::unlockWeaponNode(0, 2, 0));
  sim.push(cmd::selectWeapon(0, 1));
  sim.step();
  CHECK(w.weapon.def == 1);
  CHECK(w.weapon.skillPoints == 5);
  CHECK(w.weapon.nodes[2] == 0);
}

TEST_CASE("M5.1 weapons keep runs deterministic") {
  ContentDB db = tinyContent();
  const int target = addWeapons(db);
  const auto run = [&]() {
    Sim sim(sandboxConfig(db));
    sim.push(cmd::selectWeapon(0, 1));
    sim.push(cmd::debugGrantSkillPoints(0, 3));
    sim.push(cmd::unlockWeaponNode(0, 0, 0));
    sim.step();
    for (int k = 0; k < 5; ++k) putAt(sim.world(), target, 0.3f * static_cast<float>(k), 80.0f);
    for (int k = 0; k < 200; ++k) {
      if (k % 20 == 0) sim.push(cmd::fireWeapon(sim.tick(), 0.3f * static_cast<float>(k / 20)));
      sim.step();
    }
    return sim.hash();
  };
  CHECK(run() == run());
  // Once a weapon is picked its state is part of the hash (left out before,
  // so runs without a weapon keep their hashes).
  Sim a(sandboxConfig(db)), b(sandboxConfig(db));
  a.step();
  b.step();
  b.world().weapon.charges = 9;
  CHECK(a.hash() == b.hash());
  a.world().weapon.def = 0;
  b.world().weapon.def = 0;
  CHECK(a.hash() != b.hash());
  b.world().weapon.charges = a.world().weapon.charges;
  CHECK(a.hash() == b.hash());
  b.world().weapon.recharge = 1.0f;
  CHECK(a.hash() != b.hash());
}
