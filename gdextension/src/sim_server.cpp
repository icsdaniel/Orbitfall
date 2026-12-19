#include "sim_server.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include "content/content_loader.h"
#include "sim/mathx.h"
#include "systems/cards.h"
#include "systems/combat.h"
#include "systems/focus.h"
#include "systems/sectors.h"
#include "systems/endless.h"
#include "systems/sun.h"
#include "systems/upgrades.h"
#include "systems/waves.h"
#include "systems/planet_abilities.h"
#include "systems/weapons.h"
#include "sim/version.h"

using namespace godot;
using orbitfall::Command;
using orbitfall_binding::Snapshot;

namespace {

constexpr float kDegToRad = 0.017453292519943295f;
constexpr int kFloatsPerInstance = 16;  // BatchRenderer layout
constexpr uint32_t kMaxTicksPerAdvance = 8;
constexpr uint32_t kLogMagic = 0x31474C4Fu;  // "OLG1"
constexpr size_t kLogHeaderBytes = 20;       // magic, seed, wave set, end tick, count

// Indexed by orbitfall::EventType.
const char* const kEventNames[] = {
    "None",        "LayerPopped",   "EnemyKilled",  "PlanetHit",     "StardustChanged",
    "WaveStarted", "WaveCleared",   "ShadowChanged", "GameOver",     "Victory",
    "BuildingPlaced", "BuildingSold", "CommandRejected",
    "BuildingUpgraded",  // M2.2
    // M2.10
    "FallingWarning", "FallingImpact", "ShieldAbsorbed", "ShieldOffline", "ShieldOnline",
    "BuildingActivated",  // M2.6
    "DrillOverheated", "DrillRestarted",  // M2.7
    "LayerRegrown", "EnemySplit",  // M2.5
    "AimChanged",  // M2.11
    "WeakPointHit",  // M2.4
    "EnemyPlanetDestroyed",  // M4.2
    "EnemyPlanetScouted",    // M4.3
    "ChildrenLaunched",      // M4.5
    "EnemyMoonDestroyed",    // M4.6
    "ActivePulse",           // M5.3
    "WeaponSelected", "WeaponFired", "WeaponNodeUnlocked", "SkillPointsGranted",  // M5.1
    "LevelUp", "CardOffered", "CardPicked", "CardUnlocked",  // M5.6
    "AbilitySelected", "AbilityActivated", "AbilityEnded", "AbilityReady",  // M5.4
    "MarkPlaced", "SalvoLaunched",  // M5.8
    "MeteorStruck",  // M5.5
    "MoteCollected",  // light motes
    "SatellitePlaced", "SatelliteSold", "SatelliteFired"};  // M6.1
constexpr int kEventNameCount = static_cast<int>(sizeof(kEventNames) / sizeof(kEventNames[0]));
static_assert(kEventNameCount == static_cast<int>(orbitfall::EventType::Count), "event name table out of date");
static_assert(static_cast<int>(orbitfall::EventType::CommandRejected) == 12, "event name table out of date");
// Indexed by orbitfall::CommandType and RejectReason: CommandRejected events
// carry them as "command" / "reason" so GDScript never matches raw numbers.
const char* const kCommandNames[] = {
    "None", "RotateInput", "PlaceBuilding", "SellBuilding", "SetAim", "SetTargeting", "StartWave",
    "SetTimeScale", "UpgradeBuilding", "ActivateBuilding", "DebugDamageEnemyPlanet", "ScoutEnemyPlanet",
    "ContinueEndless",
    "SelectWeapon", "FireWeapon", "UnlockWeaponNode", "DebugGrantSkillPoints",  // M5.1
    "PickCard",  // M5.6
    "SelectAbility", "ActivateAbility",  // M5.4
    "MarkTarget",  // M5.8
    "SetWeaponAltitude", "FireWeaponAt",  // M5.9
    "CollectMote",  // light motes
    "PlaceSatellite", "SellSatellite"};  // M6.1
constexpr int kCommandNameCount = static_cast<int>(sizeof(kCommandNames) / sizeof(kCommandNames[0]));
static_assert(kCommandNameCount == static_cast<int>(orbitfall::CommandType::Count), "command name table out of date");
const char* const kRejectNames[] = {
    "None", "InvalidSlot", "InvalidBuilding", "Occupied", "Unaffordable", "EmptySlot", "NotAllowed",
    "WrongPhase", "NoFoundation", "WrongLayer", "SupportsElevated", "UpgradeBlocked", "ActiveNotReady",
    "NoWeapon",                      // M5.1
    "NoCardOffer", "InvalidChoice",  // M5.6
    "NoAbility",                     // M5.4
    "OutOfRange",  // M5.8
    "OutOfArc",    // M5.9
    "NoTarget"};   // M5.5
constexpr int kRejectNameCount = static_cast<int>(sizeof(kRejectNames) / sizeof(kRejectNames[0]));
static_assert(static_cast<int>(orbitfall::RejectReason::NoTarget) == kRejectNameCount - 1,
              "reject name table out of date");
static_assert(static_cast<int>(orbitfall::EventType::BuildingUpgraded) == 13, "event name table out of date");
static_assert(static_cast<int>(orbitfall::EventType::ShieldOnline) == 18, "event name table out of date");
static_assert(static_cast<int>(orbitfall::EventType::DrillRestarted) == 21, "event name table out of date");
static_assert(static_cast<int>(orbitfall::EventType::EnemySplit) == 23, "event name table out of date");

String to_gd(const std::string& s) { return String::utf8(s.c_str(), static_cast<int64_t>(s.size())); }

// Debug system (set_debug_scenario): exercises events and the snapshot path on
// a world without content. Deterministic; changes the state hash.
void debugScenario(orbitfall::World& w, float dt) {
  if (w.tick == 0) {
    for (int i = 0; i < 3; ++i) {
      const uint32_t e = w.enemies.add();
      if (e == orbitfall::kInvalidIndex) break;
      w.enemies.posX[e] = 300.0f;
      w.enemies.posY[e] = 40.0f * static_cast<float>(i - 1);
      w.enemies.velX[e] = -30.0f;
      w.enemies.hp[e] = 1.0f;
      w.enemies.type[e] = static_cast<uint16_t>(i);
    }
    const uint32_t p = w.projectiles.add();
    if (p != orbitfall::kInvalidIndex) {
      w.projectiles.velY[p] = 60.0f;
      w.projectiles.life[p] = 1.0e9f;
    }
  }
  for (uint32_t i = 0; i < w.enemies.count; ++i) {
    w.enemies.posX[i] += w.enemies.velX[i] * dt;
    w.enemies.posY[i] += w.enemies.velY[i] * dt;
  }
  for (uint32_t i = 0; i < w.projectiles.count; ++i) {
    w.projectiles.posX[i] += w.projectiles.velX[i] * dt;
    w.projectiles.posY[i] += w.projectiles.velY[i] * dt;
  }
  w.emit(orbitfall::EventType::None, static_cast<int32_t>(w.commandsApplied),
         static_cast<int32_t>(w.enemies.count), 0.0f, 0.0f, w.timeScale);
}

void collect_json(const String& dir, const String& rel, std::map<std::string, std::string>& files,
                  PackedStringArray& errors) {
  const PackedStringArray names = DirAccess::get_files_at(dir);
  for (int64_t i = 0; i < names.size(); ++i) {
    const String name = names[i];
    if (!name.ends_with(".json")) continue;
    const String path = dir.path_join(name);
    const String relPath = rel.is_empty() ? name : rel + String("/") + name;
    const Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
    if (f.is_null()) {
      errors.push_back(relPath + String(": cannot open file"));
      continue;
    }
    files[std::string(relPath.utf8().get_data())] = std::string(f->get_as_text().utf8().get_data());
  }
  const PackedStringArray dirs = DirAccess::get_directories_at(dir);
  for (int64_t i = 0; i < dirs.size(); ++i) {
    const String name = dirs[i];
    collect_json(dir.path_join(name), rel.is_empty() ? name : rel + String("/") + name, files, errors);
  }
}

template <typename T>
PackedInt32Array to_packed_int32(const std::vector<T>& v) {
  PackedInt32Array out;
  out.resize(static_cast<int64_t>(v.size()));
  if (!v.empty()) std::memcpy(out.ptrw(), v.data(), v.size() * sizeof(int32_t));
  return out;
}

}  // namespace

// ----------------------------------------------------------------------------
// Binding
// ----------------------------------------------------------------------------

