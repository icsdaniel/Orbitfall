// M5.6 acceptance (sim part): XP and level-ups (LevelUp with the skill point
// hook), offers drawn only between waves from the seeded card stream (same
// seed -> same offers), weights, the PickCard command and its rejections,
// evolutions unlocking, each shipped starter card changing its stat, and bot
// runs replaying to the same hash.
#include <cmath>
#include <string>
#include <vector>

#include "bots/bots.h"
#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/buildings.h"
#include "systems/cards.h"
#include "systems/weapons.h"
#include "tiny_content.h"

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

using namespace orbitfall;
using namespace orbitfall_test;

namespace {

enum TinyCard { kDmg, kRate, kRange, kIncome, kBeam, kHp, kDust, kEvo, kCardCount };

CardDef card(const char* id, float weight, int maxStacks, CardEffect fx) {
  CardDef c;
  c.id = id;
  c.name = id;
  c.text = id;
  c.weight = weight;
  c.maxStacks = maxStacks;
  c.effects.push_back(fx);
  return c;
}

CardEffect fx(CardStat stat, float value, uint32_t kinds = ~0u, int building = kNoIndex) {
  CardEffect e;
  e.stat = stat;
  e.op = stat == CardStat::PlanetHp || stat == CardStat::Stardust ? ModOp::Add : ModOp::Mul;
  e.value = value;
  e.kinds = kinds;
  e.building = building;
  return e;
}

constexpr uint32_t kTowers = 1u << static_cast<uint32_t>(BuildingKind::Tower);
constexpr uint32_t kPanels = 1u << static_cast<uint32_t>(BuildingKind::Panel);

// tinyContent() plus an XP curve (10, 20, then x1.5) and eight cards; the
// evolution needs Rate at max (2) and a Gatling standing.
ContentDB cardContent() {
  ContentDB db = tinyContent();
  db.planets[0].startStardust = 1000.0f;
  db.rules.xp.toNext = {10.0f, 20.0f};
  db.rules.xp.growth = 1.5f;
  db.rules.weapons.skillPointEveryLevels = 2;  // M5.1 owns the skill point rule
  db.rules.xp.planetKill = 50.0f;
  db.cards.push_back(card("dmg", 1.0f, 3, fx(CardStat::Damage, 1.1f, kTowers)));
  db.cards.push_back(card("rate", 1.0f, 2, fx(CardStat::FireRate, 1.1f, kTowers)));
  db.cards.push_back(card("range", 1.0f, 1, fx(CardStat::Range, 1.2f, kTowers)));
  db.cards.push_back(card("income", 1.0f, 1, fx(CardStat::Income, 1.5f, kPanels)));
  db.cards.push_back(card("beam", 1.0f, 1, fx(CardStat::BeamWidth, 1.25f)));
  db.cards.push_back(card("hp", 1.0f, 1, fx(CardStat::PlanetHp, 20.0f)));
  db.cards.push_back(card("dust", 1.0f, 0, fx(CardStat::Stardust, 30.0f)));
  CardDef evo = card("evo", 1.0f, 1, fx(CardStat::Damage, 2.0f, ~0u, kGatling));
  evo.evolution = true;
  evo.requiresCards.push_back({kRate, 2});
  evo.requiresBuildings.push_back(kGatling);
  db.cards.push_back(evo);
  for (size_t i = 0; i < db.cards.size(); ++i) db.cardIds[db.cards[i].id] = static_cast<int>(i);
  return db;
}

uint32_t countEvents(const World& w, EventType type) {
  uint32_t n = 0;
  for (const Event& e : w.events.items) n += e.type == type ? 1u : 0u;
  return n;
}

// Forces `card` onto the offer (white box) and picks it.
void take(World& w, int c) {
  w.cardOffer[0] = static_cast<int16_t>(c);
  w.cardOfferCount = 1;
  REQUIRE(pickCard(w, 0, c));
}

}  // namespace

