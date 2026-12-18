// M5.9 Orbital Gun (orbit weapons) on tiny worlds: the satellite turns with
// the planet at a player-set altitude; data curves map the altitude to sweep
// speed, reach and damage; it fires only on a command (FireWeaponAt inside
// its arc, or FireWeapon along the barrel; Q2), after the barrel slews onto
// the target; its recharge is light-charged by the satellite's own light
// (beam, planet shadow, casters between it and the sun); determinism.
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
constexpr float kDegF = kPi / 180.0f;

struct Types {
  int still;    // never moves, never dies
  int blocker;  // a still shadow caster
  int frail;    // dies to one shot
};

// Tiny content plus "gun": an orbit weapon. Altitude 20..200 (start 100),
// arc 90 deg, range 200, damage 5, cooldown 3, 2 charges. Curves: sweep 90 ->
// 45 deg/s, reach x1 -> x2, damage x2 -> x1 from altitude 0 to 200.
Types addGun(ContentDB& db) {
  WeaponDef w;
  w.id = "gun";
  w.aim = WeaponAim::Free;
  w.damageType = DamageType::Kinetic;
  w.orbit = true;
  w.minAltitude = 20.0f;
  w.startAltitude = 100.0f;
  w.sweepCurve = {{0.0f, 90.0f * kDegF}, {200.0f, 45.0f * kDegF}};
  w.reachCurve = {{0.0f, 1.0f}, {200.0f, 2.0f}};
  w.damageCurve = {{0.0f, 2.0f}, {200.0f, 1.0f}};
  w.base[WeaponStat::Damage] = 5.0f;
  w.base[WeaponStat::Cooldown] = 3.0f;
  w.base[WeaponStat::Charges] = 2.0f;
  w.base[WeaponStat::Range] = 200.0f;
  w.base[WeaponStat::Altitude] = 200.0f;
  w.base[WeaponStat::Arc] = 90.0f;
  w.base[WeaponStat::Sweep] = 1.0f;
  const WeaponStat stats[kWeaponBranches] = {WeaponStat::Damage, WeaponStat::Charges, WeaponStat::Altitude};
  for (int b = 0; b < kWeaponBranches; ++b) {
    WeaponBranchDef branch;
    branch.id = "b" + std::to_string(b);
    for (int n = 0; n < kWeaponNodes; ++n) {
      WeaponNodeDef node;
      node.id = branch.id + "n" + std::to_string(n);
      WeaponModifier m;
      m.stat = stats[b];
      m.op = ModOp::Add;
      m.value = b == 2 ? 50.0f : 1.0f;
      node.mods.push_back(m);
      branch.nodes.push_back(node);
    }
    w.branches.push_back(branch);
  }
  db.weapons.push_back(w);
  db.weaponIds[w.id] = static_cast<int>(db.weapons.size() - 1);
  db.rules.weapons.mount = 0.0f;  // the satellite faces the sun (at 0) unless a test turns it

  Types t{};
  EnemyDef e = db.enemies[kRed];
  e.id = "still";
  e.hp = e.hpPerLayer = kHuge;
  e.speed = 0.0f;
  e.bounty = 0.0f;
  db.enemies.push_back(e);
  t.still = static_cast<int>(db.enemies.size() - 1);
  e.id = "blocker";
  e.shadowCaster = true;
  e.size = 30.0f;
  db.enemies.push_back(e);
  t.blocker = static_cast<int>(db.enemies.size() - 1);
  e = db.enemies[kRed];
  e.id = "frail";
  e.speed = 0.0f;
  db.enemies.push_back(e);
  t.frail = static_cast<int>(db.enemies.size() - 1);
  for (size_t i = 0; i < db.enemies.size(); ++i) db.enemyIds[db.enemies[i].id] = static_cast<int>(i);
  return t;
}

