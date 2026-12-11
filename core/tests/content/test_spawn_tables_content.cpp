// M4.3 content tests: the enemy planets' weighted spawn tables (favoured
// enemies follow from them), the m4_sector "fromPlanet" budgets, the scout
// rules, and the loader's rejections for broken tables and budgets.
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

ContentDB shipped() {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  return db;
}

std::vector<std::string> errorsWith(const std::string& file, const std::string& from, const std::string& to) {
  Files files = shippedFiles();
  REQUIRE(files.count(file) == 1);
  std::string& text = files[file];
  const size_t at = text.find(from);
  REQUIRE_MESSAGE(at != std::string::npos, file << " does not contain: " << from);
  text.replace(at, from.size(), to);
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

float share(const EnemyPlanetDef& p, int enemy) {
  float total = 0.0f, mine = 0.0f;
  for (const auto& row : p.spawnTable) {
    total += row.weight;
    if (row.enemy == enemy) mine += row.weight;
  }
  return total > 0.0f ? mine / total : 0.0f;
}

}  // namespace

TEST_SUITE("content") {

TEST_CASE("M4.3 spawn tables: Forge about half Bricks, Hive mostly drifters and Darts") {
  const ContentDB db = shipped();
  const EnemyPlanetDef& forge = db.enemyPlanets[static_cast<size_t>(db.enemy_planet_index("forge"))];
  const EnemyPlanetDef& hive = db.enemyPlanets[static_cast<size_t>(db.enemy_planet_index("hive"))];
  CHECK(forge.spawnTable.size() == 4);  // M4.5: + a few Carriers
  CHECK(share(forge, db.enemy_index("brick")) == doctest::Approx(50.0 / 106.0));
  CHECK(share(hive, db.enemy_index("drifter_green")) + share(hive, db.enemy_index("dart")) ==
        doctest::Approx(0.8));
  CHECK(db.rules.favorShare == doctest::Approx(0.3));
  // Favoured = rows with >= 30% of the weight, heaviest first.
  REQUIRE(forge.favors.size() == 1);
  CHECK(forge.favors[0] == db.enemy_index("brick"));
  REQUIRE(hive.favors.size() == 2);
  CHECK(hive.favors[0] == db.enemy_index("drifter_green"));
  CHECK(hive.favors[1] == db.enemy_index("dart"));
  CHECK(db.rules.scoutCost == doctest::Approx(30));
  CHECK(db.rules.scoutWaves == 3);
}

TEST_CASE("M4.3 m4_sector: most entries are planet budgets on the owning planet") {
  const ContentDB db = shipped();
  const WaveSetDef& ws = db.waveSets[static_cast<size_t>(db.wave_set_index("m4_sector"))];
  int budgets = 0, total = 0;
  for (const WaveDef& wave : ws.waves) {
    for (const SpawnDef& sp : wave.spawns) {
      ++total;
      if (sp.planet == kNoIndex) {
        CHECK(sp.enemy != kNoIndex);
        continue;
      }
      ++budgets;
      CHECK(sp.enemy == kNoIndex);
      bool owner = false;
      for (const SectorPlanetDef& p : ws.sector) owner = owner || (p.lane == sp.lane && p.planet == sp.planet);
      CHECK(owner);
    }
  }
  CHECK(budgets * 2 > total);
  // The older wave sets have no budgets.
  for (const WaveSetDef& other : db.waveSets) {
    if (other.id == "m4_sector" || other.id == "m4_sector4") continue;
    for (const WaveDef& wave : other.waves)
      for (const SpawnDef& sp : wave.spawns) CHECK_MESSAGE(sp.planet == kNoIndex, other.id);
  }
}

TEST_CASE("M4.3 loader rejects broken spawn tables and budgets") {
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", "\"brick\"", "\"nobody\""), "forge.json",
                    "unknown enemy id 'nobody'"));
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", "\"weight\": 50", "\"weight\": 0"), "forge.json",
                    "weight"));
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", "\"spawnTable\": [",
                               "\"favors\": [\"brick\"], \"spawnTable\": ["),
                    "forge.json", "favors"));
  CHECK(anyContains(errorsWith("waves/m4_sector.json", "{\"lane\": \"A\", \"fromPlanet\": true, \"count\": 8}",
                               "{\"lane\": \"A\", \"fromPlanet\": true, \"enemy\": \"brick\", \"count\": 8}"),
                    "m4_sector.json", "fromPlanet"));
  // A budget on a lane whose planet has no table.
  const std::string noTable = R"("spawnTable": [
    { "enemy": "brick", "weight": 50 },
    { "enemy": "drifter_blue", "weight": 25 },
    { "enemy": "drifter_green", "weight": 25 },
    { "enemy": "carrier", "weight": 6 }
  ],)";
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", noTable, "\"favors\": [\"brick\"],"), "m4_sector.json",
                    "has no 'spawnTable'"));
  CHECK(anyContains(errorsWith("rules.json", "\"waves\": 3", "\"waves\": 0"), "rules.json", "waves"));
}

}  // TEST_SUITE
