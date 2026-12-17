// M5.3 content tests: tower actives as data (boost mods, pulse) load with the
// shipped numbers, and malformed active blocks are rejected.
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "systems/combat.h"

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

std::string joined(const std::vector<std::string>& errors) {
  std::string s;
  for (const std::string& e : errors) s += "\n  " + e;
  return s;
}

void edit(Files& files, const std::string& file, const std::string& from, const std::string& to) {
  REQUIRE_MESSAGE(files.count(file) == 1, file);
  std::string& text = files[file];
  const size_t at = text.find(from);
  REQUIRE_MESSAGE(at != std::string::npos, file << " does not contain: " << from);
  text.replace(at, from.size(), to);
}

// True when loading fails with an error naming `file` and containing `needle`.
bool rejected(const Files& files, const std::string& file, const std::string& needle) {
  ContentDB db;
  std::vector<std::string> errors;
  if (load_content_from_strings(files, db, errors)) return false;
  for (const std::string& e : errors)
    if (e.find(file) != std::string::npos && e.find(needle) != std::string::npos) return true;
  MESSAGE("errors were:" << joined(errors));
  return false;
}

ContentDB shippedDb() {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE_MESSAGE(load_content(ORBITFALL_CONTENT_DIR, db, errors), joined(errors));
  return db;
}


const BuildingDef& def(const ContentDB& db, const char* id) {
  const int i = db.building_index(id);
  REQUIRE_MESSAGE(i != kNoIndex, id);
  return db.buildings[static_cast<size_t>(i)];
}

}  // namespace

TEST_CASE("M5.3 content: shipped tower actives") {
  const ContentDB db = shippedDb();
  const BuildingDef& gat = def(db, "gatling");
  REQUIRE(gat.hasActive);
  CHECK(gat.active.kind == ActiveKind::Boost);
  REQUIRE(gat.active.mods.size() == 1);
  CHECK(gat.active.mods[0].stat == UpgradeStat::FireRate);
  CHECK(gat.active.mods[0].value == doctest::Approx(2.0f));
  const BuildingDef& flak = def(db, "flak");
  REQUIRE(flak.hasActive);
  CHECK(flak.active.mods.size() == 2);
  const BuildingDef& cryo = def(db, "cryo");
  REQUIRE(cryo.hasActive);
  CHECK(cryo.active.kind == ActiveKind::Pulse);
  CHECK(cryo.active.pulseSlow == doctest::Approx(0.8f));
  CHECK(cryo.active.pulseDamage > 0.0f);
  const BuildingDef& lens = def(db, "sun_lens");
  REQUIRE(lens.hasActive);
  CHECK(lens.active.kind == ActiveKind::Boost);
  CHECK(lens.active.mods.empty());
}

TEST_CASE("M5.3 loader: malformed actives are rejected") {
  SUBCASE("range is not an active stat") {
    Files files = shippedFiles();
    edit(files, "buildings/gatling.json", "\"mods\": [{ \"stat\": \"fireRate\", \"op\": \"mul\", \"value\": 2 }] }",
         "\"mods\": [{ \"stat\": \"range\", \"op\": \"mul\", \"value\": 2 }] }");
    CHECK(rejected(files, "gatling.json", "an active may only modify"));
  }
  SUBCASE("unknown kind") {
    Files files = shippedFiles();
    edit(files, "buildings/gatling.json", "\"kind\": \"boost\"", "\"kind\": \"nova\"");
    CHECK(rejected(files, "gatling.json", "unknown value 'nova'"));
  }
  SUBCASE("pulse without damage or slow") {
    Files files = shippedFiles();
    edit(files, "buildings/cryo.json", "\"pulse\": { \"damage\": 1, \"slow\": 0.8 }", "\"pulse\": {}");
    CHECK(rejected(files, "cryo.json", "a pulse needs damage or slow"));
  }
  SUBCASE("pulse block on a boost") {
    Files files = shippedFiles();
    edit(files, "buildings/gatling.json", "\"seconds\": 6,", "\"seconds\": 6, \"pulse\": { \"slow\": 0.5 },");
    CHECK(rejected(files, "gatling.json", "only a 'pulse' active"));
  }
}