uint32_t putXY(World& w, int type, float x, float y) {
  const uint32_t i = spawnEnemy(w, type, 0);
  REQUIRE(i != kInvalidIndex);
  w.enemies.posX[i] = x;
  w.enemies.posY[i] = y;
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

void pick(Sim& sim, const ContentDB& db) {
  sim.push(cmd::selectWeapon(0, db.weapon_index("gun")));
  sim.step();
  REQUIRE(sim.world().weapon.def == db.weapon_index("gun"));
}

// A point `dist` from the satellite, `off` rad off its normal.
float sx(const World& w, float off, float dist) {
  const OrbitalState o = orbitalState(w);
  return o.x + dist * std::cos(o.normal + off);
}
float sy(const World& w, float off, float dist) {
  const OrbitalState o = orbitalState(w);
  return o.y + dist * std::sin(o.normal + off);
}

}  // namespace

TEST_CASE("M5.9 orbital gun: altitude maps to sweep, reach and damage as the curves say") {
  ContentDB db = tinyContent();
  addGun(db);
  const WeaponDef& def = db.weapons[static_cast<size_t>(db.weapon_index("gun"))];
  const uint8_t none[kWeaponBranches] = {};
  const WeaponStats base = weaponStats(def, none, 0.1f);
  const OrbitalState low = orbitalStatsAt(def, base, 20.0f);
  const OrbitalState mid = orbitalStatsAt(def, base, 100.0f);
  const OrbitalState high = orbitalStatsAt(def, base, 200.0f);
  CHECK(low.sweep == doctest::Approx(85.5f * kDegF));
  CHECK(mid.sweep == doctest::Approx(67.5f * kDegF));
  CHECK(high.sweep == doctest::Approx(45.0f * kDegF));
  CHECK(low.reach == doctest::Approx(220.0f));
  CHECK(mid.reach == doctest::Approx(300.0f));
  CHECK(high.reach == doctest::Approx(400.0f));
  CHECK(low.damage == doctest::Approx(9.5f));
  CHECK(mid.damage == doctest::Approx(7.5f));
  CHECK(high.damage == doctest::Approx(5.0f));
  CHECK(mid.halfArc == doctest::Approx(45.0f * kDegF));
  // Clamped to [minAltitude, stats.altitude].
  CHECK(orbitalStatsAt(def, base, 0.0f).altitude == doctest::Approx(20.0f));
  CHECK(orbitalStatsAt(def, base, 999.0f).altitude == doctest::Approx(200.0f));

  // In a run: the start altitude, SetWeaponAltitude (clamped), the satellite's place.
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  CHECK(w.weapon.altitude == doctest::Approx(100.0f));
  OrbitalState o = orbitalState(w);
  CHECK(o.x == doctest::Approx(200.0f));
  CHECK(o.y == doctest::Approx(0.0f).epsilon(1e-3));
  sim.push(cmd::setWeaponAltitude(sim.tick(), 500.0f));
  sim.step();
  CHECK(w.weapon.altitude == doctest::Approx(200.0f));
  CHECK(orbitalState(w).reach == doctest::Approx(400.0f));
  sim.push(cmd::setWeaponAltitude(sim.tick(), 20.0f));
  sim.step();
  o = orbitalState(w);
  CHECK(o.sweep == doctest::Approx(low.sweep));
  CHECK(o.reach == doctest::Approx(low.reach));
  CHECK(o.damage == doctest::Approx(low.damage));
  // A tree node raises the cap (altitude +50): the slider goes higher.
  sim.push(cmd::debugGrantSkillPoints(sim.tick(), 1));
  sim.push(cmd::unlockWeaponNode(sim.tick(), 2, 0));
  sim.push(cmd::setWeaponAltitude(sim.tick(), 500.0f));
  sim.step();
  CHECK(w.weapon.altitude == doctest::Approx(250.0f));
  // The satellite turns with the planet.
  w.planetRotation = 1.0f;
  o = orbitalState(w);
  CHECK(o.normal == doctest::Approx(1.0f));
  CHECK(o.x == doctest::Approx(350.0f * std::cos(1.0f)));
  CHECK(o.y == doctest::Approx(350.0f * std::sin(1.0f)));
}

