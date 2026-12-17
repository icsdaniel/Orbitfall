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
  REQUIRE(db.cards.size() <= 10);  // a small starter set; the passives are M5.7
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
  CHECK(evolutions >= 1);
  CHECK(evolutions <= 2);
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
