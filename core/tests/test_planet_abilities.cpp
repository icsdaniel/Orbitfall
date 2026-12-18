// M5.4 planet ability framework on tiny worlds: the pick (once, before the
// first wave, then fixed for the run), the manual-fire rule, the light-charged
// cooldown (World::channel: the lit share of the panels), and each generic
// effect kind: Ring, Slow (enemies and falling objects), Push, StripShields;
// M5.5: Spin, Meteor (targeted) and LightArc.
#include <cmath>
#include <utility>

#include "doctest/doctest.h"
#include "sim/mathx.h"
#include "sim/sim.h"
#include "systems/enemies.h"
#include "systems/falling.h"
#include "systems/planet_abilities.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

namespace {

constexpr float kHuge = 1000.0f;

AbilityEffectDef effect(AbilityEffectKind kind, float reach, float amountOrDamage = 0.0f) {
  AbilityEffectDef fx;
  fx.kind = kind;
  fx.reach = reach;
  if (kind == AbilityEffectKind::Ring) fx.damage = amountOrDamage;
  else fx.amount = amountOrDamage;
  return fx;
}

// Tiny content plus abilities "ring" (reach 200, 4 damage over 2 s), "slow"
// (60% everywhere for 5 s, falling too), "pulse" (push 50 and strip shields
// within 150) and "short" (cooldown 3, slow), a target that never moves or
// dies (shielded variant too) and a falling object. Returns the target type.
int addAbilities(ContentDB& db) {
  AbilityDef a;
  a.id = "ring";
  a.cooldown = 30.0f;
  a.duration = 2.0f;
  a.effects = {effect(AbilityEffectKind::Ring, 200.0f, 4.0f)};
  db.abilities.push_back(a);
  a.id = "slow";
  a.duration = 5.0f;
  a.effects = {effect(AbilityEffectKind::Slow, 0.0f, 0.6f)};
  a.effects[0].falling = true;
  db.abilities.push_back(a);
  a.id = "pulse";
  a.duration = 0.5f;
  a.effects = {effect(AbilityEffectKind::Push, 150.0f, 50.0f), effect(AbilityEffectKind::StripShields, 150.0f)};
  db.abilities.push_back(a);
  a.id = "short";
  a.cooldown = 3.0f;
  a.duration = 1.0f;
  a.effects = {effect(AbilityEffectKind::Slow, 0.0f, 0.5f)};
  db.abilities.push_back(a);
  for (size_t i = 0; i < db.abilities.size(); ++i) db.abilityIds[db.abilities[i].id] = static_cast<int>(i);

  EnemyDef t = db.enemies[kRed];
  t.id = "target";
  t.hp = t.hpPerLayer = kHuge;
  t.speed = 0.0f;
  t.bounty = 0.0f;
  db.enemies.push_back(t);
  db.enemyIds[t.id] = static_cast<int>(db.enemies.size() - 1);
  t.id = "shielded";
  t.shield = 10.0f;
  t.traits = kTraitShielded;
  db.enemies.push_back(t);
  db.enemyIds[t.id] = static_cast<int>(db.enemies.size() - 1);

  FallingDef f;
  f.id = "rock";
  f.damage = 1.0f;
  f.speed = 50.0f;
  f.size = 5.0f;
  db.falling.push_back(f);
  db.fallingIds[f.id] = 0;
  return db.enemy_index("target");
}

uint32_t putAt(World& w, int type, float angle, float altitude) {
  const uint32_t i = spawnEnemy(w, type, 0);
  REQUIRE(i != kInvalidIndex);
  const float r = w.planet->radius + altitude;
  w.enemies.posX[i] = r * std::cos(angle);
  w.enemies.posY[i] = r * std::sin(angle);
  w.enemies.velX[i] = w.enemies.velY[i] = 0.0f;
  return i;
}

float distOf(const World& w, uint32_t i) {
  return std::sqrt(w.enemies.posX[i] * w.enemies.posX[i] + w.enemies.posY[i] * w.enemies.posY[i]);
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

void pick(Sim& sim, const ContentDB& db, const char* id) {
  sim.push(cmd::selectAbility(sim.tick(), db.ability_index(id)));
  sim.step();
  REQUIRE(sim.world().ability.def == db.ability_index(id));
}

}  // namespace

TEST_CASE("M5.4 abilities: nothing fires without a player command; cooldown refuses a second one") {
  ContentDB db = tinyContent();
  const int target = addAbilities(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  // A sandbox run is always in a wave, so the pick goes in on the first tick.
  sim.push(cmd::activateAbility(0));  // no pick yet
  pick(sim, db, "ring");
  CHECK(count(w, EventType::CommandRejected, RejectReason::NoAbility) == 1);
  const uint32_t t = putAt(w, target, 0.0f, 50.0f);
  stepN(sim, 30 * 40);
  CHECK(count(w, EventType::AbilityActivated) == 0);
  CHECK(w.enemies.hp[t] == doctest::Approx(kHuge));
  CHECK(w.ability.activations == 0);

  sim.push(cmd::activateAbility(sim.tick()));
  sim.push(cmd::activateAbility(sim.tick()));  // same tick: already firing
  sim.step();
  CHECK(count(w, EventType::AbilityActivated) == 1);
  CHECK(count(w, EventType::CommandRejected, RejectReason::ActiveNotReady) == 1);
  CHECK(w.ability.cooldown > 29.0f);
  stepN(sim, 30 * 5);
  CHECK(count(w, EventType::AbilityEnded) == 1);
  sim.push(cmd::activateAbility(sim.tick()));  // still cooling down
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::ActiveNotReady) == 2);
  CHECK(w.ability.activations == 1);
}