TEST_CASE("M5.9 orbital gun: SetWeaponAltitude is refused without an orbit weapon") {
  ContentDB db = tinyContent();
  addGun(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  sim.push(cmd::setWeaponAltitude(0, 50.0f));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::NoWeapon) == 1);
}

TEST_CASE("M5.9 orbital gun: nothing fires without a command") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  const uint32_t a = putXY(w, t.still, sx(w, 0.0f, 80.0f), sy(w, 0.0f, 80.0f));
  stepN(sim, 30 * 20);
  CHECK(count(w, EventType::WeaponFired) == 0);
  CHECK(w.weapon.shotsFired == 0);
  CHECK(w.enemies.hp[a] == doctest::Approx(kHuge));
}

TEST_CASE("M5.9 orbital gun: fires only inside its arc and reach, after the barrel slews on") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  sim.push(cmd::setWeaponAltitude(sim.tick(), 20.0f));  // sweep 85.5 deg/s, reach 220, damage 9.5
  sim.step();
  // Outside the arc (60 deg off the normal, the arc is +-45): refused.
  const uint32_t out = putXY(w, t.still, sx(w, 60.0f * kDegF, 100.0f), sy(w, 60.0f * kDegF, 100.0f));
  sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[out], w.enemies.posY[out], 5));
  // Inside the arc but beyond the reach: refused.
  sim.push(cmd::fireWeaponAt(sim.tick(), sx(w, 0.0f, 300.0f), sy(w, 0.0f, 300.0f), 5));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::OutOfArc) == 1);
  CHECK(count(w, EventType::CommandRejected, RejectReason::OutOfRange) == 1);
  CHECK(w.weapon.charges == 2);
  CHECK(w.weapon.orbitCount == 0);
  // Inside: a charge goes at once, the shot when the barrel arrives (40 deg at 85.5 deg/s).
  const uint32_t a = putXY(w, t.still, sx(w, 40.0f * kDegF, 150.0f), sy(w, 40.0f * kDegF, 150.0f));
  sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[a] + 3.0f, w.enemies.posY[a], 10));
  sim.step();
  CHECK(w.weapon.charges == 1);
  CHECK(w.weapon.orbitCount == 1);
  CHECK(w.weapon.orbitEnemy[0] == a);
  int ticks = 1;
  while (count(w, EventType::WeaponFired) == 0 && ticks < 300) {
    sim.step();
    ++ticks;
  }
  CHECK(static_cast<float>(ticks) == doctest::Approx(40.0f / 85.5f * 30.0f).epsilon(0.1));
  CHECK(w.weapon.aim == doctest::Approx(40.0f * kDegF).epsilon(0.02));
  CHECK(kHuge - w.enemies.hp[a] == doctest::Approx(9.5f));
  CHECK(w.weapon.shotsFired == 1);
  // FireWeapon (X / FIRE) fires along the barrel as it points: the same enemy.
  sim.push(cmd::fireWeapon(sim.tick(), 2.0f));
  sim.step();
  CHECK(kHuge - w.enemies.hp[a] == doctest::Approx(19.0f));
  CHECK(w.weapon.charges == 0);
  sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 10));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::ActiveNotReady) == 1);
}

TEST_CASE("M5.9 orbital gun: higher altitude reaches further and hits softer") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  const auto hitAt = [&](float altitude, float dist) {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db);
    sim.push(cmd::setWeaponAltitude(sim.tick(), altitude));
    sim.step();
    const uint32_t a = putXY(w, t.still, sx(w, 0.0f, dist), sy(w, 0.0f, dist));
    sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 5));
    stepN(sim, 5);
    return kHuge - w.enemies.hp[a];
  };
  CHECK(hitAt(20.0f, 200.0f) == doctest::Approx(9.5f));
  CHECK(hitAt(200.0f, 200.0f) == doctest::Approx(5.0f));
  CHECK(hitAt(20.0f, 330.0f) == doctest::Approx(0.0f));  // beyond reach 220 (+ size)
  CHECK(hitAt(200.0f, 330.0f) == doctest::Approx(5.0f));
}