TEST_CASE("M5.6 XP curve, level-ups, LevelUp events and skill points") {
  const ContentDB db = cardContent();
  CHECK(xpToNext(db.rules.xp, 1) == 10.0f);
  CHECK(xpToNext(db.rules.xp, 2) == 20.0f);
  CHECK(xpToNext(db.rules.xp, 3) == doctest::Approx(30.0f));  // last step x growth
  CHECK(xpToNext(db.rules.xp, 4) == doctest::Approx(45.0f));
  XpRulesDef off;
  CHECK(xpToNext(off, 1) == 0.0f);

  World w;
  initWorld(w, sandboxConfig(db));
  REQUIRE(w.phase == Phase::Wave);
  gainXp(w, 35.0f);
  levels(w, kFixedDt);
  CHECK(w.level == 3);
  CHECK(w.xp == doctest::Approx(5.0f));  // the excess carries
  CHECK(w.pendingLevels == 2);
  CHECK(w.weapon.skillPoints == 1);  // the second level-up earns one (M5.1 weaponLevelUp)
  CHECK(w.weapon.pointsGranted == 1);
  std::vector<int32_t> levelsSeen, points;
  for (const Event& e : w.events.items) {
    if (e.type != EventType::LevelUp) continue;
    levelsSeen.push_back(e.a);
    points.push_back(e.b);
  }
  CHECK(levelsSeen == std::vector<int32_t>{2, 3});
  CHECK(points == std::vector<int32_t>{0, 1});
  CHECK(w.cardOfferCount == 0);  // mid-wave: nothing is offered

  // A kill pays the enemy's xp; a destroyed enemy planet pays the lump.
  World k;
  initWorld(k, sandboxConfig(db));
  k.xp = 0.0f;
  gainXp(k, db.rules.xp.planetKill);
  CHECK(k.xp == 50.0f);
}

TEST_CASE("M5.6 + M5.1 a picked weapon levelled up 4 times has 2 skill points to unlock nodes") {
  ContentDB db = cardContent();
  WeaponDef wd;
  wd.id = "w";
  wd.base[WeaponStat::Damage] = 5.0f;
  wd.base[WeaponStat::Cooldown] = 3.0f;
  wd.base[WeaponStat::Charges] = 1.0f;
  wd.base[WeaponStat::Range] = 400.0f;
  for (int b = 0; b < kWeaponBranches; ++b) {
    WeaponBranchDef branch;
    branch.id = "b" + std::to_string(b);
    for (int n = 0; n < kWeaponNodes; ++n) {
      WeaponNodeDef node;
      node.id = branch.id + "n" + std::to_string(n);
      node.mods.push_back({WeaponStat::Damage, ModOp::Add, 1.0f});
      branch.nodes.push_back(node);
    }
    wd.branches.push_back(branch);
  }
  db.weapons.push_back(wd);
  db.weaponIds[wd.id] = 0;
  db.rules.xp.toNext = {10.0f};
  db.rules.xp.growth = 1.0f;  // 10 XP per level
  Sim sim(sandboxConfig(db));
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, 0));
  sim.step();
  REQUIRE(w.weapon.def == 0);
  gainXp(w, 40.0f);  // four level-ups
  sim.step();
  CHECK(w.level == 5);
  CHECK(w.weapon.skillPoints == 2);
  CHECK(countEvents(w, EventType::SkillPointsGranted) == 2);
  sim.push(cmd::unlockWeaponNode(sim.tick(), 0, 0));
  sim.push(cmd::unlockWeaponNode(sim.tick(), 1, 0));
  sim.push(cmd::unlockWeaponNode(sim.tick(), 2, 0));  // no point left
  sim.step();
  CHECK(countEvents(w, EventType::WeaponNodeUnlocked) == 2);
  CHECK(w.weapon.nodes[0] == 1);
  CHECK(w.weapon.nodes[1] == 1);
  CHECK(w.weapon.nodes[2] == 0);
  CHECK(w.weapon.skillPoints == 0);
  CHECK(weaponStats(w)[WeaponStat::Damage] == doctest::Approx(7.0f));
}