TEST_CASE("M5.4 abilities: the pick is made before the first wave and persists for the run") {
  ContentDB db = tinyContent();
  addAbilities(db);
  WaveSetDef ws;  // two tiny waves of two reds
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

  // Free to change the mind before the first wave; unknown ids are refused.
  sim.push(cmd::selectAbility(0, 0));
  sim.push(cmd::selectAbility(0, 2));
  sim.push(cmd::selectAbility(0, 9));
  sim.push(cmd::activateAbility(0));  // between waves: refused
  sim.step();
  CHECK(w.ability.def == 2);
  CHECK(count(w, EventType::AbilitySelected) == 2);
  CHECK(count(w, EventType::CommandRejected, RejectReason::InvalidChoice) == 1);
  CHECK(count(w, EventType::CommandRejected, RejectReason::WrongPhase) == 1);
  CHECK_FALSE(w.ability.locked);

  sim.push(cmd::startWave(sim.tick()));
  sim.step();
  REQUIRE(w.phase == Phase::Wave);
  CHECK(w.ability.locked);
  w.events.clear();
  sim.push(cmd::selectAbility(sim.tick(), 0));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::WrongPhase) == 1);
  CHECK(w.ability.def == 2);
  for (int k = 0; k < 30 * 120 && w.phase == Phase::Wave; ++k) sim.step();
  REQUIRE(w.phase == Phase::Intermission);
  sim.push(cmd::selectAbility(sim.tick(), 1));
  sim.step();
  CHECK(w.ability.def == 2);  // still the same ability for the second wave
}

TEST_CASE("M5.4 abilities: the cooldown is light-charged by the lit share of the panels") {
  ContentDB db = tinyContent();
  addAbilities(db);
  db.suns[0].speed = 0.0f;  // the beam stays on bearing 0
  // Ticks for "short" (cooldown 3 s) to come back with a panel on `slot`
  // (-1 = no panel).
  const auto ticksToReady = [&](int slot) {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    if (slot >= 0) sim.push(cmd::placeBuilding(0, slot, kPanel, 0.0f));
    pick(sim, db, "short");
    sim.push(cmd::activateAbility(sim.tick()));
    sim.step();
    REQUIRE(w.ability.cooldown > 0.0f);
    int ticks = 1;
    while (w.ability.cooldown > 0.0f && ticks < 30 * 60) {
      sim.step();
      ++ticks;
    }
    CHECK(count(w, EventType::AbilityReady) == 1);
    return ticks;
  };
  const int none = ticksToReady(-1);
  const int dark = ticksToReady(18);  // the night side
  const int lit = ticksToReady(0);    // under the sun: channel 1
  CHECK(none == doctest::Approx(3.0f * 30.0f).epsilon(0.03));
  CHECK(dark == none);
  CHECK(static_cast<float>(dark) / static_cast<float>(lit) == doctest::Approx(db.rules.lightChargeMult).epsilon(0.05));

  // Not light-charged: 1x whatever the light.
  db.abilities[static_cast<size_t>(db.ability_index("short"))].lightCharged = false;
  CHECK(ticksToReady(0) == none);
}

