// M3.1 stress scenarios (core/stress): they reach their target load, top-up
// holds it between ticks, and a stress run is deterministic.
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/sim.h"
#include "sim/world.h"
#include "stress/stress.h"

using namespace orbitfall;

namespace {

const ContentDB& shipped() {
  static ContentDB db;
  static bool loaded = false;
  if (!loaded) {
    std::vector<std::string> errors;
    REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
    loaded = true;
  }
  return db;
}

uint64_t runStress(const StressSpec& spec, uint32_t ticks) {
  const ContentDB& db = shipped();
  auto sim = std::make_unique<Sim>(stressConfig(spec, db, 99));
  StressState state;
  stressSetup(sim->world(), state, spec, db, 99);
  for (uint32_t t = 0; t < ticks; ++t) {
    stressTopUp(sim->world(), state);
    sim->step();
  }
  return sim->hash();
}

}  // namespace

TEST_CASE("stress: the three PLAN scenarios exist by name") {
  REQUIRE(kStressSpecCount == 3);
  CHECK(findStressSpec("100k-enemies") != nullptr);
  CHECK(findStressSpec("500k-projectiles") != nullptr);
  CHECK(findStressSpec("mixed-late-game") != nullptr);
  CHECK(findStressSpec("100k") == nullptr);
  CHECK(findStressSpec("") == nullptr);
  CHECK(findStressSpec(nullptr) == nullptr);
}

TEST_CASE("stress: every scenario reaches and holds its load") {
  const ContentDB& db = shipped();
  for (uint32_t k = 0; k < kStressSpecCount; ++k) {
    const StressSpec& spec = kStressSpecs[k];
    CAPTURE(spec.name);
    auto sim = std::make_unique<Sim>(stressConfig(spec, db, 5));
    World& w = sim->world();
    StressState state;
    stressSetup(w, state, spec, db, 5);
    CHECK(w.running());
    CHECK(w.enemies.count >= spec.enemies);
    CHECK(w.projectiles.count >= spec.projectiles);
    CHECK(w.falling.count >= spec.falling);
    CHECK(w.enemies.overflowCount == 0);
    CHECK(w.projectiles.overflowCount == 0);
    if (spec.buildings) {
      uint32_t built = 0;
      for (uint32_t s = 0; s < w.siteCount(); ++s) built += w.site(s).type >= 0 ? 1u : 0u;
      CHECK(built >= w.slotCount() / 2);  // footprints cover the rest
    }
    for (int t = 0; t < 3; ++t) {
      sim->step();
      stressTopUp(w, state);
      CHECK(w.enemies.count >= spec.enemies);
      CHECK(w.projectiles.count >= spec.projectiles);
      CHECK(w.falling.count >= spec.falling);
      CHECK(w.events.size() == 0);
      CHECK(w.phase == Phase::Wave);  // the planet never falls
    }
  }
}

TEST_CASE("stress: a stress run is deterministic") {
  const StressSpec* spec = findStressSpec("mixed-late-game");
  REQUIRE(spec != nullptr);
  CHECK(runStress(*spec, 6) == runStress(*spec, 6));
}
