// M5.8 content tests: the shipped Target Missiles is a marking weapon (marks
// block, salvo and delay stats), its 3 x 4 tree reaches the mark cap, regen,
// salvo size, delay and splash, the loader checks the new fields, and on the
// shipped M1 waves marks and salvos only come from commands.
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

TEST_CASE("M5.8 content: Target Missiles is a marking weapon with a real tree") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  const int i = db.weapon_index("target_missiles");
  REQUIRE(i != kNoIndex);
  const WeaponDef& w = db.weapons[static_cast<size_t>(i)];
  CHECK(w.marks);
  CHECK(w.damageType == DamageType::Explosive);
  CHECK(w.missileSpeed > 0.0f);
  CHECK(w.missileTurn > 0.0f);
  CHECK(w.base[WeaponStat::Splash] > 0.0f);
  CHECK(w.base[WeaponStat::Salvo] == 1.0f);
  CHECK(w.base[WeaponStat::Delay] > 0.0f);
  CHECK(w.base[WeaponStat::Charges] >= 2.0f);  // the mark cap
  // The tree reaches the mark cap, regen, salvo size, delay and splash.
  std::set<WeaponStat> reached;
  for (const WeaponBranchDef& b : w.branches)
    for (const WeaponNodeDef& n : b.nodes)
      for (const WeaponModifier& m : n.mods) reached.insert(m.stat);
  for (const WeaponStat s : {WeaponStat::Charges, WeaponStat::Cooldown, WeaponStat::Salvo, WeaponStat::Delay,
                             WeaponStat::Splash, WeaponStat::Damage})
    CHECK_MESSAGE(reached.count(s) == 1, weapon_stat_name(s));
  // Fully unlocked: more marks, more missiles each, sooner launch.
  uint8_t all[kWeaponBranches] = {kWeaponNodes, kWeaponNodes, kWeaponNodes};
  const WeaponStats top = weaponStats(w, all, db.rules.weapons.minCooldown);
  CHECK(top[WeaponStat::Charges] > w.base[WeaponStat::Charges]);
  CHECK(top[WeaponStat::Salvo] > 1.0f);
  CHECK(top[WeaponStat::Delay] < w.base[WeaponStat::Delay]);
  CHECK(top[WeaponStat::Cooldown] < w.base[WeaponStat::Cooldown]);
  // The other weapons are not marking weapons.
  CHECK_FALSE(db.weapons[static_cast<size_t>(db.weapon_index("slingshot"))].marks);
  CHECK_FALSE(db.weapons[static_cast<size_t>(db.weapon_index("orbital_gun"))].marks);
}

TEST_CASE("M5.8 content: on the M1 waves marks and salvos come only from commands") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  Sim sim;
  initWorld(sim.world(), db, 0, 5);
  World& w = sim.world();
  sim.push(cmd::selectWeapon(0, db.weapon_index("target_missiles")));
  sim.push(cmd::startWave(0));
  int launched = 0, hits = 0;
  float dealt = 0.0f;
  const auto drain = [&]() {
    for (const Event& e : w.events.items) {
      launched += e.type == EventType::SalvoLaunched ? 1 : 0;
      if (e.type == EventType::WeaponFired) {
        ++hits;
        dealt += e.value;
      }
    }
    w.events.clear();
  };
  // Run until an enemy comes within reach (planet radius + range).
  sim.step();
  const float reach = w.planet->radius + weaponStats(w)[WeaponStat::Range] - 40.0f;
  uint32_t best = kInvalidIndex;
  for (int k = 0; k < 30 * 60 && best == kInvalidIndex; ++k) {
    sim.step();
    drain();
    for (uint32_t e = 0; e < w.enemies.count; ++e) {
      const float d = std::sqrt(w.enemies.posX[e] * w.enemies.posX[e] + w.enemies.posY[e] * w.enemies.posY[e]);
      if (d < reach) best = e;
    }
  }
  CHECK(launched == 0);
  CHECK(w.weapon.marksPlaced == 0);
  REQUIRE(best != kInvalidIndex);
  sim.push(cmd::markTarget(sim.tick(), w.enemies.posX[best], w.enemies.posY[best], 4));
  for (int k = 0; k < 30 * 8 && hits == 0; ++k) {
    sim.step();
    drain();
  }
  CHECK(launched == 1);
  CHECK(hits == 1);
  CHECK(dealt > 0.0f);
}

TEST_CASE("M5.8 loader: malformed marking fields are rejected") {
  const Files files = contentFiles();
  const std::string f = "weapons/target_missiles.json";
  CHECK(rejectedWith(files, f, "\"salvo\": 1,", "\"salvo\": 0,", "'salvo'"));
  CHECK(rejectedWith(files, f, "\"delay\": 2.5", "\"delay\": -1", "'delay'"));
  CHECK(rejectedWith(files, f, "\"missileSpeed\": 260", "\"missileSpeed\": 0", "'missileSpeed'"));
  CHECK(rejectedWith(files, f, "{\"stat\": \"salvo\", \"op\": \"add\", \"value\": 1}",
                     "{\"stat\": \"salvo\", \"op\": \"add\", \"value\": 0.5}", "whole-number"));
}
