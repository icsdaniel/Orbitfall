// M5.8 Target Missiles (marking weapons) on tiny worlds: marks only come from
// MarkTarget commands (no auto-targeting, Q2), the mark cap (charges) and
// their light-charged regeneration, the salvo delay and LAUNCH, homing
// missiles in the projectile pool, splash, salvo size, marks on enemies that
// die, the end of a wave, and determinism.
#include <cmath>

#include "doctest/doctest.h"
#include "sim/mathx.h"
#include "sim/sim.h"
#include "systems/combat.h"
#include "systems/enemies.h"
#include "systems/weapons.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

namespace {

constexpr float kHuge = 1000.0f;
constexpr float kDt = 1.0f / 30.0f;

struct Types {
  int still;   // never moves, never dies
  int mover;   // walks toward the planet, never dies
  int frail;   // dies to one missile
};

// Tiny content plus "missiles": a marking weapon (3 marks, 3 s regen, 2 s
// delay, damage 5, splash 20, range 400, speed 300) with a 3 x 4 tree.
Types addMissiles(ContentDB& db) {
  WeaponDef w;
  w.id = "missiles";
  w.aim = WeaponAim::Free;
  w.damageType = DamageType::Kinetic;
  w.marks = true;
  w.missileSpeed = 300.0f;
  w.missileTurn = 4.0f;
  w.salvoSpread = 0.1f;
  w.base[WeaponStat::Damage] = 5.0f;
  w.base[WeaponStat::Cooldown] = 3.0f;
  w.base[WeaponStat::Charges] = 3.0f;
  w.base[WeaponStat::Range] = 400.0f;
  w.base[WeaponStat::Splash] = 20.0f;
  w.base[WeaponStat::Salvo] = 1.0f;
  w.base[WeaponStat::Delay] = 2.0f;
  const WeaponStat stats[kWeaponBranches] = {WeaponStat::Salvo, WeaponStat::Charges, WeaponStat::Splash};
  for (int b = 0; b < kWeaponBranches; ++b) {
    WeaponBranchDef branch;
    branch.id = "b" + std::to_string(b);
    for (int n = 0; n < kWeaponNodes; ++n) {
      WeaponNodeDef node;
      node.id = branch.id + "n" + std::to_string(n);
      WeaponModifier m;
      m.stat = stats[b];
      m.op = ModOp::Add;
      m.value = 1.0f;
      node.mods.push_back(m);
      branch.nodes.push_back(node);
    }
    w.branches.push_back(branch);
  }
  db.weapons.push_back(w);
  db.weaponIds[w.id] = static_cast<int>(db.weapons.size() - 1);

  Types t{};
  EnemyDef e = db.enemies[kRed];
  e.id = "still";
  e.hp = e.hpPerLayer = kHuge;
  e.speed = 0.0f;
  e.bounty = 0.0f;
  db.enemies.push_back(e);
  t.still = static_cast<int>(db.enemies.size() - 1);
  e.id = "mover";
  e.speed = 40.0f;
  db.enemies.push_back(e);
  t.mover = static_cast<int>(db.enemies.size() - 1);
  e = db.enemies[kRed];
  e.id = "frail";
  e.speed = 0.0f;
  db.enemies.push_back(e);
  t.frail = static_cast<int>(db.enemies.size() - 1);
  for (size_t i = 0; i < db.enemies.size(); ++i) db.enemyIds[db.enemies[i].id] = static_cast<int>(i);
  return t;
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

float px(float angle, float dist) { return (100.0f + dist) * std::cos(angle); }
float py(float angle, float dist) { return (100.0f + dist) * std::sin(angle); }

int count(const World& w, EventType type, RejectReason reason = RejectReason::None) {
  int n = 0;
  for (const Event& e : w.events.items)
    if (e.type == type && (reason == RejectReason::None || e.b == static_cast<int32_t>(reason))) ++n;
  return n;
}

int missiles(const World& w) {
  int n = 0;
  for (uint32_t i = 0; i < w.projectiles.count; ++i) n += (w.projectiles.flags[i] & kProjectileMissile) ? 1 : 0;
  return n;
}

void stepN(Sim& sim, int n) {
  for (int k = 0; k < n; ++k) sim.step();
}

void pick(Sim& sim, const ContentDB& db) {
  sim.push(cmd::selectWeapon(0, db.weapon_index("missiles")));
  sim.step();
  REQUIRE(sim.world().weapon.def == db.weapon_index("missiles"));
}

}  // namespace

TEST_CASE("M5.8 missiles: nothing is marked or launched without a command") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  const uint32_t a = putAt(w, t.still, 0.0f, 100.0f);
  stepN(sim, 30 * 20);
  CHECK(w.weapon.markCount == 0);
  CHECK(count(w, EventType::SalvoLaunched) == 0);
  CHECK(missiles(w) == 0);
  CHECK(w.enemies.hp[a] == doctest::Approx(kHuge));
  // The generic fire path is gone: FireWeapon without marks launches nothing.
  sim.push(cmd::fireWeapon(sim.tick(), 0.0f));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::NotAllowed) == 1);
  CHECK(count(w, EventType::WeaponFired) == 0);
  CHECK(w.weapon.charges == 3);
}