TEST_CASE("M5.4 x M5.7: lightCharge cards speed the lit ability cooldown too") {
  ContentDB db = tinyContent();
  addAbilities(db);
  db.suns[0].speed = 0.0f;
  const auto litRate = [&](float cardMult) {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    w.cardMods.lightChargeMult = cardMult;  // as a picked Sun Charged would set it
    sim.push(cmd::placeBuilding(0, 0, kPanel, 0.0f));
    pick(sim, db, "short");
    sim.step();
    REQUIRE(w.channel == doctest::Approx(1.0f));
    return abilityChargeRate(w);
  };
  CHECK(litRate(1.0f) == doctest::Approx(db.rules.lightChargeMult));
  CHECK(litRate(1.5f) == doctest::Approx(db.rules.lightChargeMult * 1.5f));
}

TEST_CASE("M5.4 abilities: Ring sweeps out to its reach and hits each enemy once") {
  ContentDB db = tinyContent();
  const int target = addAbilities(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db, "ring");
  const uint32_t nearT = putAt(w, target, 0.0f, 30.0f);
  const uint32_t edgeT = putAt(w, target, 1.0f, 180.0f);
  const uint32_t farT = putAt(w, target, 2.0f, 260.0f);  // beyond the reach (200 + size 8)
  const uint32_t mover = putAt(w, target, 3.0f, 120.0f);
  // Diving fast at the planet: it still meets the ring only once.
  w.enemies.velX[mover] = -std::cos(3.0f) * 60.0f;
  w.enemies.velY[mover] = -std::sin(3.0f) * 60.0f;
  sim.push(cmd::activateAbility(sim.tick()));
  sim.step();
  CHECK(abilityRingRadius(w, 0) > w.planet->radius);
  CHECK(abilityRingRadius(w, 0) < w.planet->radius + 10.0f);
  stepN(sim, 30);  // halfway: the ring at about 100 altitude
  CHECK(abilityRingRadius(w, 0) == doctest::Approx(w.planet->radius + 100.0f).epsilon(0.05));
  CHECK(w.enemies.hp[nearT] == doctest::Approx(kHuge - 4.0f));
  CHECK(w.enemies.hp[edgeT] == doctest::Approx(kHuge));  // not reached yet
  stepN(sim, 60);
  CHECK(w.ability.active == 0.0f);
  CHECK(abilityRingRadius(w, 0) == 0.0f);
  CHECK(w.enemies.hp[nearT] == doctest::Approx(kHuge - 4.0f));
  CHECK(w.enemies.hp[edgeT] == doctest::Approx(kHuge - 4.0f));
  CHECK(w.enemies.hp[farT] == doctest::Approx(kHuge));
  CHECK(w.enemies.hp[mover] == doctest::Approx(kHuge - 4.0f));
}

TEST_CASE("M5.4 abilities: Slow takes speed off enemies and falling objects while it runs") {
  ContentDB db = tinyContent();
  addAbilities(db);
  const auto travel = [&](bool fire) {
    Sim sim(sandboxConfig(db));
    World& w = sim.world();
    pick(sim, db, "slow");
    const uint32_t e = spawnEnemy(w, kRed, 0);
    const uint32_t f = spawnFalling(w, 0, 1.0f, 600.0f);
    REQUIRE(e != kInvalidIndex);
    REQUIRE(f != kInvalidIndex);
    if (fire) sim.push(cmd::activateAbility(sim.tick()));
    sim.step();  // the slow starts this tick (the enemy already moved)
    const float e1 = distOf(w, e);
    const float f1 = w.falling.dist[f];
    stepN(sim, 30 * 3);
    return std::make_pair(e1 - distOf(w, e), f1 - w.falling.dist[f]);
  };
  const auto normal = travel(false);
  const auto slowed = travel(true);
  CHECK(slowed.first == doctest::Approx(normal.first * 0.4f).epsilon(0.02));
  CHECK(slowed.second == doctest::Approx(normal.second * 0.4f).epsilon(0.02));

  // It ends with the ability: full speed again afterwards.
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db, "slow");
  const uint32_t e = spawnEnemy(w, kRed, 0);
  sim.push(cmd::activateAbility(sim.tick()));
  stepN(sim, 30 * 6);
  CHECK(w.ability.active == 0.0f);
  CHECK(speedFactor(w.enemies, e) == doctest::Approx(1.0f));
  CHECK(w.ability.fallingSlow == 0.0f);
}