void SimServer::_bind_methods() {
  ClassDB::bind_method(D_METHOD("core_version"), &SimServer::core_version);
  ClassDB::bind_method(D_METHOD("core_answer"), &SimServer::core_answer);

  ClassDB::bind_method(D_METHOD("load_content", "dir"), &SimServer::load_content, DEFVAL(String("res://content")));
  ClassDB::bind_method(D_METHOD("new_run", "seed", "wave_set", "planet_id"), &SimServer::new_run, DEFVAL(0),
                       DEFVAL(String()));
  ClassDB::bind_method(D_METHOD("set_threaded", "on"), &SimServer::set_threaded);
  ClassDB::bind_method(D_METHOD("is_threaded"), &SimServer::is_threaded);
  ClassDB::bind_method(D_METHOD("step_ticks", "n"), &SimServer::step_ticks);
  ClassDB::bind_method(D_METHOD("advance", "delta"), &SimServer::advance);
  ClassDB::bind_method(D_METHOD("get_alpha"), &SimServer::get_alpha);

  ClassDB::bind_method(D_METHOD("rotate_input", "v"), &SimServer::rotate_input);
  ClassDB::bind_method(D_METHOD("place_building", "slot", "building", "aim_offset", "layer"), &SimServer::place_building, DEFVAL(0.0f), DEFVAL(0));
  ClassDB::bind_method(D_METHOD("sell_building", "slot"), &SimServer::sell_building);
  ClassDB::bind_method(D_METHOD("set_aim", "slot", "offset"), &SimServer::set_aim);
  ClassDB::bind_method(D_METHOD("set_targeting", "slot", "mode"), &SimServer::set_targeting);
  ClassDB::bind_method(D_METHOD("start_wave"), &SimServer::start_wave);
  ClassDB::bind_method(D_METHOD("set_time_scale", "scale", "ease_seconds"), &SimServer::set_time_scale, DEFVAL(0.0f));
  ClassDB::bind_method(D_METHOD("get_command_log"), &SimServer::get_command_log);
  ClassDB::bind_method(D_METHOD("replay", "seed", "log"), &SimServer::replay);

  ClassDB::bind_method(D_METHOD("get_tick"), &SimServer::get_tick);
  ClassDB::bind_method(D_METHOD("get_state_hash"), &SimServer::get_state_hash);
  ClassDB::bind_method(D_METHOD("get_phase"), &SimServer::get_phase);
  ClassDB::bind_method(D_METHOD("get_wave_index"), &SimServer::get_wave_index);
  ClassDB::bind_method(D_METHOD("get_wave_count"), &SimServer::get_wave_count);
  ClassDB::bind_method(D_METHOD("get_stardust"), &SimServer::get_stardust);
  ClassDB::bind_method(D_METHOD("get_planet_hp"), &SimServer::get_planet_hp);
  ClassDB::bind_method(D_METHOD("get_planet_hp_max"), &SimServer::get_planet_hp_max);
  ClassDB::bind_method(D_METHOD("get_time_scale"), &SimServer::get_time_scale);
  ClassDB::bind_method(D_METHOD("get_planet_radius"), &SimServer::get_planet_radius);
  ClassDB::bind_method(D_METHOD("get_planet_rotation"), &SimServer::get_planet_rotation);
  ClassDB::bind_method(D_METHOD("get_planet_angular_velocity"), &SimServer::get_planet_angular_velocity);
  ClassDB::bind_method(D_METHOD("get_slot_count"), &SimServer::get_slot_count);
  ClassDB::bind_method(D_METHOD("get_slot_buildings"), &SimServer::get_slot_buildings);
  ClassDB::bind_method(D_METHOD("get_slot_flags"), &SimServer::get_slot_flags);
  ClassDB::bind_method(D_METHOD("get_sun_bearing"), &SimServer::get_sun_bearing);
  ClassDB::bind_method(D_METHOD("get_beam_width"), &SimServer::get_beam_width);
  ClassDB::bind_method(D_METHOD("get_beam_strength"), &SimServer::get_beam_strength);
  ClassDB::bind_method(D_METHOD("get_shade_intervals"), &SimServer::get_shade_intervals);
  ClassDB::bind_method(D_METHOD("get_income_per_second"), &SimServer::get_income_per_second);
  ClassDB::bind_method(D_METHOD("get_enemy_buffer"), &SimServer::get_enemy_buffer);
  ClassDB::bind_method(D_METHOD("get_enemy_count"), &SimServer::get_enemy_count);
  ClassDB::bind_method(D_METHOD("get_projectile_buffer"), &SimServer::get_projectile_buffer);
  ClassDB::bind_method(D_METHOD("get_projectile_count"), &SimServer::get_projectile_count);
  ClassDB::bind_method(D_METHOD("get_large_units"), &SimServer::get_large_units);
  ClassDB::bind_method(D_METHOD("get_building_defs"), &SimServer::get_building_defs);
  // ---- M2.1 placement depth ----
  ClassDB::bind_method(D_METHOD("get_layer_count"), &SimServer::get_layer_count);
  ClassDB::bind_method(D_METHOD("get_elevated_height"), &SimServer::get_elevated_height);
  ClassDB::bind_method(D_METHOD("get_elevated_range_bonus"), &SimServer::get_elevated_range_bonus);
  ClassDB::bind_method(D_METHOD("get_site_buildings"), &SimServer::get_site_buildings);
  ClassDB::bind_method(D_METHOD("get_site_flags"), &SimServer::get_site_flags);
  ClassDB::bind_method(D_METHOD("get_site_owners"), &SimServer::get_site_owners);
  ClassDB::bind_method(D_METHOD("get_site_modifiers"), &SimServer::get_site_modifiers);
  ClassDB::bind_method(D_METHOD("get_adjacency_links"), &SimServer::get_adjacency_links);
  // ---- end M2.1 ----
  ClassDB::bind_method(D_METHOD("get_enemy_defs"), &SimServer::get_enemy_defs);
  ClassDB::bind_method(D_METHOD("get_forecast", "count"), &SimServer::get_forecast);
  // M2.3
  ClassDB::bind_method(D_METHOD("get_damage_types"), &SimServer::get_damage_types);
  ClassDB::bind_method(D_METHOD("get_trait_defs"), &SimServer::get_trait_defs);
  ClassDB::bind_method(D_METHOD("get_shield_mults"), &SimServer::get_shield_mults);
  // M2.8
  ClassDB::bind_method(D_METHOD("get_planet_defs"), &SimServer::get_planet_defs);
  ClassDB::bind_method(D_METHOD("get_planet_id"), &SimServer::get_planet_id);
  // M2.4
  ClassDB::bind_method(D_METHOD("get_weak_point_hint"), &SimServer::get_weak_point_hint);
  // M2.10
  ClassDB::bind_method(D_METHOD("get_falling_buffer"), &SimServer::get_falling_buffer);
  ClassDB::bind_method(D_METHOD("get_falling_count"), &SimServer::get_falling_count);
  ClassDB::bind_method(D_METHOD("get_falling_warnings"), &SimServer::get_falling_warnings);
  ClassDB::bind_method(D_METHOD("get_falling_warn_seconds"), &SimServer::get_falling_warn_seconds);
  ClassDB::bind_method(D_METHOD("get_shields"), &SimServer::get_shields);
  ClassDB::bind_method(D_METHOD("get_falling_defs"), &SimServer::get_falling_defs);
  ClassDB::bind_method(D_METHOD("get_wave_sets"), &SimServer::get_wave_sets);
  ClassDB::bind_method(D_METHOD("get_debug_stats"), &SimServer::get_debug_stats);
  ClassDB::bind_method(D_METHOD("set_tunable", "path", "value"), &SimServer::set_tunable);
  ClassDB::bind_method(D_METHOD("drain_events"), &SimServer::drain_events);
  ClassDB::bind_method(D_METHOD("get_surface_time_scale"), &SimServer::get_surface_time_scale);
  ClassDB::bind_method(D_METHOD("get_surface_time_ease_seconds"), &SimServer::get_surface_time_ease_seconds);

  // --- M2.7 drills, instability and coolers ---
  ClassDB::bind_method(D_METHOD("get_instability"), &SimServer::get_instability);
  ClassDB::bind_method(D_METHOD("get_drill_states"), &SimServer::get_drill_states);
  ClassDB::bind_method(D_METHOD("get_drill_income_per_second"), &SimServer::get_drill_income_per_second);

  // --- M2.2 upgrade paths ---
  ClassDB::bind_method(D_METHOD("upgrade_building", "slot", "path"), &SimServer::upgrade_building);
  ClassDB::bind_method(D_METHOD("get_slot_tiers", "slot"), &SimServer::get_slot_tiers);
  ClassDB::bind_method(D_METHOD("get_upgrade_preview", "slot", "path"), &SimServer::get_upgrade_preview);
  ClassDB::bind_method(D_METHOD("get_slot_upgrades", "slot"), &SimServer::get_slot_upgrades);

  // --- M2.6 towers batch 1 ---
  ClassDB::bind_method(D_METHOD("activate_building", "slot"), &SimServer::activate_building);
  // M4.2 enemy planets
  ClassDB::bind_method(D_METHOD("get_enemy_planets"), &SimServer::get_enemy_planets);
  ClassDB::bind_method(D_METHOD("get_sector_radius"), &SimServer::get_sector_radius);
  ClassDB::bind_method(D_METHOD("get_beam_dimming"), &SimServer::get_beam_dimming);
  ClassDB::bind_method(D_METHOD("debug_damage_enemy_planet", "index", "amount"),
                       &SimServer::debug_damage_enemy_planet);
  ClassDB::bind_method(D_METHOD("scout_enemy_planet", "index"), &SimServer::scout_enemy_planet);  // M4.3
  ClassDB::bind_method(D_METHOD("get_scout_rules"), &SimServer::get_scout_rules);
  // M4.4 Siege Cannon and endless
  ClassDB::bind_method(D_METHOD("get_siege_hint"), &SimServer::get_siege_hint);
  ClassDB::bind_method(D_METHOD("get_siege_shells"), &SimServer::get_siege_shells);
  ClassDB::bind_method(D_METHOD("get_motes"), &SimServer::get_motes);  // light motes
  ClassDB::bind_method(D_METHOD("collect_mote", "id"), &SimServer::collect_mote);
  // M6.1 space layer
  ClassDB::bind_method(D_METHOD("get_satellite_defs"), &SimServer::get_satellite_defs);
  ClassDB::bind_method(D_METHOD("get_orbit_slot_count"), &SimServer::get_orbit_slot_count);
  ClassDB::bind_method(D_METHOD("get_orbit_radius"), &SimServer::get_orbit_radius);
  ClassDB::bind_method(D_METHOD("get_orbit_slots"), &SimServer::get_orbit_slots);
  ClassDB::bind_method(D_METHOD("place_satellite", "slot", "satellite"), &SimServer::place_satellite);
  ClassDB::bind_method(D_METHOD("sell_satellite", "slot"), &SimServer::sell_satellite);
  ClassDB::bind_method(D_METHOD("continue_endless"), &SimServer::continue_endless);
  ClassDB::bind_method(D_METHOD("pick_card", "choice"), &SimServer::pick_card);  // M5.6
  ClassDB::bind_method(D_METHOD("get_level_state"), &SimServer::get_level_state);
  ClassDB::bind_method(D_METHOD("get_card_defs"), &SimServer::get_card_defs);
  ClassDB::bind_method(D_METHOD("get_wave_loop"), &SimServer::get_wave_loop);
  ClassDB::bind_method(D_METHOD("get_enrage"), &SimServer::get_enrage);  // M4.7
  ClassDB::bind_method(D_METHOD("is_endless"), &SimServer::is_endless);
  // M5.1 active weapons
  ClassDB::bind_method(D_METHOD("get_weapon_defs"), &SimServer::get_weapon_defs);
  ClassDB::bind_method(D_METHOD("select_weapon", "index"), &SimServer::select_weapon);
  ClassDB::bind_method(D_METHOD("fire_weapon", "bearing", "power"), &SimServer::fire_weapon, DEFVAL(0.0f),
                       DEFVAL(1.0f));  // M5.2 power
  ClassDB::bind_method(D_METHOD("unlock_weapon_node", "branch", "node"), &SimServer::unlock_weapon_node);
  ClassDB::bind_method(D_METHOD("debug_grant_skill_points", "points"), &SimServer::debug_grant_skill_points);
  ClassDB::bind_method(D_METHOD("get_weapon"), &SimServer::get_weapon);
  ClassDB::bind_method(D_METHOD("get_weapon_tree"), &SimServer::get_weapon_tree);
  // M5.4 planet abilities
  ClassDB::bind_method(D_METHOD("get_ability_defs"), &SimServer::get_ability_defs);
  ClassDB::bind_method(D_METHOD("select_ability", "index"), &SimServer::select_ability);
  ClassDB::bind_method(D_METHOD("activate_ability"), &SimServer::activate_ability);
  ClassDB::bind_method(D_METHOD("activate_ability_at", "x", "y"), &SimServer::activate_ability_at);  // M5.5
  ClassDB::bind_method(D_METHOD("get_ability"), &SimServer::get_ability);
  ClassDB::bind_method(D_METHOD("mark_target", "world_pos", "tolerance"), &SimServer::mark_target);  // M5.8
  ClassDB::bind_method(D_METHOD("get_weapon_marks"), &SimServer::get_weapon_marks);
  ClassDB::bind_method(D_METHOD("set_weapon_altitude", "altitude"), &SimServer::set_weapon_altitude);  // M5.9
  ClassDB::bind_method(D_METHOD("fire_weapon_at", "world_pos", "tolerance"), &SimServer::fire_weapon_at);
  ClassDB::bind_method(D_METHOD("get_channel"), &SimServer::get_channel);
  ClassDB::bind_method(D_METHOD("get_beams"), &SimServer::get_beams);
  ClassDB::bind_method(D_METHOD("get_site_actives"), &SimServer::get_site_actives);
  ClassDB::bind_method(D_METHOD("get_light_charge_mult"), &SimServer::get_light_charge_mult);  // M5.3
  // M2.11 bent aim and focus fire
  ClassDB::bind_method(D_METHOD("get_site_aims"), &SimServer::get_site_aims);
  ClassDB::bind_method(D_METHOD("get_aim_rules"), &SimServer::get_aim_rules);
  ClassDB::bind_method(D_METHOD("get_reaim_cost", "slot"), &SimServer::get_reaim_cost);
  ClassDB::bind_method(D_METHOD("get_focus_points"), &SimServer::get_focus_points);

  ClassDB::bind_method(D_METHOD("set_palette", "colors"), &SimServer::set_palette);
  ClassDB::bind_method(D_METHOD("set_debug_scenario", "on"), &SimServer::set_debug_scenario);
  ClassDB::bind_method(D_METHOD("start_stress", "name", "seed"), &SimServer::start_stress, DEFVAL(1));  // M3.1
  ClassDB::bind_method(D_METHOD("get_stress_scenarios"), &SimServer::get_stress_scenarios);
}

String SimServer::core_version() const { return String(orbitfall::core_version()); }
int SimServer::core_answer() const { return orbitfall::core_answer(); }

SimServer::SimServer() {
  // A valid empty run from the start, so every getter is safe before new_run.
  sim_ = std::make_unique<orbitfall::Sim>(orbitfall::SimConfig());
  orbitfall_binding::fill_snapshot(sim_->world(), statics_, *curr_);
  orbitfall_binding::fill_snapshot(sim_->world(), statics_, *prev_);
}

SimServer::~SimServer() { stop_thread(); }

void SimServer::_notification(int what) {
  if (what == NOTIFICATION_READY) set_process(!Engine::get_singleton()->is_editor_hint());
}

void SimServer::_process(double delta) {
  if (!autoAdvance_ || Engine::get_singleton()->is_editor_hint()) return;
  advance(delta);
}

// ----------------------------------------------------------------------------
// Lifecycle
// ----------------------------------------------------------------------------

PackedStringArray SimServer::load_content(const String& dir) {
  PackedStringArray out;
  if (!DirAccess::dir_exists_absolute(dir)) {
    out.push_back(dir + String(": content directory not found"));
    return out;
  }
  std::map<std::string, std::string> files;
  collect_json(dir, String(), files, out);
  if (files.empty() && out.is_empty()) out.push_back(dir + String(": no .json files found"));

  orbitfall::ContentDB db;
  std::vector<std::string> errors;
  const bool ok = orbitfall::load_content_from_strings(files, db, errors);
  for (const std::string& e : errors) out.push_back(to_gd(e));
  if (!ok && out.is_empty()) out.push_back(String("content failed to load"));
  if (!out.is_empty()) return out;

  // A world points into its ContentDB, so the run in progress ends here: the
  // server goes back to an empty world until new_run builds one from the new content.
  stop_thread();
  sim_ = std::make_unique<orbitfall::Sim>(orbitfall::SimConfig());
  stressActive_ = false;  // M3.1: the stress state points into the old content
  stressName_ = String();
  content_ = std::move(db);
  contentLoaded_ = true;
  autoAdvance_ = false;
  rebuild_colors();
  rebuild_statics();
  reset_run_state();
  return out;
}

// Static copies for the cheap getters, taken from the world of the current run.
void SimServer::rebuild_statics() {
  statics_ = orbitfall_binding::RunStatics();
  const orbitfall::World& w = sim_->world();
  statics_.waveCount = static_cast<int32_t>(w.waveCount());
  statics_.planetRadius = w.planet ? w.planet->radius : 0.0f;
  statics_.planetHpMax = w.planetHpMax;
  statics_.slotCount = static_cast<int32_t>(w.slotCount());
  statics_.layerCount = w.elevated.empty() ? 1 : 2;  // M2.1
  statics_.elevatedHeight = w.planet != nullptr ? w.planet->elevatedHeight : 0.0f;
  statics_.orbitSlotCount = static_cast<int32_t>(w.orbitSlotCount);  // M6.1
  statics_.orbitRadius = w.orbitRadius();
  statics_.enemyColors = enemyColors_.empty() ? nullptr : enemyColors_.data();
  statics_.fallingColors = fallingColors_.empty() ? nullptr : fallingColors_.data();  // M2.10
  const auto shot = palette_.find("projectile");
  if (shot != palette_.end()) {
    statics_.projectileColor[0] = shot->second.r;
    statics_.projectileColor[1] = shot->second.g;
    statics_.projectileColor[2] = shot->second.b;
    statics_.projectileColor[3] = shot->second.a;
  }
}

// Clears everything that belongs to the previous run (sim thread stopped).
void SimServer::reset_run_state() {
  pending_.clear();
  events_.clear();
  readyFresh_ = false;
  targetTick_ = 0;
  doneTick_ = 0;
  msPerTick_ = 0.0f;
  log_.clear();
  accumulator_ = 0.0;
  alpha_ = 1.0f;
  hashCacheTick_ = 0xFFFFFFFFu;
  orbitfall_binding::fill_snapshot(sim_->world(), statics_, *curr_);
  orbitfall_binding::fill_snapshot(sim_->world(), statics_, *prev_);
}

