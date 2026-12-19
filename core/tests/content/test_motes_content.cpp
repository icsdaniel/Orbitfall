// Light motes content: the shipped rules turn them on with a small value
// (a bonus, not an economy), and the loader rejects nonsense.
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

using namespace orbitfall;

TEST_SUITE("content") {

TEST_CASE("light motes: shipped rules") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  REQUIRE(errors.empty());
  const MoteRulesDef& m = db.rules.motes;
  CHECK(m.enabled);
  CHECK(m.everyMin > 0.0f);
  CHECK(m.everyMax >= m.everyMin);
  CHECK(m.lifetime >= 2.0f);  // long enough to reach with a thumb
  CHECK(m.value > 0.0f);
  CHECK(m.value <= 10.0f);    // a little extra, never the main income
  CHECK(m.distMax >= m.distMin);
  CHECK(m.maxAlive >= 1);
  CHECK(m.maxAlive <= 8);
}

}  // TEST_SUITE