TEST_CASE("M5.9 orbital gun: the satellite recharges faster in the beam than in shade") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  // Ticks to get one charge back after both are spent, with the satellite at
  // `mount` (sun at 0) and optionally a caster at (bx, 0).
  const auto regen = [&](float mount, float blockerX, float altitude) {
    db.rules.weapons.mount = mount;
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db);
    sim.push(cmd::setWeaponAltitude(sim.tick(), altitude));
    sim.step();
    if (blockerX > 0.0f) putXY(w, t.blocker, blockerX, 0.0f);
    const uint32_t a = putXY(w, t.still, sx(w, 0.0f, 50.0f), sy(w, 0.0f, 50.0f));
    sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 5));
    sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 5));
    sim.step();
    REQUIRE(w.weapon.charges == 0);
    int ticks = 0;
    while (w.weapon.charges < 1 && ticks < 30 * 60) {
      sim.step();
      ++ticks;
    }
    return ticks;
  };
  const int beam = regen(0.0f, 0.0f, 100.0f);
  const int night = regen(kPi, 0.0f, 100.0f);       // behind the planet
  const int shaded = regen(0.0f, 400.0f, 100.0f);   // a caster between it and the sun
  CHECK(night == doctest::Approx(3.0f * 30.0f).epsilon(0.05));
  CHECK(shaded == doctest::Approx(night).epsilon(0.05));
  CHECK(static_cast<float>(night) / static_cast<float>(beam) == doctest::Approx(db.rules.lightChargeMult).epsilon(0.05));
  // The satellite's own light, not the rim's: a caster at x = 150 shades the
  // rim mount (x = 100) but sits below a satellite at altitude 100 (x = 200).
  const int above = regen(0.0f, 150.0f, 100.0f);
  CHECK(above == doctest::Approx(beam).epsilon(0.05));
}

TEST_CASE("M5.9 orbital gun: pointLit follows the beam, the planet's shadow and casters") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  sim.step();
  const float half = 0.5f * w.beamWidth();
  CHECK(pointLit(w, 300.0f, 0.0f));
  CHECK(pointLit(w, 300.0f, half - 1.0f));
  CHECK_FALSE(pointLit(w, 300.0f, half + 1.0f));
  CHECK_FALSE(pointLit(w, -300.0f, 0.0f));  // behind the planet
  putXY(w, t.blocker, 500.0f, 0.0f);
  CHECK_FALSE(pointLit(w, 300.0f, 10.0f));
  CHECK(pointLit(w, 600.0f, 10.0f));  // in front of the caster
}

TEST_CASE("M5.9 orbital gun: a waiting shot follows its enemy") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db);
  sim.push(cmd::setWeaponAltitude(sim.tick(), 200.0f));  // slow sweep: 45 deg/s
  sim.step();
  const uint32_t a = putXY(w, t.still, sx(w, 40.0f * kDegF, 150.0f), sy(w, 40.0f * kDegF, 150.0f));
  sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 5));
  sim.step();
  REQUIRE(w.weapon.orbitCount == 1);
  w.enemies.posY[a] -= 30.0f;  // it moved: the shot follows and still hits
  sim.step();
  CHECK(w.weapon.orbitX[0] == doctest::Approx(w.enemies.posX[a]));
  CHECK(w.weapon.orbitY[0] == doctest::Approx(w.enemies.posY[a]));
  stepN(sim, 30);
  CHECK(w.weapon.orbitCount == 0);
  CHECK(kHuge - w.enemies.hp[a] == doctest::Approx(5.0f));
}

