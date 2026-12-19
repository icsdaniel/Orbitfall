// M6.1 satellites content: the shipped batch loads, every kind is present,
// every home planet has an orbit ring, and the loader rejects nonsense.
#include <map>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

using namespace orbitfall;

TEST_SUITE("content") {

TEST_CASE("M6.1 satellites: shipped batch") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  REQUIRE(errors.empty());
  REQUIRE(db.satellites.size() >= 3);
  bool kinds[3] = {false, false, false};
  for (const SatelliteDef& s : db.satellites) {
    kinds[static_cast<int>(s.kind)] = true;
    CHECK(s.cost > 0.0f);
    CHECK(s.darkMult < 1.0f);  // every satellite wants the light
    CHECK_FALSE(s.description.empty());
  }
  CHECK(kinds[0]);
  CHECK(kinds[1]);
  CHECK(kinds[2]);
  for (const PlanetDef& p : db.planets) {
    CHECK(p.orbitSlots >= 3);
    CHECK(p.orbitSlots <= 8);
    CHECK(p.orbitAltitude > p.elevatedHeight);
  }
}

TEST_CASE("M6.1 satellites: loader errors") {
  auto load = [](const std::string& json) {
    ContentDB db;
    std::vector<std::string> errors;
    std::map<std::string, std::string> files{{"satellites/bad.json", json}};
    load_content_from_strings(files, db, errors);
    return errors;
  };
  CHECK_FALSE(load(R"({"id": "bad", "kind": "warp", "cost": 1, "visual": {"shape": "circle", "color": "x"}})").empty());
  CHECK_FALSE(load(R"({"id": "bad", "kind": "laser", "cost": 1, "range": 100, "damage": 1, "visual": {"shape": "circle", "color": "x"}})").empty());  // no fireRate
  CHECK_FALSE(load(R"({"id": "bad", "kind": "field", "cost": 1, "range": 100, "slow": 1.5, "visual": {"shape": "circle", "color": "x"}})").empty());
  CHECK_FALSE(load(R"({"id": "bad", "kind": "sail", "cost": 1, "income": 2, "darkMult": 2, "visual": {"shape": "circle", "color": "x"}})").empty());
  bool okOnlyMissingRules = true;
  for (const std::string& e : load(R"({"id": "bad", "kind": "sail", "cost": 1, "income": 2, "visual": {"shape": "diamond", "color": "x"}})"))
    if (e.find("bad.json") != std::string::npos) okOnlyMissingRules = false;
  CHECK(okOnlyMissingRules);
}

}  // TEST_SUITE
