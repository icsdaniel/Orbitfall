// M5.6 content tests: the XP rules and the starter level-up cards load with
// the numbers DECISIONS records, every evolution has prerequisites that can
// be met, and the loader rejects malformed cards.
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

using namespace orbitfall;

namespace {

using Files = std::map<std::string, std::string>;

Files shippedFiles() {
  namespace fs = std::filesystem;
  Files files;
  const fs::path root(ORBITFALL_CONTENT_DIR);
  for (const auto& entry : fs::recursive_directory_iterator(root)) {
    if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
    std::ifstream in(entry.path(), std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    files[entry.path().lexically_relative(root).generic_string()] = text.str();
  }
  return files;
}

std::vector<std::string> loadWith(const std::string& file, const std::string& text) {
  Files files = shippedFiles();
  files[file] = text;
  ContentDB db;
  std::vector<std::string> errors;
  load_content_from_strings(files, db, errors);
  return errors;
}

bool anyContains(const std::vector<std::string>& errors, const std::string& a, const std::string& b) {
  for (const std::string& e : errors)
    if (e.find(a) != std::string::npos && e.find(b) != std::string::npos) return true;
  return false;
}

}  // namespace

TEST_SUITE("content") {

TEST_CASE("M5.6 XP rules and starter cards load; evolutions are reachable") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  CHECK(db.rules.xp.toNext.size() >= 4);
  CHECK(db.rules.weapons.skillPointEveryLevels == 2);  // DECISIONS Q27: a skill point every second level-up
  CHECK(db.rules.xp.planetKill > 0.0f);
  for (const EnemyDef& e : db.enemies) CHECK(e.xp >= 0.0f);
  REQUIRE(db.cards.size() >= 6);
  REQUIRE(db.cards.size() >= 25);  // M5.7: the passives
  int evolutions = 0, endless = 0;
  for (const CardDef& c : db.cards) {
    CAPTURE(c.id);
    CHECK_FALSE(c.name.empty());
    CHECK_FALSE(c.text.empty());
    CHECK(c.weight > 0.0f);
    CHECK_FALSE(c.effects.empty());
    endless += c.maxStacks == 0 ? 1 : 0;
    if (!c.evolution) continue;
    ++evolutions;
    REQUIRE(c.hasRequirements());
    for (const CardDef::Need& n : c.requiresCards) {
      const CardDef& need = db.cards[static_cast<size_t>(n.card)];
      CHECK_FALSE(need.evolution);  // reachable from plain cards
      CHECK(n.stacks <= need.maxStacks);
    }
    for (int b : c.requiresBuildings) CHECK(db.buildings[static_cast<size_t>(b)].cost > 0.0f);
  }
  CHECK(evolutions >= 4);  // M5.6's 2 + M5.7's 2-4
  CHECK(evolutions <= 6);
  CHECK(endless >= 1);  // the pool never runs dry
}

TEST_CASE("M5.6 the loader rejects malformed cards") {
  const std::string head = R"({"id": "bad", "name": "Bad", "text": "t", "weight": 1, "maxStacks": 1, )";
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("effects": [{"stat": "speed", "mul": 1.1}]})"),
                    "cards/bad.json", "stat"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("effects": [{"stat": "planetHp", "mul": 1.1}]})"),
                    "cards/bad.json", "add"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("effects": [{"stat": "damage", "mul": 9}]})"),
                    "cards/bad.json", "mul"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("effects": [{"stat": "beamWidth", "mul": 1.1, "kinds": ["tower"]}]})"),
                    "cards/bad.json", "building stats"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("evolution": true, "effects": [{"stat": "damage", "mul": 1.1}]})"),
                    "cards/bad.json", "requires"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("requires": {"cards": [{"card": "nope"}]}, "effects": [{"stat": "damage", "mul": 1.1}]})"),
                    "cards/bad.json", "unknown card"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("requires": {"buildings": ["nope"]}, "effects": [{"stat": "damage", "mul": 1.1}]})"),
                    "cards/bad.json", "unknown building"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("requires": {"cards": [{"card": "stardust_cache", "stacks": "max"}]}, "effects": [{"stat": "damage", "mul": 1.1}]})"),
                    "cards/bad.json", "unlimited"));
  // A loop: bad needs bad2, bad2 needs bad.
  Files files = shippedFiles();
  files["cards/bad.json"] = head + R"("requires": {"cards": [{"card": "bad2", "stacks": 1}]}, "effects": [{"stat": "damage", "mul": 1.1}]})";
  files["cards/bad2.json"] = R"({"id": "bad2", "name": "B", "text": "t", "weight": 1, "maxStacks": 1, "requires": {"cards": [{"card": "bad", "stacks": 1}]}, "effects": [{"stat": "damage", "mul": 1.1}]})";
  ContentDB db;
  std::vector<std::string> errors;
  CHECK_FALSE(load_content_from_strings(files, db, errors));
  CHECK(anyContains(errors, "cards/bad.json", "loop"));
}

}  // TEST_SUITE

