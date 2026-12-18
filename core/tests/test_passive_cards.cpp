// M5.7 acceptance (sim part): every shipped card changes the stat it names,
// measured through the system that owns the number (a fresh world without
// the card vs one with it), plus the planetRegen and interest rules on tiny
// worlds. Data-driven over content/cards, but each card's every effect is
// asserted (CAPTURE names the card).
#include <cmath>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/buildings.h"
#include "systems/cards.h"
#include "systems/drills.h"
#include "systems/falling.h"
#include "systems/sectors.h"
#include "systems/systems.h"
#include "systems/towers.h"
#include "systems/upgrades.h"
#include "systems/weapons.h"
#include "tiny_content.h"

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

using namespace orbitfall;

namespace {

void take(World& w, int c) {
  w.cardOffer[0] = static_cast<int16_t>(c);
  w.cardOfferCount = 1;
  REQUIRE(pickCard(w, 0, c));
}

int firstBuilding(const ContentDB& db, BuildingKind kind, bool needActive = false) {
  for (size_t b = 0; b < db.buildings.size(); ++b)
    if (db.buildings[b].kind == kind && db.buildings[b].layer != BuildingLayer::Elevated &&
        (!needActive || db.buildings[b].hasActive))
      return static_cast<int>(b);
  return kNoIndex;
}

// A fresh world on `waveSet` with `card` taken (-1 = none) and lots of stardust.
void freshWorld(World& w, const ContentDB& db, const char* waveSet, int card) {
  const int set = db.wave_set_index(waveSet);
  REQUIRE(set != kNoIndex);
  initWorld(w, db, static_cast<uint32_t>(set), 5);
  w.stardust = 100000.0f;
  if (card >= 0) take(w, card);
}

// The number a world stat produces in its system, with or without `card`.
float probe(const ContentDB& db, CardStat stat, int card) {
  World w;
  switch (stat) {
    case CardStat::BeamWidth:
      freshWorld(w, db, "m1", card);
      return w.beamWidth();
    case CardStat::RotationSpeed: {  // speed after one tick from rest (accel), then the top speed
      freshWorld(w, db, "m1", card);
      w.rotateInput = 1.0f;
      planetRotation(w, kFixedDt);
      const float accel = w.planetAngVel;
      for (int i = 0; i < 300; ++i) planetRotation(w, kFixedDt);
      const float top = w.planetAngVel;
      CHECK(top / accel == doctest::Approx(w.planet->rotMaxSpeed / (w.planet->rotAccel * kFixedDt)));
      return top;
    }
    case CardStat::ShieldWidth: {  // the widest bearing off the shield's centre it still covers
      freshWorld(w, db, "m1", card);
      const int shield = firstBuilding(db, BuildingKind::Shield);
      REQUIRE(shield != kNoIndex);
      REQUIRE(placeBuilding(w, 0, shield, 0.0f));
      const float centre = w.siteAngle(0) + w.planetRotation;
      float covered = 0.0f;
      for (int step = 1; step < 3600; ++step) {
        const float off = static_cast<float>(step) * 0.05f * orbitfall_test::kDeg;
        if (shieldCovering(w, centre + off) != 0) break;
        covered = off;
      }
      return 2.0f * covered;
    }
    case CardStat::ShieldEnergy: {  // a new shield is placed full
      freshWorld(w, db, "m1", card);
      const int shield = firstBuilding(db, BuildingKind::Shield);
      REQUIRE(placeBuilding(w, 0, shield, 0.0f));
      return w.slots[0].energy;
    }
    case CardStat::DrillHeat: {  // heat one overloaded drill gains in a second (no coolers)
      ContentDB hot = db;
      hot.rules.instability.threshold = -1.0f;  // always over the threshold
      freshWorld(w, hot, "m1", card);
      const int drill = firstBuilding(hot, BuildingKind::Drill);
      REQUIRE(placeBuilding(w, 0, drill, 0.0f));
      w.phase = Phase::Wave;
      drills(w, 0.5f);
      return w.slots[0].heat;
    }
    case CardStat::Cooling: {
      freshWorld(w, db, "m1", card);
      const int cooler = firstBuilding(db, BuildingKind::Cooler);
      REQUIRE(placeBuilding(w, 0, cooler, 0.0f));
      return coolerCooling(w, 0);
    }
    case CardStat::ActiveCooldown: {  // cooldown set by firing a tower's active
      freshWorld(w, db, "m1", card);
      const int tower = firstBuilding(db, BuildingKind::Tower, true);
      REQUIRE(placeBuilding(w, 0, tower, 0.0f));
      w.phase = Phase::Wave;
      REQUIRE(activateBuilding(w, 0));
      return w.slots[0].activeCooldown;
    }
    case CardStat::LightCharge: {  // cooldown a lit, unshaded active sheds in a tick
      freshWorld(w, db, "m1", card);
      const int tower = firstBuilding(db, BuildingKind::Tower, true);
      REQUIRE(placeBuilding(w, 0, tower, 0.0f));
      w.phase = Phase::Wave;
      w.slots[0].activeCooldown = 100.0f;
      w.slots[0].flags = static_cast<uint8_t>((w.slots[0].flags | kSlotLit) & ~kSlotShaded);
      abilities(w, kFixedDt);
      return 100.0f - w.slots[0].activeCooldown;
    }
    case CardStat::WeaponDamage:
    case CardStat::WeaponCooldown:
    case CardStat::WeaponCharges: {
      freshWorld(w, db, "m1", card);
      REQUIRE(selectWeapon(w, 0));
      const WeaponStats s = weaponStats(w);
      if (stat == CardStat::WeaponCharges) {
        CHECK(static_cast<float>(w.weapon.charges) == s[WeaponStat::Charges]);  // a pick refills
        return s[WeaponStat::Charges];
      }
      return s[stat == CardStat::WeaponDamage ? WeaponStat::Damage : WeaponStat::Cooldown];
    }
    case CardStat::PlanetRegen: {  // HP healed in one second of a wave
      freshWorld(w, db, "m1", card);
      w.phase = Phase::Wave;
      w.planetHp = 10.0f;
      cardRegen(w, 1.0f);
      return w.planetHp - 10.0f;
    }
    case CardStat::ScoutCost: {  // stardust a scout takes
      freshWorld(w, db, "m4_sector", card);
      REQUIRE(w.enemyPlanetCount > 0);
      const float before = w.stardust;
      REQUIRE(scoutEnemyPlanet(w, 0));
      return before - w.stardust;
    }
    case CardStat::XpGain: {
      freshWorld(w, db, "m1", card);
      const float before = w.xp;
      gainXp(w, 1.0f);
      return w.xp - before;
    }
    case CardStat::Interest: {  // paid on 100 banked stardust
      freshWorld(w, db, "m1", card);
      w.stardust = 100.0f;
      payInterest(w);
      return (w.stardust - 100.0f) / 100.0f;
    }
    default: FAIL("not a world stat"); return 0.0f;
  }
}

// Building stats: every ground building placed once, the slot multiplier of
// each site with and without the card (litDamage: damage lit / damage dark).
float siteStat(const World& w, uint32_t s, CardStat stat) {
  const BuildingSlot& b = w.site(s);
  switch (stat) {
    case CardStat::Damage: return b.damageMult;
    case CardStat::FireRate: return b.fireRateMult;
    case CardStat::Range: return b.rangeMult;
    case CardStat::Income: return b.incomeMult;
    case CardStat::LitDamage: {
      const BuildingDef& def = w.content->buildings[static_cast<size_t>(b.type)];
      BuildingSlot lit = b, dark = b;
      lit.flags = static_cast<uint8_t>((lit.flags | kSlotLit) & ~kSlotShaded);
      dark.flags = static_cast<uint8_t>(dark.flags & ~kSlotLit);
      const float d = slotStats(def, dark).damage;
      return d > 0.0f ? slotStats(def, lit).damage / d : 1.0f;
    }
    default: return 0.0f;
  }
}

void everyBuilding(World& w, const ContentDB& db, int card) {
  freshWorld(w, db, "m1", -1);
  uint32_t slot = 0;
  for (size_t b = 0; b < db.buildings.size(); ++b) {
    if (db.buildings[b].layer == BuildingLayer::Elevated) continue;
    placeBuilding(w, static_cast<int32_t>(slot), static_cast<int32_t>(b), 0.0f);
    slot += static_cast<uint32_t>(db.buildings[b].footprint);
  }
  if (card >= 0) take(w, card);
}

}  // namespace