void SimServer::new_run(int64_t seed, int64_t wave_set, const String& planet_id) {
  if (contentLoaded_) {
    ERR_FAIL_COND_MSG(wave_set < 0 || wave_set >= static_cast<int64_t>(content_.waveSets.size()),
                      "SimServer.new_run: wave_set out of range");
  }
  // M2.8: resolve the home planet before anything is torn down.
  int planet = orbitfall::kNoIndex;
  if (contentLoaded_ && !planet_id.is_empty()) {
    const int found = content_.planet_index(planet_id.utf8().get_data());
    if (found == orbitfall::kNoIndex) {
      ERR_PRINT(String("SimServer.new_run: unknown planet '") + planet_id + "', playing the wave set's own");
    } else if (!content_.planet_fits_wave_set(static_cast<int>(wave_set), found)) {
      ERR_PRINT(String("SimServer.new_run: planet '") + planet_id + "' lacks the wave set's lanes");
    } else {
      planet = found;
    }
  }
  stop_thread();
  stressActive_ = false;  // M3.1
  stressName_ = String();
  // The same fold as core's content-aware initWorld, so the logged seed replays.
  const uint64_t wide = static_cast<uint64_t>(seed);
  seed_ = static_cast<uint32_t>(wide ^ (wide >> 32));
  waveSet_ = static_cast<int>(wave_set);
  planet_ = planet;

  orbitfall::SimConfig config;
  config.seed = seed_;
  sim_ = std::make_unique<orbitfall::Sim>(config);
  if (contentLoaded_) {
    // The real game: planet, sun and waves of the wave set (starts in an intermission).
    orbitfall::initWorld(sim_->world(), content_, static_cast<uint32_t>(waveSet_), wide, planet_);
    // The binding keeps the replay log itself (get_command_log).
    sim_->world().recordCommands = false;
  }
  if (debugScenario_) sim_->pipeline().add("debugScenario", debugScenario);

  rebuild_statics();
  reset_run_state();
  autoAdvance_ = true;
  if (threadedWanted_) start_thread();
}

void SimServer::set_threaded(bool on) {
#ifdef ORBITFALL_SINGLE_THREADED
  (void)on;  // web: always stepped on the main thread
#else
  threadedWanted_ = on;
  if (on)
    start_thread();
  else
    stop_thread();
#endif
}

bool SimServer::is_threaded() const { return threadRunning_; }

void SimServer::step_ticks(int64_t n) {
  const uint32_t ticks = n > 0 ? static_cast<uint32_t>(n) : 0u;
  schedule(ticks, true);
  latch();
  accumulator_ = 0.0;
  alpha_ = 1.0f;  // reads give exactly the latest tick
}

int64_t SimServer::advance(double delta) {
  if (!(delta > 0.0)) return 0;  // also rejects NaN
  const double fixed = static_cast<double>(orbitfall::kFixedDt);
  accumulator_ += delta;
  uint32_t ticks = 0;
  while (accumulator_ >= fixed && ticks < kMaxTicksPerAdvance) {
    accumulator_ -= fixed;
    ++ticks;
  }
  if (accumulator_ >= fixed) accumulator_ = 0.0;  // fell too far behind: drop the backlog
  schedule(ticks, false);
  latch();
  alpha_ = static_cast<float>(accumulator_ / fixed);
  return ticks;
}

// ----------------------------------------------------------------------------
// Tick scheduling and the sim thread
// ----------------------------------------------------------------------------

void SimServer::schedule(uint32_t ticks, bool wait) {
  if (threadRunning_) {
    if (ticks > 0) {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        targetTick_ += ticks;
      }
      workCv_.notify_one();
    }
    if (wait) wait_idle();
    return;
  }
  targetTick_ += ticks;
  for (const Command& c : pending_) sim_->push(c);
  pending_.clear();
  run_to(targetTick_);
}

void SimServer::run_to(uint32_t target) {
  using Clock = std::chrono::steady_clock;
  while (sim_->tick() < target) {
    if (stressActive_) orbitfall::stressTopUp(sim_->world(), stress_);  // M3.1, untimed
    const Clock::time_point t0 = Clock::now();
    sim_->step();
    orbitfall::World& world = sim_->world();
    orbitfall_binding::fill_snapshot(world, statics_, *back_);
    const float ms = std::chrono::duration<float, std::milli>(Clock::now() - t0).count();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::swap(back_, ready_);
      readyFresh_ = true;
      if (!stressActive_) events_.insert(events_.end(), world.events.items.begin(), world.events.items.end());
      doneTick_ = world.tick;
      msPerTick_ = msPerTick_ <= 0.0f ? ms : msPerTick_ * 0.9f + ms * 0.1f;
    }
    world.events.clear();
    doneCv_.notify_all();
  }
}

void SimServer::latch() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!readyFresh_) return;
  // prev <- curr <- ready; the old prev becomes the buffer the sim overwrites next.
  std::swap(prev_, curr_);
  std::swap(curr_, ready_);
  readyFresh_ = false;
}

void SimServer::wait_idle() {
  if (!threadRunning_) return;
  std::unique_lock<std::mutex> lock(mutex_);
  doneCv_.wait(lock, [this] { return doneTick_ >= targetTick_; });
}

void SimServer::start_thread() {
#ifndef ORBITFALL_SINGLE_THREADED
  if (threadRunning_) return;
  quit_ = false;
  threadRunning_ = true;
  thread_ = std::thread(&SimServer::thread_main, this);
#endif
}

void SimServer::stop_thread() {
#ifndef ORBITFALL_SINGLE_THREADED
  if (!threadRunning_) return;
  wait_idle();  // finish the ticks already scheduled, so both modes stay in step
  {
    std::lock_guard<std::mutex> lock(mutex_);
    quit_ = true;
  }
  workCv_.notify_one();
  thread_.join();
  threadRunning_ = false;
#endif
}

void SimServer::thread_main() {
  std::vector<Command> commands;
  for (;;) {
    uint32_t target = 0;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      workCv_.wait(lock, [this] { return quit_ || targetTick_ > doneTick_; });
      if (quit_) return;
      // Target and commands are taken together: a command stamped with tick T
      // was queued before the target moved past T, so it is always in time.
      target = targetTick_;
      commands.swap(pending_);
    }
    for (const Command& c : commands) sim_->push(c);
    commands.clear();
    run_to(target);
  }
}

// ----------------------------------------------------------------------------
// Commands
// ----------------------------------------------------------------------------

void SimServer::queue(Command c) {
  c.tick = targetTick_;  // the next tick to be scheduled; only this thread writes it
  {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.push_back(c);
  }
  log_.push_back(c);
}

void SimServer::rotate_input(float v) { queue(orbitfall::cmd::rotateInput(0, v)); }
void SimServer::place_building(int64_t slot, int64_t building, float aim_offset, int64_t layer) {
  // M2.1: the command addresses a site. A bad slot stays out of range so the
  // sim rejects it (InvalidSlot) instead of it landing on the other ring.
  int64_t site = slot;
  if (layer != 0) {
    const int64_t n = statics_.slotCount;
    site = (layer == 1 && slot >= 0 && slot < n) ? slot + n : -1;
  }
  queue(orbitfall::cmd::placeBuilding(0, static_cast<int32_t>(site), static_cast<int32_t>(building), aim_offset));
}
void SimServer::sell_building(int64_t slot) { queue(orbitfall::cmd::sellBuilding(0, static_cast<int32_t>(slot))); }
void SimServer::set_aim(int64_t slot, float offset) {
  queue(orbitfall::cmd::setAim(0, static_cast<int32_t>(slot), offset));
}
void SimServer::set_targeting(int64_t slot, int64_t mode) {
  const uint8_t m = static_cast<uint8_t>(mode < 0 ? 0 : (mode > 255 ? 255 : mode));
  queue(orbitfall::cmd::setTargeting(0, static_cast<int32_t>(slot), m));
}
void SimServer::start_wave() { queue(orbitfall::cmd::startWave(0)); }
void SimServer::set_time_scale(float scale, float ease_seconds) {
  queue(orbitfall::cmd::setTimeScale(0, scale, ease_seconds));
}

// Log layout (little-endian): magic "OLG1", seed u32, wave set u32, end tick u32,
// command count u32, then count x 24-byte orbitfall::Command. M2.8: the wave
// set word holds the wave set in its low 16 bits and the planet index + 1 in
// its high 16 bits (0 = the wave set's own planet, so older logs still replay).
PackedByteArray SimServer::get_command_log() const {
  PackedByteArray out;
  out.resize(static_cast<int64_t>(kLogHeaderBytes + log_.size() * sizeof(Command)));
  uint8_t* p = out.ptrw();
  const uint32_t setWord = (static_cast<uint32_t>(waveSet_) & 0xFFFFu) |
                           (static_cast<uint32_t>(planet_ + 1) << 16);
  const uint32_t header[5] = {kLogMagic, seed_, setWord, targetTick_,
                              static_cast<uint32_t>(log_.size())};
  std::memcpy(p, header, kLogHeaderBytes);
  if (!log_.empty()) std::memcpy(p + kLogHeaderBytes, log_.data(), log_.size() * sizeof(Command));
  return out;
}

bool SimServer::replay(int64_t seed, const PackedByteArray& log) {
  const size_t size = static_cast<size_t>(log.size());
  ERR_FAIL_COND_V_MSG(size < kLogHeaderBytes, false, "SimServer.replay: log too short");
  uint32_t header[5];
  std::memcpy(header, log.ptr(), kLogHeaderBytes);
  ERR_FAIL_COND_V_MSG(header[0] != kLogMagic, false, "SimServer.replay: not a run log");
  const size_t count = header[4];
  ERR_FAIL_COND_V_MSG(size != kLogHeaderBytes + count * sizeof(Command), false,
                      "SimServer.replay: log size does not match its command count");
  std::vector<Command> commands(count);
  if (count) std::memcpy(commands.data(), log.ptr() + kLogHeaderBytes, count * sizeof(Command));
  for (const Command& c : commands) {
    ERR_FAIL_COND_V_MSG(c.tick > header[3] || c.type >= orbitfall::CommandType::Count, false,
                        "SimServer.replay: corrupt command in log");
  }

  const int logPlanet = static_cast<int>(header[2] >> 16) - 1;
  String planetId;
  if (logPlanet >= 0 && logPlanet < static_cast<int>(content_.planets.size()))
    planetId = to_gd(content_.planets[static_cast<size_t>(logPlanet)].id);
  new_run(seed, static_cast<int32_t>(header[2] & 0xFFFFu), planetId);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_ = commands;  // already stamped with their original ticks
  }
  log_ = std::move(commands);
  step_ticks(header[3]);
  return true;
}

// ----------------------------------------------------------------------------
// Snapshot getters
// ----------------------------------------------------------------------------

int64_t SimServer::get_state_hash() {
  // Hashing walks every pool, so it is done on demand (and cached per tick),
  // not per snapshot. Waits for the sim thread to finish its scheduled ticks.
  wait_idle();
  const uint32_t tick = sim_->tick();
  if (tick != hashCacheTick_) {
    hashCache_ = sim_->hash();
    hashCacheTick_ = tick;
  }
  return static_cast<int64_t>(hashCache_);
}

float SimServer::get_planet_rotation() const {
  if (curr_->tick == prev_->tick + 1) {
    // Rotation is kept in [0, 2*pi): interpolate along the short way round.
    float d = curr_->planetRotation - prev_->planetRotation;
    if (d > orbitfall::kPi) d -= orbitfall::kTau;
    if (d < -orbitfall::kPi) d += orbitfall::kTau;
    return curr_->planetRotation - d * (1.0f - alpha_);
  }
  return curr_->planetRotation;
}

PackedInt32Array SimServer::get_slot_buildings() const { return to_packed_int32(curr_->slotBuildings); }
PackedInt32Array SimServer::get_slot_flags() const { return to_packed_int32(curr_->slotFlags); }

// ---- M2.1 placement depth ----
PackedInt32Array SimServer::get_site_buildings() const { return to_packed_int32(curr_->siteBuildings); }
PackedInt32Array SimServer::get_site_flags() const { return to_packed_int32(curr_->siteFlags); }
PackedInt32Array SimServer::get_site_owners() const { return to_packed_int32(curr_->siteOwners); }
PackedInt32Array SimServer::get_adjacency_links() const { return to_packed_int32(curr_->auraLinks); }
PackedFloat32Array SimServer::get_site_modifiers() const {
  PackedFloat32Array out;
  const std::vector<float>& v = curr_->siteModifiers;
  out.resize(static_cast<int64_t>(v.size()));
  if (!v.empty()) std::memcpy(out.ptrw(), v.data(), v.size() * sizeof(float));
  return out;
}
// ---- end M2.1 ----

PackedFloat32Array SimServer::get_shade_intervals() const {
  PackedFloat32Array out;
  const std::vector<float>& v = curr_->shadeIntervals;
  out.resize(static_cast<int64_t>(v.size()));
  if (!v.empty()) std::memcpy(out.ptrw(), v.data(), v.size() * sizeof(float));
  return out;
}

namespace {
// Entities are swap-removed, so indices do not match between two snapshots.
// Positions are therefore interpolated inside the latest tick: the buffer core
// filled for that tick, with each origin moved back along its velocity by the
// part of the tick not yet shown.
PackedFloat32Array interpolated(const std::vector<float>& render, const std::vector<float>& velX,
                                const std::vector<float>& velY, uint32_t count, float back) {
  PackedFloat32Array out;
  out.resize(static_cast<int64_t>(count) * kFloatsPerInstance);
  if (count == 0) return out;
  float* f = out.ptrw();
  std::memcpy(f, render.data(), static_cast<size_t>(count) * kFloatsPerInstance * sizeof(float));
  if (back > 0.0f) {
    for (uint32_t i = 0; i < count; ++i, f += kFloatsPerInstance) {
      f[3] -= velX[i] * back;
      f[7] -= velY[i] * back;
    }
  }
  return out;
}
}  // namespace

PackedFloat32Array SimServer::get_enemy_buffer() {
  const Snapshot& s = *curr_;
  return interpolated(s.enemyRender, s.enemyVelX, s.enemyVelY, s.enemyCount, back_seconds());
}

PackedFloat32Array SimServer::get_projectile_buffer() {
  const Snapshot& s = *curr_;
  return interpolated(s.projRender, s.projVelX, s.projVelY, s.projectileCount, back_seconds());
}