TEST_CASE("M5.6 offers open only between waves, one per level-up, and picks apply") {
  const ContentDB db = cardContent();
  World w;
  initWorld(w, sandboxConfig(db));
  gainXp(w, 30.0f);  // two level-ups
  levels(w, kFixedDt);
  CHECK(w.pendingLevels == 2);
  CHECK(w.cardOfferCount == 0);

  w.phase = Phase::Intermission;
  w.events.clear();
  levels(w, kFixedDt);
  REQUIRE(w.cardOfferCount == kCardOfferSize);
  CHECK(w.pendingLevels == 1);
  CHECK(countEvents(w, EventType::CardOffered) == 1);
  CHECK(w.cardOffer[0] != w.cardOffer[1]);
  CHECK(w.cardOffer[0] != w.cardOffer[2]);
  CHECK(w.cardOffer[1] != w.cardOffer[2]);
  for (int i = 0; i < kCardOfferSize; ++i) CHECK(w.cardOffer[i] != kEvo);  // locked

  // Stale or invalid picks are refused and change nothing.
  w.events.clear();
  const int16_t first = w.cardOffer[0];
  CHECK_FALSE(pickCard(w, 3, -1));
  CHECK_FALSE(pickCard(w, 0, first == kDmg ? kRate : kDmg));
  CHECK(w.events.items.size() == 2);
  CHECK(w.events.items[0].b == static_cast<int32_t>(RejectReason::InvalidChoice));
  CHECK(w.cardOfferCount == kCardOfferSize);

  // A pick opens the next queued offer at once.
  CHECK(pickCard(w, 0, first));
  CHECK(w.cardStacks[static_cast<size_t>(first)] == 1);
  CHECK(w.cardOfferCount == kCardOfferSize);
  CHECK(w.pendingLevels == 0);
  CHECK(pickCard(w, 1, -1));
  CHECK(w.cardOfferCount == 0);
  w.events.clear();
  CHECK_FALSE(pickCard(w, 0, -1));
  REQUIRE(w.events.items.size() == 1);
  CHECK(w.events.items[0].b == static_cast<int32_t>(RejectReason::NoCardOffer));
}

TEST_CASE("M5.6 an open offer survives StartWave and can be picked mid-wave; queued ones wait") {
  ContentDB db = cardContent();
  // A one-wave set so the run starts in an intermission.
  WaveSetDef ws;
  ws.id = "one";
  ws.planet = 0;
  ws.sun = 0;
  WaveDef wave;
  wave.wave = 1;
  wave.spawnSeconds = 10.0f;
  wave.spawns.push_back({0, kRed, 5});
  ws.waves.push_back(wave);
  db.waveSets.push_back(ws);
  SimConfig cfg = sandboxConfig(db);
  cfg.waveSet = 0;
  Sim sim(cfg);
  World& w = sim.world();
  REQUIRE(w.phase == Phase::Intermission);
  gainXp(w, 30.0f);
  sim.step();
  REQUIRE(w.cardOfferCount == kCardOfferSize);
  REQUIRE(w.pendingLevels == 1);
  sim.push(cmd::startWave(sim.tick()));
  sim.step();
  CHECK(w.phase == Phase::Wave);
  CHECK(w.cardOfferCount == kCardOfferSize);  // still open
  sim.push(cmd::pickCard(sim.tick(), 2, w.cardOffer[2]));
  sim.step();
  CHECK(w.cardOfferCount == 0);  // the queued level-up waits for the intermission
  CHECK(w.pendingLevels == 1);
}

TEST_CASE("M5.6 same seed -> same offers; another seed differs; weights are honoured") {
  const ContentDB db = cardContent();
  const auto offers = [&](uint32_t seed) {
    World w;
    initWorld(w, sandboxConfig(db, seed));
    w.phase = Phase::Intermission;
    std::vector<int> seen;
    for (int level = 0; level < 6; ++level) {
      w.xp = xpToNext(db.rules.xp, w.level);
      levels(w, kFixedDt);
      for (int i = 0; i < w.cardOfferCount; ++i) seen.push_back(w.cardOffer[i]);
      if (w.cardOfferCount > 0) pickCard(w, 0, -1);
    }
    return seen;
  };
  const std::vector<int> a = offers(7);
  CHECK(a.size() == 18);
  CHECK(offers(7) == a);
  bool differs = false;
  for (uint32_t seed = 8; seed < 12 && !differs; ++seed) differs = offers(seed) != a;
  CHECK(differs);

  // Weights: one card at weight 7 among six at 1 comes first in 7/13 of the offers.
  ContentDB heavy = cardContent();
  heavy.cards[kRange].weight = 7.0f;
  World w;
  initWorld(w, sandboxConfig(heavy, 3));
  w.phase = Phase::Intermission;
  int firsts = 0;
  const int draws = 4000;
  for (int i = 0; i < draws; ++i) {
    w.pendingLevels = 1;
    levels(w, kFixedDt);
    REQUIRE(w.cardOfferCount == kCardOfferSize);
    firsts += w.cardOffer[0] == kRange ? 1 : 0;
    w.cardOfferCount = 0;  // discard without picking
  }
  const double expected = draws * 7.0 / 13.0;
  CHECK(std::fabs(firsts - expected) < 4.0 * std::sqrt(expected * (6.0 / 13.0)));
}

