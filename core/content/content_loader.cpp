// JSON -> ContentDB with validation. Exception-free (the GDExtension builds
// with -fno-exceptions). Every problem becomes one line in `errors`.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

#include "content/content_loader.h"
#include "systems/upgrades.h"
#include "third_party/json/mini_json.h"

namespace orbitfall {

std::vector<int> ContentDB::layer_chain(int enemy) const {
  std::vector<int> chain;
  const int n = static_cast<int>(enemies.size());
  while (enemy >= 0 && enemy < n && static_cast<int>(chain.size()) < n) {
    chain.push_back(enemy);
    enemy = enemies[static_cast<size_t>(enemy)].popsInto;
  }
  return chain;
}

bool ContentDB::planet_fits_wave_set(int waveSet, int planet) const {
  if (waveSet < 0 || waveSet >= static_cast<int>(waveSets.size())) return false;
  if (planet < 0 || planet >= static_cast<int>(planets.size())) return false;
  const int own = waveSets[static_cast<size_t>(waveSet)].planet;
  if (own == planet) return true;
  if (own < 0 || own >= static_cast<int>(planets.size())) return false;
  const std::vector<LaneDef>& need = planets[static_cast<size_t>(own)].lanes;
  const std::vector<LaneDef>& have = planets[static_cast<size_t>(planet)].lanes;
  if (have.size() < need.size()) return false;
  for (size_t i = 0; i < need.size(); ++i)
    if (have[i].id != need[i].id) return false;
  return true;
}

namespace {

using mini_json::Value;

constexpr double kPi = 3.14159265358979323846;
constexpr double kInf = std::numeric_limits<double>::infinity();
float deg2rad(double deg) { return static_cast<float>(deg * kPi / 180.0); }

template <typename E>
struct Named {
  const char* name;
  E value;
};

constexpr Named<Shape> kShapes[] = {
    {"circle", Shape::Circle},   {"triangle", Shape::Triangle}, {"square", Shape::Square},
    {"hexagon", Shape::Hexagon}, {"star", Shape::Star},         {"diamond", Shape::Diamond},
    {"disc", Shape::Disc}};
constexpr Named<BuildingKind> kBuildingKinds[] = {{"tower", BuildingKind::Tower},
                                                  {"panel", BuildingKind::Panel},
                                                  {"support", BuildingKind::Support},
                                                  {"shield", BuildingKind::Shield},  // M2.10
                                                  {"drill", BuildingKind::Drill},    // M2.7
                                                  {"cooler", BuildingKind::Cooler}};  // M2.7
constexpr Named<BuildingLayer> kBuildingLayers[] = {{"ground", BuildingLayer::Ground},
                                                    {"elevated", BuildingLayer::Elevated},
                                                    {"any", BuildingLayer::Any}};
constexpr Named<SatelliteKind> kSatelliteKinds[] = {{"laser", SatelliteKind::Laser},  // M6.1
                                                    {"field", SatelliteKind::Field},
                                                    {"sail", SatelliteKind::Sail}};
constexpr Named<AuraStat> kAuraStats[] = {{"range", AuraStat::Range},
                                          {"fireRate", AuraStat::FireRate},
                                          {"damage", AuraStat::Damage},
                                          {"income", AuraStat::Income},
                                          {"detect", AuraStat::Detect},          // M2.6
                                          {"shieldDamage", AuraStat::ShieldDamage}};
constexpr Named<ProjectileKind> kProjectileKinds[] = {{"dot", ProjectileKind::Dot},
                                                      {"shell", ProjectileKind::Shell},
                                                      {"beam", ProjectileKind::Beam}};  // M2.6
constexpr Named<DamageType> kDamageTypes[] = {
    {"kinetic", DamageType::Kinetic}, {"explosive", DamageType::Explosive},
    {"energy", DamageType::Energy},   {"cryo", DamageType::Cryo},
    {"emp", DamageType::Emp},         {"pierce", DamageType::Pierce}};
constexpr Named<TargetingMode> kTargetingModes[] = {{"first", TargetingMode::First},
                                                    {"strong", TargetingMode::Strong},
                                                    {"close", TargetingMode::Close}};
constexpr Named<SunPathType> kSunPathTypes[] = {{"constant_drift", SunPathType::ConstantDrift},
                                                {"fixed", SunPathType::Fixed}};
constexpr Named<EnemyBehavior> kEnemyBehaviors[] = {{"lane", EnemyBehavior::Lane},
                                                    {"eclipser", EnemyBehavior::Eclipser},
                                                    {"bomber", EnemyBehavior::Bomber}};  // M2.10
// M2.2: stats an upgrade tier may modify, and how.
constexpr Named<UpgradeStat> kUpgradeStats[] = {
    {"damage", UpgradeStat::Damage}, {"fireRate", UpgradeStat::FireRate},
    {"range", UpgradeStat::Range},   {"arc", UpgradeStat::Arc},
    {"splash", UpgradeStat::Splash}, {"income", UpgradeStat::Income},
    // M2.6
    {"slow", UpgradeStat::Slow},     {"pierce", UpgradeStat::Pierce},
    {"auraAmount", UpgradeStat::AuraAmount}, {"auraRadius", UpgradeStat::AuraRadius},
    {"activeCooldown", UpgradeStat::ActiveCooldown}, {"activePower", UpgradeStat::ActivePower},
    {"instability", UpgradeStat::Instability}, {"cooling", UpgradeStat::Cooling}};  // M2.7
constexpr Named<ModOp> kModOps[] = {{"add", ModOp::Add}, {"mul", ModOp::Mul}};
constexpr Named<ActiveKind> kActiveKinds[] = {{"boost", ActiveKind::Boost}, {"pulse", ActiveKind::Pulse}};  // M5.3
// M5.1 weapons.
constexpr Named<WeaponAim> kWeaponAims[] = {{"mount", WeaponAim::Mount}, {"free", WeaponAim::Free}};
constexpr Named<WeaponStat> kWeaponStats[] = {
    {"damage", WeaponStat::Damage}, {"cooldown", WeaponStat::Cooldown}, {"charges", WeaponStat::Charges},
    {"range", WeaponStat::Range},   {"splash", WeaponStat::Splash},     {"pierce", WeaponStat::Pierce},  // M5.2
    {"shots", WeaponStat::Shots},   {"speed", WeaponStat::Speed},
    {"salvo", WeaponStat::Salvo},   {"delay", WeaponStat::Delay},  // M5.8
    {"altitude", WeaponStat::Altitude}, {"arc", WeaponStat::Arc}, {"sweep", WeaponStat::Sweep}};  // M5.9
// M5.4 planet ability effect kinds.
constexpr Named<AbilityEffectKind> kAbilityEffectKinds[] = {
    {"ring", AbilityEffectKind::Ring}, {"slow", AbilityEffectKind::Slow},
    {"push", AbilityEffectKind::Push}, {"stripShields", AbilityEffectKind::StripShields},
    {"spin", AbilityEffectKind::Spin}, {"meteor", AbilityEffectKind::Meteor},  // M5.5
    {"lightArc", AbilityEffectKind::LightArc}};
// M5.6: stats a level-up card may modify.
constexpr Named<CardStat> kCardStats[] = {
    {"damage", CardStat::Damage},       {"fireRate", CardStat::FireRate},
    {"range", CardStat::Range},         {"income", CardStat::Income},
    {"beamWidth", CardStat::BeamWidth}, {"planetHp", CardStat::PlanetHp},
    {"stardust", CardStat::Stardust},
    // M5.7
    {"rotationSpeed", CardStat::RotationSpeed}, {"shieldWidth", CardStat::ShieldWidth},
    {"shieldEnergy", CardStat::ShieldEnergy},   {"drillHeat", CardStat::DrillHeat},
    {"cooling", CardStat::Cooling},             {"activeCooldown", CardStat::ActiveCooldown},
    {"lightCharge", CardStat::LightCharge},     {"litDamage", CardStat::LitDamage},
    {"weaponDamage", CardStat::WeaponDamage},   {"weaponCooldown", CardStat::WeaponCooldown},
    {"weaponCharges", CardStat::WeaponCharges}, {"planetRegen", CardStat::PlanetRegen},
    {"scoutCost", CardStat::ScoutCost},         {"xpGain", CardStat::XpGain},
    {"interest", CardStat::Interest}};
constexpr Named<uint32_t> kTraits[] = {
    {"camo", kTraitCamo},         {"armored", kTraitArmored},
    {"shielded", kTraitShielded}, {"fast", kTraitFast},
    {"regrow", kTraitRegrow},     {"splitter", kTraitSplitter},
    {"heat_resistant", kTraitHeatResistant}, {"burrower", kTraitBurrower},
    {"orbiter", kTraitOrbiter},   {"healer", kTraitHealer},
    {"bulwark", kTraitBulwark},   {"carrier", kTraitCarrier},
    {"layered", kTraitLayered}};

// M2.2/M2.7: which upgrade stats each kind of building has.
bool statFitsKind(UpgradeStat stat, BuildingKind kind) {
  switch (kind) {
    case BuildingKind::Panel: return stat == UpgradeStat::Income;
    case BuildingKind::Drill: return stat == UpgradeStat::Income || stat == UpgradeStat::Instability;
    case BuildingKind::Cooler: return stat == UpgradeStat::Cooling;
    case BuildingKind::Tower:
    case BuildingKind::Support:
    case BuildingKind::Shield:
    case BuildingKind::Count: break;
  }
  return stat != UpgradeStat::Income && stat != UpgradeStat::Instability && stat != UpgradeStat::Cooling;
}

int trait_bit_index(uint32_t bit) {
  int i = 0;
  while (i < kTraitCount - 1 && (1u << i) != bit) ++i;
  return i;
}

template <typename E, size_t N>
bool lookup_named(const Named<E> (&table)[N], const std::string& name, E& out) {
  for (const auto& e : table) {
    if (name == e.name) {
      out = e.value;
      return true;
    }
  }
  return false;
}

template <typename E, size_t N>
std::string names_of(const Named<E> (&table)[N]) {
  std::string s;
  for (const auto& e : table) {
    if (!s.empty()) s += ", ";
    s += e.name;
  }
  return s;
}

// "tier.<name>" palette keys are the health colour tiers, in BRIEF §4.6 order.
int color_tier(const std::string& key) {
  static const char* const kTiers[] = {"red", "blue", "green", "yellow", "pink", "black", "white", "ceramic"};
  if (key.compare(0, 5, "tier.") != 0) return -1;
  for (int i = 0; i < 8; ++i)
    if (key.compare(5, std::string::npos, kTiers[i]) == 0) return i;
  return -1;
}

std::string fmt(double v) {
  std::string s = std::to_string(v);
  while (s.size() > 1 && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}

// Numeric bound: value must be > or >= `min`, and <= `max`.
struct Range {
  double min;
  bool exclusiveMin;
  double max;
};
constexpr Range kAny{-kInf, false, kInf};
constexpr Range kNonNeg{0.0, false, kInf};
constexpr Range kPositive{0.0, true, kInf};
constexpr Range kUnit{0.0, false, 1.0};

// A JSON object being read, with the context needed for error messages.
class Obj {
 public:
  Obj(const Value* v, std::string where, std::vector<std::string>& errors)
      : v_(v), where_(std::move(where)), errors_(errors) {}

  bool valid() const { return v_ != nullptr && v_->is_object(); }
  const std::string& where() const { return where_; }
  bool has(const char* key) const {
    const Value* f = v_->find(key);
    return f != nullptr && !f->is_null();
  }

  void error(const std::string& msg) const { errors_.push_back(where_ + ": " + msg); }
  void field_error(const char* key, const std::string& msg) const {
    error(std::string("'") + key + "': " + msg);
  }

  // Required field of the given type; reports "missing field" or a type error.
  const Value* get(const char* key, mini_json::Type type) const {
    const Value* f = v_->find(key);
    if (f == nullptr) {
      error(std::string("missing field '") + key + "'");
      return nullptr;
    }
    if (f->type != type) {
      field_error(key, std::string("expected ") + mini_json::type_name(type) + ", got " +
                           mini_json::type_name(f->type));
      return nullptr;
    }
    return f;
  }

  bool check_range(const char* key, double v, const Range& r) const {
    if (!std::isfinite(v)) {
      field_error(key, "must be finite");
      return false;
    }
    if (v < r.min || (r.exclusiveMin && v <= r.min)) {
      const bool negative = v < 0.0 && r.min >= 0.0;
      field_error(key, std::string(negative ? "must not be negative: " : "") + "must be " +
                           (r.exclusiveMin ? "> " : ">= ") + fmt(r.min) + ", got " + fmt(v));
      return false;
    }
    if (v > r.max) {
      field_error(key, "must be <= " + fmt(r.max) + ", got " + fmt(v));
      return false;
    }
    return true;
  }

  bool num(const char* key, double& out, const Range& r) const {
    const Value* f = get(key, mini_json::Type::Number);
    if (f == nullptr || !check_range(key, f->number, r)) return false;
    out = f->number;
    return true;
  }
  bool num(const char* key, float& out, const Range& r) const {
    double d = 0.0;
    if (!num(key, d, r)) return false;
    out = static_cast<float>(d);
    return true;
  }
  // Degrees in JSON -> radians in memory.
  bool angle(const char* key, float& out, const Range& rDeg) const {
    double d = 0.0;
    if (!num(key, d, rDeg)) return false;
    out = deg2rad(d);
    return true;
  }
  bool integer(const char* key, int& out, const Range& r) const {
    double d = 0.0;
    if (!num(key, d, r)) return false;
    if (d != std::floor(d) || std::fabs(d) > 1e9) {
      field_error(key, "must be a whole number, got " + fmt(d));
      return false;
    }
    out = static_cast<int>(d);
    return true;
  }
  bool str(const char* key, std::string& out) const {
    const Value* f = get(key, mini_json::Type::String);
    if (f == nullptr) return false;
    if (f->string.empty()) {
      field_error(key, "must not be empty");
      return false;
    }
    out = f->string;
    return true;
  }
  bool boolean(const char* key, bool& out) const {
    const Value* f = get(key, mini_json::Type::Bool);
    if (f == nullptr) return false;
    out = f->boolean;
    return true;
  }
  template <typename E, size_t N>
  bool named(const char* key, const Named<E> (&table)[N], E& out) const {
    std::string s;
    if (!str(key, s)) return false;
    if (!lookup_named(table, s, out)) {
      field_error(key, "unknown value '" + s + "' (expected one of: " + names_of(table) + ")");
      return false;
    }
    return true;
  }
  const Value* array(const char* key) const { return get(key, mini_json::Type::Array); }
  Obj object(const char* key) const {
    return Obj(get(key, mini_json::Type::Object), where_ + ": " + key, errors_);
  }
  // Element `i` of array field `key`, expected to be an object.
  Obj element(const char* key, const Value& arr, size_t i) const {
    const std::string w = where_ + ": " + key + "[" + std::to_string(i) + "]";
    if (!arr.array[i].is_object()) {
      errors_.push_back(w + ": expected object, got " + mini_json::type_name(arr.array[i].type));
      return Obj(nullptr, w, errors_);
    }
    return Obj(&arr.array[i], w, errors_);
  }

 private:
  const Value* v_;
  std::string where_;
  std::vector<std::string>& errors_;
};

// References by id are resolved after every file has been read.
struct PendingEnemy {
  std::string where;
  std::string popsInto;
  std::string bomb;  // M2.10: the falling object a Bomber drops
  std::string splitInto;  // M2.5: the enemy a Splitter splits into
  std::string launchInto;  // M4.5: the enemy a Carrier launches
  bool weakWindowSet = false;  // M2.4: else rules.weakWindowDeg applies
};
struct PendingSpawn {
  std::string lane, enemy;
  bool fromPlanet = false;  // M4.3: a budget filled from the lane's enemy planet table
  bool boss = false;        // M4.5: the boss of the lane's enemy planet
};
struct PendingCard {  // M5.6
  std::string where;
  std::vector<std::string> effectBuildings;  // per effect, "" = by kinds
  std::vector<std::pair<std::string, int>> needCards;  // id, stacks (-1 = that card's max)
  std::vector<std::string> needBuildings;
};
struct PendingSector {  // M4.2
  std::string planet, lane;
};
struct PendingWaveSet {
  std::string where;
  std::string planet, sun;
  std::vector<PendingSector> sector;  // M4.2
  std::vector<std::vector<PendingSpawn>> spawns;  // per wave
  std::vector<std::vector<std::string>> volleys;  // M2.10: falling object id per volley, per wave
};

struct Loader {
  ContentDB db;
  std::vector<std::string>& errors;
  bool haveRules = false;
  bool haveDamage = false;
  std::string damageWhere = "damage.json";
  std::vector<PendingEnemy> pendingEnemies;
  std::vector<std::vector<std::string>> pendingFavors;  // M4.2: per enemy planet
  std::vector<std::vector<std::pair<std::string, float>>> pendingTables;  // M4.3: per enemy planet
  std::vector<std::string> enemyPlanetWhere;            // M4.2
  std::vector<std::string> pendingPlanetBoss;           // M4.5: per enemy planet, its boss id
  std::vector<std::vector<std::pair<std::string, int>>> pendingBigLaunch;  // M4.6: per enemy planet
  std::vector<PendingWaveSet> pendingWaveSets;
  std::vector<PendingCard> pendingCards;  // M5.6
  std::vector<std::string> buildingWhere;

  explicit Loader(std::vector<std::string>& errs) : errors(errs) {}

  // Reads "id", checks it matches the file name and is unique.
  bool read_id(const Obj& o, const std::string& stem, std::unordered_map<std::string, int>& ids,
               size_t index, std::string& out) {
    if (!o.str("id", out)) return false;
    if (out != stem) o.field_error("id", "'" + out + "' must match the file name '" + stem + "'");
    if (!ids.emplace(out, static_cast<int>(index)).second) {
      o.field_error("id", "duplicate id '" + out + "'");
      return false;
    }
    return true;
  }

  void read_visual(const Obj& parent, VisualDef& out, bool needShape) {
    const Obj v = parent.object("visual");
    if (!v.valid()) return;
    if (needShape) v.named("shape", kShapes, out.shape);
    v.str("color", out.color);
    out.colorTier = color_tier(out.color);
    if (v.has("trail")) v.boolean("trail", out.trail);
  }

  void read_rules(const Obj& o) {
    haveRules = true;
    RulesDef& r = db.rules;
    o.integer("tickRate", r.tickRate, Range{1.0, false, 1000.0});
    o.num("killBounty", r.killBounty, kNonNeg);
    o.num("minDamageMult", r.minDamageMult, Range{kHardMinDamageMult, false, 1.0});
    o.num("lightChargeMult", r.lightChargeMult, kPositive);
    o.num("spawnRadius", r.spawnRadius, kPositive);
    o.angle("spawnJitterDeg", r.spawnJitter, Range{0.0, false, 180.0});
    o.num("surfaceTimeEaseSeconds", r.surfaceTimeEaseSeconds, kNonNeg);
    if (o.has("elevatedRangeBonus")) o.num("elevatedRangeBonus", r.elevatedRangeBonus, Range{-0.9, false, 10.0});
    if (o.has("upgradeExclusiveTier"))  // M2.2
      o.integer("upgradeExclusiveTier", r.upgradeExclusiveTier,
                Range{0.0, false, static_cast<double>(kMaxUpgradeTiers)});
    if (o.has("weakWindowDeg")) o.angle("weakWindowDeg", r.weakWindow, Range{0.0, true, 45.0});
    if (o.has("weakPointPrecisionOnly")) o.boolean("weakPointPrecisionOnly", r.weakPointPrecisionOnly);
    if (o.has("fallingWarnSeconds")) o.num("fallingWarnSeconds", r.fallingWarnSeconds, kNonNeg);  // M2.10
    if (o.has("instability")) read_instability(o.object("instability"), r.instability);  // M2.7
    if (o.has("aim")) read_aim(o.object("aim"), r.aim);        // M2.11
    if (o.has("motes")) {  // light motes { enabled, everyMin, everyMax, lifetime, value, distMin, distMax, maxAlive }
      const Obj m = o.object("motes");
      if (m.valid()) {
        if (m.has("enabled")) m.boolean("enabled", r.motes.enabled);
        m.num("everyMin", r.motes.everyMin, Range{0.1, false, 600.0});
        m.num("everyMax", r.motes.everyMax, Range{0.1, false, 600.0});
        m.num("lifetime", r.motes.lifetime, Range{0.1, false, 120.0});
        m.num("value", r.motes.value, kNonNeg);
        m.num("distMin", r.motes.distMin, kNonNeg);
        m.num("distMax", r.motes.distMax, kNonNeg);
        m.integer("maxAlive", r.motes.maxAlive, Range{0.0, false, 8.0});
        if (r.motes.everyMax < r.motes.everyMin) r.motes.everyMax = r.motes.everyMin;
        if (r.motes.distMax < r.motes.distMin) r.motes.distMax = r.motes.distMin;
      }
    }
    if (o.has("focus")) read_focus(o.object("focus"), r.focus);  // M2.11
    if (o.has("beamDimFloor")) o.num("beamDimFloor", r.beamDimFloor, Range{0.0, true, 1.0});  // M4.2
    if (o.has("favorShare")) o.num("favorShare", r.favorShare, Range{0.0, true, 1.0});  // M4.3
    if (o.has("scout")) {  // M4.3 { "cost", "waves" }
      const Obj sc = o.object("scout");
      if (sc.valid()) {
        sc.num("cost", r.scoutCost, kNonNeg);
        sc.integer("waves", r.scoutWaves, Range{1.0, false, 100.0});
      }
    }
    if (o.has("endless")) {  // M4.4
      const Obj en = o.object("endless");
      if (en.valid()) {
        en.num("hpMultPerLoop", r.endless.hpMultPerLoop, Range{1.0, false, 10.0});
        en.num("countMultPerLoop", r.endless.countMultPerLoop, Range{1.0, false, 10.0});
      }
    }
    if (o.has("xp")) read_xp(o.object("xp"), r.xp);  // M5.6
    if (o.has("cards")) {  // M5.7 { "interestCap" }
      const Obj cr = o.object("cards");
      if (cr.valid() && cr.has("interestCap")) cr.num("interestCap", r.cards.interestCap, kNonNeg);
    }
    if (o.has("enrage")) {  // M4.7 { "afterWaves", "countMultPerWave", "toughnessMultPerWave" }
      const Obj en = o.object("enrage");
      if (en.valid()) {
        en.integer("afterWaves", r.enrage.afterWaves, Range{0.0, false, 10000.0});
        en.num("countMultPerWave", r.enrage.countMultPerWave, Range{1.0, false, 10.0});
        en.num("toughnessMultPerWave", r.enrage.toughnessMultPerWave, Range{1.0, false, 10.0});
      }
    }
    if (o.has("weapons")) {  // M5.1 { "skillPointEveryLevels", "mountDeg", "minCooldown" }
      const Obj wr = o.object("weapons");
      if (wr.valid()) {
        if (wr.has("skillPointEveryLevels"))
          wr.integer("skillPointEveryLevels", r.weapons.skillPointEveryLevels, Range{1.0, false, 100.0});
        if (wr.has("mountDeg")) wr.angle("mountDeg", r.weapons.mount, Range{-360.0, false, 360.0});
        if (wr.has("minCooldown")) wr.num("minCooldown", r.weapons.minCooldown, kPositive);
      }
    }
  }

  // M5.6 "xp": { "killMult", "planetKill", "toNext": [xp, ...], "growth",
  // }. Skill points per level-up are rules.weapons.skillPointEveryLevels (M5.1).
  void read_xp(const Obj& o, XpRulesDef& d) {
    if (!o.valid()) return;
    if (o.has("killMult")) o.num("killMult", d.killMult, kNonNeg);
    if (o.has("planetKill")) o.num("planetKill", d.planetKill, kNonNeg);
    if (o.has("growth")) o.num("growth", d.growth, Range{1.0, false, 10.0});
    const Value* list = o.array("toNext");
    if (list == nullptr) return;
    if (list->array.empty()) o.field_error("toNext", "must not be empty");
    for (const Value& v : list->array) {
      if (!v.is_number()) {
        o.field_error("toNext", "each step must be a number of XP");
        continue;
      }
      if (!o.check_range("toNext", v.number, kPositive)) continue;
      d.toNext.push_back(static_cast<float>(v.number));
    }
  }

  // M5.6: content/cards/<id>.json.
  void read_card(const Obj& o, const std::string& stem) {
    CardDef c;
    if (!read_id(o, stem, db.cardIds, db.cards.size(), c.id)) return;
    o.str("name", c.name);
    o.str("text", c.text);
    o.num("weight", c.weight, kPositive);
    o.integer("maxStacks", c.maxStacks, Range{0.0, false, static_cast<double>(kMaxCardStacks)});
    if (o.has("evolution")) o.boolean("evolution", c.evolution);
    PendingCard pc;
    pc.where = o.where();
    if (const Value* list = o.array("effects")) {
      if (list->array.empty()) o.field_error("effects", "must not be empty");
      for (size_t i = 0; i < list->array.size(); ++i) {
        const Obj e = o.element("effects", *list, i);
        if (!e.valid()) continue;
        CardEffect fx;
        const bool statOk = e.named("stat", kCardStats, fx.stat);
        const bool buildingStat = cardBuildingStat(fx.stat);
        const bool mul = !cardAddStat(fx.stat);
        if (statOk) {
          // Multipliers stay within [0.5, 3] per stack; a card never removes a stat.
          if (mul) e.num("mul", fx.value, Range{0.5, false, 3.0});
          else if (fx.stat == CardStat::Interest) e.num("add", fx.value, Range{0.0, true, 0.5});  // M5.7 share
          else if (fx.stat == CardStat::WeaponCharges) e.num("add", fx.value, Range{-10.0, false, 10.0});
          else e.num("add", fx.value, Range{-1000.0, false, 1000.0});
          fx.op = mul ? ModOp::Mul : ModOp::Add;
          if (e.has(mul ? "add" : "mul"))
            e.field_error(mul ? "add" : "mul", std::string("this stat takes '") + (mul ? "mul" : "add") + "'");
        }
        std::string building;
        if (e.has("kinds") || e.has("building")) {
          if (statOk && !buildingStat) e.error("'kinds' / 'building' only apply to building stats");
          if (e.has("building")) e.str("building", building);
          if (e.has("kinds")) {
            fx.kinds = 0;
            if (const Value* kinds = e.array("kinds")) {
              for (const Value& k : kinds->array) {
                BuildingKind kind;
                if (!k.is_string() || !lookup_named(kBuildingKinds, k.string, kind)) {
                  e.field_error("kinds", "unknown kind (expected one of: " + names_of(kBuildingKinds) + ")");
                  continue;
                }
                fx.kinds |= 1u << static_cast<uint32_t>(kind);
              }
            }
          }
        }
        c.effects.push_back(fx);
        pc.effectBuildings.push_back(building);
      }
    }
    if (o.has("requires")) {
      const Obj r = o.object("requires");
      if (r.valid()) {
        if (r.has("cards")) {
          if (const Value* list = r.array("cards")) {
            for (size_t i = 0; i < list->array.size(); ++i) {
              const Obj e = r.element("cards", *list, i);
              if (!e.valid()) continue;
              std::string id;
              e.str("card", id);
              int stacks = -1;  // "max"
              const Value* sv = &list->array[i];
              const Value* f = sv->find("stacks");
              if (f != nullptr && !(f->is_string() && f->string == "max"))
                e.integer("stacks", stacks, Range{1.0, false, static_cast<double>(kMaxCardStacks)});
              pc.needCards.emplace_back(id, stacks);
            }
          }
        }
        if (r.has("buildings")) {
          if (const Value* list = r.array("buildings")) {
            for (const Value& b : list->array) {
              if (b.is_string()) pc.needBuildings.push_back(b.string);
              else r.field_error("buildings", "must be a list of building ids");
            }
          }
        }
      }
    }
    pendingCards.push_back(std::move(pc));
    db.cards.push_back(std::move(c));
  }

  // M2.11 "aim": { "offsetsDeg": [-60, -30, 0, 30, 60], "reaimCostFrac",
  // "reaimBetweenWavesOnly" }.
  void read_aim(const Obj& o, AimRulesDef& d) {
    if (!o.valid()) return;
    if (o.has("reaimCostFrac")) o.num("reaimCostFrac", d.reaimCostFrac, Range{0.0, false, 10.0});
    if (o.has("reaimBetweenWavesOnly")) o.boolean("reaimBetweenWavesOnly", d.reaimBetweenWavesOnly);
    const Value* list = o.array("offsetsDeg");
    if (list == nullptr) return;
    if (list->array.empty()) o.field_error("offsetsDeg", "must not be empty");
    double prev = -1.0e9;
    bool zero = false;
    for (const Value& v : list->array) {
      if (!v.is_number()) {
        o.field_error("offsetsDeg", "each offset must be a number of degrees");
        continue;
      }
      const double deg = v.number;
      if (!o.check_range("offsetsDeg", deg, Range{-kMaxAimOffsetDeg, false, kMaxAimOffsetDeg})) continue;
      if (deg <= prev) o.field_error("offsetsDeg", "offsets must be strictly ascending");
      prev = deg;
      zero = zero || deg == 0.0;
      d.offsets.push_back(deg2rad(deg));
    }
    if (!list->array.empty() && !zero) o.field_error("offsetsDeg", "must include 0 (the straight mount)");
  }

  // M2.11 "focus": { "bonusPerExtra", "cap", "radius", "minAltitude", "lensMerge",
  // "preferZone" }.
  void read_focus(const Obj& o, FocusRulesDef& d) {
    if (!o.valid()) return;
    o.num("bonusPerExtra", d.bonusPerExtra, Range{0.0, false, 5.0});
    o.num("cap", d.cap, Range{0.0, false, 5.0});
    o.num("radius", d.radius, kPositive);
    if (o.has("minAltitude")) o.num("minAltitude", d.minAltitude, kNonNeg);
    if (o.has("lensMerge")) o.boolean("lensMerge", d.lensMerge);
    if (o.has("preferZone")) o.boolean("preferZone", d.preferZone);
  }

  // M2.7 "instability": { "curve": [[drills, level], ...], "threshold",
  // "riseBase", "risePerExcess", "decayPerSec", "overheatSeconds" }.
  void read_instability(const Obj& o, InstabilityDef& d) {
    if (!o.valid()) return;
    o.num("threshold", d.threshold, kPositive);
    o.num("riseBase", d.riseBase, kPositive);
    o.num("risePerExcess", d.risePerExcess, kNonNeg);
    o.num("decayPerSec", d.decayPerSec, kNonNeg);
    o.num("overheatSeconds", d.overheatSeconds, kPositive);
    const Value* c = o.array("curve");
    if (c == nullptr) return;
    if (c->array.empty()) o.field_error("curve", "must not be empty");
    double prevX = -1.0, prevY = 0.0;
    for (const Value& pt : c->array) {
      if (!pt.is_array() || pt.array.size() != 2 || !pt.array[0].is_number() ||
          !pt.array[1].is_number()) {
        o.field_error("curve", "each point must be [drills, level]");
        continue;
      }
      const double x = pt.array[0].number, y = pt.array[1].number;
      if (!o.check_range("curve", x, kNonNeg) || !o.check_range("curve", y, kNonNeg)) continue;
      if (x <= prevX) o.field_error("curve", "points must be in strictly ascending drill order");
      if (y < prevY) o.field_error("curve", "instability must not fall as drills are added");
      prevX = x;
      prevY = y;
      d.curve.push_back({static_cast<float>(x), static_cast<float>(y)});
    }
  }

  // {"kinetic": 0.5, ...} -> out[type]. The floor is checked in resolve().
  void read_type_mults(const Obj& parent, const char* key, float* out) {
    const Obj m = parent.object(key);
    if (!m.valid()) return;
    const Value* raw = parent.get(key, mini_json::Type::Object);
    for (const auto& kv : raw->object) {
      DamageType type = DamageType::Kinetic;
      if (!lookup_named(kDamageTypes, kv.first, type)) {
        m.error("unknown damage type '" + kv.first + "'");
        continue;
      }
      m.num(kv.first.c_str(), out[static_cast<int>(type)], kNonNeg);
    }
  }

  // M2.3: content/damage.json, the soft-counter matrix and trait legend.
  void read_damage(const Obj& o) {
    haveDamage = true;
    DamageRulesDef& d = db.damage;
    if (o.has("shieldMult")) read_type_mults(o, "shieldMult", d.shieldMult);
    const Obj traits = o.object("traits");
    if (!traits.valid()) return;
    const Value* raw = o.get("traits", mini_json::Type::Object);
    for (const auto& kv : raw->object) {
      uint32_t bit = 0;
      if (!lookup_named(kTraits, kv.first, bit)) {
        traits.error("unknown trait '" + kv.first + "'");
        continue;
      }
      const Obj t = traits.object(kv.first.c_str());
      if (!t.valid()) continue;
      TraitDef& def = d.traits[trait_bit_index(bit)];
      t.str("name", def.name);
      t.str("cue", def.cue);
      t.str("effect", def.effect);
      if (t.has("easierWith")) t.str("easierWith", def.easierWith);
      if (t.has("mult")) read_type_mults(t, "mult", def.mult);
      if (t.has("missChance")) t.num("missChance", def.missChance, Range{0.0, false, 0.75});  // M2.6
    }
  }

  void read_planet(const Obj& o, const std::string& stem) {
    PlanetDef p;
    if (!read_id(o, stem, db.planetIds, db.planets.size(), p.id)) return;
    if (o.has("name")) o.str("name", p.name);
    if (p.name.empty()) p.name = p.id;
    o.num("radius", p.radius, kPositive);
    o.integer("slots", p.slots, Range{1.0, false, 4096.0});
    o.num("hp", p.hp, kPositive);
    o.angle("rotMaxSpeed", p.rotMaxSpeed, kPositive);
    o.angle("rotAccel", p.rotAccel, kPositive);
    o.num("rotDamping", p.rotDamping, kNonNeg);
    o.num("startStardust", p.startStardust, kNonNeg);
    o.num("surfaceTimeScale", p.surfaceTimeScale, Range{0.0, true, 1.0});
    o.num("sellRefund", p.sellRefund, kUnit);
    // M2.1 (optional): the elevated ring; its height defaults to 10% of the radius.
    if (o.has("elevatedLayer")) o.boolean("elevatedLayer", p.elevatedLayer);
    p.elevatedHeight = 0.1f * p.radius;
    if (o.has("elevatedHeight")) o.num("elevatedHeight", p.elevatedHeight, kNonNeg);
    // M6.1 (optional): the orbit ring; its altitude defaults to 55% of the radius.
    if (o.has("orbitSlots")) o.integer("orbitSlots", p.orbitSlots, Range{0.0, false, 8.0});
    p.orbitAltitude = 0.55f * p.radius;
    if (o.has("orbitAltitude")) o.num("orbitAltitude", p.orbitAltitude, kPositive);
    if (const Value* lanes = o.array("lanes")) {
      if (lanes->array.empty()) o.field_error("lanes", "must not be empty");
      for (size_t i = 0; i < lanes->array.size(); ++i) {
        const Obj l = o.element("lanes", *lanes, i);
        if (!l.valid()) continue;
        LaneDef lane;
        l.angle("bearingDeg", lane.bearing, kAny);
        if (!l.str("id", lane.id)) continue;
        if (p.lane_index(lane.id) != kNoIndex) {
          l.field_error("id", "duplicate lane id '" + lane.id + "'");
          continue;
        }
        p.lanes.push_back(lane);
      }
    }
    if (o.has("visual")) read_visual(o, p.visual, true);
    db.planets.push_back(std::move(p));
  }

  void read_sun(const Obj& o, const std::string& stem) {
    SunDef s;
    if (!read_id(o, stem, db.sunIds, db.suns.size(), s.id)) return;
    o.named("type", kSunPathTypes, s.type);
    o.angle("startDeg", s.start, kAny);
    o.angle("speedDegPerSec", s.speed, kAny);
    o.num("beamWidth", s.beamWidth, kPositive);
    o.num("baseStrength", s.baseStrength, kNonNeg);
    db.suns.push_back(std::move(s));
  }

  void read_building(const Obj& o, const std::string& stem) {
    BuildingDef b;
    if (!read_id(o, stem, db.buildingIds, db.buildings.size(), b.id)) return;
    const bool kindOk = o.named("kind", kBuildingKinds, b.kind);
    // M1 files give both; optional since M2.1 (1 slot, ground only).
    if (o.has("footprint")) o.integer("footprint", b.footprint, Range{1.0, false, 3.0});
    if (o.has("layer")) o.named("layer", kBuildingLayers, b.layer);
    read_auras(o, b);
    o.num("cost", b.cost, kNonNeg);
    o.boolean("aimMount", b.aimMount);
    if (o.has("aimOffsetDeg"))
      o.angle("aimOffsetDeg", b.aimOffset, Range{-kMaxAimOffsetDeg, false, kMaxAimOffsetDeg});
    read_visual(o, b.visual, true);
    b.name = b.id;  // M2.6: display name (the client capitalises the id when absent)
    if (o.has("name")) o.str("name", b.name);

    if (kindOk && b.kind == BuildingKind::Tower) {
      o.angle("arcDeg", b.arc, Range{0.0, true, 180.0});
      o.num("range", b.range, kPositive);
      const Obj pr = o.object("projectile");
      if (pr.valid()) {
        b.hasProjectile = true;
        pr.named("kind", kProjectileKinds, b.projectile.kind);
        // M2.6: a beam has no flying shot: speed is optional (unused).
        if (b.projectile.kind != ProjectileKind::Beam || pr.has("speed"))
          pr.num("speed", b.projectile.speed, kPositive);
        pr.num("damage", b.projectile.damage, kNonNeg);
        pr.named("type", kDamageTypes, b.projectile.type);
        if (pr.has("splash")) pr.num("splash", b.projectile.splash, kNonNeg);
        // M2.6 (optional)
        if (pr.has("pierce")) pr.integer("pierce", b.projectile.pierce, Range{0.0, false, 32.0});
        if (pr.has("slow")) pr.num("slow", b.projectile.slow, Range{0.0, false, kMaxSlow});
        if (pr.has("slowSeconds")) pr.num("slowSeconds", b.projectile.slowSeconds, kNonNeg);
      }
      // M2.6: a beam deals damage per second and has no fire rate (default 1).
      if (b.hasProjectile && b.projectile.kind == ProjectileKind::Beam && !o.has("fireRate")) {
        b.fireRate = 1.0f;
      } else {
        o.num("fireRate", b.fireRate, kPositive);
      }
      if (o.has("beam")) {  // M2.6 Sun Lens
        const Obj bo = o.object("beam");
        if (bo.valid()) {
          if (bo.has("rampSeconds")) bo.num("rampSeconds", b.beam.rampSeconds, kNonNeg);
          if (bo.has("rampStart")) bo.num("rampStart", b.beam.rampStart, kUnit);
          if (bo.has("channelFloor")) bo.num("channelFloor", b.beam.channelFloor, kUnit);
        }
      }
      if (const Value* t = o.array("targeting")) {
        if (t->array.empty()) o.field_error("targeting", "a tower needs at least one mode");
        for (const Value& m : t->array) {
          TargetingMode mode = TargetingMode::First;
          if (!m.is_string() || !lookup_named(kTargetingModes, m.string, mode)) {
            o.field_error("targeting", "unknown targeting mode '" + m.string +
                                           "' (expected one of: " + names_of(kTargetingModes) + ")");
            continue;
          }
          b.targeting.push_back(mode);
        }
      }
      read_falloff(o, b);
      if (o.has("precision")) o.boolean("precision", b.precision);  // M2.4
      if (o.has("siege")) o.boolean("siege", b.siege);  // M4.4
      if (b.siege && (!b.hasProjectile || b.projectile.kind == ProjectileKind::Beam))
        o.field_error("siege", "a siege tower needs a flying projectile (dot or shell)");
    } else if (kindOk && b.kind == BuildingKind::Panel) {
      o.num("panelRate", b.panelRate, kNonNeg);
    } else if (kindOk && b.kind == BuildingKind::Shield) {  // M2.10
      const Obj sh = o.object("shield");
      if (sh.valid()) {
        sh.angle("widthDeg", b.shield.width, Range{0.0, true, 360.0});
        sh.num("height", b.shield.height, kPositive);
        sh.num("energy", b.shield.energy, kPositive);
        sh.num("rechargeSeconds", b.shield.rechargeSeconds, kPositive);
        if (sh.has("regenPerSec")) sh.num("regenPerSec", b.shield.regenPerSec, kNonNeg);
        if (sh.has("upkeepPerSec")) sh.num("upkeepPerSec", b.shield.upkeepPerSec, kNonNeg);
      }
    } else if (kindOk && b.kind == BuildingKind::Drill) {  // M2.7
      o.num("drillRate", b.drillRate, kNonNeg);
      if (o.has("instability")) o.num("instability", b.instability, kNonNeg);
    } else if (kindOk && b.kind == BuildingKind::Cooler) {  // M2.7
      o.num("cooling", b.cooling, kNonNeg);
      if (o.has("litCoolingMult")) o.num("litCoolingMult", b.litCoolingMult, kNonNeg);
    }
    if (o.has("active")) read_active(o, b);  // M2.6
    if (kindOk && o.has("paths")) read_paths(o, b);  // M2.2
    buildingWhere.push_back(o.where());
    db.buildings.push_back(std::move(b));
  }

  // M2.6 "active": { "id", "name", "cooldown", "seconds", "damageMult" } or null.
  void read_active(const Obj& o, BuildingDef& b) {
    const Obj a = o.object("active");
    if (!a.valid()) return;
    b.hasActive = true;
    a.str("id", b.active.id);
    b.active.name = b.active.id;
    if (a.has("name")) a.str("name", b.active.name);
    a.num("cooldown", b.active.cooldown, kPositive);
    a.num("seconds", b.active.seconds, kPositive);
    if (a.has("damageMult")) a.num("damageMult", b.active.damageMult, Range{1.0, false, 20.0});
    // M5.3 tower actives: "kind": "boost" | "pulse", "mods" while active,
    // "pulse": { "damage", "slow" } fired once on the enemies in range.
    if (a.has("kind")) a.named("kind", kActiveKinds, b.active.kind);
    const bool tower = b.kind == BuildingKind::Tower && b.hasProjectile;
    if (a.has("mods")) {
      if (const Value* mods = a.array("mods")) {
        for (size_t m = 0; m < mods->array.size(); ++m) {
          const Obj mo = a.element("mods", *mods, m);
          if (!mo.valid()) continue;
          StatModifier mod;
          if (!mo.named("stat", kUpgradeStats, mod.stat) || !mo.named("op", kModOps, mod.op)) continue;
          // Combat stats only: range and arc feed the focus solver, which
          // runs on layout changes, not every tick.
          const UpgradeStat st = mod.stat;
          if (!tower || !(st == UpgradeStat::Damage || st == UpgradeStat::FireRate ||
                          st == UpgradeStat::Splash || st == UpgradeStat::Slow ||
                          st == UpgradeStat::Pierce)) {
            mo.field_error("stat", "an active may only modify a tower's damage, fireRate, splash, slow or pierce");
            continue;
          }
          double value = 0.0;
          if (!mo.num("value", value, mod.op == ModOp::Mul ? kPositive : kAny)) continue;
          mod.value = static_cast<float>(value);
          b.active.mods.push_back(mod);
        }
      }
    }
    if (b.active.kind == ActiveKind::Pulse) {
      if (!tower) a.field_error("kind", "a pulse active needs a tower with a projectile");
      const Obj po = a.object("pulse");
      if (po.valid()) {
        if (po.has("damage")) po.num("damage", b.active.pulseDamage, kNonNeg);
        if (po.has("slow")) po.num("slow", b.active.pulseSlow, kUnit);
        if (!(b.active.pulseDamage > 0.0f) && !(b.active.pulseSlow > 0.0f))
          po.field_error("damage", "a pulse needs damage or slow");
      }
    } else if (a.has("pulse")) {
      a.field_error("pulse", "only a 'pulse' active takes a pulse block");
    }
  }

  // "auras": [{ "stat", "amount", "radius", "affects": [kinds] }] (M2.1,
  // optional). No "affects" = every kind of building.
  void read_auras(const Obj& o, BuildingDef& b) {
    if (!o.has("auras")) return;
    const Value* list = o.array("auras");
    if (list == nullptr) return;
    for (size_t i = 0; i < list->array.size(); ++i) {
      const Obj a = o.element("auras", *list, i);
      if (!a.valid()) continue;
      AuraDef aura;
      a.named("stat", kAuraStats, aura.stat);
      a.num("amount", aura.amount, Range{-0.9, false, 10.0});
      a.integer("radius", aura.radius, Range{0.0, false, 4096.0});
      if (a.has("affects")) {
        aura.kinds = 0;
        if (const Value* kinds = a.array("affects")) {
          if (kinds->array.empty()) a.field_error("affects", "must not be empty");
          for (const Value& k : kinds->array) {
            BuildingKind kind = BuildingKind::Tower;
            if (!k.is_string() || !lookup_named(kBuildingKinds, k.string, kind)) {
              a.field_error("affects", "unknown building kind '" + k.string +
                                           "' (expected one of: " + names_of(kBuildingKinds) + ")");
              continue;
            }
            aura.kinds |= 1u << static_cast<uint32_t>(kind);
          }
        }
      }
      b.auras.push_back(aura);
    }
  }

  // M2.2 "paths": [{ "id", "name", "tiers": [{ "name", "cost", "mods":
  // [{ "stat", "op": "add" | "mul", "value" }] }] }]. Optional; at most
  // kUpgradePaths paths of 1..kMaxUpgradeTiers tiers. "arc" + "add" is in degrees.
  void read_paths(const Obj& o, BuildingDef& b) {
    const Value* paths = o.array("paths");
    if (paths == nullptr) return;
    if (paths->array.size() > static_cast<size_t>(kUpgradePaths)) {
      o.field_error("paths", "at most " + std::to_string(kUpgradePaths) + " upgrade paths, got " +
                                 std::to_string(paths->array.size()));
      return;
    }
    for (size_t i = 0; i < paths->array.size(); ++i) {
      const Obj po = o.element("paths", *paths, i);
      if (!po.valid()) continue;
      UpgradePathDef path;
      po.str("id", path.id);
      path.name = path.id;
      if (po.has("name")) po.str("name", path.name);
      for (const UpgradePathDef& other : b.paths)
        if (!path.id.empty() && other.id == path.id)
          po.field_error("id", "duplicate path id '" + path.id + "'");
      if (const Value* tiers = po.array("tiers")) {
        if (tiers->array.empty() || tiers->array.size() > static_cast<size_t>(kMaxUpgradeTiers))
          po.field_error("tiers", "a path has 1 to " + std::to_string(kMaxUpgradeTiers) +
                                      " tiers, got " + std::to_string(tiers->array.size()));
        for (size_t t = 0; t < tiers->array.size() && t < static_cast<size_t>(kMaxUpgradeTiers); ++t) {
          const Obj to = po.element("tiers", *tiers, t);
          UpgradeTierDef tier;
          if (to.valid()) {
            tier.name = "Tier " + std::to_string(t + 1);
            if (to.has("name")) to.str("name", tier.name);
            to.num("cost", tier.cost, kNonNeg);
            if (const Value* mods = to.array("mods")) {
              if (mods->array.empty()) to.field_error("mods", "a tier needs at least one modifier");
              for (size_t m = 0; m < mods->array.size(); ++m) {
                const Obj mo = to.element("mods", *mods, m);
                if (mo.valid()) read_modifier(mo, b, tier);
              }
            }
          }
          path.tiers.push_back(std::move(tier));  // kept even when invalid, so tier numbers stay aligned
        }
      }
      b.paths.push_back(std::move(path));
    }
  }

  void read_modifier(const Obj& mo, const BuildingDef& b, UpgradeTierDef& tier) {
    StatModifier mod;
    const bool statOk = mo.named("stat", kUpgradeStats, mod.stat);
    const bool opOk = mo.named("op", kModOps, mod.op);
    double value = 0.0;
    if (!statOk || !opOk) return;
    const bool forAura = mod.stat == UpgradeStat::AuraAmount || mod.stat == UpgradeStat::AuraRadius;
    const bool forActive =
        mod.stat == UpgradeStat::ActiveCooldown || mod.stat == UpgradeStat::ActivePower;
    // M2.6: aura stats need auras (any kind); active stats need an active.
    if (forAura) {
      if (b.auras.empty()) {
        mo.field_error("stat", "'auraAmount' and 'auraRadius' need the building to have auras");
        return;
      }
    } else if (forActive) {
      if (!b.hasActive) {
        mo.field_error("stat", "'activeCooldown' and 'activePower' need an 'active'");
        return;
      }
    } else if (b.kind == BuildingKind::Support) {
      mo.field_error("stat", "support buildings only take aura stats");
      return;
    } else if (!statFitsKind(mod.stat, b.kind)) {
      // M2.2 wording kept for towers and panels; M2.7 adds drills and coolers.
      std::string msg;
      if (b.kind == BuildingKind::Panel) {
        msg = "only 'income' applies to panels";
      } else if (b.kind == BuildingKind::Drill) {
        msg = "only 'income' and 'instability' apply to drills";
      } else if (b.kind == BuildingKind::Cooler) {
        msg = "only 'cooling' applies to coolers";
      } else if (mod.stat == UpgradeStat::Income) {
        msg = "'income' only applies to panels";
      } else if (mod.stat == UpgradeStat::Cooling) {
        msg = "'cooling' only applies to coolers";
      } else {
        msg = "'instability' only applies to drills";
      }
      mo.field_error("stat", msg);
      return;
    }
    // A multiplier of 0 or less would switch the stat off: not an upgrade.
    if (!mo.num("value", value, mod.op == ModOp::Mul ? kPositive : kAny)) return;
    mod.value = mod.stat == UpgradeStat::Arc && mod.op == ModOp::Add ? deg2rad(value)
                                                                      : static_cast<float>(value);
    tier.mods.push_back(mod);
  }

  // "falloff": [[t, mult], ...] with t in 0..1 ascending. Optional: flat 1.
  // The multiplier floor is checked in resolve(), once rules are known.
  void read_falloff(const Obj& o, BuildingDef& b) {
    if (!o.has("falloff")) {
      b.falloff = {{0.0f, 1.0f}, {1.0f, 1.0f}};
      return;
    }
    const Value* f = o.array("falloff");
    if (f == nullptr) return;
    if (f->array.empty()) o.field_error("falloff", "must not be empty");
    double prevT = 0.0;
    for (const Value& pt : f->array) {
      if (!pt.is_array() || pt.array.size() != 2 || !pt.array[0].is_number() ||
          !pt.array[1].is_number()) {
        o.field_error("falloff", "each point must be [t, multiplier]");
        continue;
      }
      const double t = pt.array[0].number, m = pt.array[1].number;
      if (!o.check_range("falloff", t, kUnit) || !o.check_range("falloff", m, kNonNeg)) continue;
      if (t < prevT) o.field_error("falloff", "points must be in ascending t order");
      prevT = t;
      b.falloff.push_back({static_cast<float>(t), static_cast<float>(m)});
    }
  }

  void read_enemy(const Obj& o, const std::string& stem) {
    EnemyDef e;
    if (!read_id(o, stem, db.enemyIds, db.enemies.size(), e.id)) return;
    if (o.has("behavior")) o.named("behavior", kEnemyBehaviors, e.behavior);
    o.named("shape", kShapes, e.shape);
    e.visual.shape = e.shape;
    read_visual(o, e.visual, false);
    o.integer("layers", e.layers, Range{1.0, false, 64.0});
    if (o.has("hpPerLayer")) o.num("hpPerLayer", e.hpPerLayer, kPositive);
    e.hp = e.hpPerLayer * static_cast<float>(e.layers);
    if (o.has("hp")) {
      o.num("hp", e.hp, kPositive);
      if (e.layers != 1) o.field_error("hp", "only allowed on single-layer enemies");
      e.hpPerLayer = e.hp;
    }
    o.num("speed", e.speed, kPositive);
    o.num("size", e.size, kPositive);
    if (o.has("landDamage")) {
      e.flatLandDamage = true;
      o.num("landDamage", e.landDamage, kNonNeg);
      if (o.has("landDamagePerLayer"))
        o.error("give either 'landDamage' or 'landDamagePerLayer', not both");
    } else if (o.has("landDamagePerLayer")) {
      o.num("landDamagePerLayer", e.landDamagePerLayer, kNonNeg);
    } else {
      o.error("missing field 'landDamagePerLayer' (or 'landDamage')");
    }
    o.num("bounty", e.bounty, kNonNeg);
    e.xp = e.bounty;  // M5.6: XP defaults to the bounty
    if (o.has("xp")) o.num("xp", e.xp, kNonNeg);
    o.boolean("shadowCaster", e.shadowCaster);
    if (o.has("hpBar")) o.boolean("hpBar", e.hpBar);
    if (const Value* t = o.array("traits")) {
      for (const Value& tr : t->array) {
        uint32_t bit = 0;
        if (!tr.is_string() || !lookup_named(kTraits, tr.string, bit)) {
          o.field_error("traits", "unknown trait '" + tr.string + "'");
          continue;
        }
        e.traits |= bit;
      }
    }
    if (o.has("damageMult")) read_type_mults(o, "damageMult", e.damageMult);
    if (e.layers > 1) e.traits |= kTraitLayered;
    if (o.has("shield")) o.num("shield", e.shield, kPositive);
    if ((e.traits & kTraitShielded) && !(e.shield > 0.0f))
      o.field_error("traits", "'shielded' needs a 'shield' amount > 0");
    if (e.shield > 0.0f) e.traits |= kTraitShielded;
    if (o.has("hpBarSegments")) o.integer("hpBarSegments", e.hpBarSegments, Range{1.0, false, 64.0});
    PendingEnemy pe;
    pe.where = o.where();
    // M2.4: "weakPoint": {"mult": 3.5, "bodyMult": 0.25, "windowDeg": 8 (optional)}.
    if (o.has("weakPoint")) {
      const Obj w = o.object("weakPoint");
      if (w.valid()) {
        e.hasWeakPoint = true;
        w.num("mult", e.weakPoint.mult, Range{1.0, false, 10.0});
        w.num("bodyMult", e.weakPoint.bodyMult, Range{0.0, false, 1.0});
        if (w.has("windowDeg")) {
          pe.weakWindowSet = w.angle("windowDeg", e.weakPoint.window, Range{0.0, true, 45.0});
        }
      }
    }
    if (o.has("spawnJitterDeg")) {
      if (e.behavior != EnemyBehavior::Lane)
        o.field_error("spawnJitterDeg", "only for lane enemies (an Eclipser sets it in 'hover')");
      else
        o.angle("spawnJitterDeg", e.laneJitter, Range{0.0, false, 180.0});
    }
    if ((e.traits & kTraitBulwark) && !e.hasWeakPoint)
      o.field_error("traits", "'bulwark' needs a 'weakPoint' object");
    if (e.hasWeakPoint) e.traits |= kTraitBulwark;
    if (e.behavior == EnemyBehavior::Bomber) {  // M2.10
      const Obj bo = o.object("bomber");
      if (bo.valid()) {
        e.hasBomber = true;
        bo.num("orbitRadius", e.bomber.orbitRadius, kPositive);
        bo.angle("orbitDegPerSec", e.bomber.orbitSpeed, kAny);
        bo.num("dropSeconds", e.bomber.dropSeconds, kPositive);
        bo.integer("bombs", e.bomber.bombs, Range{0.0, false, 63.0});
        bo.str("bomb", pe.bomb);
      }
    }
    if (e.behavior == EnemyBehavior::Eclipser) {
      const Obj h = o.object("hover");
      if (h.valid()) {
        e.hasHover = true;
        h.num("hoverRadius", e.hover.hoverRadius, kPositive);
        h.num("hoverSeconds", e.hover.hoverSeconds, kNonNeg);
        h.num("descendSpeed", e.hover.descendSpeed, kPositive);
        h.num("spawnRadius", e.hover.spawnRadius, kPositive);
        h.angle("spawnJitterDeg", e.hover.spawnJitter, Range{0.0, false, 180.0});
        if (e.hover.spawnRadius < e.hover.hoverRadius)
          h.field_error("spawnRadius", "must be >= hoverRadius");
      }
    }
    // --- M2.5: Regrow and Splitter (optional blocks; the trait bit follows the block) ---
    if (o.has("regrow")) {
      const Obj ro = o.object("regrow");
      if (ro.valid()) ro.num("seconds", e.regrowSeconds, kPositive);
    }
    if (e.regrowSeconds > 0.0f) e.traits |= kTraitRegrow;
    else if (e.traits & kTraitRegrow) o.field_error("traits", "'regrow' needs a 'regrow' block with 'seconds' > 0");
    if (o.has("split")) {
      const Obj so = o.object("split");
      if (so.valid()) {
        so.str("into", pe.splitInto);
        so.integer("count", e.splitCount, Range{1.0, false, 8.0});
        if (so.has("spread")) so.num("spread", e.splitSpread, kNonNeg);
      }
    }
    if (e.splitCount > 0) e.traits |= kTraitSplitter;
    else if (e.traits & kTraitSplitter) o.field_error("traits", "'splitter' needs a 'split' block");
    // --- M4.5: Carrier launches and the boss section ---
    if (o.has("launches")) {
      const Obj lo = o.object("launches");
      if (lo.valid()) {
        lo.str("enemy", pe.launchInto);
        lo.integer("count", e.launchCount, Range{1.0, false, 16.0});
        lo.num("every", e.launchEvery, kPositive);
        lo.integer("total", e.launchTotal, Range{1.0, false, 63.0});
        if (e.launchCount > e.launchTotal) lo.field_error("count", "must not exceed 'total'");
      }
      if (e.behavior != EnemyBehavior::Lane) o.field_error("launches", "only for lane enemies");
    }
    if (e.launchTotal > 0) e.traits |= kTraitCarrier;
    else if (e.traits & kTraitCarrier) o.field_error("traits", "'carrier' needs a 'launches' block");
    if (o.has("name")) o.str("name", e.name);
    if (o.has("boss")) {
      const Obj bo = o.object("boss");
      if (bo.valid()) {
        e.boss = true;
        if (bo.has("name")) bo.str("name", e.name);
      }
      if (e.shape != Shape::Star) o.field_error("shape", "a boss is a star (PLAN 5.5: shape = movement class)");
      e.hpBar = true;  // bosses always show their HP bar
    } else if (e.shape == Shape::Star) {
      o.field_error("shape", "'star' is the boss shape (add a 'boss' block)");
    }
    pe.where = o.where();
    if (o.has("popsInto")) o.str("popsInto", pe.popsInto);
    pendingEnemies.push_back(std::move(pe));
    db.enemies.push_back(std::move(e));
  }

  // M6.1: content/satellites/<id>.json. { "id", "name", "description",
  // "kind": "laser" | "field" | "sail", "cost", "range" (laser reach, field
  // radius), "damage", "fireRate", "damageType" (laser), "slow" (field),
  // "income" (sail), "darkMult" (strength out of the light, default 0.5),
  // "visual": { "shape", "color" } }.
  void read_satellite(const Obj& o, const std::string& stem) {
    SatelliteDef s;
    if (!read_id(o, stem, db.satelliteIds, db.satellites.size(), s.id)) return;
    s.name = s.id;
    if (o.has("name")) o.str("name", s.name);
    if (o.has("description")) o.str("description", s.description);
    const bool kindOk = o.named("kind", kSatelliteKinds, s.kind);
    o.num("cost", s.cost, kNonNeg);
    if (o.has("darkMult")) o.num("darkMult", s.darkMult, kUnit);
    if (kindOk && s.kind != SatelliteKind::Sail) o.num("range", s.range, kPositive);
    if (kindOk && s.kind == SatelliteKind::Laser) {
      o.num("damage", s.damage, kPositive);
      o.num("fireRate", s.fireRate, kPositive);
      if (o.has("damageType")) o.named("damageType", kDamageTypes, s.damageType);
    }
    if (kindOk && s.kind == SatelliteKind::Field) o.num("slow", s.slow, Range{0.0, true, 0.9});
    if (kindOk && s.kind == SatelliteKind::Sail) o.num("income", s.income, kPositive);
    read_visual(o, s.visual, true);
    db.satellites.push_back(std::move(s));
  }

  // M2.10: content/falling/<id>.json.
  void read_falling(const Obj& o, const std::string& stem) {
    FallingDef f;
    if (!read_id(o, stem, db.fallingIds, db.falling.size(), f.id)) return;
    o.num("damage", f.damage, kNonNeg);
    o.num("speed", f.speed, kPositive);
    o.num("size", f.size, kPositive);
    if (o.has("spawnRadius")) o.num("spawnRadius", f.spawnRadius, kPositive);
    read_visual(o, f.visual, true);
    db.falling.push_back(std::move(f));
  }

  // M5.1: content/weapons/<id>.json. { "id", "name", "description", "aim":
  // "mount" | "free", "damageType", "stats": { "damage", "cooldown", "charges",
  // "range", "splash" }, "branches": [3 x { "id", "name", "nodes": [4 x { "id",
  // "name", "cost" (skill points, default 1), "mods": [{ "stat", "op", "value" }] }] }],
  // "visual": { "color" } }.
  // M5.9 [[altitude, value], ...]: x strictly ascending and >= 0, y > 0.
  void read_altitude_curve(const Obj& o, const char* key, float yScale, std::vector<CurvePoint>& out) {
    const Value* c = o.array(key);
    if (c == nullptr) return;
    if (c->array.empty()) o.field_error(key, "must not be empty");
    double prevX = -1.0;
    for (const Value& pt : c->array) {
      if (!pt.is_array() || pt.array.size() != 2 || !pt.array[0].is_number() || !pt.array[1].is_number()) {
        o.field_error(key, "each point must be [altitude, value]");
        continue;
      }
      const double x = pt.array[0].number, y = pt.array[1].number;
      if (!o.check_range(key, x, kNonNeg) || !o.check_range(key, y, kPositive)) continue;
      if (x <= prevX) o.field_error(key, "points must be in strictly ascending altitude order");
      prevX = x;
      out.push_back({static_cast<float>(x), static_cast<float>(y * yScale)});
    }
  }

  // M5.9 "orbit": {"minAltitude", "startAltitude", "sweepDeg": curve (deg/s),
  // "reach": curve (x range), "damage": curve (x damage)}; needs stats.altitude
  // > minAltitude and stats.arc.
  void read_weapon_orbit(const Obj& o, WeaponDef& w) {
    const Obj ob = o.object("orbit");
    if (!ob.valid()) return;
    w.orbit = true;
    ob.num("minAltitude", w.minAltitude, kNonNeg);
    ob.num("startAltitude", w.startAltitude, kNonNeg);
    read_altitude_curve(ob, "sweepDeg", static_cast<float>(kPi / 180.0), w.sweepCurve);
    read_altitude_curve(ob, "reach", 1.0f, w.reachCurve);
    read_altitude_curve(ob, "damage", 1.0f, w.damageCurve);
    const float top = w.base[WeaponStat::Altitude];
    if (!(top > w.minAltitude)) o.error("an orbit weapon needs stats.altitude above orbit.minAltitude");
    if (w.startAltitude < w.minAltitude || w.startAltitude > top)
      ob.field_error("startAltitude", "must lie in [minAltitude, stats.altitude]");
    if (!(w.base[WeaponStat::Arc] > 0.0f)) o.error("an orbit weapon needs stats.arc");
  }

  void read_weapon(const Obj& o, const std::string& stem) {
    WeaponDef w;
    if (!read_id(o, stem, db.weaponIds, db.weapons.size(), w.id)) return;
    w.name = w.id;
    if (o.has("name")) o.str("name", w.name);
    if (o.has("description")) o.str("description", w.description);
    o.named("aim", kWeaponAims, w.aim);
    o.named("damageType", kDamageTypes, w.damageType);
    const Obj st = o.object("stats");
    if (st.valid()) {
      st.num("damage", w.base[WeaponStat::Damage], kPositive);
      st.num("cooldown", w.base[WeaponStat::Cooldown], kPositive);
      int charges = 1;
      if (st.integer("charges", charges, Range{1.0, false, 20.0})) w.base[WeaponStat::Charges] = static_cast<float>(charges);
      st.num("range", w.base[WeaponStat::Range], kPositive);
      if (st.has("splash")) st.num("splash", w.base[WeaponStat::Splash], kNonNeg);
      // M5.2 projectile weapons: speed > 0 launches projectiles.
      int whole = 0;
      if (st.has("pierce") && st.integer("pierce", whole, Range{0.0, false, 50.0}))
        w.base[WeaponStat::Pierce] = static_cast<float>(whole);
      w.base[WeaponStat::Shots] = 1.0f;
      if (st.has("shots") && st.integer("shots", whole, Range{1.0, false, 9.0}))
        w.base[WeaponStat::Shots] = static_cast<float>(whole);
      if (st.has("speed")) st.num("speed", w.base[WeaponStat::Speed], kPositive);
      // M5.8 marking weapons: missiles per mark and the launch delay.
      int salvo = 1;
      if (st.has("salvo") && st.integer("salvo", salvo, Range{1.0, false, 8.0}))
        w.base[WeaponStat::Salvo] = static_cast<float>(salvo);
      else
        w.base[WeaponStat::Salvo] = 1.0f;
      if (st.has("delay")) st.num("delay", w.base[WeaponStat::Delay], Range{0.0, false, 30.0});
      // M5.9 orbit weapons: highest altitude, firing arc (deg), sweep multiplier.
      if (st.has("altitude")) st.num("altitude", w.base[WeaponStat::Altitude], kPositive);
      if (st.has("arc")) st.num("arc", w.base[WeaponStat::Arc], Range{1.0, false, 360.0});
      w.base[WeaponStat::Sweep] = 1.0f;
      if (st.has("sweep")) st.num("sweep", w.base[WeaponStat::Sweep], kPositive);
    }
    if (o.has("orbit")) read_weapon_orbit(o, w);  // M5.9
    if (o.has("marks")) {  // M5.8 { "missileSpeed", "turnRateDeg", "spreadDeg" }
      const Obj mk = o.object("marks");
      if (mk.valid()) {
        w.marks = true;
        mk.num("missileSpeed", w.missileSpeed, kPositive);
        if (mk.has("turnRateDeg")) mk.angle("turnRateDeg", w.missileTurn, Range{1.0, false, 3600.0});
        if (mk.has("spreadDeg")) mk.angle("spreadDeg", w.salvoSpread, Range{0.0, false, 45.0});
      }
    }
    if (o.has("power")) {  // M5.2 { "minRange", "minSpeed" } fractions at power 0
      const Obj po = o.object("power");
      if (po.valid()) {
        w.hasPower = true;
        po.num("minRange", w.minRange, Range{0.05, false, 1.0});
        po.num("minSpeed", w.minSpeed, Range{0.05, false, 1.0});
      }
    }
    if (o.has("spreadDeg")) o.angle("spreadDeg", w.spread, Range{0.0, false, 30.0});  // M5.2
    if (const Value* branches = o.array("branches")) {
      if (branches->array.size() != static_cast<size_t>(kWeaponBranches))
        o.field_error("branches", "a weapon has exactly " + std::to_string(kWeaponBranches) + " branches, got " +
                                      std::to_string(branches->array.size()));
      for (size_t i = 0; i < branches->array.size(); ++i) {
        const Obj bo = o.element("branches", *branches, i);
        if (!bo.valid()) continue;
        WeaponBranchDef branch;
        bo.str("id", branch.id);
        branch.name = branch.id;
        if (bo.has("name")) bo.str("name", branch.name);
        if (const Value* nodes = bo.array("nodes")) {
          if (nodes->array.size() != static_cast<size_t>(kWeaponNodes))
            bo.field_error("nodes", "a branch has exactly " + std::to_string(kWeaponNodes) + " nodes, got " +
                                        std::to_string(nodes->array.size()));
          for (size_t k = 0; k < nodes->array.size(); ++k) {
            const Obj no = bo.element("nodes", *nodes, k);
            if (!no.valid()) continue;
            WeaponNodeDef node;
            no.str("id", node.id);
            node.name = node.id;
            if (no.has("name")) no.str("name", node.name);
            if (no.has("cost")) no.integer("cost", node.cost, Range{1.0, false, 10.0});
            if (const Value* mods = no.array("mods")) {
              if (mods->array.empty()) no.field_error("mods", "a node needs at least one modifier");
              for (size_t m = 0; m < mods->array.size(); ++m) {
                const Obj mo = no.element("mods", *mods, m);
                if (!mo.valid()) continue;
                WeaponModifier mod;
                if (!mo.named("stat", kWeaponStats, mod.stat) || !mo.named("op", kModOps, mod.op)) continue;
                double value = 0.0;
                if (!mo.num("value", value, mod.op == ModOp::Mul ? kPositive : kAny)) continue;
                const bool whole = mod.stat == WeaponStat::Charges || mod.stat == WeaponStat::Pierce ||
                                   mod.stat == WeaponStat::Shots || mod.stat == WeaponStat::Salvo;  // M5.2, M5.8
                if (whole && (mod.op != ModOp::Add || value != std::floor(value))) {
                  mo.field_error("value", std::string("'") + weapon_stat_name(mod.stat) +
                                              "' takes whole-number 'add' modifiers only");
                  continue;
                }
                mod.value = static_cast<float>(value);
                node.mods.push_back(mod);
              }
            }
            branch.nodes.push_back(std::move(node));
          }
        }
        w.branches.push_back(std::move(branch));
      }
    }
    if (o.has("visual")) {
      const Obj v = o.object("visual");
      if (v.valid() && v.has("color")) v.str("color", w.visual.color);
    }
    db.weapons.push_back(std::move(w));
  }

  // M5.4: content/abilities/<id>.json. { "id", "name", "description",
  // "cooldown" (s), "duration" (s, 0 = instant), "lightCharged" (default
  // true), "effects": [{ "kind": "ring" | "slow" | "push" | "stripShields",
  // "reach", "damage" + "damageType" (ring), "amount" (slow: fraction,
  // push: distance), "falling" (slow) }], "visual": { "color" } }.
  // M5.5 kinds: "spin" ("amount" top speed x, "accel" acceleration x,
  // default = amount), "meteor" ("count", "damage" + "damageType", "radius",
  // "spread", "reach" = farthest target altitude; makes the ability targeted)
  // and "lightArc" ("amount" rad of extra lit arc per side).
  void read_ability(const Obj& o, const std::string& stem) {
    AbilityDef a;
    if (!read_id(o, stem, db.abilityIds, db.abilities.size(), a.id)) return;
    a.name = a.id;
    if (o.has("name")) o.str("name", a.name);
    if (o.has("description")) o.str("description", a.description);
    o.num("cooldown", a.cooldown, Range{0.5, false, 600.0});
    if (o.has("duration")) o.num("duration", a.duration, Range{0.0, false, 120.0});
    if (o.has("lightCharged")) o.boolean("lightCharged", a.lightCharged);
    if (const Value* list = o.array("effects")) {
      if (list->array.empty()) o.field_error("effects", "must not be empty");
      for (size_t i = 0; i < list->array.size(); ++i) {
        const Obj e = o.element("effects", *list, i);
        if (!e.valid()) continue;
        AbilityEffectDef fx;
        if (!e.named("kind", kAbilityEffectKinds, fx.kind)) continue;
        if (e.has("reach")) e.num("reach", fx.reach, kNonNeg);
        switch (fx.kind) {
          case AbilityEffectKind::Ring:
            e.num("damage", fx.damage, kPositive);
            if (e.has("damageType")) e.named("damageType", kDamageTypes, fx.damageType);
            if (!(fx.reach > 0.0f)) e.field_error("reach", "a ring needs a reach > 0");
            if (!(a.duration > 0.0f)) e.error("a ring sweeps over the ability's duration: set 'duration' > 0");
            break;
          case AbilityEffectKind::Slow:
            e.num("amount", fx.amount, Range{0.0, true, kMaxSlow});
            if (e.has("falling")) e.boolean("falling", fx.falling);
            if (!(a.duration > 0.0f)) e.error("a slow lasts the ability's duration: set 'duration' > 0");
            break;
          case AbilityEffectKind::Push:
            e.num("amount", fx.amount, Range{0.0, true, 1000.0});
            break;
          case AbilityEffectKind::Spin:  // M5.5
            e.num("amount", fx.amount, Range{1.0, false, 10.0});
            fx.accel = fx.amount;
            if (e.has("accel")) e.num("accel", fx.accel, Range{1.0, false, 10.0});
            if (!(a.duration > 0.0f)) e.error("a spin boost lasts the ability's duration: set 'duration' > 0");
            break;
          case AbilityEffectKind::Meteor:  // M5.5
            e.integer("count", fx.count, Range{1.0, false, static_cast<double>(kMaxAbilityMeteors)});
            e.num("damage", fx.damage, kPositive);
            if (e.has("damageType")) e.named("damageType", kDamageTypes, fx.damageType);
            e.num("radius", fx.radius, Range{0.0, true, 500.0});
            if (e.has("spread")) e.num("spread", fx.spread, Range{0.0, false, 500.0});
            if (!(a.duration > 0.0f)) e.error("meteors strike over the ability's duration: set 'duration' > 0");
            a.targeted = true;
            break;
          case AbilityEffectKind::LightArc:  // M5.5
            e.num("amount", fx.amount, Range{0.0, true, 1.5});
            if (!(a.duration > 0.0f)) e.error("a light arc lasts the ability's duration: set 'duration' > 0");
            break;
          case AbilityEffectKind::StripShields:
          case AbilityEffectKind::Count:
            break;
        }
        a.effects.push_back(fx);
      }
    }
    if (a.duration > a.cooldown) o.field_error("duration", "must not exceed 'cooldown' (it starts at the activation)");
    if (o.has("visual")) {
      const Obj v = o.object("visual");
      if (v.valid() && v.has("color")) v.str("color", a.visual.color);
    }
    db.abilities.push_back(std::move(a));
  }

  // M4.2: content/enemy_planets/<id>.json.
  void read_enemy_planet(const Obj& o, const std::string& stem) {
    EnemyPlanetDef p;
    if (!read_id(o, stem, db.enemyPlanetIds, db.enemyPlanets.size(), p.id)) return;
    if (o.has("name")) o.str("name", p.name);
    if (p.name.empty()) p.name = p.id;
    o.num("hp", p.hp, kPositive);
    if (o.has("shield")) o.num("shield", p.shield, kNonNeg);
    o.num("dim", p.dim, Range{0.0, true, 1.0});
    o.num("radius", p.radius, kPositive);
    if (o.has("reward")) o.num("reward", p.reward, kNonNeg);  // M4.4
    std::vector<std::string> favors;
    if (o.has("favors")) {
      if (const Value* list = o.array("favors")) {
        for (const Value& f : list->array) {
          if (f.is_string()) favors.push_back(f.string);
          else o.field_error("favors", "must be a list of enemy ids");
        }
      }
    }
    // M4.3: optional weighted spawn table, [ { "enemy", "weight" } ]; with it
    // the favoured enemies follow from the weights (rules.favorShare).
    std::vector<std::pair<std::string, float>> table;
    if (o.has("spawnTable")) {
      if (!favors.empty()) o.field_error("favors", "comes from 'spawnTable' (drop one of them)");
      if (const Value* list = o.array("spawnTable")) {
        if (list->array.empty()) o.field_error("spawnTable", "must not be empty");
        if (list->array.size() > kMaxSpawnTable)
          o.field_error("spawnTable", "at most " + std::to_string(kMaxSpawnTable) + " entries");
        for (size_t i = 0; i < list->array.size(); ++i) {
          const Obj e = o.element("spawnTable", *list, i);
          if (!e.valid()) continue;
          std::pair<std::string, float> row;
          e.str("enemy", row.first);
          e.num("weight", row.second, kPositive);
          table.push_back(std::move(row));
        }
      }
    }
    // --- M4.5 gimmicks (all optional) ---
    std::string boss;
    if (o.has("boss")) o.str("boss", boss);
    if (o.has("spawnCurve")) {
      if (const Value* c = o.array("spawnCurve")) {
        if (c->array.empty()) o.field_error("spawnCurve", "must not be empty");
        double prevX = -1.0;
        for (const Value& pt : c->array) {
          if (!pt.is_array() || pt.array.size() != 2 || !pt.array[0].is_number() || !pt.array[1].is_number()) {
            o.field_error("spawnCurve", "each point must be [hpFraction, countMult]");
            continue;
          }
          const double x = pt.array[0].number, y = pt.array[1].number;
          if (!o.check_range("spawnCurve", x, kUnit) || !o.check_range("spawnCurve", y, Range{0.0, true, 10.0})) continue;
          if (x <= prevX) o.field_error("spawnCurve", "points must be in strictly ascending hpFraction order");
          prevX = x;
          p.spawnCurve.push_back({static_cast<float>(x), static_cast<float>(y)});
        }
      }
    }
    if (o.has("shell")) {
      const Obj so = o.object("shell");
      if (so.valid()) {
        so.num("aboveHp", p.shellAbove, kUnit);
        so.num("damageMult", p.shellMult, Range{0.0, true, 1.0});
      }
    }
    if (o.has("veiled")) o.boolean("veiled", p.veiled);
    if (o.has("regrow")) {
      const Obj ro = o.object("regrow");
      if (ro.valid()) {
        ro.num("hpPerSecond", p.regrowPerSec, kPositive);
        ro.num("pauseSeconds", p.regrowPause, kNonNeg);
      }
    }
    // --- M4.6 gimmicks (all optional) ---
    std::vector<std::pair<std::string, int>> big;
    if (o.has("bigLaunch")) {  // Shipyard
      const Obj bo = o.object("bigLaunch");
      if (bo.valid()) {
        bo.integer("every", p.bigLaunchEvery, Range{1.0, false, 100.0});
        if (const Value* list = bo.array("spawns")) {
          if (list->array.empty()) bo.field_error("spawns", "must not be empty");
          if (list->array.size() > kMaxBigLaunch)
            bo.field_error("spawns", "at most " + std::to_string(kMaxBigLaunch) + " entries");
          for (size_t i = 0; i < list->array.size(); ++i) {
            const Obj e = bo.element("spawns", *list, i);
            if (!e.valid()) continue;
            std::pair<std::string, int> row;
            e.str("enemy", row.first);
            e.integer("count", row.second, Range{1.0, false, 64.0});
            big.push_back(std::move(row));
          }
        }
      }
    }
    if (o.has("orbit")) {  // Comet
      const Obj oo = o.object("orbit");
      if (oo.valid()) {
        oo.angle("degPerSecond", p.orbitSpeed, Range{-30.0, false, 30.0});
        if (p.orbitSpeed == 0.0f) oo.field_error("degPerSecond", "must not be 0 (leave the block out)");
      }
    }
    if (o.has("moons")) {  // Bastion
      const Obj mo = o.object("moons");
      if (mo.valid()) {
        mo.integer("count", p.moonCount, Range{1.0, false, static_cast<double>(kMaxMoons)});
        mo.num("hp", p.moonHp, kPositive);
        mo.num("orbitRadius", p.moonOrbit, kPositive);
        mo.num("radius", p.moonRadius, kPositive);
        if (p.moonOrbit > 0.0f && p.moonOrbit <= p.radius)
          mo.field_error("orbitRadius", "must be beyond the planet's 'radius'");
      }
    }
    read_visual(o, p.visual, true);
    pendingBigLaunch.push_back(std::move(big));
    pendingPlanetBoss.push_back(std::move(boss));
    pendingFavors.push_back(std::move(favors));
    pendingTables.push_back(std::move(table));
    enemyPlanetWhere.push_back(o.where());
    db.enemyPlanets.push_back(std::move(p));
  }

  void read_wave_set(const Obj& o, const std::string& stem) {
    WaveSetDef ws;
    if (!read_id(o, stem, db.waveSetIds, db.waveSets.size(), ws.id)) return;
    PendingWaveSet pw;
    pw.where = o.where();
    o.str("planet", pw.planet);
    o.str("sun", pw.sun);
    if (o.has("autoStartSeconds")) o.num("autoStartSeconds", ws.autoStartSeconds, kNonNeg);
    if (o.has("startStardust")) o.num("startStardust", ws.startStardust, kNonNeg);  // M2.10
    // M4.5: optional lanes added to the home planet for this wave set.
    if (o.has("extraLanes")) {
      if (const Value* lanes = o.array("extraLanes")) {
        for (size_t i = 0; i < lanes->array.size(); ++i) {
          const Obj l = o.element("extraLanes", *lanes, i);
          if (!l.valid()) continue;
          LaneDef lane;
          l.angle("bearingDeg", lane.bearing, kAny);
          if (l.str("id", lane.id)) ws.extraLanes.push_back(lane);
        }
      }
    }
    // M4.2: optional sector, { "planets": [ { "planet", "lane", "distance", "distanceJitter" } ] }.
    if (o.has("sector")) {
      const Obj sec = o.object("sector");
      const Value* list = sec.valid() ? sec.array("planets") : nullptr;
      if (list != nullptr) {
        if (list->array.empty()) sec.field_error("planets", "must not be empty");
        if (list->array.size() > static_cast<size_t>(kMaxEnemyPlanets))
          sec.field_error("planets", "at most " + std::to_string(kMaxEnemyPlanets) + " enemy planets");
        for (size_t i = 0; i < list->array.size() && i < static_cast<size_t>(kMaxEnemyPlanets); ++i) {
          const Obj e = sec.element("planets", *list, i);
          if (!e.valid()) continue;
          SectorPlanetDef sp;
          PendingSector ps;
          e.str("planet", ps.planet);
          e.str("lane", ps.lane);
          e.num("distance", sp.distance, kPositive);
          if (e.has("distanceJitter")) e.num("distanceJitter", sp.distanceJitter, kNonNeg);
          if (sp.distanceJitter >= sp.distance) e.field_error("distanceJitter", "must be below 'distance'");
          ws.sector.push_back(sp);
          pw.sector.push_back(std::move(ps));
        }
      }
      if (sec.valid() && sec.has("enrageAfterWaves"))  // M4.7
        sec.integer("enrageAfterWaves", ws.enrageAfterWaves, Range{1.0, false, 10000.0});
    }
    if (const Value* waves = o.array("waves")) {
      if (waves->array.empty()) o.field_error("waves", "must not be empty");
      for (size_t i = 0; i < waves->array.size(); ++i) {
        const Obj w = o.element("waves", *waves, i);
        if (!w.valid()) continue;
        WaveDef wave;
        std::vector<PendingSpawn> pending;
        if (w.integer("wave", wave.wave, Range{1.0, false, 100000.0}) &&
            wave.wave != static_cast<int>(ws.waves.size()) + 1) {
          w.field_error("wave", "waves must be numbered 1, 2, 3... in order; expected " +
                                    std::to_string(ws.waves.size() + 1) + ", got " +
                                    std::to_string(wave.wave));
        }
        w.num("lightMult", wave.lightMult, kPositive);
        w.num("spawnSeconds", wave.spawnSeconds, kPositive);
        // M2.10: optional volleys of falling objects; a wave with volleys may
        // have no lane spawns.
        std::vector<std::string> volleyIds;
        if (w.has("falling")) {
          if (const Value* fall = w.array("falling")) {
            for (size_t j = 0; j < fall->array.size(); ++j) {
              const Obj v = w.element("falling", *fall, j);
              if (!v.valid()) continue;
              VolleyDef volley;
              std::string id;
              v.str("object", id);
              v.angle("bearingDeg", volley.bearing, kAny);
              if (v.has("spreadDeg")) v.angle("spreadDeg", volley.spread, Range{0.0, false, 180.0});
              v.integer("count", volley.count, Range{1.0, false, 100000.0});
              if (v.has("startSeconds")) v.num("startSeconds", volley.startSeconds, kNonNeg);
              v.num("seconds", volley.seconds, kNonNeg);
              wave.volleys.push_back(volley);
              volleyIds.push_back(std::move(id));
            }
          }
        }
        const Obj fc = w.object("forecast");
        if (fc.valid()) {
          fc.integer("exactAhead", wave.forecast.exactAhead, Range{0.0, false, 1000.0});
          fc.integer("iconsAhead", wave.forecast.iconsAhead, Range{0.0, false, 1000.0});
          if (wave.forecast.iconsAhead < wave.forecast.exactAhead)
            fc.field_error("iconsAhead", "must be >= exactAhead");
        }
        if (const Value* spawns = w.array("spawns")) {
          if (spawns->array.empty() && wave.volleys.empty())
            w.field_error("spawns", "must not be empty (unless the wave has 'falling' volleys)");
          for (size_t j = 0; j < spawns->array.size(); ++j) {
            const Obj s = w.element("spawns", *spawns, j);
            if (!s.valid()) continue;
            SpawnDef spawn;
            PendingSpawn ps;
            s.str("lane", ps.lane);
            if (s.has("fromPlanet")) s.boolean("fromPlanet", ps.fromPlanet);  // M4.3
            if (s.has("boss")) s.boolean("boss", ps.boss);  // M4.5
            if ((ps.fromPlanet || ps.boss) && s.has("enemy"))
              s.field_error("enemy", "a 'fromPlanet' budget or 'boss' entry has no 'enemy'");
            else if (ps.fromPlanet && ps.boss)
              s.field_error("boss", "an entry is either a 'fromPlanet' budget or a 'boss'");
            else if (!ps.fromPlanet && !ps.boss)
              s.str("enemy", ps.enemy);
            if (ps.boss && !s.has("count")) spawn.count = 1;
            else s.integer("count", spawn.count, Range{1.0, false, 1000000.0});
            wave.spawns.push_back(spawn);
            pending.push_back(std::move(ps));
          }
        }
        ws.waves.push_back(std::move(wave));
        pw.spawns.push_back(std::move(pending));
        pw.volleys.push_back(std::move(volleyIds));
      }
    }
    pendingWaveSets.push_back(std::move(pw));
    db.waveSets.push_back(std::move(ws));
  }

  void err(const std::string& where, const std::string& msg) { errors.push_back(where + ": " + msg); }

  // M5.6: card references by id; an evolution must have prerequisites, and
  // the prerequisite graph must not loop.
  void resolve_cards() {
    if (db.cards.size() > kMaxCards) errors.push_back("cards/: at most " + std::to_string(kMaxCards) + " cards");
    for (size_t i = 0; i < db.cards.size(); ++i) {
      CardDef& c = db.cards[i];
      const PendingCard& pc = pendingCards[i];
      for (size_t k = 0; k < c.effects.size() && k < pc.effectBuildings.size(); ++k) {
        const std::string& id = pc.effectBuildings[k];
        if (id.empty()) continue;
        c.effects[k].building = db.building_index(id);
        if (c.effects[k].building == kNoIndex) err(pc.where, "'effects': unknown building id '" + id + "'");
      }
      for (const auto& need : pc.needCards) {
        CardDef::Need n;
        n.card = db.card_index(need.first);
        if (n.card == kNoIndex) {
          err(pc.where, "'requires': unknown card id '" + need.first + "'");
          continue;
        }
        if (n.card == static_cast<int>(i)) err(pc.where, "'requires': a card cannot require itself");
        n.stacks = need.second;
        c.requiresCards.push_back(n);
      }
      for (const std::string& id : pc.needBuildings) {
        const int b = db.building_index(id);
        if (b == kNoIndex) err(pc.where, "'requires': unknown building id '" + id + "'");
        else c.requiresBuildings.push_back(b);
      }
      if (c.evolution && !c.hasRequirements()) err(pc.where, "'evolution': an evolution needs 'requires'");
    }
    // "max" resolves after every card is known; a required stack count must be reachable.
    for (size_t i = 0; i < db.cards.size(); ++i) {
      for (CardDef::Need& n : db.cards[i].requiresCards) {
        const int max = db.cards[static_cast<size_t>(n.card)].maxStacks;
        if (n.stacks < 0) {
          if (max == 0) err(pendingCards[i].where, "'requires': 'max' of a card with unlimited stacks");
          n.stacks = max > 0 ? max : 1;
        } else if (max > 0 && n.stacks > max) {
          err(pendingCards[i].where, "'requires': more stacks than '" + db.cards[static_cast<size_t>(n.card)].id + "' allows");
        }
      }
    }
    // Loops: follow the requirement graph from every card (cards are few).
    for (size_t i = 0; i < db.cards.size(); ++i) {
      std::vector<int> stack{static_cast<int>(i)};
      std::vector<uint8_t> seen(db.cards.size(), 0);
      bool loop = false;
      while (!stack.empty() && !loop) {
        const int c = stack.back();
        stack.pop_back();
        for (const CardDef::Need& n : db.cards[static_cast<size_t>(c)].requiresCards) {
          if (n.card == static_cast<int>(i)) loop = true;
          if (!seen[static_cast<size_t>(n.card)]) {
            seen[static_cast<size_t>(n.card)] = 1;
            stack.push_back(n.card);
          }
        }
      }
      if (loop) err(pendingCards[i].where, "'requires': prerequisites loop back to this card");
    }
  }

  void resolve() {
    const float floor = db.rules.minDamageMult;
    const std::string floorMsg = " is below the damage multiplier floor " + fmt(floor) +
                                 " (no hard counters)";

    for (size_t i = 0; i < db.buildings.size(); ++i) {
      for (const FalloffPoint& pt : db.buildings[i].falloff)
        if (pt.mult < floor)
          err(buildingWhere[i], "'falloff': multiplier " + fmt(pt.mult) + floorMsg);
    }

    // M2.3: trait names always resolve, with or without a damage.json.
    for (const auto& t : kTraits) {
      TraitDef& def = db.damage.traits[trait_bit_index(t.value)];
      def.id = t.name;
      if (def.name.empty()) def.name = t.name;
      for (const auto& dt : kDamageTypes) {
        const float m = def.mult[static_cast<int>(dt.value)];
        if (m < floor)
          err(damageWhere, std::string("traits: ") + t.name + ": mult: '" + dt.name +
                               "': multiplier " + fmt(m) + floorMsg);
      }
    }
    for (const auto& dt : kDamageTypes) {
      const float m = db.damage.shieldMult[static_cast<int>(dt.value)];
      if (m < floor)
        err(damageWhere, std::string("shieldMult: '") + dt.name + "': multiplier " + fmt(m) + floorMsg);
    }

    // M2.2: a tower must keep working at every tier combination.
    for (size_t i = 0; i < db.buildings.size(); ++i) {
      const BuildingDef& b = db.buildings[i];
      if (b.kind != BuildingKind::Tower || b.paths.empty()) continue;
      const size_t n0 = b.paths[0].tiers.size();
      const size_t n1 = b.paths.size() > 1 ? b.paths[1].tiers.size() : 0;
      bool bad = false;
      for (size_t t0 = 0; t0 <= n0 && !bad; ++t0) {
        for (size_t t1 = 0; t1 <= n1 && !bad; ++t1) {
          const uint8_t tiers[kUpgradePaths] = {static_cast<uint8_t>(t0), static_cast<uint8_t>(t1)};
          const BuildingStats s = effectiveStats(b, tiers);
          if (s.range > 0.0f && s.fireRate > 0.0f && s.arc > 0.0f) continue;
          err(buildingWhere[i], "'paths': range, fireRate and arc must stay above 0 (tiers " +
                                    std::to_string(t0) + "/" + std::to_string(t1) + ")");
          bad = true;
        }
      }
    }

    for (size_t i = 0; i < db.enemies.size(); ++i) {
      EnemyDef& e = db.enemies[i];
      const PendingEnemy& pe = pendingEnemies[i];
      for (const auto& dt : kDamageTypes) {
        const float m = e.damageMult[static_cast<int>(dt.value)];
        if (m < floor)
          err(pe.where, std::string("damageMult: '") + dt.name + "': multiplier " + fmt(m) + floorMsg);
      }
      if (e.hasWeakPoint) {  // M2.4
        if (!pe.weakWindowSet) e.weakPoint.window = db.rules.weakWindow;
        if (e.weakPoint.bodyMult < floor)
          err(pe.where, "'weakPoint': 'bodyMult' " + fmt(e.weakPoint.bodyMult) + floorMsg);
      }
      if (e.hasBomber) {  // M2.10
        e.bomber.bomb = db.falling_index(pe.bomb);
        if (e.bomber.bomb == kNoIndex) err(pe.where, "'bomber': 'bomb': unknown falling object id '" + pe.bomb + "'");
      }
      if (e.behavior == EnemyBehavior::Bomber && !e.hasBomber)
        err(pe.where, "missing field 'bomber' (behavior 'bomber')");
      if (!pe.splitInto.empty()) {  // M2.5
        e.splitInto = db.enemy_index(pe.splitInto);
        if (e.splitInto == kNoIndex) err(pe.where, "'split': 'into': unknown enemy id '" + pe.splitInto + "'");
      } else if (e.splitCount > 0) {
        err(pe.where, "'split': missing field 'into'");
      }
      if (!pe.launchInto.empty()) {  // M4.5
        e.launchInto = db.enemy_index(pe.launchInto);
        if (e.launchInto == kNoIndex) err(pe.where, "'launches': 'enemy': unknown enemy id '" + pe.launchInto + "'");
        else if (e.launchInto == static_cast<int>(i))
          err(pe.where, "'launches': a unit may not launch itself");
        else if (db.enemies[static_cast<size_t>(e.launchInto)].boss)
          err(pe.where, "'launches': a unit may not launch a boss");
      } else if (e.launchTotal > 0) {
        err(pe.where, "'launches': missing field 'enemy'");
      }
      if (!pe.popsInto.empty()) {
        e.popsInto = db.enemy_index(pe.popsInto);
        if (e.popsInto == kNoIndex)
          err(pe.where, "'popsInto': unknown enemy id '" + pe.popsInto + "'");
      }
    }
    // Layer chains: no cycles, and each step down removes exactly one layer.
    for (size_t i = 0; i < db.enemies.size(); ++i) {
      const EnemyDef& e = db.enemies[i];
      const std::string& where = pendingEnemies[i].where;
      if (e.popsInto == kNoIndex) {
        if (e.layers > 1 && pendingEnemies[i].popsInto.empty())
          err(where, "missing field 'popsInto': an enemy with " + std::to_string(e.layers) +
                         " layers must name what it pops into");
        continue;
      }
      int cur = static_cast<int>(i);
      size_t steps = 0;
      while (cur != kNoIndex && steps <= db.enemies.size()) {
        cur = db.enemies[static_cast<size_t>(cur)].popsInto;
        ++steps;
      }
      if (cur != kNoIndex) {
        err(where, "'popsInto': chain loops back on itself");
        continue;
      }
      const EnemyDef& next = db.enemies[static_cast<size_t>(e.popsInto)];
      if (e.layers != next.layers + 1)
        err(where, "'layers': " + std::to_string(e.layers) + " but popsInto '" + next.id + "' has " +
                       std::to_string(next.layers) + " (must be exactly one fewer)");
    }

    // M2.5: a split may not lead back to itself (it would never end), and a
    // regrowing enemy must have layers to regrow.
    for (size_t i = 0; i < db.enemies.size(); ++i) {
      const EnemyDef& e = db.enemies[i];
      const std::string& where = pendingEnemies[i].where;
      if (e.regrowSeconds > 0.0f && e.layers < 2 && e.popsInto == kNoIndex) {
        bool isLayer = false;  // the bottom of a chain regrows into the layer above
        for (const EnemyDef& o : db.enemies) isLayer = isLayer || o.popsInto == static_cast<int>(i);
        if (!isLayer) err(where, "'regrow': a single-layer enemy that no chain pops into has nothing to regrow");
      }
      // M4.6: launches nest at most two levels (a Dreadnought launches
      // Carriers, which launch drifters); the children's children may not launch.
      if (e.launchInto != kNoIndex) {
        const EnemyDef& child = db.enemies[static_cast<size_t>(e.launchInto)];
        if (child.launchInto != kNoIndex && child.launchInto != static_cast<int>(i) &&
            db.enemies[static_cast<size_t>(child.launchInto)].launchTotal > 0)
          err(where, "'launches': launches nest at most two levels ('" + child.id + "' launches units that launch)");
        else if (child.launchInto == static_cast<int>(i))
          err(where, "'launches': '" + child.id + "' launches '" + e.id + "' back (it would never end)");
      }
      if (e.splitInto == kNoIndex) continue;
      // Every type reachable through splitInto and popsInto must never split back into i.
      std::vector<int> seen(db.enemies.size(), 0), stack{e.splitInto};
      bool loops = false;
      while (!stack.empty() && !loops) {
        const int cur = stack.back();
        stack.pop_back();
        if (cur == kNoIndex || seen[static_cast<size_t>(cur)]) continue;
        seen[static_cast<size_t>(cur)] = 1;
        if (cur == static_cast<int>(i)) loops = true;
        const EnemyDef& c = db.enemies[static_cast<size_t>(cur)];
        stack.push_back(c.splitInto);
        stack.push_back(c.popsInto);
      }
      if (loops) err(where, "'split': splitting leads back to '" + e.id + "' (it would never end)");
    }

    // M4.2: favoured enemies of each enemy planet. M4.3: or its spawn table,
    // whose entries with at least rules.favorShare of the weight are favoured
    // (heaviest first).
    for (size_t i = 0; i < db.enemyPlanets.size(); ++i) {
      EnemyPlanetDef& ep = db.enemyPlanets[i];
      for (const std::string& id : pendingFavors[i]) {
        const int e = db.enemy_index(id);
        if (e == kNoIndex) err(enemyPlanetWhere[i], "'favors': unknown enemy id '" + id + "'");
        else ep.favors.push_back(e);
      }
      float total = 0.0f;
      for (const auto& row : pendingTables[i]) {
        const int e = db.enemy_index(row.first);
        if (e == kNoIndex) {
          err(enemyPlanetWhere[i], "'spawnTable': unknown enemy id '" + row.first + "'");
          continue;
        }
        ep.spawnTable.push_back({e, row.second});
        total += row.second;
      }
      std::vector<EnemyPlanetDef::SpawnWeight> byWeight = ep.spawnTable;
      std::stable_sort(byWeight.begin(), byWeight.end(),
                       [](const EnemyPlanetDef::SpawnWeight& a, const EnemyPlanetDef::SpawnWeight& b) {
                         return a.weight > b.weight;
                       });
      for (const EnemyPlanetDef::SpawnWeight& row : byWeight)
        if (row.weight >= db.rules.favorShare * total) ep.favors.push_back(row.enemy);
      if (!pendingPlanetBoss[i].empty()) {  // M4.5
        ep.boss = db.enemy_index(pendingPlanetBoss[i]);
        if (ep.boss == kNoIndex)
          err(enemyPlanetWhere[i], "'boss': unknown enemy id '" + pendingPlanetBoss[i] + "'");
        else if (!db.enemies[static_cast<size_t>(ep.boss)].boss)
          err(enemyPlanetWhere[i], "'boss': enemy '" + pendingPlanetBoss[i] + "' has no 'boss' block");
      }
      for (const auto& row : pendingBigLaunch[i]) {  // M4.6 Shipyard
        const int e = db.enemy_index(row.first);
        if (e == kNoIndex) {
          err(enemyPlanetWhere[i], "'bigLaunch': unknown enemy id '" + row.first + "'");
          continue;
        }
        if (db.enemies[static_cast<size_t>(e)].boss)
          err(enemyPlanetWhere[i], "'bigLaunch': '" + row.first + "' is a boss (send it with a boss entry)");
        ep.bigLaunch.push_back({e, row.second});
        if (std::find(ep.favors.begin(), ep.favors.end(), e) == ep.favors.end()) ep.favors.push_back(e);
      }
    }

    for (size_t i = 0; i < db.waveSets.size(); ++i) {
      WaveSetDef& ws = db.waveSets[i];
      const PendingWaveSet& pw = pendingWaveSets[i];
      if (!pw.planet.empty()) {
        ws.planet = db.planet_index(pw.planet);
        if (ws.planet == kNoIndex) err(pw.where, "'planet': unknown planet id '" + pw.planet + "'");
      }
      if (!pw.sun.empty()) {
        ws.sun = db.sun_index(pw.sun);
        if (ws.sun == kNoIndex) err(pw.where, "'sun': unknown sun id '" + pw.sun + "'");
      }
      // M4.5: every home planet with the extra lanes appended.
      if (!ws.extraLanes.empty()) {
        ws.hosts = db.planets;
        for (PlanetDef& host : ws.hosts) {
          for (const LaneDef& lane : ws.extraLanes) {
            if (host.lane_index(lane.id) != kNoIndex) {
              if (&host == &ws.hosts[static_cast<size_t>(ws.planet < 0 ? 0 : ws.planet)])
                err(pw.where, "'extraLanes': planet '" + host.id + "' already has lane '" + lane.id + "'");
              continue;
            }
            host.lanes.push_back(lane);
          }
        }
      }
      const PlanetDef* planet = ws.host(db.planets, ws.planet);
      // M4.2 sector: known enemy planets on known lanes, one planet per lane,
      // beyond the spawn radius; every spawn lane must belong to a planet.
      std::vector<int> laneOwned(planet != nullptr ? planet->lanes.size() : 0, 0);
      for (size_t k = 0; k < ws.sector.size(); ++k) {
        SectorPlanetDef& sp = ws.sector[k];
        const PendingSector& ps = pw.sector[k];
        const std::string where = pw.where + ": sector.planets[" + std::to_string(k) + "]";
        sp.planet = db.enemy_planet_index(ps.planet);
        if (sp.planet == kNoIndex) err(where, "'planet': unknown enemy planet id '" + ps.planet + "'");
        if (planet == nullptr) continue;
        sp.lane = planet->lane_index(ps.lane);
        if (sp.lane == kNoIndex) {
          err(where, "'lane': unknown lane '" + ps.lane + "' on planet '" + planet->id + "'");
          continue;
        }
        if (laneOwned[static_cast<size_t>(sp.lane)]++) err(where, "'lane': lane '" + ps.lane + "' already has an enemy planet");
        if (!(sp.distance - sp.distanceJitter > db.rules.spawnRadius))
          err(where, "'distance': the planet must sit beyond rules.spawnRadius (distance - distanceJitter)");
      }
      for (size_t w = 0; w < ws.waves.size(); ++w) {
        for (size_t s = 0; s < ws.waves[w].spawns.size(); ++s) {
          SpawnDef& spawn = ws.waves[w].spawns[s];
          const PendingSpawn& ps = pw.spawns[w][s];
          const std::string where =
              pw.where + ": waves[" + std::to_string(w) + "]: spawns[" + std::to_string(s) + "]";
          if (!ps.enemy.empty()) {
            spawn.enemy = db.enemy_index(ps.enemy);
            if (spawn.enemy == kNoIndex) err(where, "'enemy': unknown enemy id '" + ps.enemy + "'");
          }
          if (!ps.lane.empty() && planet != nullptr) {
            spawn.lane = planet->lane_index(ps.lane);
            if (spawn.lane == kNoIndex)
              err(where, "'lane': unknown lane '" + ps.lane + "' on planet '" + planet->id + "'");
            else if (!ws.sector.empty() && !laneOwned[static_cast<size_t>(spawn.lane)])
              err(where, "'lane': lane '" + ps.lane + "' has no enemy planet in the sector");
          }
          // M4.5: a boss entry sends the boss of the lane's enemy planet.
          if (ps.boss && spawn.lane != kNoIndex) {
            int owner = kNoIndex;
            for (const SectorPlanetDef& sp : ws.sector)
              if (sp.lane == spawn.lane) owner = sp.planet;
            if (owner == kNoIndex)
              err(where, "'boss': the lane has no enemy planet in the sector");
            else if (db.enemyPlanets[static_cast<size_t>(owner)].boss == kNoIndex)
              err(where, "'boss': enemy planet '" + db.enemyPlanets[static_cast<size_t>(owner)].id + "' has no 'boss'");
            else
              spawn.enemy = db.enemyPlanets[static_cast<size_t>(owner)].boss;
          }
          // M4.3: a budget is filled from the spawn table of the lane's enemy planet.
          if (ps.fromPlanet && spawn.lane != kNoIndex) {
            for (const SectorPlanetDef& sp : ws.sector)
              if (sp.lane == spawn.lane) spawn.planet = sp.planet;
            if (spawn.planet == kNoIndex)
              err(where, "'fromPlanet': the lane has no enemy planet in the sector");
            else if (db.enemyPlanets[static_cast<size_t>(spawn.planet)].spawnTable.empty())
              err(where, "'fromPlanet': enemy planet '" + db.enemyPlanets[static_cast<size_t>(spawn.planet)].id +
                             "' has no 'spawnTable'");
          }
        }
        // M2.10 volleys: the object must exist and start above the planet.
        for (size_t v = 0; v < ws.waves[w].volleys.size(); ++v) {
          VolleyDef& volley = ws.waves[w].volleys[v];
          const std::string& id = pw.volleys[w][v];
          const std::string where =
              pw.where + ": waves[" + std::to_string(w) + "]: falling[" + std::to_string(v) + "]";
          if (id.empty()) continue;
          volley.falling = db.falling_index(id);
          if (volley.falling == kNoIndex) {
            err(where, "'object': unknown falling object id '" + id + "'");
            continue;
          }
          const FallingDef& f = db.falling[static_cast<size_t>(volley.falling)];
          if (planet != nullptr && !(f.spawnRadius > planet->radius))
            err(where, "'object': '" + id + "' needs a 'spawnRadius' above the planet's radius to fall in a volley");
        }
      }
    }

    resolve_cards();  // M5.6

    if (!haveRules) errors.push_back("rules.json: missing file");
    if (db.planets.empty()) errors.push_back("planets/: no planet defined");
    if (db.suns.empty()) errors.push_back("sun/: no sun defined");
  }
};

// "res://content/enemies/dart.json" -> category "enemies", stem "dart",
// display "enemies/dart.json".
void split_path(const std::string& path, std::string& category, std::string& stem,
                std::string& display) {
  std::string p = path;
  for (char& c : p)
    if (c == '\\') c = '/';
  const size_t slash = p.find_last_of('/');
  const std::string file = slash == std::string::npos ? p : p.substr(slash + 1);
  const std::string dir = slash == std::string::npos ? std::string() : p.substr(0, slash);
  const size_t dslash = dir.find_last_of('/');
  category = dslash == std::string::npos ? dir : dir.substr(dslash + 1);
  const size_t dot = file.find_last_of('.');
  stem = dot == std::string::npos ? file : file.substr(0, dot);
  display = file == "rules.json" || file == "damage.json" ? file : category + "/" + file;
}

}  // namespace

const char* damage_type_name(DamageType type) {
  for (const auto& dt : kDamageTypes)
    if (dt.value == type) return dt.name;
  return "";
}

float curveValue(const std::vector<CurvePoint>& c, float x) {  // M5.9
  if (c.empty()) return 1.0f;
  if (!(x > c.front().x)) return c.front().y;
  for (size_t i = 1; i < c.size(); ++i) {
    if (x <= c[i].x) {
      const float t = (x - c[i - 1].x) / (c[i].x - c[i - 1].x);
      return c[i - 1].y + (c[i].y - c[i - 1].y) * t;
    }
  }
  return c.back().y;
}

const char* weapon_stat_name(WeaponStat stat) {  // M5.1
  for (const auto& ws : kWeaponStats)
    if (ws.value == stat) return ws.name;
  return "";
}

const char* ability_effect_kind_name(AbilityEffectKind kind) {  // M5.4
  for (const auto& k : kAbilityEffectKinds)
    if (k.value == kind) return k.name;
  return "";
}

bool load_content_from_strings(const std::map<std::string, std::string>& files, ContentDB& out,
                               std::vector<std::string>& errors) {
  const size_t errorsBefore = errors.size();
  Loader loader(errors);
  for (const auto& kv : files) {
    std::string category, stem, display;
    split_path(kv.first, category, stem, display);
    Value doc;
    std::string perr;
    if (!mini_json::parse(kv.second, doc, perr)) {
      errors.push_back(display + ": JSON parse error: " + perr);
      continue;
    }
    if (!doc.is_object()) {
      errors.push_back(display + ": top level must be an object");
      continue;
    }
    const Obj o(&doc, display, errors);
    if (display == "rules.json") {
      if (loader.haveRules) o.error("more than one rules.json");
      else loader.read_rules(o);
    } else if (display == "damage.json") {
      if (loader.haveDamage) o.error("more than one damage.json");
      else loader.read_damage(o);
    } else if (category == "planets") {
      loader.read_planet(o, stem);
    } else if (category == "sun") {
      loader.read_sun(o, stem);
    } else if (category == "buildings") {
      loader.read_building(o, stem);
    } else if (category == "enemies") {
      loader.read_enemy(o, stem);
    } else if (category == "waves") {
      loader.read_wave_set(o, stem);
    } else if (category == "falling") {  // M2.10
      loader.read_falling(o, stem);
    } else if (category == "enemy_planets") {  // M4.2
      loader.read_enemy_planet(o, stem);
    } else if (category == "weapons") {  // M5.1
      loader.read_weapon(o, stem);
    } else if (category == "cards") {  // M5.6
      loader.read_card(o, stem);
    } else if (category == "abilities") {  // M5.4
      loader.read_ability(o, stem);
    } else if (category == "satellites") {  // M6.1
      loader.read_satellite(o, stem);
    } else {
      errors.push_back(kv.first + ": unknown content category '" + category + "'");
    }
  }
  loader.resolve();
  if (errors.size() != errorsBefore) return false;
  out = std::move(loader.db);
  return true;
}

}  // namespace orbitfall