TypedArray<Dictionary> SimServer::get_large_units() const {
  TypedArray<Dictionary> out;
  const float back = back_seconds();
  for (const orbitfall_binding::LargeUnit& u : curr_->largeUnits) {
    Dictionary d;
    d["pos"] = Vector2(u.x - u.vx * back, u.y - u.vy * back);
    d["radius"] = u.radius;
    d["hp_frac"] = u.hpFrac;
    d["shadow"] = u.shadow;
    d["segments"] = u.segments;        // M2.3
    d["shield_frac"] = u.shieldFrac;   // M2.3
    d["children"] = u.children;        // M4.5: children still aboard (Carrier, launching boss)
    d["children_max"] = u.childrenMax;
    d["boss"] = u.boss;
    out.push_back(d);
  }
  return out;
}

float SimServer::get_surface_time_scale() const {
  const orbitfall::PlanetDef* planet = sim_->world().planet;  // fixed for the run
  return planet ? planet->surfaceTimeScale : 1.0f;
}

float SimServer::get_surface_time_ease_seconds() const {
  return contentLoaded_ ? content_.rules.surfaceTimeEaseSeconds : 0.0f;
}

// ----------------------------------------------------------------------------
// Content info
// ----------------------------------------------------------------------------

// Instance colours per enemy definition from the client palette: white for
// colour tiers (the shader tints those from its palette texture).
void SimServer::rebuild_colors() {
  enemyColors_.assign(content_.enemies.size() * 4, 1.0f);
  for (size_t i = 0; i < content_.enemies.size(); ++i) {
    const orbitfall::EnemyDef& e = content_.enemies[i];
    if (e.visual.colorTier >= 0) continue;
    const auto it = palette_.find(e.visual.color);
    if (it == palette_.end()) continue;
    enemyColors_[i * 4 + 0] = it->second.r;
    enemyColors_[i * 4 + 1] = it->second.g;
    enemyColors_[i * 4 + 2] = it->second.b;
    enemyColors_[i * 4 + 3] = it->second.a;
  }
  // M2.10: falling objects, same rules.
  fallingColors_.assign(content_.falling.size() * 4, 1.0f);
  for (size_t i = 0; i < content_.falling.size(); ++i) {
    const orbitfall::FallingDef& f = content_.falling[i];
    if (f.visual.colorTier >= 0) continue;
    const auto it = palette_.find(f.visual.color);
    if (it == palette_.end()) continue;
    fallingColors_[i * 4 + 0] = it->second.r;
    fallingColors_[i * 4 + 1] = it->second.g;
    fallingColors_[i * 4 + 2] = it->second.b;
    fallingColors_[i * 4 + 3] = it->second.a;
  }
}

void SimServer::set_palette(const Dictionary& colors) {
  wait_idle();  // the sim thread reads the colours while it fills snapshots
  palette_.clear();
  const Array keys = colors.keys();
  for (int64_t i = 0; i < keys.size(); ++i) {
    const String key = keys[i];
    palette_[std::string(key.utf8().get_data())] = colors[keys[i]];
  }
  rebuild_colors();
  rebuild_statics();
  // Show the new colours without waiting for the next tick.
  orbitfall_binding::fill_snapshot(sim_->world(), statics_, *curr_);
}

void SimServer::set_debug_scenario(bool on) { debugScenario_ = on; }

// M3.1: the core_bench loads in the engine (see core/stress/stress.h).
bool SimServer::start_stress(const String& name, int64_t seed) {
  ERR_FAIL_COND_V_MSG(!contentLoaded_, false, "SimServer.start_stress: load_content first");
  const orbitfall::StressSpec* spec = orbitfall::findStressSpec(name.utf8().get_data());
  ERR_FAIL_NULL_V_MSG(spec, false, String("SimServer.start_stress: unknown scenario '") + name + "'");
  stop_thread();
  const uint64_t wide = static_cast<uint64_t>(seed);
  seed_ = static_cast<uint32_t>(wide ^ (wide >> 32));
  waveSet_ = 0;
  planet_ = orbitfall::kNoIndex;
  sim_ = std::make_unique<orbitfall::Sim>(orbitfall::stressConfig(*spec, content_, seed_));
  orbitfall::stressSetup(sim_->world(), stress_, *spec, content_, seed_);
  stressActive_ = true;
  stressName_ = name;
  rebuild_statics();
  reset_run_state();
  autoAdvance_ = true;
  if (threadedWanted_) start_thread();
  return true;
}

PackedStringArray SimServer::get_stress_scenarios() const {
  PackedStringArray out;
  for (uint32_t i = 0; i < orbitfall::kStressSpecCount; ++i) out.push_back(String(orbitfall::kStressSpecs[i].name));
  return out;
}

TypedArray<Dictionary> SimServer::get_building_defs() const {
  TypedArray<Dictionary> out;
  for (size_t i = 0; i < content_.buildings.size(); ++i) {
    const orbitfall::BuildingDef& b = content_.buildings[i];
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(b.id);
    d["name"] = b.name.empty() || b.name == b.id ? to_gd(b.id).capitalize() : to_gd(b.name);
    d["cost"] = b.cost;
    d["arc"] = b.arc;  // rad, half-angle
    d["range"] = b.range;
    static const char* const kKindNames[] = {"tower", "panel", "support", "shield", "drill", "cooler"};  // M2.10, M2.7
    static_assert(sizeof(kKindNames) / sizeof(kKindNames[0]) ==
                      static_cast<size_t>(orbitfall::BuildingKind::Count),
                  "building kind names out of date");
    d["kind"] = String(kKindNames[static_cast<size_t>(b.kind)]);
    // M2.1: where it may stand (0 ground, 1 elevated, 2 any) and its auras.
    d["layer"] = static_cast<int64_t>(b.layer);
    TypedArray<Dictionary> auras;
    for (const orbitfall::AuraDef& a : b.auras) {
      Dictionary ad;
      ad["stat"] = static_cast<int64_t>(a.stat);
      ad["amount"] = a.amount;
      ad["radius"] = static_cast<int64_t>(a.radius);
      ad["kinds"] = static_cast<int64_t>(a.kinds & 0xffu);
      auras.push_back(ad);
    }
    d["auras"] = auras;
    d["shape"] = static_cast<int64_t>(b.visual.shape);
    d["color"] = to_gd(b.visual.color);  // palette key
    d["footprint"] = b.footprint;
    d["aim_mount"] = b.aimMount;
    d["aim_offset"] = b.aimOffset;
    d["fire_rate"] = b.fireRate;
    d["panel_rate"] = b.panelRate;
    // M2.7: drills and coolers (0 for other kinds).
    d["drill_rate"] = b.drillRate;
    d["instability"] = b.kind == orbitfall::BuildingKind::Drill ? b.instability : 0.0f;
    d["cooling"] = b.cooling;
    d["lit_cooling_mult"] = b.litCoolingMult;
    // M2.3: towers declare a damage type (-1 for buildings that do not shoot).
    d["damage_type"] = b.hasProjectile ? static_cast<int64_t>(b.projectile.type) : int64_t(-1);
    d["damage_type_name"] =
        b.hasProjectile ? String(orbitfall::damage_type_name(b.projectile.type)) : String();
    d["damage"] = b.hasProjectile ? b.projectile.damage : 0.0f;
    d["splash"] = b.hasProjectile ? b.projectile.splash : 0.0f;
    d["precision"] = b.precision;  // M2.4: what the weak-point aim assist lines up
    d["siege"] = b.siege;  // M4.4: fires only at enemy planets
    // M2.10: shields (zeros for other buildings). Width is the FULL arc in rad.
    d["shield_width"] = b.shield.width;
    d["shield_height"] = b.shield.height;
    d["shield_energy"] = b.shield.energy;
    d["recharge_seconds"] = b.shield.rechargeSeconds;
    d["regen_per_sec"] = b.shield.regenPerSec;
    d["upkeep_per_sec"] = b.shield.upkeepPerSec;
    // M2.6: falloff curve as [t0, mult0, t1, mult1, ...] (t = distance / range),
    // shot kind (0 dot, 1 shell, 2 beam), pierce, slow and the active ability.
    PackedFloat32Array falloff;
    for (const orbitfall::FalloffPoint& pt : b.falloff) {
      falloff.push_back(pt.t);
      falloff.push_back(pt.mult);
    }
    d["falloff"] = falloff;
    d["projectile_kind"] = b.hasProjectile ? static_cast<int64_t>(b.projectile.kind) : int64_t(-1);
    d["pierce"] = b.hasProjectile ? b.projectile.pierce : 0;
    d["slow"] = b.hasProjectile ? b.projectile.slow : 0.0f;
    d["slow_seconds"] = b.hasProjectile ? b.projectile.slowSeconds : 0.0f;
    d["channel_floor"] = b.beam.channelFloor;
    d["has_active"] = b.hasActive;
    if (b.hasActive) {
      Dictionary a;
      a["id"] = to_gd(b.active.id);
      a["name"] = to_gd(b.active.name);
      a["cooldown"] = b.active.cooldown;
      a["seconds"] = b.active.seconds;
      a["damage_mult"] = b.active.damageMult;
      a["kind"] = b.active.kind == orbitfall::ActiveKind::Pulse ? "pulse" : "boost";  // M5.3
      a["pulse_damage"] = b.active.pulseDamage;
      a["pulse_slow"] = b.active.pulseSlow;
      d["active"] = a;
    }
    out.push_back(d);
  }
  return out;
}

// ----------------------------------------------------------------------------
// M2.2 upgrade paths (begin)
// ----------------------------------------------------------------------------

namespace {

const char* const kStatKeys[] = {"damage", "fire_rate", "range", "arc", "splash", "income",
                                 // M2.6
                                 "slow", "pierce", "aura_amount", "aura_radius",
                                 "active_cooldown", "active_power",
                                 "instability", "cooling"};  // M2.7
static_assert(sizeof(kStatKeys) / sizeof(kStatKeys[0]) == orbitfall::kUpgradeStatCount,
              "stat key table out of date");

Dictionary stats_dict(const orbitfall::BuildingStats& s) {
  Dictionary d;
  for (int i = 0; i < orbitfall::kUpgradeStatCount; ++i)
    d[String(kStatKeys[i])] = s.get(static_cast<orbitfall::UpgradeStat>(i));
  return d;
}

// M2.1 multipliers of a site (range, fire rate, damage, income), applied to
// the upgraded stats so the UI shows what the building really uses.
struct SiteMods {
  float range = 1.0f, fireRate = 1.0f, damage = 1.0f, income = 1.0f;
  void apply(orbitfall::BuildingStats& st) const {
    st.range *= range;
    st.fireRate *= fireRate;
    st.damage *= damage;
    st.income *= income;
  }
};

Dictionary preview_dict(const orbitfall::RulesDef& rules, const orbitfall::BuildingDef& def,
                        const uint8_t tiers[orbitfall::kUpgradePaths], int path, float stardust,
                        const SiteMods& mods) {
  const orbitfall::UpgradePathDef& pd = def.paths[static_cast<size_t>(path)];
  orbitfall::UpgradePreview pv = orbitfall::upgradePreview(rules, def, tiers, path, stardust);
  mods.apply(pv.before);
  mods.apply(pv.after);
  Dictionary d;
  d["path"] = path;
  d["id"] = to_gd(pd.id);
  d["name"] = to_gd(pd.name);
  d["tier"] = pv.tier;
  d["max_tier"] = pv.maxTier;
  d["cap"] = pv.cap;
  d["has_next"] = pv.hasNext;
  d["next_name"] = pv.hasNext ? to_gd(pd.tiers[static_cast<size_t>(pv.tier)].name) : String();
  d["cost"] = pv.cost;
  d["affordable"] = pv.hasNext && stardust >= pv.cost;
  d["can_upgrade"] = pv.reason == orbitfall::RejectReason::None;
  d["locked"] = pv.hasNext && pv.tier >= pv.cap;
  d["before"] = stats_dict(pv.before);
  d["after"] = stats_dict(pv.after);
  TypedArray<Dictionary> changes;
  for (int i = 0; i < orbitfall::kUpgradeStatCount; ++i) {
    const orbitfall::UpgradeStat stat = static_cast<orbitfall::UpgradeStat>(i);
    if (pv.before.get(stat) == pv.after.get(stat)) continue;
    Dictionary c;
    c["stat"] = String(kStatKeys[i]);
    c["before"] = pv.before.get(stat);
    c["after"] = pv.after.get(stat);
    changes.push_back(c);
  }
  d["changes"] = changes;
  return d;
}

// The building covering site `slot` (M2.1: either ring, any slot of a
// footprint) from a latched snapshot: its definition, anchor site, tiers and
// M2.1 multipliers; nullptr when the slot is empty or invalid.
const orbitfall::BuildingDef* slot_def(const orbitfall::ContentDB& content, const Snapshot& s,
                                       int64_t slot, uint8_t tiers[orbitfall::kUpgradePaths],
                                       int64_t* anchorOut = nullptr, SiteMods* modsOut = nullptr) {
  for (int p = 0; p < orbitfall::kUpgradePaths; ++p) tiers[p] = 0;
  if (slot < 0 || slot >= static_cast<int64_t>(s.siteOwners.size())) return nullptr;
  const int32_t anchor = s.siteOwners[static_cast<size_t>(slot)];
  if (anchor < 0 || anchor >= static_cast<int32_t>(s.siteBuildings.size())) return nullptr;
  const int32_t building = s.siteBuildings[static_cast<size_t>(anchor)];
  if (building < 0 || building >= static_cast<int32_t>(content.buildings.size())) return nullptr;
  const size_t base = static_cast<size_t>(anchor) * orbitfall::kUpgradePaths;
  for (int p = 0; p < orbitfall::kUpgradePaths; ++p) {
    if (base + static_cast<size_t>(p) < s.slotTiers.size())
      tiers[p] = static_cast<uint8_t>(s.slotTiers[base + static_cast<size_t>(p)]);
  }
  if (anchorOut != nullptr) *anchorOut = anchor;
  if (modsOut != nullptr && 4 * static_cast<size_t>(anchor) + 3 < s.siteModifiers.size()) {
    const float* m = &s.siteModifiers[4 * static_cast<size_t>(anchor)];
    modsOut->range = m[0];
    modsOut->fireRate = m[1];
    modsOut->damage = m[2];
    modsOut->income = m[3];
  }
  return &content.buildings[static_cast<size_t>(building)];
}

}  // namespace