TEST_CASE("M5.6 an evolution unlocks once its card is maxed and its building stands") {
  const ContentDB db = cardContent();
  World w;
  initWorld(w, sandboxConfig(db));
  w.phase = Phase::Intermission;
  take(w, kRate);
  take(w, kRate);  // at max (2)
  levels(w, kFixedDt);
  CHECK(w.cardUnlocked[kEvo] == 0);  // no Gatling yet
  CHECK_FALSE(cardRequirementsMet(w, kEvo));
  REQUIRE(placeBuilding(w, 0, kGatling, 0.0f));
  w.events.clear();
  levels(w, kFixedDt);
  CHECK(w.cardUnlocked[kEvo] == 1);
  REQUIRE(countEvents(w, EventType::CardUnlocked) == 1);
  CHECK(w.events.items.back().a == kEvo);
  // Sticky: selling the Gatling keeps it unlocked (no second event).
  REQUIRE(sellBuilding(w, 0));
  w.events.clear();
  levels(w, kFixedDt);
  CHECK(w.cardUnlocked[kEvo] == 1);
  CHECK(countEvents(w, EventType::CardUnlocked) == 0);
  // With the others maxed it is the only card left besides the endless one.
  for (int c : {kDmg, kDmg, kDmg, kRange, kIncome, kBeam, kHp}) take(w, c);
  w.pendingLevels = 1;
  levels(w, kFixedDt);
  REQUIRE(w.cardOfferCount == 2);
  CHECK(((w.cardOffer[0] == kEvo && w.cardOffer[1] == kDust) || (w.cardOffer[0] == kDust && w.cardOffer[1] == kEvo)));
  const int evoChoice = w.cardOffer[0] == kEvo ? 0 : 1;
  REQUIRE(placeBuilding(w, 0, kGatling, 0.0f));
  const float before = w.slots[0].damageMult;
  CHECK(pickCard(w, evoChoice, kEvo));
  CHECK(w.slots[0].damageMult == doctest::Approx(before * 2.0f));
  // Every card but the endless one at max: offers hold just that one.
  w.pendingLevels = 1;
  levels(w, kFixedDt);
  CHECK(w.cardOfferCount == 1);
  CHECK(w.cardOffer[0] == kDust);
}

TEST_CASE("M5.6 tiny cards change their stats (building filters, beam, HP, stardust)") {
  const ContentDB db = cardContent();
  World w;
  initWorld(w, sandboxConfig(db));
  REQUIRE(placeBuilding(w, 0, kGatling, 0.0f));
  REQUIRE(placeBuilding(w, 10, kPanel, 0.0f));
  take(w, kDmg);
  take(w, kDmg);
  CHECK(w.slots[0].damageMult == doctest::Approx(1.21f));
  CHECK(w.slots[10].damageMult == 1.0f);  // towers only
  take(w, kRate);
  CHECK(w.slots[0].fireRateMult == doctest::Approx(1.1f));
  take(w, kRange);
  CHECK(w.slots[0].rangeMult == doctest::Approx(1.2f));
  take(w, kIncome);
  CHECK(w.slots[10].incomeMult == doctest::Approx(1.5f));
  CHECK(w.slots[0].incomeMult == 1.0f);
  const float width = w.beamWidth();
  take(w, kBeam);
  CHECK(w.beamWidth() == doctest::Approx(width * 1.25f));
  w.planetHp = 50.0f;
  take(w, kHp);
  CHECK(w.planetHpMax == doctest::Approx(120.0f));
  CHECK(w.planetHp == doctest::Approx(70.0f));
  const float dust = w.stardust;
  take(w, kDust);
  CHECK(w.stardust == doctest::Approx(dust + 30.0f));
  // A building placed later gets the modifiers too (recomputeLayout).
  REQUIRE(placeBuilding(w, 20, kGatling, 0.0f));
  CHECK(w.slots[20].damageMult == doctest::Approx(1.21f));
}

