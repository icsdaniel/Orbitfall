// M5.4 content tests: the three planet abilities (Ring Laser, Time Dilation,
// Magnetic Pulse) load as generic effect lists, and the loader rejects
// malformed ability files. M5.5 adds Spin Overdrive, Meteor Call and Terraform.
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

bool hasKind(const AbilityDef& a, AbilityEffectKind kind) {
  for (const AbilityEffectDef& fx : a.effects)
    if (fx.kind == kind) return true;
  return false;
}

}  // namespace

TEST_CASE("M5.4 abilities: the three shipped planet abilities load as effect lists") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  REQUIRE(db.abilities.size() >= 3);
  for (const AbilityDef& a : db.abilities) {
    INFO(a.id);
    CHECK(!a.name.empty());
    CHECK(!a.description.empty());
    CHECK(a.cooldown > 0.0f);
    CHECK(a.duration <= a.cooldown);
    CHECK(a.lightCharged);
    CHECK(!a.effects.empty());
    CHECK(a.visual.color.rfind("ability.", 0) == 0);
  }
  const int ring = db.ability_index("ring_laser");
  const int dilation = db.ability_index("time_dilation");
  const int pulse = db.ability_index("magnetic_pulse");
  REQUIRE(ring >= 0);
  REQUIRE(dilation >= 0);
  REQUIRE(pulse >= 0);
  const AbilityDef& r = db.abilities[static_cast<size_t>(ring)];
  CHECK(hasKind(r, AbilityEffectKind::Ring));
  CHECK(r.duration > 0.0f);
  CHECK(r.effects[0].reach > 0.0f);
  CHECK(r.effects[0].damage > 0.0f);
  const AbilityDef& t = db.abilities[static_cast<size_t>(dilation)];
  CHECK(hasKind(t, AbilityEffectKind::Slow));
  CHECK(t.effects[0].falling);
  CHECK(t.effects[0].amount > 0.0f);
  CHECK(t.effects[0].amount <= kMaxSlow);
  const AbilityDef& p = db.abilities[static_cast<size_t>(pulse)];
  CHECK(hasKind(p, AbilityEffectKind::Push));
  CHECK(hasKind(p, AbilityEffectKind::StripShields));
  CHECK(std::string(ability_effect_kind_name(AbilityEffectKind::StripShields)) == "stripShields");
}

TEST_CASE("M5.4 abilities: the loader rejects malformed ability files") {
  const Files files = contentFiles();
  const std::string ring = "abilities/ring_laser.json";
  const std::string dil = "abilities/time_dilation.json";
  const std::string pulse = "abilities/magnetic_pulse.json";
  CHECK(rejectedWith(files, ring, "\"kind\": \"ring\"", "\"kind\": \"nuke\"", "unknown value 'nuke'"));
  CHECK(rejectedWith(files, ring, "\"reach\": 220", "\"reach\": 0", "a ring needs a reach"));
  CHECK(rejectedWith(files, ring, "\"duration\": 1.2", "\"duration\": 0", "duration"));
  CHECK(rejectedWith(files, ring, "\"cooldown\": 45", "\"cooldown\": 1", "must not exceed 'cooldown'"));
  CHECK(rejectedWith(files, dil, "\"amount\": 0.6", "\"amount\": 1", "amount"));
  CHECK(rejectedWith(files, pulse, "\"amount\": 60", "\"amount\": -5", "amount"));
  CHECK(rejectedWith(files, pulse, "\"effects\": [", "\"effects\": [], \"x\": [", "must not be empty"));
}

TEST_CASE("M5.5 abilities: Spin Overdrive, Meteor Call and Terraform load as generic effects") {
  ContentDB db;
  std::vector<std::string> errors;
  REQUIRE(load_content(ORBITFALL_CONTENT_DIR, db, errors));
  REQUIRE(db.abilities.size() >= 6);
  const int spin = db.ability_index("spin_overdrive");
  const int meteor = db.ability_index("meteor_call");
  const int terra = db.ability_index("terraform");
  REQUIRE(spin >= 0);
  REQUIRE(meteor >= 0);
  REQUIRE(terra >= 0);
  const AbilityDef& s = db.abilities[static_cast<size_t>(spin)];
  REQUIRE(hasKind(s, AbilityEffectKind::Spin));
  CHECK(s.effects[0].amount > 1.0f);
  CHECK(s.effects[0].accel >= 1.0f);
  CHECK(s.duration > 0.0f);
  CHECK_FALSE(s.targeted);
  const AbilityDef& m = db.abilities[static_cast<size_t>(meteor)];
  REQUIRE(hasKind(m, AbilityEffectKind::Meteor));
  CHECK(m.targeted);  // the only targeted one: the command carries the point
  CHECK(m.effects[0].count >= 1);
  CHECK(m.effects[0].count <= kMaxAbilityMeteors);
  CHECK(m.effects[0].damage > 0.0f);
  CHECK(m.effects[0].radius > 0.0f);
  CHECK(m.effects[0].reach > 0.0f);
  const AbilityDef& t = db.abilities[static_cast<size_t>(terra)];
  REQUIRE(hasKind(t, AbilityEffectKind::LightArc));
  CHECK(t.effects[0].amount > 0.0f);
  CHECK(t.duration > 0.0f);
  CHECK_FALSE(t.targeted);
  CHECK(std::string(ability_effect_kind_name(AbilityEffectKind::LightArc)) == "lightArc");
  for (const AbilityDef& a : db.abilities)
    if (a.id != "meteor_call") CHECK_FALSE(a.targeted);
}

TEST_CASE("M5.5 abilities: the loader rejects malformed spin, meteor and lightArc effects") {
  const Files files = contentFiles();
  const std::string spin = "abilities/spin_overdrive.json";
  const std::string meteor = "abilities/meteor_call.json";
  const std::string terra = "abilities/terraform.json";
  CHECK(rejectedWith(files, spin, "\"amount\": 2", "\"amount\": 0.5", "amount"));
  CHECK(rejectedWith(files, spin, "\"accel\": 2.5", "\"accel\": 50", "accel"));
  CHECK(rejectedWith(files, spin, "\"duration\": 8", "\"duration\": 0", "duration"));
  CHECK(rejectedWith(files, meteor, "\"count\": 6", "\"count\": 0", "count"));
  CHECK(rejectedWith(files, meteor, "\"count\": 6", "\"count\": 99", "count"));
  CHECK(rejectedWith(files, meteor, "\"radius\": 40", "\"radius\": 0", "radius"));
  CHECK(rejectedWith(files, meteor, "\"damage\": 4", "\"damage\": 0", "damage"));
  CHECK(rejectedWith(files, meteor, "\"duration\": 2", "\"duration\": 0", "duration"));
  CHECK(rejectedWith(files, terra, "\"amount\": 0.26", "\"amount\": 0", "amount"));
  CHECK(rejectedWith(files, terra, "\"amount\": 0.26", "\"amount\": 3", "amount"));
}