TEST_CASE("M5.4 abilities: Push throws enemies in reach outward, StripShields breaks their shields") {
  ContentDB db = tinyContent();
  const int target = addAbilities(db);
  const int shielded = db.enemy_index("shielded");
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db, "pulse");
  const uint32_t nearT = putAt(w, target, 0.0f, 60.0f);
  const uint32_t nearS = putAt(w, shielded, 1.0f, 100.0f);
  const uint32_t farS = putAt(w, shielded, 2.0f, 300.0f);
  REQUIRE(w.enemies.shield[nearS] == doctest::Approx(10.0f));
  const float d0 = distOf(w, nearT), d1 = distOf(w, nearS), d2 = distOf(w, farS);
  sim.push(cmd::activateAbility(sim.tick()));
  sim.step();
  CHECK(distOf(w, nearT) == doctest::Approx(d0 + 50.0f));
  CHECK(distOf(w, nearS) == doctest::Approx(d1 + 50.0f));
  CHECK(distOf(w, farS) == doctest::Approx(d2));
  CHECK(w.enemies.shield[nearS] == 0.0f);
  CHECK((w.enemies.traits[nearS] & kTraitShielded) == 0u);
  CHECK(w.enemies.shield[farS] == doctest::Approx(10.0f));
  CHECK((w.enemies.traits[farS] & kTraitShielded) != 0u);
  CHECK(w.enemies.hp[nearT] == doctest::Approx(kHuge));  // no damage
  // Instant only: no second push while it "runs".
  stepN(sim, 30);
  CHECK(distOf(w, nearT) == doctest::Approx(d0 + 50.0f));
}

TEST_CASE("M5.4 abilities: same seed and commands give the same hash") {
  ContentDB db = tinyContent();
  addAbilities(db);
  const auto run = [&](bool fire) {
    Sim sim(sandboxConfig(db, 7));
    for (int k = 0; k < 4; ++k) spawnEnemy(sim.world(), kGreen, k % 2);
    sim.push(cmd::selectAbility(0, db.ability_index("ring")));
    if (fire) sim.push(cmd::activateAbility(30));
    stepN(sim, 30 * 6);
    return hashWorld(sim.world());
  };
  CHECK(run(true) == run(true));
  CHECK(run(true) != run(false));
}

// --- M5.5 Spin, Meteor and LightArc effects ---------------------------------

namespace {

// Abilities "spin" (top speed x2, acceleration x3 for 4 s), "meteor" (3
// meteors of 5 damage, blast 30, no spread, targets up to 300 altitude, over
// 1.5 s), "scatter" (8 meteors spread over 80) and "ridge" (lit arc +0.15 rad
// per side for 4 s).
void addM55(ContentDB& db) {
  AbilityDef a;
  a.id = "spin";
  a.cooldown = 20.0f;
  a.duration = 4.0f;
  AbilityEffectDef fx;
  fx.kind = AbilityEffectKind::Spin;
  fx.amount = 2.0f;
  fx.accel = 3.0f;
  a.effects = {fx};
  db.abilities.push_back(a);
  a.id = "meteor";
  a.duration = 1.5f;
  a.targeted = true;
  fx = AbilityEffectDef{};
  fx.kind = AbilityEffectKind::Meteor;
  fx.count = 3;
  fx.damage = 5.0f;
  fx.radius = 30.0f;
  fx.reach = 300.0f;
  a.effects = {fx};
  db.abilities.push_back(a);
  a.id = "scatter";
  a.effects[0].count = 8;
  a.effects[0].spread = 80.0f;
  db.abilities.push_back(a);
  a.id = "ridge";
  a.duration = 4.0f;
  a.targeted = false;
  fx = AbilityEffectDef{};
  fx.kind = AbilityEffectKind::LightArc;
  fx.amount = 0.15f;
  a.effects = {fx};
  db.abilities.push_back(a);
  for (size_t i = 0; i < db.abilities.size(); ++i) db.abilityIds[db.abilities[i].id] = static_cast<int>(i);
}

}  // namespace