TEST_SUITE("content") {

TEST_CASE("M5.7 passive cards: 25+, every stat the task names is covered, light cards exist, evolutions reachable") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  CHECK(db.cards.size() >= 25);
  CHECK(db.rules.cards.interestCap == doctest::Approx(40.0f));
  std::map<int, int> perStat;
  std::map<int, uint32_t> towerFamilies;  // building stat -> building indices it targets (single-building effects)
  for (const CardDef& c : db.cards) {
    CAPTURE(c.id);
    CHECK(c.name.size() <= 20);   // fits the card panel title
    CHECK(c.text.size() <= 80);   // fits three lines of card text
    for (const CardEffect& e : c.effects) {
      ++perStat[static_cast<int>(e.stat)];
      if (e.building != kNoIndex) towerFamilies[static_cast<int>(e.stat)] |= 1u << e.building;
    }
    if (!c.evolution) {
      CHECK_FALSE(c.hasRequirements());
      continue;
    }
    // Each evolution needs a plain card that can actually be stacked that far.
    REQUIRE_FALSE(c.requiresCards.empty());
    for (const CardDef::Need& n : c.requiresCards) {
      const CardDef& need = db.cards[static_cast<size_t>(n.card)];
      CHECK_FALSE(need.evolution);
      CHECK(need.maxStacks > 0);
      CHECK(n.stacks >= 1);
      CHECK(n.stacks <= need.maxStacks);
    }
  }
  const CardStat required[] = {CardStat::RotationSpeed, CardStat::BeamWidth,     CardStat::ShieldWidth,
                               CardStat::ShieldEnergy,  CardStat::Income,        CardStat::DrillHeat,
                               CardStat::Cooling,       CardStat::Damage,        CardStat::FireRate,
                               CardStat::Range,         CardStat::ActiveCooldown, CardStat::WeaponDamage,
                               CardStat::WeaponCooldown, CardStat::WeaponCharges, CardStat::PlanetHp,
                               CardStat::PlanetRegen,   CardStat::ScoutCost,     CardStat::XpGain,
                               CardStat::Interest,      CardStat::Stardust,      CardStat::LightCharge,
                               CardStat::LitDamage};
  for (CardStat s : required) {
    CAPTURE(static_cast<int>(s));
    CHECK(perStat[static_cast<int>(s)] >= 1);
  }
  // Per tower family: single-building damage / fireRate / range cards on 3+ families.
  uint32_t families = towerFamilies[static_cast<int>(CardStat::Damage)] |
                      towerFamilies[static_cast<int>(CardStat::FireRate)] |
                      towerFamilies[static_cast<int>(CardStat::Range)];
  int n = 0;
  for (; families != 0; families &= families - 1) ++n;
  CHECK(n >= 3);
  // Chasing the light: at least two cards reward light play.
  CHECK(perStat[static_cast<int>(CardStat::LightCharge)] + perStat[static_cast<int>(CardStat::LitDamage)] >= 2);
}

TEST_CASE("M5.7 the loader checks the new stats' ranges and filters") {
  const std::string head = R"({"id": "bad", "name": "Bad", "text": "t", "weight": 1, "maxStacks": 1, )";
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("effects": [{"stat": "interest", "add": 0.9}]})"),
                    "cards/bad.json", "add"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("effects": [{"stat": "rotationSpeed", "add": 1}]})"),
                    "cards/bad.json", "mul"));
  CHECK(anyContains(loadWith("cards/bad.json", head + R"("effects": [{"stat": "shieldWidth", "mul": 1.1, "kinds": ["shield"]}]})"),
                    "cards/bad.json", "building stats"));
  CHECK(loadWith("cards/bad.json", head + R"("effects": [{"stat": "litDamage", "mul": 1.1, "kinds": ["tower"]}]})").empty());
  CHECK(anyContains(loadWith("rules.json", R"({"tickRate": 30, "cards": {"interestCap": -1}})"), "rules.json", "interestCap"));
}

}  // TEST_SUITE