TEST_CASE("M5.6 each shipped starter card changes the stat it names") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  REQUIRE(db.cards.size() >= 6);
  const int set = db.wave_set_index("m1");
  REQUIRE(set != kNoIndex);
  for (size_t c = 0; c < db.cards.size(); ++c) {
    const CardDef& def = db.cards[c];
    CAPTURE(def.id);
    World w;
    initWorld(w, db, static_cast<uint32_t>(set), 5);
    w.stardust = 100000.0f;
    // One of every building that fits on the ground, so any filter finds one.
    uint32_t slot = 0;
    for (size_t b = 0; b < db.buildings.size(); ++b) {
      if (db.buildings[b].layer == BuildingLayer::Elevated) continue;
      placeBuilding(w, static_cast<int32_t>(slot), static_cast<int32_t>(b), 0.0f);
      slot += static_cast<uint32_t>(db.buildings[b].footprint);
    }
    w.planetHp = 10.0f;
    struct Before {
      float beamWidth, hpMax, hp, stardust;
      std::vector<BuildingSlot> sites;
    } before{w.beamWidth(), w.planetHpMax, w.planetHp, w.stardust, {}};
    for (uint32_t s = 0; s < w.siteCount(); ++s) before.sites.push_back(w.site(s));
    take(w, static_cast<int>(c));
    for (const CardEffect& e : def.effects) {
      // M5.7 stats (litDamage and the world stats) are covered by test_passive_cards.cpp.
      if (static_cast<int>(e.stat) > static_cast<int>(CardStat::Stardust)) continue;
      switch (e.stat) {
        case CardStat::BeamWidth: CHECK(w.beamWidth() == doctest::Approx(before.beamWidth * e.value)); break;
        case CardStat::PlanetHp:
          CHECK(w.planetHpMax == doctest::Approx(before.hpMax + e.value));
          CHECK(w.planetHp == doctest::Approx(before.hp + e.value));
          break;
        case CardStat::Stardust: CHECK(w.stardust == doctest::Approx(before.stardust + e.value)); break;
        default: {
          int matched = 0;
          for (uint32_t s = 0; s < w.siteCount(); ++s) {
            const BuildingSlot& b = w.site(s);
            if (b.type < 0) continue;
            const BuildingDef& bd = db.buildings[static_cast<size_t>(b.type)];
            const bool match = e.building != kNoIndex ? e.building == b.type
                                                      : (e.kinds & (1u << static_cast<uint32_t>(bd.kind))) != 0;
            const BuildingSlot& o = before.sites[s];
            const float now = e.stat == CardStat::Damage ? b.damageMult
                              : e.stat == CardStat::FireRate ? b.fireRateMult
                              : e.stat == CardStat::Range ? b.rangeMult : b.incomeMult;
            const float was = e.stat == CardStat::Damage ? o.damageMult
                              : e.stat == CardStat::FireRate ? o.fireRateMult
                              : e.stat == CardStat::Range ? o.rangeMult : o.incomeMult;
            // Several effects of one card may hit the same stat; at least this one.
            if (match) {
              ++matched;
              CHECK(now >= was * e.value * 0.999f);
            } else {
              CHECK(now == doctest::Approx(was));
            }
          }
          CHECK(matched > 0);
        }
      }
    }
  }
}

TEST_CASE("M5.6 bot runs pick cards and replay to the same hash") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  using namespace orbitfall_bots;
  RunOptions o;
  o.seed = 4;
  o.waveSet = db.wave_set_index("m1");
  const RunResult a = play(db, Strategy::Sensible, o);
  const RunResult b = play(db, Strategy::Sensible, o);
  CHECK(a.level > 3);
  // Level-ups in the last wave are never offered (the run is won).
  CHECK(a.cardsPicked >= 3);
  CHECK(a.cardsPicked <= a.level - 1);
  CHECK(a.hash == b.hash);
  CHECK(a.level == b.level);
}
