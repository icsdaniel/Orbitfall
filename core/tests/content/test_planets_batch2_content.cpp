// M4.6 content tests: the Dreadnought, the Shipyard (big launch), Comet
// (orbit) and Bastion (moons) planets and their bosses, the m4_sector_b wave
// set, and the loader's rejections for broken blocks and nested launches.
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
  const bool ok = load_content(ORBITFALL_CONTENT_DIR, db, errors);
  REQUIRE(errors.empty());
  REQUIRE(ok);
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

const EnemyDef& enemy(const ContentDB& db, const char* id) {
  const int i = db.enemy_index(id);
  REQUIRE(i != kNoIndex);
  return db.enemies[static_cast<size_t>(i)];
}

const EnemyPlanetDef& planet(const ContentDB& db, const char* id) {
  const int i = db.enemy_planet_index(id);
  REQUIRE(i != kNoIndex);
  return db.enemyPlanets[static_cast<size_t>(i)];
}

}  // namespace

TEST_SUITE("content") {

TEST_CASE("M4.6 Dreadnought: a bigger hexagon than the Carrier that launches Carriers") {
  const ContentDB db = shipped();
  const EnemyDef& d = enemy(db, "dreadnought");
  const EnemyDef& c = enemy(db, "carrier");
  CHECK(d.shape == Shape::Hexagon);
  CHECK(d.size > c.size);
  CHECK(d.hp > c.hp);
  CHECK(d.speed < c.speed);
  CHECK(d.hpBar);
  CHECK(d.hpBarSegments > c.hpBarSegments);
  CHECK(d.shadowCaster);
  CHECK_FALSE(d.boss);
  CHECK(d.launchInto == db.enemy_index("carrier"));
  CHECK(d.launchTotal >= 1);
  CHECK((d.traits & kTraitCarrier) != 0);
  CHECK(d.visual.color == "enemy.dreadnought");
}

TEST_CASE("M4.6 Shipyard, Comet and Bastion: one gimmick block each, a boss each") {
  const ContentDB db = shipped();
  const EnemyPlanetDef& yard = planet(db, "shipyard");
  CHECK(yard.bigLaunchEvery == 3);
  REQUIRE(yard.bigLaunch.size() == 1);  // M4.7: the Carrier beside the Dreadnought made wave 3 too heavy
  CHECK(yard.bigLaunch[0].enemy == db.enemy_index("dreadnought"));
  CHECK(yard.bigLaunch[0].count == 1);
  bool favCarrier = false, favDread = false;
  for (int e : yard.favors) {
    favCarrier = favCarrier || e == db.enemy_index("carrier");
    favDread = favDread || e == db.enemy_index("dreadnought");
  }
  CHECK(favCarrier);  // favours Carriers -> Dreadnoughts (PLAN 5.8)
  CHECK(favDread);
  const EnemyPlanetDef& comet = planet(db, "comet");
  CHECK(comet.orbitSpeed == doctest::Approx(1.2f * 3.14159265f / 180.0f));
  REQUIRE_FALSE(comet.favors.empty());
  CHECK(comet.favors[0] == db.enemy_index("dart"));
  const EnemyPlanetDef& bastion = planet(db, "bastion");
  CHECK(bastion.moonCount == 3);
  CHECK(bastion.moonHp == doctest::Approx(90.0f));
  CHECK(bastion.moonOrbit > bastion.radius);
  REQUIRE_FALSE(bastion.favors.empty());
  CHECK(bastion.favors[0] == db.enemy_index("bulwark"));
  for (const char* p : {"shipyard", "comet", "bastion"}) {
    CAPTURE(p);
    const EnemyPlanetDef& ep = planet(db, p);
    REQUIRE(ep.boss != kNoIndex);
    const EnemyDef& b = db.enemies[static_cast<size_t>(ep.boss)];
    CHECK(b.boss);
    CHECK(b.shape == Shape::Star);
    CHECK(b.hpBar);
    CHECK(b.hp >= 100.0f);  // M4.7: bosses tuned down
    CHECK(b.launchTotal > 0);
    CHECK(ep.visual.color == "enemy_planet." + std::string(p));
  }
  // The batch 1 planets have none of these blocks.
  for (const char* p : {"forge", "hive", "veil", "garden"}) {
    CAPTURE(p);
    const EnemyPlanetDef& ep = planet(db, p);
    CHECK(ep.bigLaunch.empty());
    CHECK(ep.orbitSpeed == 0.0f);
    CHECK(ep.moonCount == 0);
  }
}

TEST_CASE("M4.6 m4_sector_b: three lanes (one added), Shipyard, Bastion and Comet, a boss each") {
  const ContentDB db = shipped();
  const int set = db.wave_set_index("m4_sector_b");
  REQUIRE(set != kNoIndex);
  const WaveSetDef& ws = db.waveSets[static_cast<size_t>(set)];
  CHECK(ws.planet == db.planet_index("large"));
  REQUIRE(ws.extraLanes.size() == 1);
  REQUIRE(ws.sector.size() == 3);
  std::map<int, int> planetsByDef;
  for (const SectorPlanetDef& sp : ws.sector) ++planetsByDef[sp.planet];
  CHECK(planetsByDef.count(db.enemy_planet_index("shipyard")) == 1);
  CHECK(planetsByDef.count(db.enemy_planet_index("comet")) == 1);
  CHECK(planetsByDef.count(db.enemy_planet_index("bastion")) == 1);
  int bosses = 0;
  for (const WaveDef& wave : ws.waves)
    for (const SpawnDef& sp : wave.spawns) bosses += sp.enemy != kNoIndex && db.enemies[static_cast<size_t>(sp.enemy)].boss;
  CHECK(bosses == 3);
  CHECK(ws.waves.size() >= 6);  // two Shipyard big launches (waves 3 and 6)
}

TEST_CASE("M4.6 loader rejects broken big launches, orbits, moons and nested launches") {
  CHECK(anyContains(errorsWith("enemy_planets/shipyard.json", "\"enemy\": \"dreadnought\"", "\"enemy\": \"nobody\""),
                    "shipyard.json", "unknown enemy id 'nobody'"));
  CHECK(anyContains(errorsWith("enemy_planets/shipyard.json", "\"enemy\": \"dreadnought\"", "\"enemy\": \"hive_queen\""),
                    "shipyard.json", "boss"));
  CHECK(anyContains(errorsWith("enemy_planets/shipyard.json", "\"every\": 3", "\"every\": 0"), "shipyard.json", "every"));
  CHECK(anyContains(errorsWith("enemy_planets/comet.json", "\"degPerSecond\": 1.2", "\"degPerSecond\": 0"),
                    "comet.json", "degPerSecond"));
  CHECK(anyContains(errorsWith("enemy_planets/bastion.json", "\"count\": 3", "\"count\": 9"), "bastion.json", "count"));
  CHECK(anyContains(errorsWith("enemy_planets/bastion.json", "\"orbitRadius\": 270", "\"orbitRadius\": 100"),
                    "bastion.json", "orbitRadius"));
  // Three levels of launches (Dreadnought -> Dreadnought -> Carrier -> drifters) are refused.
  CHECK(anyContains(errorsWith("enemies/carrier.json", "\"enemy\": \"drifter_red\"", "\"enemy\": \"dreadnought\""),
                    "carrier.json", "launch"));
  CHECK(anyContains(errorsWith("enemies/dreadnought.json", "\"enemy\": \"carrier\"", "\"enemy\": \"dreadnought\""),
                    "dreadnought.json", "itself"));
}

}  // TEST_SUITE