TEST_CASE("M5.5 abilities: Spin boosts the planet's top spin and acceleration while it runs") {
  ContentDB db = tinyContent();
  addAbilities(db);
  addM55(db);
  const float top = db.planets[0].rotMaxSpeed, accel = db.planets[0].rotAccel;
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db, "spin");
  sim.push(cmd::rotateInput(sim.tick(), 1.0f));
  stepN(sim, 30 * 2);
  CHECK(w.planetAngVel == doctest::Approx(top));  // capped without the boost
  sim.push(cmd::activateAbility(sim.tick()));
  sim.step();  // fires at the end of this tick; the planet feels it next tick
  CHECK(w.ability.spinSpeedMult == doctest::Approx(2.0f));
  CHECK(w.ability.spinAccelMult == doctest::Approx(3.0f));
  const float v0 = w.planetAngVel;
  sim.step();
  CHECK(w.planetAngVel - v0 == doctest::Approx(3.0f * accel * kFixedDt));
  stepN(sim, 30);
  CHECK(w.planetAngVel == doctest::Approx(2.0f * top));
  stepN(sim, 30 * 3);
  CHECK(w.ability.active == 0.0f);
  CHECK(w.ability.spinSpeedMult == 1.0f);
  // It bleeds back to the normal top speed at the normal acceleration.
  sim.step();
  CHECK(w.planetAngVel > top);
  CHECK(w.planetAngVel < 2.0f * top);
  stepN(sim, 30);
  CHECK(w.planetAngVel == doctest::Approx(top));

  // M5.7: stacks with the rotationSpeed card multiplier.
  Sim card(sandboxConfig(db));
  World& cw = card.world();
  cw.cardMods.rotSpeedMult = 1.5f;  // as a picked rotation card would set it
  pick(card, db, "spin");
  card.push(cmd::rotateInput(card.tick(), -1.0f));
  card.push(cmd::activateAbility(card.tick()));
  stepN(card, 30 * 2);
  CHECK(cw.planetAngVel == doctest::Approx(-3.0f * top));
}

TEST_CASE("M5.5 abilities: Meteor strikes the commanded point over the duration, area damage") {
  ContentDB db = tinyContent();
  const int target = addAbilities(db);
  addM55(db);
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  pick(sim, db, "meteor");
  const float pi2 = 1.5707963f;
  const uint32_t hit = putAt(w, target, pi2, 150.0f);         // on the target point
  const uint32_t edge = putAt(w, target, pi2 + 0.1f, 150.0f);  // 25 away: blast 30 + size reaches it
  const uint32_t miss = putAt(w, target, pi2 + 0.6f, 150.0f);  // far outside the blast
  const uint32_t other = putAt(w, target, -pi2, 150.0f);
  // Targeted: no point, no fire (and no cooldown spent).
  sim.push(cmd::activateAbility(sim.tick()));
  sim.step();
  CHECK(count(w, EventType::CommandRejected, RejectReason::NoTarget) == 1);
  CHECK(w.ability.cooldown == 0.0f);
  CHECK(w.ability.activations == 0);

  const float ty = w.planet->radius + 150.0f;
  sim.push(cmd::activateAbilityAt(sim.tick(), 0.0f, ty));
  sim.step();
  CHECK(count(w, EventType::AbilityActivated) == 1);
  CHECK(w.ability.targetX == doctest::Approx(0.0f));
  CHECK(w.ability.targetY == doctest::Approx(ty));
  CHECK(count(w, EventType::MeteorStruck) == 0);  // still falling
  stepN(sim, 20);  // 0.7 s: the first of three (one per 0.5 s) has landed
  CHECK(count(w, EventType::MeteorStruck) == 1);
  CHECK(w.enemies.hp[hit] == doctest::Approx(kHuge - 5.0f));
  stepN(sim, 30 * 2);
  CHECK(w.ability.active == 0.0f);
  CHECK(count(w, EventType::MeteorStruck) == 3);  // every meteor lands, none twice
  CHECK(w.enemies.hp[hit] == doctest::Approx(kHuge - 15.0f));
  CHECK(w.enemies.hp[edge] == doctest::Approx(kHuge - 15.0f));
  CHECK(w.enemies.hp[miss] == doctest::Approx(kHuge));
  CHECK(w.enemies.hp[other] == doctest::Approx(kHuge));

  // A point beyond the reach is pulled in along its bearing, one inside the
  // planet out to the surface.
  Sim far(sandboxConfig(db));
  pick(far, db, "meteor");
  far.push(cmd::activateAbilityAt(far.tick(), 3000.0f, 0.0f));
  far.step();
  CHECK(far.world().ability.targetX == doctest::Approx(far.world().planet->radius + 300.0f));
  CHECK(far.world().ability.targetY == doctest::Approx(0.0f));
  Sim in(sandboxConfig(db));
  pick(in, db, "meteor");
  in.push(cmd::activateAbilityAt(in.tick(), 0.0f, -10.0f));
  in.step();
  CHECK(in.world().ability.targetY == doctest::Approx(-in.world().planet->radius));
}

