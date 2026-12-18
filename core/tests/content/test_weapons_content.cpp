// M5.1 content tests: the three player weapons (DECISIONS Q26) load with
// their archetype data and a 3 x 4 skill tree, rules.weapons is read, and the
// loader rejects malformed weapon files.
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/mathx.h"
#include "sim/sim.h"
#include "systems/weapons.h"

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

using namespace orbitfall;

namespace {

using Files = std::map<std::string, std::string>;

Files weaponFiles() {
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

bool rejectedWith(Files files, const std::string& file, const std::string& from, const std::string& to,
                  const std::string& needle) {
  std::string& text = files[file];
  const size_t at = text.find(from);
  REQUIRE_MESSAGE(at != std::string::npos, file << " lacks " << from);
  text.replace(at, from.size(), to);
  ContentDB db;
  std::vector<std::string> errors;
  if (load_content_from_strings(files, db, errors)) return false;
  for (const std::string& e : errors)
    if (e.find(file) != std::string::npos && e.find(needle) != std::string::npos) return true;
  for (const std::string& e : errors) MESSAGE(e);
  return false;
}

}  // namespace

TEST_CASE("M5.1 weapons: the three shipped weapons load with a 3 x 4 tree") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  REQUIRE(db.weapons.size() == 3);
  for (const char* id : {"slingshot", "target_missiles", "orbital_gun"}) {
    CAPTURE(id);
    const int i = db.weapon_index(id);
    REQUIRE(i != kNoIndex);
    const WeaponDef& w = db.weapons[static_cast<size_t>(i)];
    CHECK(!w.name.empty());
    CHECK(!w.description.empty());
    CHECK(w.base[WeaponStat::Damage] > 0.0f);
    CHECK(w.base[WeaponStat::Cooldown] > 0.0f);
    CHECK(w.base[WeaponStat::Charges] >= 1.0f);
    CHECK(w.base[WeaponStat::Range] > 0.0f);
    REQUIRE(w.branches.size() == kWeaponBranches);
    for (const WeaponBranchDef& b : w.branches) {
      REQUIRE(b.nodes.size() == kWeaponNodes);
      for (const WeaponNodeDef& n : b.nodes) {
        CHECK(n.cost >= 1);
        CHECK(!n.mods.empty());
      }
    }
    // Every node changes at least one stat.
    uint8_t nodes[kWeaponBranches] = {};
    WeaponStats before = weaponStats(w, nodes, db.rules.weapons.minCooldown);
    for (int b = 0; b < kWeaponBranches; ++b) {
      for (int n = 0; n < kWeaponNodes; ++n) {
        ++nodes[b];
        const WeaponStats after = weaponStats(w, nodes, db.rules.weapons.minCooldown);
        bool changed = false;
        for (int s = 0; s < kWeaponStatCount; ++s) changed = changed || after.v[s] != before.v[s];
        CHECK_MESSAGE(changed, w.branches[static_cast<size_t>(b)].nodes[static_cast<size_t>(n)].id);
        before = after;
      }
    }
  }
  // Q9: the Slingshot aims along the mount (rotation aims it); the others aim freely.
  CHECK(db.weapons[static_cast<size_t>(db.weapon_index("slingshot"))].aim == WeaponAim::Mount);
  CHECK(db.weapons[static_cast<size_t>(db.weapon_index("target_missiles"))].aim == WeaponAim::Free);
  CHECK(db.weapons[static_cast<size_t>(db.weapon_index("orbital_gun"))].aim == WeaponAim::Free);
  CHECK(db.rules.weapons.skillPointEveryLevels == 2);  // Q27
  CHECK(db.rules.weapons.mount == doctest::Approx(-0.5f * kPi));
}

TEST_CASE("M5.1 weapons: a shipped weapon picked on the M1 waves fires only on command") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  Sim sim;
  initWorld(sim.world(), db, 0, 5);
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, db.weapon_index("slingshot")));
  sim.push(cmd::startWave(0));
  int fired = 0;
  for (int k = 0; k < 30 * 20; ++k) {
    sim.step();
    for (const Event& e : w.events.items) fired += e.type == EventType::WeaponFired ? 1 : 0;
    w.events.clear();
  }
  CHECK(w.weapon.def == db.weapon_index("slingshot"));
  CHECK(w.weapon.locked);
  CHECK(fired == 0);
  sim.push(cmd::fireWeapon(sim.tick()));
  sim.step();
  for (const Event& e : w.events.items) fired += e.type == EventType::WeaponFired ? 1 : 0;
  CHECK(fired == 1);
}