TEST_CASE("M5.7 every shipped card changes each stat it names, in the system that reads it") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  REQUIRE(db.cards.size() >= 25);
  int checked = 0;
  for (size_t c = 0; c < db.cards.size(); ++c) {
    const CardDef& def = db.cards[c];
    CAPTURE(def.id);
    for (const CardEffect& e : def.effects) {
      CAPTURE(static_cast<int>(e.stat));
      ++checked;
      if (e.stat == CardStat::PlanetHp || e.stat == CardStat::Stardust) {
        World w;
        freshWorld(w, db, "m1", -1);
        w.planetHp = 10.0f;
        const float hpMax = w.planetHpMax, dust = w.stardust;
        take(w, static_cast<int>(c));
        if (e.stat == CardStat::PlanetHp) {
          CHECK(w.planetHpMax == doctest::Approx(hpMax + e.value));
          CHECK(w.planetHp == doctest::Approx(10.0f + e.value));
        } else {
          CHECK(w.stardust == doctest::Approx(dust + e.value));
        }
      } else if (cardBuildingStat(e.stat)) {
        World before, after;
        everyBuilding(before, db, -1);
        everyBuilding(after, db, static_cast<int>(c));
        int matched = 0;
        for (uint32_t s = 0; s < after.siteCount(); ++s) {
          const BuildingSlot& b = after.site(s);
          if (b.type < 0 || b.anchor != static_cast<int16_t>(s)) continue;
          const BuildingDef& bd = db.buildings[static_cast<size_t>(b.type)];
          const bool match = e.building != kNoIndex ? e.building == b.type
                                                    : (e.kinds & (1u << static_cast<uint32_t>(bd.kind))) != 0;
          const float was = siteStat(before, s, e.stat), now = siteStat(after, s, e.stat);
          if (match) {
            ++matched;
            CHECK(now >= was * e.value * 0.999f);  // another effect of the card may stack on top
          } else {
            CHECK(now == doctest::Approx(was));
          }
        }
        CHECK(matched > 0);
      } else {
        const float was = probe(db, e.stat, -1);
        const float now = probe(db, e.stat, static_cast<int>(c));
        if (e.op == ModOp::Add) {
          CHECK(now - was == doctest::Approx(e.value).epsilon(0.01));
        } else if (e.stat == CardStat::ShieldWidth) {
          CHECK(now / was == doctest::Approx(e.value).epsilon(0.02));  // sampled in 0.05 deg steps
        } else {
          REQUIRE(was > 0.0f);
          CHECK(now / was == doctest::Approx(e.value).epsilon(0.001));
        }
      }
    }
  }
  CHECK(checked >= static_cast<int>(db.cards.size()));
}

