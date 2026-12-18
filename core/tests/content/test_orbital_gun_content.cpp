// M5.9 content tests: the shipped Orbital Gun is an orbit weapon whose data
// curves make altitude trade damage and sweep for reach, its 3 x 4 tree
// reaches damage, cooldown, charges, sweep, altitude, arc and range, the
// loader checks the orbit fields, and on the shipped M1 waves it fires only
// on command.
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/weapons.h"

#ifndef ORBITFALL_CONTENT_DIR
#define ORBITFALL_CONTENT_DIR "../content"
#endif

using namespace orbitfall;

namespace {

using Files = std::map<std::string, std::string>;

Files contentFiles() {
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

TEST_CASE("M5.9 content: the Orbital Gun is an orbit weapon; altitude trades damage and sweep for reach") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  const int i = db.weapon_index("orbital_gun");
  REQUIRE(i != kNoIndex);
  const WeaponDef& w = db.weapons[static_cast<size_t>(i)];
  CHECK(w.orbit);
  CHECK_FALSE(w.marks);
  CHECK(w.base[WeaponStat::Speed] == 0.0f);  // an instant beam, no projectile
  CHECK(w.minAltitude > 0.0f);
  CHECK(w.base[WeaponStat::Altitude] > w.minAltitude);
  CHECK(w.startAltitude >= w.minAltitude);
  CHECK(w.startAltitude <= w.base[WeaponStat::Altitude]);
  CHECK(w.base[WeaponStat::Arc] > 0.0f);
  CHECK(w.base[WeaponStat::Sweep] == 1.0f);
  const uint8_t none[kWeaponBranches] = {};
  const WeaponStats base = weaponStats(w, none, db.rules.weapons.minCooldown);
  const OrbitalState low = orbitalStatsAt(w, base, w.minAltitude);
  const OrbitalState high = orbitalStatsAt(w, base, w.base[WeaponStat::Altitude]);
  CHECK(low.sweep > high.sweep);
  CHECK(low.damage > high.damage);
  CHECK(low.reach < high.reach);
  // Exactly as the curves say, between their points.
  const float mid = 0.5f * (w.minAltitude + w.base[WeaponStat::Altitude]);
  const OrbitalState m = orbitalStatsAt(w, base, mid);
  CHECK(m.sweep == doctest::Approx(curveValue(w.sweepCurve, mid)));
  CHECK(m.reach == doctest::Approx(curveValue(w.reachCurve, mid) * base[WeaponStat::Range]));
  CHECK(m.damage == doctest::Approx(curveValue(w.damageCurve, mid) * base[WeaponStat::Damage]));
  // The tree.
  std::set<WeaponStat> reached;
  for (const WeaponBranchDef& b : w.branches)
    for (const WeaponNodeDef& n : b.nodes)
      for (const WeaponModifier& mod : n.mods) reached.insert(mod.stat);
  for (const WeaponStat s : {WeaponStat::Damage, WeaponStat::Cooldown, WeaponStat::Charges, WeaponStat::Sweep,
                             WeaponStat::Altitude, WeaponStat::Arc, WeaponStat::Range})
    CHECK_MESSAGE(reached.count(s) == 1, weapon_stat_name(s));
  uint8_t all[kWeaponBranches] = {kWeaponNodes, kWeaponNodes, kWeaponNodes};
  const WeaponStats top = weaponStats(w, all, db.rules.weapons.minCooldown);
  CHECK(top[WeaponStat::Altitude] > base[WeaponStat::Altitude]);
  CHECK(top[WeaponStat::Arc] > base[WeaponStat::Arc]);
  CHECK(top[WeaponStat::Sweep] > 1.0f);
  // The curves cover the highest altitude the tree allows.
  CHECK(w.sweepCurve.back().x >= top[WeaponStat::Altitude]);
  CHECK(w.reachCurve.back().x >= top[WeaponStat::Altitude]);
  CHECK(w.damageCurve.back().x >= top[WeaponStat::Altitude]);
  CHECK_FALSE(db.weapons[static_cast<size_t>(db.weapon_index("slingshot"))].orbit);
  CHECK_FALSE(db.weapons[static_cast<size_t>(db.weapon_index("target_missiles"))].orbit);
}

TEST_CASE("M5.9 content: on the M1 waves the Orbital Gun fires only on command") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  Sim sim;
  initWorld(sim.world(), db, 0, 5);
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, db.weapon_index("orbital_gun")));
  sim.push(cmd::setWeaponAltitude(0, 1000.0f));  // the top: the longest reach
  sim.push(cmd::startWave(0));
  int fired = 0;
  float dealt = 0.0f;
  const auto drain = [&]() {
    for (const Event& e : w.events.items) {
      if (e.type == EventType::WeaponFired) {
        ++fired;
        dealt += e.value;
      }
    }
    w.events.clear();
  };
  sim.step();
  uint32_t best = kInvalidIndex;
  for (int k = 0; k < 30 * 90 && best == kInvalidIndex; ++k) {
    sim.step();
    drain();
    const OrbitalState o = orbitalState(w);
    for (uint32_t e = 0; e < w.enemies.count; ++e) {
      const float dx = w.enemies.posX[e] - o.x, dy = w.enemies.posY[e] - o.y;
      const float off = std::fabs(std::remainder(std::atan2(dy, dx) - o.normal, 6.2831853f));
      if (std::sqrt(dx * dx + dy * dy) < o.reach - 30.0f && off < o.halfArc * 0.8f) best = e;
    }
    if (k % 3 == 0) sim.push(cmd::rotateInput(sim.tick(), 1.0f));  // sweep the satellite round
  }
  CHECK(fired == 0);
  CHECK(w.weapon.shotsFired == 0);
  REQUIRE(best != kInvalidIndex);
  sim.push(cmd::rotateInput(sim.tick(), 0.0f));
  sim.push(cmd::fireWeaponAt(sim.tick(), w.enemies.posX[best], w.enemies.posY[best], 4));
  for (int k = 0; k < 30 * 3 && fired == 0; ++k) {
    sim.step();
    drain();
  }
  CHECK(fired == 1);
  CHECK(dealt > 0.0f);
}

TEST_CASE("M5.9 loader: malformed orbit fields are rejected") {
  const Files files = contentFiles();
  const std::string f = "weapons/orbital_gun.json";
  CHECK(rejectedWith(files, f, "\"startAltitude\": 120", "\"startAltitude\": 900", "'startAltitude'"));
  CHECK(rejectedWith(files, f, "\"sweepDeg\": [[40, 480], [360, 120]]", "\"sweepDeg\": [[40, 480], [30, 120]]",
                     "ascending"));
  CHECK(rejectedWith(files, f, "\"damage\": [[40, 1.6], [360, 0.6]]", "\"damage\": [[40, 1.6], [360, 0]]",
                     "'damage'"));
  CHECK(rejectedWith(files, f, "\"reach\": [[40, 0.7], [360, 1.6]]", "\"reach\": [40, 0.7]", "[altitude, value]"));
  CHECK(rejectedWith(files, f, "\"altitude\": 240", "\"altitude\": 30", "stats.altitude"));
  CHECK(rejectedWith(files, f, "\"arc\": 110", "\"arc\": 0", "'arc'"));
}