TEST_CASE("M5.8 missiles: a tap marks the enemy under it, else the point; range applies") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  const uint32_t a = putAt(w, t.still, 0.0f, 100.0f);
  const uint32_t b = putAt(w, t.still, 1.0f, 150.0f);
  // 15 units off enemy a with tolerance 20: marks a, at its centre.
  sim.push(cmd::markTarget(sim.tick(), px(0.0f, 100.0f), py(0.0f, 100.0f) + 15.0f, 20));
  // Nothing within tolerance 5 of this point: a point mark.
  sim.push(cmd::markTarget(sim.tick(), px(2.0f, 200.0f), py(2.0f, 200.0f), 5));
  // Beyond radius + range (500): refused, no charge spent.
  sim.push(cmd::markTarget(sim.tick(), px(3.0f, 450.0f), py(3.0f, 450.0f), 5));
  sim.step();
  REQUIRE(w.weapon.markCount == 2);
  CHECK(w.weapon.markEnemy[0] == a);
  CHECK(w.weapon.markX[0] == doctest::Approx(w.enemies.posX[a]));
  CHECK(w.weapon.markY[0] == doctest::Approx(w.enemies.posY[a]));
  CHECK(w.weapon.markEnemy[1] == kInvalidIndex);
  CHECK(w.weapon.markX[1] == doctest::Approx(px(2.0f, 200.0f)));
  CHECK(count(w, EventType::MarkPlaced) == 2);
  CHECK(count(w, EventType::CommandRejected, RejectReason::OutOfRange) == 1);
  CHECK(w.weapon.charges == 1);
  (void)b;
}

TEST_CASE("M5.8 missiles: marks are capped by the charges and regenerate faster in the light") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  const auto regen = [&](float mount, int unlockCap) {
    db.rules.weapons.mount = mount;
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db);
    if (unlockCap > 0) {
      sim.push(cmd::debugGrantSkillPoints(sim.tick(), unlockCap));
      for (int n = 0; n < unlockCap; ++n) sim.push(cmd::unlockWeaponNode(sim.tick(), 1, n));
      sim.step();
    }
    const int cap = 3 + unlockCap;
    for (int k = 0; k < 30 * 30 && w.weapon.charges < cap; ++k) sim.step();  // new slots fill one by one
    REQUIRE(w.weapon.charges == cap);
    putAt(w, t.still, 0.5f, 100.0f);
    for (int k = 0; k < cap + 2; ++k) sim.push(cmd::markTarget(sim.tick(), px(0.5f, 100.0f), py(0.5f, 100.0f), 10));
    sim.step();
    CHECK(w.weapon.markCount == cap);  // the cap
    CHECK(w.weapon.charges == 0);
    CHECK(count(w, EventType::CommandRejected, RejectReason::ActiveNotReady) == 2);
    int ticks = 0;
    while (w.weapon.charges < 1 && ticks < 30 * 60) {
      sim.step();
      ++ticks;
    }
    return ticks;
  };
  const int dark = regen(kPi, 0);  // the night side (sun at 0)
  const int lit = regen(0.0f, 0);  // under the sun
  CHECK(dark == doctest::Approx(3.0f * 30.0f).epsilon(0.05));
  CHECK(static_cast<float>(dark) / static_cast<float>(lit) == doctest::Approx(db.rules.lightChargeMult).epsilon(0.05));
  // A "charges" node raises the cap.
  regen(kPi, 2);
}

