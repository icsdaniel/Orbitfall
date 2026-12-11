// M4.5 content tests: the Carrier, the four bosses, the Veil and Garden
// planets and the Forge/Hive gimmicks, the m4_sector4 wave set (extra lanes,
// one boss per planet), and the loader's rejections for broken launches,
// bosses, boss entries and extra lanes.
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

TEST_CASE("M4.5 Carrier: a slow hexagon with an HP bar and a shadow that launches red drifters") {
  const ContentDB db = shipped();
  const EnemyDef& c = enemy(db, "carrier");
  CHECK(c.shape == Shape::Hexagon);
  CHECK(c.hpBar);
  CHECK(c.shadowCaster);
  CHECK((c.traits & kTraitCarrier) != 0u);
  CHECK(c.launchInto == db.enemy_index("drifter_red"));
  CHECK(c.launchCount == 2);
  CHECK(c.launchEvery == doctest::Approx(5.0));
  CHECK(c.launchTotal == 8);
  CHECK(c.hp == doctest::Approx(40.0));
  CHECK(c.speed < enemy(db, "brick").speed);  // slow
  CHECK_FALSE(c.boss);
}

TEST_CASE("M4.5 bosses: one star per planet with an HP bar and one behaviour hook") {
  const ContentDB db = shipped();
  for (const char* p : {"forge", "hive", "veil", "garden"}) {
    CAPTURE(p);
    const EnemyPlanetDef& ep = planet(db, p);
    REQUIRE(ep.boss != kNoIndex);
    const EnemyDef& b = db.enemies[static_cast<size_t>(ep.boss)];
    CHECK(b.boss);
    CHECK(b.shape == Shape::Star);
    CHECK(b.hpBar);
    CHECK_FALSE(b.name.empty());
    CHECK(b.hp >= 100.0f);  // M4.7: bosses tuned down (120-150 HP) so lane towers can stop them
    CHECK((b.launchTotal > 0 || b.shield > 0.0f));  // launches like a Carrier, or a shield
  }
  int bosses = 0;
  for (const EnemyDef& e : db.enemies) bosses += e.boss ? 1 : 0;
  CHECK(bosses == 7);  // M4.6: + one per batch 2 planet
}

TEST_CASE("M4.5 planet gimmicks: Hive curve, Forge shell and Carriers, Veil veiled, Garden regrow") {
  const ContentDB db = shipped();
  const EnemyPlanetDef& hive = planet(db, "hive");
  REQUIRE(hive.spawnCurve.size() == 3);
  CHECK(hive.spawnCurve.front().y == doctest::Approx(2.0));  // twice the units near death
  CHECK(hive.spawnCurve.back().x == doctest::Approx(1.0));
  CHECK(hive.spawnCurve.back().y == doctest::Approx(1.0));   // as authored at full HP
  const EnemyPlanetDef& forge = planet(db, "forge");
  CHECK(forge.shellAbove == doctest::Approx(0.5));
  CHECK(forge.shellMult == doctest::Approx(0.5));
  bool carriers = false;
  for (const auto& row : forge.spawnTable) carriers = carriers || row.enemy == db.enemy_index("carrier");
  CHECK(carriers);
  const EnemyPlanetDef& veil = planet(db, "veil");
  CHECK(veil.veiled);
  REQUIRE_FALSE(veil.favors.empty());
  CHECK(veil.favors[0] == db.enemy_index("phantom"));
  const EnemyPlanetDef& garden = planet(db, "garden");
  CHECK(garden.regrowPerSec == doctest::Approx(3.0));
  CHECK(garden.regrowPause == doctest::Approx(6.0));
  REQUIRE_FALSE(garden.favors.empty());
  CHECK(garden.favors[0] == db.enemy_index("spore"));
  // Only their own gimmick each.
  CHECK_FALSE(hive.veiled);
  CHECK(hive.shellMult == doctest::Approx(1.0));
  CHECK(garden.spawnCurve.empty());
  CHECK(veil.regrowPerSec == 0.0f);
}

