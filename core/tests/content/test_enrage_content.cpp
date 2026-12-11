// M4.7 content tests: the enrage rules (run pacing) load from rules.json with
// the numbers DECISIONS records, a sector may set its own start, and the
// loader rejects values that would calm a run down instead.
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

}  // namespace

TEST_SUITE("content") {

TEST_CASE("M4.7 enrage: shipped rules, sector override, rejections") {
  const ContentDB db = shipped();
  CHECK(db.rules.enrage.afterWaves == 18);
  CHECK(db.rules.enrage.countMultPerWave == doctest::Approx(1.15f));
  CHECK(db.rules.enrage.toughnessMultPerWave == doctest::Approx(1.15f));
  for (const WaveSetDef& ws : db.waveSets) CHECK(ws.enrageAfterWaves < 0);  // every set uses the rules

  const std::string rule = "\"enrage\": { \"afterWaves\": 18, \"countMultPerWave\": 1.15";
  CHECK(anyContains(errorsWith("rules.json", rule, "\"enrage\": { \"afterWaves\": 18, \"countMultPerWave\": 0.9"),
                    "rules.json", "countMultPerWave"));
  CHECK(anyContains(errorsWith("rules.json", rule, "\"enrage\": { \"afterWaves\": -1, \"countMultPerWave\": 1.15"),
                    "rules.json", "afterWaves"));
  CHECK(anyContains(errorsWith("rules.json", rule, "\"enrage\": { \"afterWaves\": 2.5, \"countMultPerWave\": 1.15"),
                    "rules.json", "whole number"));
  CHECK(anyContains(errorsWith("waves/m4_sector.json", "\"sector\": {", "\"sector\": { \"enrageAfterWaves\": 0,"),
                    "m4_sector.json", "enrageAfterWaves"));

  // A valid override loads.
  Files files = shippedFiles();
  std::string& text = files["waves/m4_sector.json"];
  const size_t at = text.find("\"sector\": {");
  REQUIRE(at != std::string::npos);
  text.replace(at, 11, "\"sector\": { \"enrageAfterWaves\": 12,");
  ContentDB custom;
  std::vector<std::string> errors;
  REQUIRE(load_content_from_strings(files, custom, errors));
  CHECK(errors.empty());
  CHECK(custom.waveSets[static_cast<size_t>(custom.wave_set_index("m4_sector"))].enrageAfterWaves == 12);
}

}  // TEST_SUITE