TEST_CASE("M5.8 missiles: the salvo flies after the delay, or at once on LAUNCH") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  SUBCASE("delay") {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db);
    putAt(w, t.still, 0.0f, 300.0f);
    sim.push(cmd::markTarget(sim.tick(), px(0.0f, 300.0f), py(0.0f, 300.0f), 10));
    sim.step();
    int ticks = 1;
    // A second mark later in the batch does not restart the countdown.
    while (count(w, EventType::SalvoLaunched) == 0 && ticks < 30 * 10) {
      if (ticks == 30) sim.push(cmd::markTarget(sim.tick(), px(0.0f, 300.0f), py(0.0f, 300.0f), 10));
      sim.step();
      ++ticks;
    }
    CHECK(ticks == doctest::Approx(2.0f * 30.0f).epsilon(0.05));
    CHECK(missiles(w) == 2);
    CHECK(w.weapon.markCount == 0);
    CHECK(w.weapon.missilesLaunched == 2);
  }
  SUBCASE("launch") {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db);
    putAt(w, t.still, 0.0f, 300.0f);
    sim.push(cmd::markTarget(sim.tick(), px(0.0f, 300.0f), py(0.0f, 300.0f), 10));
    sim.step();
    sim.push(cmd::fireWeapon(sim.tick(), 0.0f));
    sim.step();
    CHECK(count(w, EventType::SalvoLaunched) == 1);
    CHECK(missiles(w) == 1);
  }
}

TEST_CASE("M5.8 missiles: homing missiles hit their mark with splash; salvo size multiplies") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  const auto strike = [&](int salvoNodes) {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db);
    if (salvoNodes > 0) {
      sim.push(cmd::debugGrantSkillPoints(sim.tick(), salvoNodes));
      for (int n = 0; n < salvoNodes; ++n) sim.push(cmd::unlockWeaponNode(sim.tick(), 0, n));
      sim.step();
    }
    const uint32_t a = putAt(w, t.still, 1.0f, 250.0f);
    const uint32_t near = putAt(w, t.still, 1.0f, 275.0f);  // 25 behind: inside splash 20 + size
    const uint32_t far = putAt(w, t.still, 1.0f, 340.0f);
    sim.push(cmd::markTarget(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 1));
    sim.push(cmd::fireWeapon(sim.tick(), 0.0f));
    stepN(sim, 30 * 4);
    CHECK(missiles(w) == 0);
    CHECK(count(w, EventType::WeaponFired) == 1 + salvoNodes);
    CHECK(kHuge - w.enemies.hp[a] == doctest::Approx(5.0f * static_cast<float>(1 + salvoNodes)));
    CHECK(kHuge - w.enemies.hp[near] == doctest::Approx(5.0f * static_cast<float>(1 + salvoNodes)));
    CHECK(w.enemies.hp[far] == doctest::Approx(kHuge));
  };
  strike(0);
  strike(2);  // salvo 3
}

TEST_CASE("M5.8 missiles: a missile follows a moving enemy") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  db.weapons[0].base[WeaponStat::Splash] = 0.0f;  // only a direct hit counts
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  const uint32_t m = putAt(w, t.mover, 2.0f, 380.0f);
  sim.push(cmd::markTarget(sim.tick(), w.enemies.posX[m], w.enemies.posY[m], 1));
  sim.push(cmd::fireWeapon(sim.tick(), 0.0f));
  stepN(sim, 30 * 4);
  CHECK(count(w, EventType::WeaponFired) == 1);
  CHECK(kHuge - w.enemies.hp[m] == doctest::Approx(5.0f));
}

TEST_CASE("M5.8 missiles: a mark whose enemy dies drops and refunds; marks end with the wave") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  const uint32_t f = putAt(w, t.frail, 0.5f, 200.0f);
  putAt(w, t.still, 2.5f, 200.0f);
  sim.push(cmd::markTarget(sim.tick(), w.enemies.posX[f], w.enemies.posY[f], 1));
  sim.push(cmd::markTarget(sim.tick(), px(2.5f, 200.0f), py(2.5f, 200.0f), 1));
  sim.step();
  REQUIRE(w.weapon.markCount == 2);
  CHECK(w.weapon.charges == 1);
  damageEnemy(w, f, 1000.0f, DamageType::Kinetic);  // killed by something else
  sim.step();
  CHECK(w.weapon.markCount == 1);
  CHECK(w.weapon.charges == 2);
  CHECK(w.weapon.markEnemy[0] != kInvalidIndex);
  CHECK(w.enemies.type[w.weapon.markEnemy[0]] == t.still);  // the swap-remove was followed
}