TEST_CASE("M5.7 planetRegen heals only while a wave runs, never past max HP") {
  using namespace orbitfall_test;
  ContentDB db = tinyContent();
  CardEffect fx;
  fx.stat = CardStat::PlanetRegen;
  fx.op = ModOp::Add;
  fx.value = 2.0f;
  CardDef c;
  c.id = c.name = c.text = "regen";
  c.maxStacks = 2;
  c.effects.push_back(fx);
  db.cards.push_back(c);
  World w;
  initWorld(w, sandboxConfig(db));
  take(w, 0);
  take(w, 0);
  CHECK(w.cardMods.planetRegen == doctest::Approx(4.0f));
  w.planetHp = 50.0f;
  w.phase = Phase::Intermission;
  cardRegen(w, 1.0f);
  CHECK(w.planetHp == 50.0f);  // not between waves
  w.phase = Phase::Wave;
  cardRegen(w, 1.0f);
  CHECK(w.planetHp == doctest::Approx(54.0f));
  w.planetHp = w.planetHpMax - 1.0f;
  cardRegen(w, 1.0f);
  CHECK(w.planetHp == w.planetHpMax);
}

TEST_CASE("M5.7 interest pays a share of the bank when a wave is cleared, capped") {
  using namespace orbitfall_test;
  ContentDB db = tinyContent();
  db.rules.cards.interestCap = 10.0f;
  CardEffect fx;
  fx.stat = CardStat::Interest;
  fx.op = ModOp::Add;
  fx.value = 0.05f;
  CardDef c;
  c.id = c.name = c.text = "interest";
  c.maxStacks = 3;
  c.effects.push_back(fx);
  db.cards.push_back(c);
  World w;
  initWorld(w, sandboxConfig(db));
  w.stardust = 100.0f;
  CHECK(payInterest(w) == 0.0f);  // no card, no interest
  take(w, 0);
  CHECK(payInterest(w) == doctest::Approx(5.0f));
  CHECK(w.stardust == doctest::Approx(105.0f));
  w.stardust = 1000.0f;
  CHECK(payInterest(w) == doctest::Approx(10.0f));  // capped
  // Wired into the wave flow: on m1 with nothing built (no income, no
  // bounties) clearing wave 1 pays exactly the interest on the bank.
  ContentDB shipped;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, shipped, errors));
  int card = kNoIndex;
  for (size_t k = 0; k < shipped.cards.size(); ++k)
    for (const CardEffect& e : shipped.cards[k].effects)
      if (e.stat == CardStat::Interest && card == kNoIndex) card = static_cast<int>(k);
  REQUIRE(card != kNoIndex);
  const float share = shipped.cards[static_cast<size_t>(card)].effects[0].value;
  auto clearOne = [&](bool withCard) {
    SimConfig cfg;
    cfg.seed = 3;
    cfg.content = &shipped;
    cfg.waveSet = shipped.wave_set_index("m1");
    Sim sim(cfg);
    World& world = sim.world();
    if (withCard) take(world, card);
    world.stardust = 200.0f;
    sim.push(cmd::startWave(sim.tick()));
    for (int t = 0; t < 30 * 600 && !(world.phase == Phase::Intermission && world.waveIndex == 1); ++t) sim.step();
    REQUIRE(world.waveIndex == 1);
    return world.stardust;
  };
  const float plain = clearOne(false);
  const float paid = clearOne(true);
  float expect = plain * share;
  if (expect > shipped.rules.cards.interestCap) expect = shipped.rules.cards.interestCap;
  CHECK(paid - plain == doctest::Approx(expect));
}