// ---- M2.6 towers batch 1 ----------------------------------------------------
// --- M4.2 enemy planets ---
TypedArray<Dictionary> SimServer::get_enemy_planets() const {
  TypedArray<Dictionary> out;
  const Snapshot& s = *curr_;
  for (uint32_t i = 0; i < s.enemyPlanetCount; ++i) {
    const orbitfall::EnemyPlanetState& p = s.enemyPlanets[i];
    if (p.def < 0 || p.def >= static_cast<int>(content_.enemyPlanets.size())) continue;
    const orbitfall::EnemyPlanetDef& def = content_.enemyPlanets[static_cast<size_t>(p.def)];
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(def.id);
    d["name"] = to_gd(def.name);
    d["x"] = p.x;
    d["y"] = p.y;
    d["radius"] = def.radius;
    d["hp"] = p.hp;
    d["hp_max"] = def.hp;
    d["shield"] = p.shield;
    d["shield_max"] = def.shield;
    d["alive"] = p.alive;
    d["lane"] = static_cast<int64_t>(p.lane);
    d["dim"] = def.dim;
    d["color_key"] = to_gd(def.visual.color);
    PackedStringArray favored;
    for (int e : def.favors) favored.push_back(to_gd(content_.enemies[static_cast<size_t>(e)].id));
    d["favored"] = favored;
    // M4.3: 0-based index of the last wave whose counts scouting reveals (-1: none).
    d["scouted_through"] = static_cast<int64_t>(p.scoutedThrough);
    // M4.5 gimmicks (each off when the def does not have it).
    d["veiled"] = def.veiled;
    d["hidden"] = s.enemyPlanetHidden[i];  // Veil: its lane is hidden for the next wave
    d["spawn_curve"] = !def.spawnCurve.empty();
    d["spawn_mult"] = s.enemyPlanetSpawnMult[i];  // Hive: what the next wave start fixes
    d["shell"] = def.shellMult < 1.0f;
    d["shell_above"] = def.shellAbove;
    d["shell_mult"] = def.shellMult;
    d["shelled"] = p.alive && def.shellMult < 1.0f && p.hp > def.shellAbove * def.hp;
    d["regrow_per_sec"] = def.regrowPerSec;
    d["regrow_pause"] = def.regrowPause;
    d["regrowing"] = p.alive && def.regrowPerSec > 0.0f && p.hp < def.hp && p.calm >= def.regrowPause;
    d["boss"] = def.boss >= 0 ? to_gd(content_.enemies[static_cast<size_t>(def.boss)].id) : String();
    // M4.6 gimmicks. Shipyard: its big launch, every N waves, and the countdown
    // (waves from the next one to start, -1 none; big_launch_now while one flies).
    d["big_launch_every"] = static_cast<int64_t>(def.bigLaunchEvery);
    PackedStringArray big;
    PackedInt32Array bigCounts;
    for (const orbitfall::EnemyPlanetDef::LaunchRow& row : def.bigLaunch) {
      big.push_back(to_gd(content_.enemies[static_cast<size_t>(row.enemy)].id));
      bigCounts.push_back(row.count);
    }
    d["big_launch"] = big;
    d["big_launch_counts"] = bigCounts;
    d["big_launch_in"] = static_cast<int64_t>(s.enemyPlanetBigLaunchIn[i]);
    d["big_launch_now"] = s.enemyPlanetBigLaunchNow[i];
    // Comet: it circles home at orbit_distance (rad/s while a wave spawns); lane_bearing is its lane now.
    d["orbit_speed"] = def.orbitSpeed;
    d["orbit_distance"] = p.distance;
    d["lane_bearing"] = s.enemyPlanetLaneBearing[i];
    // Bastion: its moons ({pos, radius, hp, hp_max, alive}), standing first.
    Array moons;
    int standing = 0;
    for (int k = 0; k < def.moonCount && k < orbitfall::kMaxMoons; ++k) {
      Dictionary m;
      m["pos"] = Vector2(s.enemyPlanetMoonX[i][k], s.enemyPlanetMoonY[i][k]);
      m["radius"] = def.moonRadius;
      m["hp"] = p.moonHp[k];
      m["hp_max"] = def.moonHp;
      m["alive"] = p.alive && p.moonHp[k] > 0.0f;
      standing += p.alive && p.moonHp[k] > 0.0f ? 1 : 0;
      moons.push_back(m);
    }
    d["moons"] = moons;
    d["moon_count"] = static_cast<int64_t>(def.moonCount);
    d["moons_alive"] = static_cast<int64_t>(standing);
    out.push_back(d);
  }
  return out;
}

// --- M4.4 Siege Cannon and endless ---
Dictionary SimServer::get_siege_hint() const {
  Dictionary d;
  const Snapshot& s = *curr_;
  d["active"] = s.hasSiegeHint;
  if (!s.hasSiegeHint) return d;
  d["site"] = s.siegeHint.slot;
  d["planet"] = s.siegeHint.planet;
  d["bearing"] = s.siegeHint.bearing;
  d["pos"] = Vector2(s.siegePlanetX, s.siegePlanetY);
  d["distance"] = s.siegeHint.distance;
  d["window"] = s.siegeHint.arc;
  d["locked"] = s.siegeHint.locked;
  // Against the interpolated rotation the client draws with.
  float turn = s.siegeHint.bearing - (s.siegeSiteAngle + get_planet_rotation());
  d["turn"] = std::remainder(turn, orbitfall::kTau);
  return d;
}

PackedFloat32Array SimServer::get_siege_shells() const {
  const Snapshot& s = *curr_;
  const float back = back_seconds();
  PackedFloat32Array out;
  out.resize(static_cast<int64_t>(s.siegeShells.size()));
  for (size_t i = 0; i + 3 < s.siegeShells.size(); i += 4) {
    out.set(static_cast<int64_t>(i), s.siegeShells[i] - s.siegeShells[i + 2] * back);
    out.set(static_cast<int64_t>(i + 1), s.siegeShells[i + 1] - s.siegeShells[i + 3] * back);
    out.set(static_cast<int64_t>(i + 2), s.siegeShells[i + 2]);
    out.set(static_cast<int64_t>(i + 3), s.siegeShells[i + 3]);
  }
  return out;
}

void SimServer::continue_endless() { queue(orbitfall::cmd::continueEndless(0)); }

Array SimServer::get_motes() const {  // light motes
  Array out;
  if (!curr_) return out;
  const std::vector<float>& m = curr_->motes;
  for (size_t i = 0; i + 5 < m.size(); i += 6) {
    Dictionary d;
    d["x"] = m[i];
    d["y"] = m[i + 1];
    d["ttl"] = m[i + 2];
    d["life"] = m[i + 3];
    d["value"] = m[i + 4];
    d["id"] = static_cast<int64_t>(m[i + 5]);
    out.push_back(d);
  }
  return out;
}

void SimServer::collect_mote(int64_t id) {
  if (id > 0) queue(orbitfall::cmd::collectMote(0, static_cast<uint32_t>(id)));
}

// ---- M6.1 space layer ------------------------------------------------------------
Array SimServer::get_satellite_defs() const {
  Array out;
  static const char* const kKinds[] = {"laser", "field", "sail"};
  for (size_t i = 0; i < content_.satellites.size(); ++i) {
    const orbitfall::SatelliteDef& s = content_.satellites[i];
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(s.id);
    d["name"] = to_gd(s.name);
    d["description"] = to_gd(s.description);
    d["kind"] = String(kKinds[static_cast<size_t>(s.kind)]);
    d["cost"] = s.cost;
    d["range"] = s.range;
    d["damage"] = s.damage;
    d["fire_rate"] = s.fireRate;
    d["slow"] = s.slow;
    d["income"] = s.income;
    d["dark_mult"] = s.darkMult;
    d["shape"] = static_cast<int64_t>(s.visual.shape);
    d["color"] = to_gd(s.visual.color);
    out.push_back(d);
  }
  return out;
}

int64_t SimServer::get_orbit_slot_count() const { return statics_.orbitSlotCount; }
float SimServer::get_orbit_radius() const { return statics_.orbitRadius; }

Array SimServer::get_orbit_slots() const {
  Array out;
  if (!curr_) return out;
  for (size_t k = 0; k < curr_->orbit.size(); ++k) {
    const orbitfall::OrbitSlot& o = curr_->orbit[k];
    Dictionary d;
    d["slot"] = static_cast<int64_t>(k);
    d["local_angle"] = statics_.orbitSlotCount > 0
                           ? Math_TAU * (static_cast<double>(k) + 0.5) / static_cast<double>(statics_.orbitSlotCount)
                           : 0.0;
    d["satellite"] = static_cast<int64_t>(o.type);
    d["lit"] = o.lit;
    d["flash"] = o.flash;
    d["shot_x"] = o.shotX;
    d["shot_y"] = o.shotY;
    out.push_back(d);
  }
  return out;
}

void SimServer::place_satellite(int64_t slot, int64_t satellite) {
  queue(orbitfall::cmd::placeSatellite(0, static_cast<int32_t>(slot), static_cast<int32_t>(satellite)));
}
void SimServer::sell_satellite(int64_t slot) { queue(orbitfall::cmd::sellSatellite(0, static_cast<int32_t>(slot))); }

// ---- M5.1 active weapons ------------------------------------------------------
namespace {

Dictionary weapon_stats_dict(const orbitfall::WeaponStats& s) {
  Dictionary d;
  for (int i = 0; i < orbitfall::kWeaponStatCount; ++i)
    d[String(orbitfall::weapon_stat_name(static_cast<orbitfall::WeaponStat>(i)))] = s.v[i];
  return d;
}

Array weapon_mods(const std::vector<orbitfall::WeaponModifier>& mods) {
  Array out;
  for (const orbitfall::WeaponModifier& m : mods) {
    Dictionary d;
    d["stat"] = String(orbitfall::weapon_stat_name(m.stat));
    d["op"] = String(m.op == orbitfall::ModOp::Add ? "add" : "mul");
    d["value"] = m.value;
    out.push_back(d);
  }
  return out;
}

}  // namespace

TypedArray<Dictionary> SimServer::get_weapon_defs() const {
  TypedArray<Dictionary> out;
  if (!contentLoaded_) return out;
  for (size_t i = 0; i < content_.weapons.size(); ++i) {
    const orbitfall::WeaponDef& w = content_.weapons[i];
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(w.id);
    d["name"] = to_gd(w.name);
    d["description"] = to_gd(w.description);
    d["aim"] = String(w.aim == orbitfall::WeaponAim::Mount ? "mount" : "free");
    d["damage_type"] = String(orbitfall::damage_type_name(w.damageType));
    d["color"] = to_gd(w.visual.color);
    d["stats"] = weapon_stats_dict(w.base);
    d["marking"] = w.marks;  // M5.8
    Array branches;
    for (const orbitfall::WeaponBranchDef& b : w.branches) {
      Dictionary bd;
      bd["id"] = to_gd(b.id);
      bd["name"] = to_gd(b.name);
      Array nodes;
      for (const orbitfall::WeaponNodeDef& n : b.nodes) {
        Dictionary nd;
        nd["id"] = to_gd(n.id);
        nd["name"] = to_gd(n.name);
        nd["cost"] = static_cast<int64_t>(n.cost);
        nd["mods"] = weapon_mods(n.mods);
        nodes.push_back(nd);
      }
      bd["nodes"] = nodes;
      branches.push_back(bd);
    }
    d["branches"] = branches;
    out.push_back(d);
  }
  return out;
}

void SimServer::select_weapon(int64_t index) {
  queue(orbitfall::cmd::selectWeapon(0, static_cast<int32_t>(index)));
}

void SimServer::fire_weapon(float bearing, float power) { queue(orbitfall::cmd::fireWeapon(0, bearing, power)); }

void SimServer::unlock_weapon_node(int64_t branch, int64_t node) {
  queue(orbitfall::cmd::unlockWeaponNode(0, static_cast<int32_t>(branch), static_cast<int32_t>(node)));
}

void SimServer::debug_grant_skill_points(int64_t points) {
  queue(orbitfall::cmd::debugGrantSkillPoints(0, static_cast<int32_t>(points)));
}

Dictionary SimServer::get_weapon() const {
  const orbitfall::WeaponState& w = curr_->weapon;
  Dictionary d;
  const bool picked = contentLoaded_ && w.def >= 0 && static_cast<size_t>(w.def) < content_.weapons.size();
  d["index"] = static_cast<int64_t>(picked ? w.def : -1);
  d["locked"] = w.locked;
  d["skill_points"] = static_cast<int64_t>(w.skillPoints);
  d["points_granted"] = static_cast<int64_t>(w.pointsGranted);
  d["shots_fired"] = static_cast<int64_t>(w.shotsFired);
  d["lit"] = w.lit;
  d["light_mult"] = get_light_charge_mult();  // M5.7: with cards
  const float mount = contentLoaded_ ? content_.rules.weapons.mount : 0.0f;
  d["mount_angle"] = orbitfall::wrapTau(mount + get_planet_rotation());
  PackedInt32Array nodes;
  for (const uint8_t n : w.nodes) nodes.push_back(n);
  d["nodes"] = nodes;
  if (!picked) return d;
  const orbitfall::WeaponDef& def = content_.weapons[static_cast<size_t>(w.def)];
  const orbitfall::WeaponStats stats = orbitfall::weaponStats(def, w.nodes, content_.rules.weapons.minCooldown);
  d["id"] = to_gd(def.id);
  d["name"] = to_gd(def.name);
  d["aim"] = String(def.aim == orbitfall::WeaponAim::Mount ? "mount" : "free");
  d["color"] = to_gd(def.visual.color);
  d["charges"] = static_cast<int64_t>(w.charges);
  d["charges_max"] = static_cast<int64_t>(stats[orbitfall::WeaponStat::Charges]);
  d["recharge"] = w.recharge;
  const float cd = stats[orbitfall::WeaponStat::Cooldown];
  d["recharge_frac"] = w.recharge > 0.0f && cd > 0.0f ? 1.0f - w.recharge / cd : 1.0f;
  d["stats"] = weapon_stats_dict(stats);
  // M5.2 pull-to-power: the range and speed at no pull and at a full pull,
  // and the spread of a volley, so the client can draw the trajectory preview.
  d["has_power"] = def.hasPower;
  d["range_min"] = orbitfall::weaponLaunch(def, stats, 0.0f).range;
  d["range_max"] = orbitfall::weaponLaunch(def, stats, 1.0f).range;
  d["spread"] = def.spread;
  d["hits"] = static_cast<int64_t>(w.hits);
  d["marking"] = def.marks;  // M5.8
  d["marks"] = static_cast<int64_t>(w.markCount);
  d["salvo_in"] = w.markCount > 0 ? w.salvoTimer : 0.0f;
  d["missiles_launched"] = static_cast<int64_t>(w.missilesLaunched);
  d["orbit"] = def.orbit;  // M5.9
  if (def.orbit) {
    const orbitfall::OrbitalState& o = curr_->weaponOrbit;  // with cards
    d["altitude"] = o.altitude;
    d["altitude_min"] = def.minAltitude;
    d["altitude_max"] = curr_->weaponAltitudeMax;
    d["sweep"] = o.sweep;
    d["reach"] = o.reach;
    d["orbit_damage"] = o.damage;
    d["arc"] = 2.0f * o.halfArc;
    const float normal = orbitfall::wrapTau(mount + get_planet_rotation());
    const float r = get_planet_radius() + o.altitude;
    d["sat_x"] = std::cos(normal) * r;
    d["sat_y"] = std::sin(normal) * r;
    d["sat_angle"] = normal;
    d["barrel_angle"] = orbitfall::wrapTau(normal + w.aim);
    d["queued"] = static_cast<int64_t>(w.orbitCount);
  }
  return d;
}