TEST_CASE("M5.9 orbital gun: waiting shots are dropped (and refunded) when the wave ends") {
  ContentDB db = tinyContent();
  addGun(db);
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
  sim.push(cmd::selectWeapon(0, db.weapon_index("gun")));
  sim.push(cmd::setWeaponAltitude(0, 200.0f));
  sim.push(cmd::startWave(0));
  sim.step();
  sim.push(cmd::fireWeaponAt(sim.tick(), sx(w, 44.0f * kDegF, 100.0f), sy(w, 44.0f * kDegF, 100.0f), 1));
  sim.step();
  REQUIRE(w.weapon.orbitCount == 1);
  CHECK(w.weapon.charges == 1);
  w.weapon.aim = -44.0f * kDegF;  // far from the target: it keeps waiting
  for (uint32_t i = 0; i < w.enemies.count; ++i) damageEnemy(w, i, 1000.0f, DamageType::Kinetic);
  int guard = 0;
  while (w.running() && guard++ < 30 * 30) {
    for (uint32_t i = 0; i < w.enemies.count; ++i) damageEnemy(w, i, 1000.0f, DamageType::Kinetic);
    if (w.weapon.orbitCount > 0) w.weapon.aim = -44.0f * kDegF;
    w.weapon.recharge = 1000.0f;  // no recharge: a charge back can only be the refund
    sim.step();
  }
  sim.step();
  CHECK_FALSE(w.running());
  CHECK(w.weapon.orbitCount == 0);
  CHECK(w.weapon.charges == 2);
}

TEST_CASE("M5.9 orbital gun keeps runs deterministic") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  const auto run = [&]() {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db);
    for (int k = 0; k < 6; ++k) {
      const float off = (static_cast<float>(k) - 2.5f) * 12.0f * kDegF;
      putXY(w, k % 2 ? t.still : t.frail, sx(w, off, 120.0f), sy(w, off, 120.0f));
    }
    for (int k = 0; k < 400; ++k) {
      if (k % 20 == 0) {
        const float off = (static_cast<float>((k / 20) % 6) - 2.5f) * 12.0f * kDegF;
        sim.push(cmd::fireWeaponAt(sim.tick(), sx(w, off, 120.0f), sy(w, off, 120.0f), 15));
      }
      if (k % 50 == 0) sim.push(cmd::setWeaponAltitude(sim.tick(), 20.0f + static_cast<float>(k % 180)));
      if (k % 90 == 0) sim.push(cmd::fireWeapon(sim.tick(), 0.0f));
      if (k % 7 == 0) sim.push(cmd::rotateInput(sim.tick(), 0.5f));
      sim.step();
    }
    CHECK(w.weapon.shotsFired > 3);
    return sim.hash();
  };
  CHECK(run() == run());
  Sim a(sandboxConfig(db)), b(sandboxConfig(db));
  pick(a, db);
  pick(b, db);
  CHECK(a.hash() == b.hash());
  b.world().weapon.altitude = 150.0f;  // the altitude is hashed for orbit weapons
  CHECK(a.hash() != b.hash());
}

TEST_CASE("M5.9 x M5.7: weapon cards (damage, cooldown, charges) apply to the orbital gun") {
  ContentDB db = tinyContent();
  const Types t = addGun(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  w.cardMods.weaponDamageMult = 2.0f;
  w.cardMods.weaponCooldownMult = 0.5f;
  w.cardMods.weaponChargesAdd = 1.0f;
  pick(sim, db);
  CHECK(w.weapon.charges == 3);
  CHECK(weaponStats(w)[WeaponStat::Cooldown] == doctest::Approx(1.5f));
  CHECK(orbitalState(w).damage == doctest::Approx(15.0f));  // 5 x 1.5 (altitude 100) x 2
  const uint32_t a = putXY(w, t.still, sx(w, 0.0f, 100.0f), sy(w, 0.0f, 100.0f));
  sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[a], w.enemies.posY[a], 5));
  stepN(sim, 3);
  CHECK(kHuge - w.enemies.hp[a] == doctest::Approx(15.0f));
}
