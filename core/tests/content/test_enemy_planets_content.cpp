// M4.2 content tests: content/enemy_planets/*.json (forge, hive) and the
// m4_sector demo wave set load with the numbers below, the older wave sets
// have no sector, and the loader rejects broken enemy planets and sectors.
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
constexpr float kDeg = 3.14159265358979323846f / 180.0f;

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

std::string joined(const std::vector<std::string>& errors) {
  std::string s;
  for (const std::string& e : errors) s += "\n  " + e;
  return s;
}

ContentDB shipped() {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE_MESSAGE(load_content(ORBITFALL_CONTENT_DIR, db, errors), joined(errors));
  return db;
}

// Shipped content with one exact edit; returns the loader's errors.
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

const EnemyPlanetDef& ep(const ContentDB& db, const char* id) {
  const int i = db.enemy_planet_index(id);
  REQUIRE_MESSAGE(i != kNoIndex, id);
  return db.enemyPlanets[static_cast<size_t>(i)];
}

}  // namespace

TEST_SUITE("content") {

TEST_CASE("M4.2 enemy planets: forge and hive") {
  const ContentDB db = shipped();
  CHECK(db.enemyPlanets.size() == 7);  // M4.5: + veil, garden; M4.6: + shipyard, comet, bastion
  const EnemyPlanetDef& forge = ep(db, "forge");
  CHECK(forge.name == "Forge");
  CHECK(forge.hp == doctest::Approx(300));
  CHECK(forge.shield == doctest::Approx(100));
  CHECK(forge.dim == doctest::Approx(0.85));
  CHECK(forge.radius == doctest::Approx(130));
  REQUIRE(forge.favors.size() == 1);
  CHECK(forge.favors[0] == db.enemy_index("brick"));
  CHECK(forge.visual.color == "enemy_planet.forge");
  const EnemyPlanetDef& hive = ep(db, "hive");
  CHECK(hive.hp == doctest::Approx(400));
  CHECK(hive.shield == 0.0f);
  CHECK(hive.dim == doctest::Approx(0.85));
  CHECK(hive.radius == doctest::Approx(170));
  CHECK(hive.favors.size() == 2);
  CHECK(hive.visual.color == "enemy_planet.hive");
}

TEST_CASE("M4.2 m4_sector: two enemy planets on the medium planet's two lanes") {
  const ContentDB db = shipped();
  const int set = db.wave_set_index("m4_sector");
  REQUIRE(set != kNoIndex);
  const WaveSetDef& ws = db.waveSets[static_cast<size_t>(set)];
  CHECK(ws.planet == db.planet_index("medium"));
  REQUIRE(ws.sector.size() == 2);
  CHECK(ws.sector[0].planet == db.enemy_planet_index("forge"));
  CHECK(ws.sector[0].lane == 0);
  CHECK(ws.sector[0].distance == doctest::Approx(3300));
  CHECK(ws.sector[1].planet == db.enemy_planet_index("hive"));
  CHECK(ws.sector[1].lane == 1);
  CHECK(ws.sector[1].distance == doctest::Approx(3800));
  for (const SectorPlanetDef& sp : ws.sector) CHECK(sp.distance - sp.distanceJitter > db.rules.spawnRadius);
  CHECK(db.rules.beamDimFloor == doctest::Approx(0.2));  // default (rules.json does not set it)
  // Every enemy it sends is an existing one; the older sets have no sector.
  for (const WaveSetDef& other : db.waveSets)
    if (other.id.rfind("m4_", 0) != 0) CHECK_MESSAGE(other.sector.empty(), other.id);
}

TEST_CASE("M4.2 loader rejects broken enemy planets and sectors") {
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", "\"dim\": 0.85", "\"dim\": 0"), "forge.json", "dim"));
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", "\"dim\": 0.85", "\"dim\": 1.5"), "forge.json", "dim"));
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", "\"brick\"", "\"nobody\""), "forge.json", "spawnTable"));  // M4.3: favours come from the table
  CHECK(anyContains(errorsWith("waves/m4_sector.json", "\"planet\": \"forge\"", "\"planet\": \"nowhere\""),
                    "m4_sector.json", "unknown enemy planet"));
  CHECK(anyContains(errorsWith("waves/m4_sector.json", "\"planet\": \"hive\", \"lane\": \"B\"",
                               "\"planet\": \"hive\", \"lane\": \"A\""),
                    "m4_sector.json", "already has an enemy planet"));
  CHECK(anyContains(errorsWith("waves/m4_sector.json", "\"distance\": 3300", "\"distance\": 500"),
                    "m4_sector.json", "spawnRadius"));
  // Lane B without its planet: its spawns have nobody to come from.
  const std::vector<std::string> unowned = errorsWith("waves/m4_sector.json", "\"planet\": \"hive\", \"lane\": \"B\"",
                                                      "\"planet\": \"hive\", \"lane\": \"C\"");
  CHECK(anyContains(unowned, "m4_sector.json", "unknown lane 'C'"));
  CHECK(anyContains(unowned, "m4_sector.json", "has no enemy planet in the sector"));
}

}  // TEST_SUITE