TEST_CASE("M5.1 loader: malformed weapon files are rejected") {
  const Files files = weaponFiles();
  const std::string f = "weapons/slingshot.json";
  CHECK(rejectedWith(files, f, "\"aim\": \"mount\"", "\"aim\": \"auto\"", "'aim'"));
  CHECK(rejectedWith(files, f, "\"charges\": 1,", "\"charges\": 0,", "'charges'"));
  CHECK(rejectedWith(files, f, "\"cooldown\": 6", "\"cooldown\": 0", "'cooldown'"));
  CHECK(rejectedWith(files, f, "{\"stat\": \"charges\", \"op\": \"add\", \"value\": 1}",
                     "{\"stat\": \"charges\", \"op\": \"mul\", \"value\": 2}", "whole-number"));
  CHECK(rejectedWith(files, f, "{\"stat\": \"damage\", \"op\": \"add\", \"value\": 2}",
                     "{\"stat\": \"warp\", \"op\": \"add\", \"value\": 2}", "'stat'"));
  // M5.2: pierce and shots take whole-number adds; power fractions stay in (0, 1].
  CHECK(rejectedWith(files, f, "{\"stat\": \"pierce\", \"op\": \"add\", \"value\": 1}",
                     "{\"stat\": \"pierce\", \"op\": \"add\", \"value\": 1.5}", "whole-number"));
  CHECK(rejectedWith(files, f, "{\"stat\": \"shots\", \"op\": \"add\", \"value\": 1}",
                     "{\"stat\": \"shots\", \"op\": \"mul\", \"value\": 2}", "whole-number"));
  CHECK(rejectedWith(files, f, "\"minRange\": 0.35", "\"minRange\": 0", "'minRange'"));
  CHECK(rejectedWith(files, f, "\"spreadDeg\": 7", "\"spreadDeg\": 90", "'spreadDeg'"));
  // A branch with three nodes, and a tree with two branches.
  CHECK(rejectedWith(files, f,
                     ",\n      {\"id\": \"meteor_sling\", \"name\": \"Meteor Sling\", \"cost\": 2, \"mods\": "
                     "[{\"stat\": \"damage\", \"op\": \"mul\", \"value\": 1.5}]}",
                     "", "exactly 4 nodes"));
  const std::string text = files.at(f);
  const size_t reach = text.find(",\n    { \"id\": \"volley\"");
  REQUIRE(reach != std::string::npos);
  const size_t end = text.find("\n  ],", reach);
  REQUIRE(end != std::string::npos);
  CHECK(rejectedWith(files, f, text.substr(reach, end - reach), "", "exactly 3 branches"));
}

TEST_CASE("M5.2 slingshot content: a pull-powered, piercing projectile weapon with a real tree") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  const WeaponDef& w = db.weapons[static_cast<size_t>(db.weapon_index("slingshot"))];
  CHECK(w.aim == WeaponAim::Mount);  // Q9: rotation aims it
  CHECK(w.base[WeaponStat::Speed] > 0.0f);  // real projectiles
  CHECK(w.base[WeaponStat::Pierce] >= 1.0f);
  CHECK(w.base[WeaponStat::Shots] == 1.0f);
  CHECK(w.hasPower);
  CHECK(w.minRange < 1.0f);
  CHECK(w.minSpeed < 1.0f);
  CHECK(w.spread > 0.0f);
  // The tree reaches pierce, power (damage), multi-shot and the cooldown.
  bool seen[kWeaponStatCount] = {};
  for (const WeaponBranchDef& b : w.branches)
    for (const WeaponNodeDef& n : b.nodes)
      for (const WeaponModifier& m : n.mods) seen[static_cast<int>(m.stat)] = true;
  for (const WeaponStat s : {WeaponStat::Pierce, WeaponStat::Damage, WeaponStat::Shots, WeaponStat::Cooldown}) {
    CAPTURE(weapon_stat_name(s));
    CHECK(seen[static_cast<int>(s)]);
  }
  // Fully unlocked, it stays within the volley cap.
  uint8_t all[kWeaponBranches] = {kWeaponNodes, kWeaponNodes, kWeaponNodes};
  const WeaponStats top = weaponStats(w, all, db.rules.weapons.minCooldown);
  CHECK(top[WeaponStat::Shots] <= static_cast<float>(kMaxWeaponVolley));
  CHECK(top[WeaponStat::Pierce] > w.base[WeaponStat::Pierce]);
  // The other two weapons keep the instant M5.1 path until M5.8 / M5.9.
  CHECK(db.weapons[static_cast<size_t>(db.weapon_index("target_missiles"))].base[WeaponStat::Speed] == 0.0f);
  CHECK(db.weapons[static_cast<size_t>(db.weapon_index("orbital_gun"))].base[WeaponStat::Speed] == 0.0f);
}

TEST_CASE("M5.2 slingshot content: a full pull on the M1 waves launches a stone that hits") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  Sim sim;
  initWorld(sim.world(), db, 0, 5);
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, db.weapon_index("slingshot")));
  sim.push(cmd::startWave(0));
  // Fire whenever a charge is ready while the planet spins: the mount sweeps the sky.
  sim.push(cmd::rotateInput(0, 1.0f));
  for (int k = 0; k < 30 * 60; ++k) {
    if (w.running() && w.weapon.charges > 0) sim.push(cmd::fireWeapon(sim.tick(), 0.0f, 1.0f));
    sim.step();
    w.events.clear();
  }
  CHECK(w.weapon.shotsFired >= 3);
  CHECK(w.weapon.hits >= 1);
}