TEST_CASE("M5.8 missiles: waiting marks are dropped (and refunded) when the wave ends") {
  ContentDB db = tinyContent();
  addMissiles(db);
  WaveSetDef ws;
  ws.id = "tiny";
  ws.planet = 0;
  ws.sun = 0;
  WaveDef wave;
  wave.spawnSeconds = 1.0f;
  SpawnDef sp;
  sp.lane = 0;
  sp.enemy = kRed;
  sp.count = 1;
  wave.spawns.push_back(sp);
  ws.waves.push_back(wave);
  ws.waves.push_back(wave);
  db.waveSets.push_back(ws);
  SimConfig cfg = sandboxConfig(db);
  cfg.waveSet = static_cast<int16_t>(db.waveSets.size() - 1);
  Sim sim(cfg);
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, db.weapon_index("missiles")));
  sim.push(cmd::startWave(0));
  sim.step();
  sim.push(cmd::markTarget(sim.tick(), 0.0f, 300.0f, 1));  // a point mark
  sim.step();
  REQUIRE(w.weapon.markCount == 1);
  w.weapon.salvoTimer = 1000.0f;  // keep it waiting
  for (uint32_t i = 0; i < w.enemies.count; ++i) damageEnemy(w, i, 1000.0f, DamageType::Kinetic);
  int guard = 0;
  while (w.running() && guard++ < 30 * 30) {
    for (uint32_t i = 0; i < w.enemies.count; ++i) damageEnemy(w, i, 1000.0f, DamageType::Kinetic);
    sim.step();
  }
  sim.step();
  CHECK_FALSE(w.running());
  CHECK(w.weapon.markCount == 0);
  CHECK(w.weapon.charges == 3);
}

TEST_CASE("M5.8 missiles keep runs deterministic") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  const auto run = [&]() {
    Sim sim(sandboxConfig(db));
    pick(sim, db);
    for (int k = 0; k < 6; ++k) putAt(sim.world(), k % 2 ? t.mover : t.frail, 0.9f * static_cast<float>(k), 220.0f);
    for (int k = 0; k < 400; ++k) {
      if (k % 25 == 0) {
        const float a = 0.9f * static_cast<float>((k / 25) % 6);
        sim.push(cmd::markTarget(sim.tick(), px(a, 220.0f), py(a, 220.0f), 15));
      }
      if (k % 70 == 0) sim.push(cmd::fireWeapon(sim.tick(), 0.0f));
      sim.step();
    }
    CHECK(sim.world().weapon.missilesLaunched > 3);
    return sim.hash();
  };
  CHECK(run() == run());
  // Marks are part of the hash once one was placed.
  Sim a(sandboxConfig(db)), b(sandboxConfig(db));
  pick(a, db);
  pick(b, db);
  a.world().weapon.marksPlaced = b.world().weapon.marksPlaced = 1;
  CHECK(a.hash() == b.hash());
  b.world().weapon.salvoTimer = 0.5f;
  CHECK(a.hash() != b.hash());
}

TEST_CASE("M5.8 x M5.7: weapon cards (damage, cooldown, charges) apply to missiles and marks") {
  ContentDB db = tinyContent();
  const Types t = addMissiles(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  // As picked Honed Payload / Fast Reload / Extra Magazine cards would set them.
  w.cardMods.weaponDamageMult = 2.0f;
  w.cardMods.weaponCooldownMult = 0.5f;
  w.cardMods.weaponChargesAdd = 1.0f;
  pick(sim, db);
  const WeaponStats s = weaponStats(w);
  CHECK(s[WeaponStat::Damage] == doctest::Approx(10.0f));
  CHECK(s[WeaponStat::Cooldown] == doctest::Approx(1.5f));
  CHECK(w.weapon.charges == 4);  // the mark cap: 3 + 1
  const uint32_t a = putAt(w, t.still, 1.0f, 250.0f);
  for (int m = 0; m < 4; ++m) sim.push(cmd::markTarget(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 1));
  sim.step();
  CHECK(w.weapon.markCount == 4);
  sim.push(cmd::fireWeapon(sim.tick(), 0.0f));
  stepN(sim, 30 * 4);
  CHECK(missiles(w) == 0);
  CHECK(kHuge - w.enemies.hp[a] == doctest::Approx(4.0f * 10.0f));  // four missiles at 10
}