// --- M5.9 orbit weapons ---
void SimServer::set_weapon_altitude(float altitude) { queue(orbitfall::cmd::setWeaponAltitude(0, altitude)); }

void SimServer::fire_weapon_at(Vector2 world_pos, float tolerance) {
  const int32_t tol = tolerance > 0.0f ? static_cast<int32_t>(tolerance + 0.5f) : 0;
  queue(orbitfall::cmd::fireWeaponAt(0, world_pos.x, world_pos.y, tol));
}

// --- M5.8 marking weapons ---
void SimServer::mark_target(Vector2 world_pos, float tolerance) {
  const int32_t tol = tolerance > 0.0f ? static_cast<int32_t>(tolerance + 0.5f) : 0;
  queue(orbitfall::cmd::markTarget(0, world_pos.x, world_pos.y, tol));
}

TypedArray<Dictionary> SimServer::get_weapon_marks() const {
  TypedArray<Dictionary> out;
  const orbitfall::WeaponState& w = curr_->weapon;
  for (uint8_t m = 0; m < w.markCount; ++m) {
    Dictionary d;
    d["x"] = w.markX[m];
    d["y"] = w.markY[m];
    const uint32_t k = w.markEnemy[m];
    d["enemy"] = k != orbitfall::kInvalidIndex ? static_cast<int64_t>(k) : static_cast<int64_t>(-1);
    d["size"] = curr_->weaponMarkSize[m];
    out.push_back(d);
  }
  return out;
}

TypedArray<Dictionary> SimServer::get_weapon_tree() const {
  TypedArray<Dictionary> out;
  const orbitfall::WeaponState& w = curr_->weapon;
  if (!contentLoaded_ || w.def < 0 || static_cast<size_t>(w.def) >= content_.weapons.size()) return out;
  const orbitfall::WeaponDef& def = content_.weapons[static_cast<size_t>(w.def)];
  const float minCd = content_.rules.weapons.minCooldown;
  for (size_t b = 0; b < def.branches.size() && b < static_cast<size_t>(orbitfall::kWeaponBranches); ++b) {
    const orbitfall::WeaponBranchDef& branch = def.branches[b];
    for (size_t n = 0; n < branch.nodes.size(); ++n) {
      const orbitfall::WeaponNodeDef& node = branch.nodes[n];
      Dictionary d;
      d["branch"] = static_cast<int64_t>(b);
      d["branch_name"] = to_gd(branch.name);
      d["node"] = static_cast<int64_t>(n);
      d["id"] = to_gd(node.id);
      d["name"] = to_gd(node.name);
      d["cost"] = static_cast<int64_t>(node.cost);
      const bool unlocked = n < w.nodes[b];
      const bool next = n == w.nodes[b];
      d["unlocked"] = unlocked;
      d["next"] = next;
      d["can_unlock"] = next && w.skillPoints >= static_cast<uint32_t>(node.cost);
      d["mods"] = weapon_mods(node.mods);
      // What the node adds: its branch up to it vs. up to and with it, the
      // other branches as they are (for the next node, "before" = now).
      uint8_t upTo[orbitfall::kWeaponBranches];
      for (int k = 0; k < orbitfall::kWeaponBranches; ++k) upTo[k] = w.nodes[k];
      upTo[b] = static_cast<uint8_t>(n);
      const orbitfall::WeaponStats before = orbitfall::weaponStats(def, upTo, minCd);
      upTo[b] = static_cast<uint8_t>(n + 1);
      const orbitfall::WeaponStats after = orbitfall::weaponStats(def, upTo, minCd);
      Array changes;
      for (const orbitfall::WeaponModifier& m : node.mods) {
        Dictionary c;
        c["stat"] = String(orbitfall::weapon_stat_name(m.stat));
        c["before"] = before[m.stat];
        c["after"] = after[m.stat];
        changes.push_back(c);
      }
      d["changes"] = changes;
      out.push_back(d);
    }
  }
  return out;
}
// ---- end M5.1 ------------------------------------------------------------------

// ---- M5.4 planet abilities -----------------------------------------------------
namespace {

Array ability_effects(const orbitfall::AbilityDef& a) {
  Array out;
  for (const orbitfall::AbilityEffectDef& fx : a.effects) {
    Dictionary d;
    d["kind"] = String(orbitfall::ability_effect_kind_name(fx.kind));
    d["reach"] = fx.reach;
    d["damage"] = fx.damage;
    d["damage_type"] = String(orbitfall::damage_type_name(fx.damageType));
    d["amount"] = fx.amount;
    d["falling"] = fx.falling;
    d["accel"] = fx.accel;  // M5.5
    d["count"] = static_cast<int64_t>(fx.count);
    d["radius"] = fx.radius;
    d["spread"] = fx.spread;
    out.push_back(d);
  }
  return out;
}

}  // namespace

TypedArray<Dictionary> SimServer::get_ability_defs() const {
  TypedArray<Dictionary> out;
  if (!contentLoaded_) return out;
  for (size_t i = 0; i < content_.abilities.size(); ++i) {
    const orbitfall::AbilityDef& a = content_.abilities[i];
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(a.id);
    d["name"] = to_gd(a.name);
    d["description"] = to_gd(a.description);
    d["cooldown"] = a.cooldown;
    d["duration"] = a.duration;
    d["light_charged"] = a.lightCharged;
    d["targeted"] = a.targeted;  // M5.5
    d["color"] = to_gd(a.visual.color);
    d["effects"] = ability_effects(a);
    out.push_back(d);
  }
  return out;
}

void SimServer::select_ability(int64_t index) {
  queue(orbitfall::cmd::selectAbility(0, static_cast<int32_t>(index)));
}

void SimServer::activate_ability() { queue(orbitfall::cmd::activateAbility(0)); }

void SimServer::activate_ability_at(double x, double y) {  // M5.5
  queue(orbitfall::cmd::activateAbilityAt(0, static_cast<float>(x), static_cast<float>(y)));
}

Dictionary SimServer::get_ability() const {
  const orbitfall::AbilityState& s = curr_->ability;
  Dictionary d;
  const bool picked = contentLoaded_ && s.def >= 0 && static_cast<size_t>(s.def) < content_.abilities.size();
  d["index"] = static_cast<int64_t>(picked ? s.def : -1);
  d["locked"] = s.locked;
  d["activations"] = static_cast<int64_t>(s.activations);
  d["light_mult"] = contentLoaded_ ? content_.rules.lightChargeMult : 1.0f;
  d["rate"] = s.rate;
  d["lit"] = s.rate > 1.001f;
  if (!picked) return d;
  const orbitfall::AbilityDef& def = content_.abilities[static_cast<size_t>(s.def)];
  d["id"] = to_gd(def.id);
  d["name"] = to_gd(def.name);
  d["color"] = to_gd(def.visual.color);
  d["light_charged"] = def.lightCharged;
  d["cooldown"] = s.cooldown;
  d["cooldown_max"] = def.cooldown;
  d["cooldown_frac"] = def.cooldown > 0.0f ? 1.0f - s.cooldown / def.cooldown : 1.0f;
  d["ready"] = s.cooldown <= 0.0f && !s.pending;
  d["active"] = s.active;
  d["elapsed"] = s.elapsed;
  d["duration"] = def.duration;
  d["effects"] = ability_effects(def);
  // M5.5: the target of the last activation and, while it runs, each meteor
  // {x, y, struck}; the lit arc bonus with the beam's own half arc.
  d["targeted"] = def.targeted;
  d["target"] = Vector2(s.targetX, s.targetY);
  Array meteors;
  if (s.active > 0.0f) {
    for (const orbitfall::AbilityEffectDef& fx : def.effects) {
      if (fx.kind != orbitfall::AbilityEffectKind::Meteor) continue;
      const int struck = orbitfall::abilityMeteorsStruck(fx, def.duration, s.elapsed);
      for (int k = 0; k < fx.count; ++k) {
        float x = 0.0f, y = 0.0f;
        orbitfall::abilityMeteorPoint(fx, k, s.targetX, s.targetY, x, y);
        Dictionary m;
        m["x"] = x;
        m["y"] = y;
        m["struck"] = k < struck;
        m["radius"] = fx.radius;
        m["at"] = def.duration * static_cast<float>(k + 1) / static_cast<float>(fx.count);  // s after activation
        meteors.push_back(m);
      }
    }
  }
  d["meteors"] = meteors;
  d["spin_mult"] = s.spinSpeedMult;
  d["lit_arc_bonus"] = s.litArcBonus;
  d["lit_half_arc"] = 0.5f * orbitfall::litArc(statics_.planetRadius, curr_->beamWidth);
  return d;
}
// ---- end M5.4 ------------------------------------------------------------------

// --- M5.6 XP and cards ---
void SimServer::pick_card(int64_t choice) {
  // The card shown at that place now guards against a stale pick (InvalidChoice).
  const int32_t expect = choice >= 0 && choice < curr_->cardOfferCount ? curr_->cardOffer[choice] : -1;
  queue(orbitfall::cmd::pickCard(0, static_cast<int32_t>(choice), expect));
}

Dictionary SimServer::card_dict(int index) const {
  Dictionary d;
  if (!contentLoaded_ || index < 0 || static_cast<size_t>(index) >= content_.cards.size()) return d;
  const orbitfall::CardDef& c = content_.cards[static_cast<size_t>(index)];
  d["index"] = static_cast<int64_t>(index);
  d["id"] = String(c.id.c_str());
  d["name"] = String::utf8(c.name.c_str());
  d["text"] = String::utf8(c.text.c_str());
  d["weight"] = c.weight;
  d["max_stacks"] = static_cast<int64_t>(c.maxStacks);
  d["evolution"] = c.evolution;
  const size_t i = static_cast<size_t>(index);
  d["stacks"] = static_cast<int64_t>(i < curr_->cardStacks.size() ? curr_->cardStacks[i] : 0);
  d["unlocked"] = !c.hasRequirements() || (i < curr_->cardUnlocked.size() && curr_->cardUnlocked[i] != 0);
  PackedStringArray needs;  // "Rapid Fire 5/5", "Gatling built"
  for (const orbitfall::CardDef::Need& n : c.requiresCards) {
    const orbitfall::CardDef& o = content_.cards[static_cast<size_t>(n.card)];
    needs.push_back(String::utf8(o.name.c_str()) + " x" + String::num_int64(n.stacks));
  }
  for (int b : c.requiresBuildings) {
    const orbitfall::BuildingDef& o = content_.buildings[static_cast<size_t>(b)];
    needs.push_back(String::utf8(o.name.c_str()) + " built");
  }
  d["requires"] = needs;
  return d;
}

Dictionary SimServer::get_level_state() const {
  const orbitfall_binding::Snapshot& s = *curr_;
  Dictionary d;
  d["level"] = static_cast<int64_t>(s.level);
  d["xp"] = s.xp;
  d["xp_to_next"] = s.xpToNext;
  d["xp_frac"] = s.xpToNext > 0.0f ? (s.xp < s.xpToNext ? s.xp / s.xpToNext : 1.0f) : 0.0f;
  d["pending"] = static_cast<int64_t>(s.pendingLevels);  // level-ups not offered yet
  d["skill_points"] = static_cast<int64_t>(s.weapon.skillPoints);  // M5.1 holds them
  Array offer;
  for (int i = 0; i < s.cardOfferCount; ++i) {
    Dictionary c = card_dict(s.cardOffer[i]);
    c["choice"] = static_cast<int64_t>(i);
    offer.push_back(c);
  }
  d["offer"] = offer;
  return d;
}

TypedArray<Dictionary> SimServer::get_card_defs() const {
  TypedArray<Dictionary> out;
  if (!contentLoaded_) return out;
  for (size_t i = 0; i < content_.cards.size(); ++i) out.push_back(card_dict(static_cast<int>(i)));
  return out;
}

void SimServer::debug_damage_enemy_planet(int64_t index, float amount) {
  queue(orbitfall::cmd::debugDamageEnemyPlanet(0, static_cast<int32_t>(index), amount));
}

void SimServer::scout_enemy_planet(int64_t index) {  // M4.3
  queue(orbitfall::cmd::scoutEnemyPlanet(0, static_cast<int32_t>(index)));
}

float SimServer::get_light_charge_mult() const {  // M5.3 / M5.7
  if (!contentLoaded_) return 1.0f;
  return sim_ ? orbitfall::lightChargeMult(sim_->world()) : content_.rules.lightChargeMult;
}

