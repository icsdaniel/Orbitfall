// M4.4 content tests: content/buildings/siege_cannon.json, the enemy planets'
// rewards and the rules.json endless block load with the numbers below, and the
// loader rejects broken ones.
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

const BuildingDef& building(const ContentDB& db, const char* id) {
  const int i = db.building_index(id);
  REQUIRE_MESSAGE(i != kNoIndex, id);
  return db.buildings[static_cast<size_t>(i)];
}

}  // namespace

TEST_SUITE("content") {

TEST_CASE("M4.4 siege_cannon: a 2-slot siege tower that reaches every sector planet") {
  const ContentDB db = shipped();
  const BuildingDef& s = building(db, "siege_cannon");
  CHECK(s.name == "Siege Cannon");
  CHECK(s.kind == BuildingKind::Tower);
  CHECK(s.siege);
  CHECK_FALSE(s.precision);
  CHECK_FALSE(s.aimMount);
  CHECK(s.footprint == 2);
  CHECK(s.layer == BuildingLayer::Ground);
  CHECK(s.cost == doctest::Approx(200));
  CHECK(s.arc == doctest::Approx(5.0f * kDeg));
  CHECK(s.fireRate == doctest::Approx(0.25));
  REQUIRE(s.hasProjectile);
  CHECK(s.projectile.kind == ProjectileKind::Shell);
  CHECK(s.projectile.damage == doctest::Approx(40));
  CHECK(s.projectile.speed == doctest::Approx(550));
  REQUIRE(s.paths.size() == 2);
  for (const UpgradePathDef& p : s.paths) CHECK(p.tiers.size() == 4);
  // Costly: dearer than every other tower.
  for (const BuildingDef& b : db.buildings)
    if (b.kind == BuildingKind::Tower && !b.siege) CHECK_MESSAGE(b.cost < s.cost, b.id);
  // Its range covers the farthest planet any wave set can place (distance + jitter).
  for (const WaveSetDef& ws : db.waveSets)
    for (const SectorPlanetDef& sp : ws.sector) CHECK(s.range > sp.distance + sp.distanceJitter);
  // It is the only siege building.
  int siege = 0;
  for (const BuildingDef& b : db.buildings) siege += b.siege ? 1 : 0;
  CHECK(siege == 1);
}

TEST_CASE("M4.4 planet rewards and endless rules") {
  const ContentDB db = shipped();
  CHECK(db.enemyPlanets[static_cast<size_t>(db.enemy_planet_index("forge"))].reward == doctest::Approx(150));
  CHECK(db.enemyPlanets[static_cast<size_t>(db.enemy_planet_index("hive"))].reward == doctest::Approx(150));
  CHECK(db.rules.endless.hpMultPerLoop == doctest::Approx(1.25));
  CHECK(db.rules.endless.countMultPerLoop == doctest::Approx(1.15));
}

TEST_CASE("M4.4 loader rejects a broken siege tower, reward or endless block") {
  CHECK(anyContains(errorsWith("buildings/sun_lens.json", "\"kind\": \"tower\"", "\"kind\": \"tower\", \"siege\": true"),
                    "sun_lens.json", "siege"));
  CHECK(anyContains(errorsWith("enemy_planets/forge.json", "\"reward\": 150", "\"reward\": -5"), "forge.json", "reward"));
  CHECK(anyContains(errorsWith("rules.json", "\"hpMultPerLoop\": 1.25", "\"hpMultPerLoop\": 0.5"), "rules.json",
                    "hpMultPerLoop"));
}

}  // TEST_SUITE