TEST_CASE("M4.5 m4_sector4: four lanes (two added by the set), four planets, one boss each") {
  const ContentDB db = shipped();
  const int set = db.wave_set_index("m4_sector4");
  REQUIRE(set != kNoIndex);
  const WaveSetDef& ws = db.waveSets[static_cast<size_t>(set)];
  CHECK(ws.planet == db.planet_index("large"));
  REQUIRE(ws.extraLanes.size() == 2);
  const PlanetDef* host = ws.host(db.planets, ws.planet);
  REQUIRE(host != nullptr);
  REQUIRE(host->lanes.size() == 4);
  CHECK(host->lanes[2].id == "C");
  CHECK(host->lanes[3].id == "D");
  CHECK(db.planets[static_cast<size_t>(ws.planet)].lanes.size() == 2);  // the planet itself is unchanged
  REQUIRE(ws.sector.size() == 4);
  std::map<int, int> bosses;
  for (const WaveDef& wave : ws.waves) {
    for (const SpawnDef& sp : wave.spawns) {
      if (sp.enemy == kNoIndex || !db.enemies[static_cast<size_t>(sp.enemy)].boss) continue;
      ++bosses[sp.lane];
      CHECK(sp.count == 1);
      for (const SectorPlanetDef& p : ws.sector)
        if (p.lane == sp.lane) CHECK(db.enemyPlanets[static_cast<size_t>(p.planet)].boss == sp.enemy);
    }
  }
  CHECK(bosses.size() == 4);
  // Older sets have no extra lanes.
  for (const WaveSetDef& other : db.waveSets)
    if (other.id != "m4_sector4" && other.id != "m4_sector_b") CHECK_MESSAGE(other.hosts.empty(), other.id);
}

TEST_CASE("M4.5 loader rejects broken launches, bosses, boss entries and extra lanes") {
  CHECK(anyContains(errorsWith("enemies/carrier.json", "\"enemy\": \"drifter_red\"", "\"enemy\": \"nobody\""),
                    "carrier.json", "unknown enemy id 'nobody'"));
  CHECK(anyContains(errorsWith("enemies/carrier.json", "\"count\": 2", "\"count\": 9"), "carrier.json", "total"));
  CHECK(anyContains(errorsWith("enemies/carrier.json", "\"enemy\": \"drifter_red\"", "\"enemy\": \"hive_queen\""),
                    "carrier.json", "may not launch"));
  CHECK(anyContains(errorsWith("enemies/hive_queen.json", "\"shape\": \"star\"", "\"shape\": \"circle\""),
                    "hive_queen.json", "star"));
  CHECK(anyContains(errorsWith("enemies/carrier.json", "\"shape\": \"hexagon\"", "\"shape\": \"star\""),
                    "carrier.json", "boss"));
  CHECK(anyContains(errorsWith("enemy_planets/hive.json", "\"boss\": \"hive_queen\"", "\"boss\": \"carrier\""),
                    "hive.json", "no 'boss' block"));
  CHECK(anyContains(errorsWith("enemy_planets/hive.json", "\"boss\": \"hive_queen\",", ""), "m4_sector4.json",
                    "has no 'boss'"));
  CHECK(anyContains(errorsWith("enemy_planets/hive.json", "[[0, 2.0], [0.5, 1.5], [1, 1.0]]", "[[0.5, 2.0], [0.2, 1.0]]"),
                    "hive.json", "ascending"));
  CHECK(anyContains(errorsWith("waves/m4_sector4.json", "{ \"id\": \"C\", \"bearingDeg\": 100 }",
                               "{ \"id\": \"A\", \"bearingDeg\": 100 }"),
                    "m4_sector4.json", "already has lane 'A'"));
  CHECK(anyContains(errorsWith("waves/m4_sector4.json", "{\"lane\": \"A\", \"boss\": true}",
                               "{\"lane\": \"A\", \"boss\": true, \"enemy\": \"brick\"}"),
                    "m4_sector4.json", "enemy"));
}

}  // TEST_SUITE