Dictionary SimServer::get_scout_rules() const {  // M4.3
  Dictionary d;
  d["cost"] = contentLoaded_ && sim_ ? orbitfall::scoutCost(sim_->world()) : 0.0f;  // M5.7: with cards
  d["waves"] = static_cast<int64_t>(contentLoaded_ ? content_.rules.scoutWaves : 0);
  return d;
}

void SimServer::activate_building(int64_t slot) {
  queue(orbitfall::cmd::activateBuilding(0, static_cast<int32_t>(slot)));
}

PackedFloat32Array SimServer::get_beams() const {
  PackedFloat32Array out;
  out.resize(static_cast<int64_t>(curr_->beams.size()));
  if (!curr_->beams.empty())
    std::memcpy(out.ptrw(), curr_->beams.data(), curr_->beams.size() * sizeof(float));
  return out;
}

PackedFloat32Array SimServer::get_site_actives() const {
  PackedFloat32Array out;
  out.resize(static_cast<int64_t>(curr_->siteActives.size()));
  if (!curr_->siteActives.empty())
    std::memcpy(out.ptrw(), curr_->siteActives.data(), curr_->siteActives.size() * sizeof(float));
  return out;
}
// ---- end M2.6 ---------------------------------------------------------------

// ---- M2.11 bent aim and focus fire ------------------------------------------
PackedFloat32Array SimServer::get_site_aims() const {
  PackedFloat32Array out;
  out.resize(static_cast<int64_t>(curr_->siteAims.size()));
  if (!curr_->siteAims.empty())
    std::memcpy(out.ptrw(), curr_->siteAims.data(), curr_->siteAims.size() * sizeof(float));
  return out;
}

Dictionary SimServer::get_aim_rules() const {
  const orbitfall::RulesDef& r = content_.rules;
  PackedFloat32Array offsets;
  for (const float o : r.aim.offsets) offsets.push_back(o);
  Dictionary d;
  d["offsets"] = offsets;
  d["reaim_cost_frac"] = r.aim.reaimCostFrac;
  d["between_waves_only"] = r.aim.reaimBetweenWavesOnly;
  d["focus_bonus"] = r.focus.bonusPerExtra;
  d["focus_cap"] = r.focus.cap;
  d["focus_radius"] = r.focus.radius;
  d["lens_merge"] = r.focus.lensMerge;
  return d;
}

float SimServer::get_reaim_cost(int64_t slot) const {
  if (!contentLoaded_ || slot < 0 || slot >= static_cast<int64_t>(curr_->siteOwners.size())) return -1.0f;
  const int32_t anchor = curr_->siteOwners[static_cast<size_t>(slot)];
  if (anchor < 0) return -1.0f;
  const int32_t type = curr_->siteBuildings[static_cast<size_t>(anchor)];
  if (type < 0 || type >= static_cast<int32_t>(content_.buildings.size())) return -1.0f;
  const orbitfall::BuildingDef& def = content_.buildings[static_cast<size_t>(type)];
  return def.aimMount ? orbitfall::reaimCost(content_.rules, def) : -1.0f;
}

Array SimServer::get_focus_points() const {
  Array out;
  const float rot = get_planet_rotation();
  const float c = std::cos(rot), sn = std::sin(rot);
  for (const orbitfall::FocusPoint& f : curr_->focus) {
    Dictionary d;
    d["local"] = Vector2(f.x, f.y);
    d["pos"] = Vector2(f.x * c - f.y * sn, f.x * sn + f.y * c);
    d["radius"] = f.radius;
    PackedInt32Array feeders;
    for (int k = 0; k < f.feeders; ++k) feeders.push_back(f.sites[k]);
    d["feeders"] = feeders;
    d["lenses"] = static_cast<int64_t>(f.lenses);
    d["mult"] = orbitfall::focusMultiplier(content_.rules.focus, f.feeders);
    out.push_back(d);
  }
  return out;
}
// ---- end M2.11 --------------------------------------------------------------

void SimServer::upgrade_building(int64_t slot, int64_t path) {
  queue(orbitfall::cmd::upgradeBuilding(0, static_cast<int32_t>(slot), static_cast<int32_t>(path)));
}

PackedInt32Array SimServer::get_slot_tiers(int64_t slot) const {
  uint8_t tiers[orbitfall::kUpgradePaths];
  slot_def(content_, *curr_, slot, tiers);
  PackedInt32Array out;
  for (const uint8_t t : tiers) out.push_back(t);
  return out;
}

Dictionary SimServer::get_upgrade_preview(int64_t slot, int64_t path) const {
  uint8_t tiers[orbitfall::kUpgradePaths];
  SiteMods mods;
  const orbitfall::BuildingDef* def = slot_def(content_, *curr_, slot, tiers, nullptr, &mods);
  if (def == nullptr || path < 0 || path >= static_cast<int64_t>(def->paths.size()) ||
      path >= orbitfall::kUpgradePaths) {
    return Dictionary();
  }
  return preview_dict(content_.rules, *def, tiers, static_cast<int>(path), curr_->stardust, mods);
}

Dictionary SimServer::get_slot_upgrades(int64_t slot) const {
  uint8_t tiers[orbitfall::kUpgradePaths];
  int64_t anchor = -1;
  SiteMods mods;
  const orbitfall::BuildingDef* def = slot_def(content_, *curr_, slot, tiers, &anchor, &mods);
  Dictionary d;
  if (def == nullptr) return d;
  d["slot"] = anchor;  // M2.1: the anchor site of the building covering `slot`
  d["building"] = static_cast<int64_t>(curr_->siteBuildings[static_cast<size_t>(anchor)]);
  PackedInt32Array tierArray;
  for (const uint8_t t : tiers) tierArray.push_back(t);
  d["tiers"] = tierArray;
  orbitfall::BuildingStats stats = orbitfall::effectiveStats(*def, tiers);
  mods.apply(stats);  // M2.1 elevated bonus and auras
  d["stats"] = stats_dict(stats);
  const float spent = orbitfall::upgradeSpent(*def, tiers);
  d["spent"] = spent;
  const orbitfall::PlanetDef* planet = sim_->world().planet;  // fixed for the run
  d["sell_refund"] = (def->cost + spent) * (planet ? planet->sellRefund : 0.0f);
  TypedArray<Dictionary> paths;
  for (int p = 0; p < static_cast<int>(def->paths.size()) && p < orbitfall::kUpgradePaths; ++p)
    paths.push_back(preview_dict(content_.rules, *def, tiers, p, curr_->stardust, mods));
  d["paths"] = paths;
  return d;
}

// ----------------------------------------------------------------------------
// M2.2 upgrade paths (end)
// ----------------------------------------------------------------------------

TypedArray<Dictionary> SimServer::get_enemy_defs() const {
  TypedArray<Dictionary> out;
  for (size_t i = 0; i < content_.enemies.size(); ++i) {
    const orbitfall::EnemyDef& e = content_.enemies[i];
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(e.id);
    d["name"] = e.name.empty() ? to_gd(e.id).capitalize() : to_gd(e.name);  // M4.5: bosses are named
    d["shape"] = static_cast<int64_t>(e.visual.shape);
    d["color"] = to_gd(e.visual.color);  // palette key
    d["tier"] = static_cast<int64_t>(e.visual.colorTier);  // -1 when not a colour tier
    d["layers"] = e.layers;
    d["hp"] = e.hp;
    d["speed"] = e.speed;
    d["size"] = e.size;
    d["bounty"] = e.bounty;
    d["traits"] = static_cast<int64_t>(e.traits);
    d["shadow_caster"] = e.shadowCaster;
    d["hp_bar"] = e.hpBar;
    d["pops_into"] = e.popsInto;
    // M2.3 (codex): shield, HP bar segments, landing damage and the final
    // multiplier per damage type (own damageMult x trait rows, floored).
    d["shield"] = e.shield;
    d["hp_bar_segments"] = e.hpBarSegments;
    d["land_damage"] = e.land_damage(e.layers);
    PackedFloat32Array mults;
    mults.resize(orbitfall::kDamageTypeCount);
    for (int t = 0; t < orbitfall::kDamageTypeCount; ++t)
      mults[t] = orbitfall::typeMultiplier(content_, e, static_cast<orbitfall::DamageType>(t));
    d["damage_mult"] = mults;
    // M2.4: weak point (empty dictionary when it has none).
    Dictionary weak;
    if (e.hasWeakPoint) {
      weak["mult"] = e.weakPoint.mult;
      weak["body_mult"] = e.weakPoint.bodyMult;
      weak["window"] = e.weakPoint.window;
    }
    d["weak_point"] = weak;
    // M2.5 (codex): Regrow seconds (0 = none) and the Splitter's children.
    d["regrow_seconds"] = e.regrowSeconds;
    d["splits_into"] = e.splitInto;
    d["split_count"] = e.splitCount;
    // M4.5: boss flag and a Carrier's launches (empty dictionary when it has none).
    d["boss"] = e.boss;
    Dictionary launches;
    if (e.launchTotal > 0) {
      launches["enemy"] = e.launchInto;
      launches["count"] = e.launchCount;
      launches["every"] = e.launchEvery;
      launches["total"] = e.launchTotal;
    }
    d["launches"] = launches;
    out.push_back(d);
  }
  return out;
}

// --- M2.3 damage types and traits ---
PackedStringArray SimServer::get_damage_types() const {
  PackedStringArray out;
  for (int t = 0; t < orbitfall::kDamageTypeCount; ++t)
    out.push_back(String(orbitfall::damage_type_name(static_cast<orbitfall::DamageType>(t))));
  return out;
}

TypedArray<Dictionary> SimServer::get_trait_defs() const {
  TypedArray<Dictionary> out;
  if (!contentLoaded_) return out;
  for (int bit = 0; bit < orbitfall::kTraitCount; ++bit) {
    const orbitfall::TraitDef& t = content_.damage.traits[bit];
    Dictionary d;
    d["bit"] = bit;
    d["mask"] = static_cast<int64_t>(1u << bit);
    d["id"] = to_gd(t.id);
    d["name"] = to_gd(t.name);
    d["cue"] = to_gd(t.cue);
    d["effect"] = to_gd(t.effect);
    d["easier_with"] = to_gd(t.easierWith);
    PackedFloat32Array mults;
    mults.resize(orbitfall::kDamageTypeCount);
    for (int k = 0; k < orbitfall::kDamageTypeCount; ++k) mults[k] = t.mult[k];
    d["mult"] = mults;
    out.push_back(d);
  }
  return out;
}

PackedFloat32Array SimServer::get_shield_mults() const {
  PackedFloat32Array out;
  out.resize(orbitfall::kDamageTypeCount);
  for (int t = 0; t < orbitfall::kDamageTypeCount; ++t)
    out[t] = orbitfall::shieldMultiplier(content_, static_cast<orbitfall::DamageType>(t));
  return out;
}
// --- end M2.3 ---

// --- M2.7 drills, instability and coolers (begin) ---
Dictionary SimServer::get_instability() const {
  const Snapshot& s = *curr_;
  const orbitfall::InstabilityDef& rules = content_.rules.instability;
  int64_t overheated = 0;
  for (const float t : s.drillOverheat) overheated += t > 0.0f ? 1 : 0;
  Dictionary d;
  d["level"] = s.instability;
  d["threshold"] = rules.threshold;
  d["load"] = s.instabilityLoad;
  d["cooling"] = s.cooling;
  d["drills"] = static_cast<int64_t>(s.drillSites.size());
  d["running"] = static_cast<int64_t>(s.drillSites.size()) - overheated;
  d["overheated"] = overheated;
  d["coolers"] = static_cast<int64_t>(s.coolers);
  d["drill_income"] = s.drillIncomePerSecond;
  d["overheat_seconds"] = rules.overheatSeconds;
  return d;
}

TypedArray<Dictionary> SimServer::get_drill_states() const {
  const Snapshot& s = *curr_;
  TypedArray<Dictionary> out;
  for (size_t i = 0; i < s.drillSites.size(); ++i) {
    const int32_t site = s.drillSites[i];
    Dictionary d;
    d["site"] = static_cast<int64_t>(site);
    d["building"] = static_cast<int64_t>(
        site >= 0 && static_cast<size_t>(site) < s.siteBuildings.size() ? s.siteBuildings[static_cast<size_t>(site)] : -1);
    d["heat"] = s.drillHeat[i];
    d["overheated"] = s.drillOverheat[i] > 0.0f;
    d["cooldown"] = s.drillOverheat[i];
    d["cooldown_max"] = content_.rules.instability.overheatSeconds;
    out.push_back(d);
  }
  return out;
}
// --- M2.7 drills, instability and coolers (end) ---

// --- M2.8 home planets ---
TypedArray<Dictionary> SimServer::get_planet_defs() const {
  TypedArray<Dictionary> out;
  const orbitfall::WaveSetDef* ws = content_.waveSets.empty() ? nullptr : &content_.waveSets[0];
  const float beam = ws != nullptr && ws->sun >= 0 && ws->sun < static_cast<int>(content_.suns.size())
                         ? content_.suns[static_cast<size_t>(ws->sun)].beamWidth
                         : 0.0f;
  for (size_t i = 0; i < content_.planets.size(); ++i) {
    const orbitfall::PlanetDef& p = content_.planets[i];
    const float arc = orbitfall::litArc(p.radius, beam);
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(p.id);
    d["name"] = to_gd(p.name);
    d["radius"] = p.radius;
    d["slots"] = static_cast<int64_t>(p.slots);
    d["hp"] = p.hp;
    d["rot_max_speed"] = p.rotMaxSpeed;
    d["rot_accel"] = p.rotAccel;
    d["lit_arc"] = arc;
    d["lit_fraction"] = arc / orbitfall::kTau;
    d["color"] = to_gd(p.visual.color);
    d["default"] = ws != nullptr && ws->planet == static_cast<int>(i);
    d["fits"] = content_.planet_fits_wave_set(0, static_cast<int>(i));
    out.push_back(d);
  }
  return out;
}