TEST_CASE("M5.5 abilities: Meteor scatter is a fixed pattern around the target") {
  ContentDB db = tinyContent();
  addAbilities(db);
  addM55(db);
  const AbilityEffectDef& fx = db.abilities[static_cast<size_t>(db.ability_index("scatter"))].effects[0];
  float x = 0.0f, y = 0.0f;
  abilityMeteorPoint(fx, 0, 10.0f, 20.0f, x, y);
  CHECK(x == doctest::Approx(10.0f));  // the first lands on the target
  CHECK(y == doctest::Approx(20.0f));
  for (int k = 1; k < fx.count; ++k) {
    abilityMeteorPoint(fx, k, 10.0f, 20.0f, x, y);
    const float d = std::sqrt((x - 10.0f) * (x - 10.0f) + (y - 20.0f) * (y - 20.0f));
    CHECK(d > 0.0f);
    CHECK(d <= fx.spread);
  }
  CHECK(abilityMeteorsStruck(fx, 1.5f, 0.0f) == 0);
  CHECK(abilityMeteorsStruck(fx, 1.5f, 0.75f) == 4);
  CHECK(abilityMeteorsStruck(fx, 1.5f, 1.5f) == 8);

  // Same seed and commands (with a target) give the same hash; another target another.
  const auto run = [&](float tx) {
    Sim sim(sandboxConfig(db, 5));
    for (int k = 0; k < 6; ++k) spawnEnemy(sim.world(), kGreen, k % 2);
    sim.push(cmd::selectAbility(0, db.ability_index("scatter")));
    sim.push(cmd::activateAbilityAt(30, tx, 160.0f));
    stepN(sim, 30 * 4);
    return hashWorld(sim.world());
  };
  CHECK(run(40.0f) == run(40.0f));
  CHECK(run(40.0f) != run(-40.0f));
}

TEST_CASE("M5.5 abilities: LightArc lights the slots past the beam's edge while it runs") {
  ContentDB db = tinyContent();
  addAbilities(db);
  addM55(db);
  db.suns[0].speed = 0.0f;  // the beam stays on bearing 0; slots are 10 deg apart, lit to 44.8 deg
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  sim.push(cmd::placeBuilding(0, 5, kPanel, 0.0f));   // 50 deg: just past the edge
  sim.push(cmd::placeBuilding(0, 18, kPanel, 0.0f));  // night side
  pick(sim, db, "ridge");
  sim.step();
  CHECK((w.slots[5].flags & kSlotLit) == 0);
  CHECK(w.channel == 0.0f);
  CHECK(w.incomePerSecond == 0.0f);
  sim.push(cmd::activateAbility(sim.tick()));
  stepN(sim, 2);
  CHECK(w.ability.litArcBonus == doctest::Approx(0.15f));
  CHECK((w.slots[5].flags & kSlotLit) != 0);
  CHECK((w.slots[6].flags & kSlotLit) == 0);  // 60 deg: beyond the ridge too
  CHECK((w.slots[31].flags & kSlotLit) != 0);  // -50 deg: both edges
  CHECK((w.slots[18].flags & kSlotLit) == 0);
  CHECK(w.channel > 0.0f);  // the panel there counts: income and a faster recharge
  CHECK(w.incomePerSecond > 0.0f);
  CHECK(abilityChargeRate(w) > 1.0f);
  stepN(sim, 30 * 4);
  CHECK(w.ability.active == 0.0f);
  CHECK((w.slots[5].flags & kSlotLit) == 0);
  CHECK(w.incomePerSecond == 0.0f);
}