String SimServer::get_planet_id() const {
  const orbitfall::PlanetDef* p = sim_->world().planet;
  return p != nullptr ? to_gd(p->id) : String();
}
// --- end M2.8 ---
// --- M2.4 weak points ---
Dictionary SimServer::get_weak_point_hint() const {
  Dictionary d;
  const Snapshot& s = *curr_;
  d["active"] = s.hasHint;
  if (!s.hasHint) return d;
  const float back = back_seconds();
  const float x = s.hintX - s.hintVX * back, y = s.hintY - s.hintVY * back;
  const float bearing = std::atan2(y, x);
  d["site"] = s.hint.slot;
  d["site_angle"] = s.hintSiteAngle;
  d["bearing"] = bearing;
  d["pos"] = Vector2(x, y);
  d["distance"] = std::sqrt(x * x + y * y);
  // Against the interpolated rotation the client draws with.
  float turn = bearing - (s.hintSiteAngle + get_planet_rotation());
  turn = std::remainder(turn, orbitfall::kTau);
  d["turn"] = turn;
  float window = 0.0f;
  if (contentLoaded_) {
    for (const orbitfall::EnemyDef& e : content_.enemies)
      if (e.hasWeakPoint && e.weakPoint.window > window) window = e.weakPoint.window;
  }
  d["window"] = window;
  return d;
}

// --- end M2.4 ---

// --- M2.10 falling objects and shields ---
PackedFloat32Array SimServer::get_falling_buffer() {
  const Snapshot& s = *curr_;
  return interpolated(s.fallingRender, s.fallingVelX, s.fallingVelY, s.fallingCount, back_seconds());
}

TypedArray<Dictionary> SimServer::get_falling_warnings() const {
  TypedArray<Dictionary> out;
  const float back = back_seconds();
  const float radius = statics_.planetRadius;
  for (const orbitfall_binding::FallingWarningView& v : curr_->warnings) {
    Dictionary d;
    d["pos"] = Vector2(v.x - v.vx * back, v.y - v.vy * back);
    d["impact"] = Vector2(std::cos(v.bearing), std::sin(v.bearing)) * radius;
    d["bearing"] = v.bearing;
    d["eta"] = v.eta + back;
    d["damage"] = v.damage;
    d["falling"] = v.type;
    d["shield_slot"] = v.shieldSlot;
    out.push_back(d);
  }
  return out;
}

float SimServer::get_falling_warn_seconds() const {
  return contentLoaded_ ? content_.rules.fallingWarnSeconds : 3.0f;
}

TypedArray<Dictionary> SimServer::get_shields() const {
  TypedArray<Dictionary> out;
  const float rotation = get_planet_rotation();
  for (const orbitfall_binding::ShieldView& v : curr_->shields) {
    Dictionary d;
    d["slot"] = v.slot;  // site index (M2.1)
    d["angle"] = v.localAngle + rotation;
    d["half_width"] = v.halfWidth;
    d["dome_radius"] = v.domeRadius;
    d["energy"] = v.energy;
    d["energy_max"] = v.energyMax;
    d["energy_frac"] = v.energyMax > 0.0f ? v.energy / v.energyMax : 0.0f;
    d["online"] = v.online;
    d["charge_frac"] = v.chargeFrac;
    d["lit"] = v.lit;
    out.push_back(d);
  }
  return out;
}

TypedArray<Dictionary> SimServer::get_falling_defs() const {
  TypedArray<Dictionary> out;
  for (size_t i = 0; i < content_.falling.size(); ++i) {
    const orbitfall::FallingDef& f = content_.falling[i];
    Dictionary d;
    d["index"] = static_cast<int64_t>(i);
    d["id"] = to_gd(f.id);
    d["name"] = to_gd(f.id).capitalize();
    d["damage"] = f.damage;
    d["speed"] = f.speed;
    d["size"] = f.size;
    d["spawn_radius"] = f.spawnRadius;
    d["shape"] = static_cast<int64_t>(f.visual.shape);
    d["color"] = to_gd(f.visual.color);  // palette key
    out.push_back(d);
  }
  return out;
}

PackedStringArray SimServer::get_wave_sets() const {
  PackedStringArray out;
  for (const orbitfall::WaveSetDef& ws : content_.waveSets) out.push_back(to_gd(ws.id));
  return out;
}
// --- end M2.10 ---

namespace {
Dictionary forecast_to_dict(const orbitfall::WaveForecast& f) {
  Dictionary d;
  d["wave"] = f.wave;
  d["loop"] = f.loop;  // M4.4
  d["enrage"] = f.enrage;        // M4.7: enrage steps (0 = calm); counts already include them
  d["toughness"] = f.toughness;  // M4.7: loop x enrage; damage taken is divided by it
  d["light_mult"] = f.lightMult;
  d["exact"] = f.exact;
  Array entries;
  for (const orbitfall::ForecastEntry& e : f.entries) {
    Dictionary entry;
    entry["lane"] = e.lane;
    entry["source"] = e.source;  // M4.3: index into get_enemy_planets(), -1 without a source planet
    entry["lane_bearing"] = e.laneBearing;
    entry["enemy"] = e.enemy;
    entry["count"] = e.count;
    entry["shadow_caster"] = e.shadowCaster;
    // M2.10: volleys of falling objects (enemy -1) and what an enemy drops.
    entry["falling"] = e.falling;
    entry["volley"] = e.falling >= 0;
    entry["spread"] = e.spread;
    entry["drops"] = e.drops;
    entry["hidden"] = e.hidden;  // M4.5 Veil: a whole lane shown as "?" (enemy -1, count -1, no bearing)
    entry["boss"] = e.boss;
    entry["big_launch"] = e.bigLaunch;    // M4.6 Shipyard: a big launch (its count always shown)
    entry["lane_sweep"] = e.laneSweep;    // M4.6 Comet: how far its lane turns over the wave (rad)
    entries.push_back(entry);
  }
  d["entries"] = entries;
  PackedFloat32Array ghosts;
  ghosts.resize(static_cast<int64_t>(f.eclipserGhostArcs.size()));
  if (!f.eclipserGhostArcs.empty()) {
    std::memcpy(ghosts.ptrw(), f.eclipserGhostArcs.data(), f.eclipserGhostArcs.size() * sizeof(float));
  }
  d["eclipser_ghost_arcs"] = ghosts;
  return d;
}
}  // namespace

// Core's forecast(): the same rolled spawns the spawner reads (the forecast
// never lies). During a wave the wave in flight comes first (exact, no ghost
// arcs: its shadow casters are live), then the upcoming ones.
TypedArray<Dictionary> SimServer::get_forecast(int64_t count) {
  TypedArray<Dictionary> out;
  if (!contentLoaded_ || count <= 0) return out;
  wait_idle();  // reads the World
  const orbitfall::World& w = sim_->world();
  if (w.waveSet == nullptr || w.planet == nullptr) return out;
  int upcoming = static_cast<int>(count > 64 ? 64 : count);
  if (w.phase == orbitfall::Phase::Wave && w.waveIndex < w.waveCount()) {
    const orbitfall::WaveForecast now = orbitfall::forecastWave(w, w.waveIndex, true, true, false);
    out.push_back(forecast_to_dict(now));
    --upcoming;
  }
  for (const orbitfall::WaveForecast& f : orbitfall::forecast(w, upcoming)) out.push_back(forecast_to_dict(f));
  return out;
}

// M4.7 enrage (run pacing): after_waves (0 = this run never enrages), the
// run's number of the next wave to start (the wave in flight during a wave),
// its enrage steps, and the per-wave multipliers.
Dictionary SimServer::get_enrage() {
  Dictionary d;
  d["after_waves"] = 0;
  d["wave_number"] = 0;
  d["steps"] = 0;
  d["count_mult_per_wave"] = 1.0f;
  d["toughness_mult_per_wave"] = 1.0f;
  if (!contentLoaded_) return d;
  wait_idle();  // reads the World
  const orbitfall::World& w = sim_->world();
  if (w.waveSet == nullptr || w.waveCount() == 0) return d;
  const size_t index = w.waveIndex < w.waveCount() ? w.waveIndex : w.waveCount() - 1;
  d["after_waves"] = static_cast<int64_t>(orbitfall::enrageAfterWaves(w));
  d["wave_number"] = static_cast<int64_t>(orbitfall::runWaveNumber(w, index));
  d["steps"] = static_cast<int64_t>(orbitfall::enrageSteps(w, index));
  d["count_mult_per_wave"] = content_.rules.enrage.countMultPerWave;
  d["toughness_mult_per_wave"] = content_.rules.enrage.toughnessMultPerWave;
  return d;
}

Dictionary SimServer::get_debug_stats() const {
  Dictionary d;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    d["ms_per_tick"] = msPerTick_;
    d["sim_tick"] = static_cast<int64_t>(doneTick_);
    d["pending_events"] = static_cast<int64_t>(events_.size());
  }
  d["tick"] = static_cast<int64_t>(curr_->tick);
  d["enemies"] = static_cast<int64_t>(curr_->enemyCount);
  d["projectiles"] = static_cast<int64_t>(curr_->projectileCount);
  d["enemy_overflow"] = static_cast<int64_t>(curr_->enemyOverflow);
  d["projectile_overflow"] = static_cast<int64_t>(curr_->projectileOverflow);
  d["falling"] = static_cast<int64_t>(curr_->fallingCount);  // M2.10
  d["falling_overflow"] = static_cast<int64_t>(curr_->fallingOverflow);
  d["lit_fraction"] = curr_->litFraction;
  d["channel"] = curr_->channel;  // M2.6
  d["shade_intervals"] = static_cast<int64_t>(curr_->shadeIntervals.size() / 2);
  d["wave_time"] = curr_->waveTime;
  d["time_scale"] = curr_->timeScale;
  d["sim_time"] = curr_->simTime;
  d["threaded"] = threadRunning_;
  d["seed"] = static_cast<int64_t>(seed_);
  d["weak_hits"] = static_cast<int64_t>(curr_->weakPointHits);  // M2.4
  d["body_hits"] = static_cast<int64_t>(curr_->bodyHits);       // M2.4
  d["stress"] = stressName_;                                     // M3.1
  return d;
}

// Live tuning (debug panel). Paths are "<group>.<json key>" for the current
// run's sun and planet and for rules; values use the JSON units (degrees).
// The World reads its ContentDB every tick, so mutating the ContentDB between
// ticks (sim idle) is all it takes. Tuned runs do not replay from their log:
// the log does not record tunables.
bool SimServer::set_tunable(const String& path, float value) {
  if (!contentLoaded_ || waveSet_ < 0 || waveSet_ >= static_cast<int>(content_.waveSets.size())) return false;
  if (!(value - value == 0.0f)) return false;  // NaN or infinity
  const orbitfall::WaveSetDef& ws = content_.waveSets[static_cast<size_t>(waveSet_)];
  orbitfall::SunDef* sun = ws.sun >= 0 && ws.sun < static_cast<int>(content_.suns.size())
                               ? &content_.suns[static_cast<size_t>(ws.sun)]
                               : nullptr;
  const int runPlanet = planet_ != orbitfall::kNoIndex ? planet_ : ws.planet;  // M2.8
  orbitfall::PlanetDef* planet = runPlanet >= 0 && runPlanet < static_cast<int>(content_.planets.size())
                                     ? &content_.planets[static_cast<size_t>(runPlanet)]
                                     : nullptr;
  orbitfall::RulesDef& rules = content_.rules;

  struct Entry {
    const char* path;
    float* field;
    float scale;
  };
  const Entry table[] = {
      {"sun.startDeg", sun ? &sun->start : nullptr, kDegToRad},
      {"sun.speedDegPerSec", sun ? &sun->speed : nullptr, kDegToRad},
      {"sun.beamWidth", sun ? &sun->beamWidth : nullptr, 1.0f},
      {"sun.baseStrength", sun ? &sun->baseStrength : nullptr, 1.0f},
      {"planet.rotMaxSpeed", planet ? &planet->rotMaxSpeed : nullptr, kDegToRad},
      {"planet.rotAccel", planet ? &planet->rotAccel : nullptr, kDegToRad},
      {"planet.rotDamping", planet ? &planet->rotDamping : nullptr, 1.0f},
      {"planet.surfaceTimeScale", planet ? &planet->surfaceTimeScale : nullptr, 1.0f},
      {"planet.sellRefund", planet ? &planet->sellRefund : nullptr, 1.0f},
      {"rules.killBounty", &rules.killBounty, 1.0f},
      {"rules.lightChargeMult", &rules.lightChargeMult, 1.0f},
      {"rules.spawnRadius", &rules.spawnRadius, 1.0f},
      {"rules.spawnJitterDeg", &rules.spawnJitter, kDegToRad},
      {"rules.surfaceTimeEaseSeconds", &rules.surfaceTimeEaseSeconds, 1.0f},
  };
  const CharString key = path.utf8();
  for (const Entry& e : table) {
    if (std::strcmp(e.path, key.get_data()) != 0) continue;
    if (e.field == nullptr) return false;
    wait_idle();  // the sim may read content and statics while it runs ticks
    *e.field = value * e.scale;
    return true;
  }
  return false;
}

// ----------------------------------------------------------------------------
// Events
// ----------------------------------------------------------------------------

TypedArray<Dictionary> SimServer::drain_events() {
  std::vector<orbitfall::Event> events;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    events.swap(events_);
  }
  TypedArray<Dictionary> out;
  for (const orbitfall::Event& e : events) {
    const int type = static_cast<int>(e.type);
    Dictionary d;
    d["type"] = String(type < kEventNameCount ? kEventNames[type] : "Unknown");
    d["tick"] = static_cast<int64_t>(e.tick);
    d["a"] = e.a;
    d["b"] = e.b;
    d["x"] = e.x;
    d["y"] = e.y;
    d["value"] = e.value;
    if (e.type == orbitfall::EventType::CommandRejected) {
      const int command = static_cast<int>(e.x);
      d["command"] = String(command >= 0 && command < kCommandNameCount ? kCommandNames[command] : "Unknown");
      d["reason"] = String(e.b >= 0 && e.b < kRejectNameCount ? kRejectNames[e.b] : "Unknown");
    }
    out.push_back(d);
  }
  return out;
}
