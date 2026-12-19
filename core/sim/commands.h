#pragma once
// Commands in: every player action reaches the sim as a Command stamped with
// the tick it applies on. A run is fully described by seed + command log.
// Command is a flat POD so the GDExtension binding can marshal it directly.
#include <cstdint>
#include <type_traits>
#include <vector>

namespace orbitfall {

enum class CommandType : uint8_t {
  None = 0,
  RotateInput,    // value = input in [-1, 1]
  PlaceBuilding,  // slot (site index: slot + layer * ring slots), id = building index, value = aimOffset (rad)
  SellBuilding,   // slot
  SetAim,         // slot, value = aimOffset (rad)
  SetTargeting,   // slot, mode = targeting mode index
  StartWave,      // no payload
  SetTimeScale,   // value = scale (0 = pause), value2 = ease seconds (0 = instant)
  UpgradeBuilding,  // M2.2: slot, id = upgrade path index; buys that path's next tier
  ActivateBuilding, // M2.6: slot; fires the building's active ability (Sun Lens Overcharge)
  DebugDamageEnemyPlanet,  // M4.2 (debug): slot = enemy planet index, value = damage
  ScoutEnemyPlanet,        // M4.3: slot = enemy planet index; costs rules.scoutCost
  ContinueEndless,  // M4.4: no payload; only in Phase::Won, starts endless (systems/endless.h)
  // M5.1 active weapons (systems/weapons.h)
  SelectWeapon,      // id = weapon index; before the first wave only
  FireWeapon,        // value = world bearing (rad; free-aim weapons only), value2 = pull power [0, 1] (M5.2)
  UnlockWeaponNode,  // slot = branch, id = node
  DebugGrantSkillPoints,  // id = points (debug and tests; M5.6 grants them from levels)
  PickCard,         // M5.6: id = choice in the open offer (0-based), slot = the card index expected there (-1 = any)
  // M5.4 planet abilities (systems/planet_abilities.h)
  SelectAbility,    // id = ability index; before the first wave only
  ActivateAbility,  // fires the run's planet ability; M5.5: mode 1 = with a target, value / value2 = world x / y
  MarkTarget,       // M5.8: value / value2 = world x / y, id = pick tolerance (world units)
  SetWeaponAltitude,  // M5.9: value = altitude above the surface (orbit weapons)
  FireWeaponAt,       // M5.9: value / value2 = world x / y, id = pick tolerance (world units)
  CollectMote,        // light motes: id = mote id (World::motes)
  PlaceSatellite,     // M6.1: slot = orbit slot, id = satellite index
  SellSatellite,      // M6.1: slot = orbit slot
  Count
};

struct Command {
  uint32_t tick = 0;  // tick the command applies on; late commands apply on the next tick
  CommandType type = CommandType::None;
  uint8_t mode = 0;
  uint16_t reserved = 0;
  int32_t slot = -1;
  int32_t id = -1;
  float value = 0.0f;
  float value2 = 0.0f;
};
static_assert(std::is_trivially_copyable<Command>::value, "Command must stay a POD");
static_assert(sizeof(Command) == 24, "Command layout is part of the binding contract");

// Constructors for each command kind.
namespace cmd {
inline Command make(uint32_t tick, CommandType type) {
  Command c;
  c.tick = tick;
  c.type = type;
  return c;
}
inline Command rotateInput(uint32_t tick, float value) {
  Command c = make(tick, CommandType::RotateInput);
  c.value = value;
  return c;
}
inline Command placeBuilding(uint32_t tick, int32_t slot, int32_t buildingIndex, float aimOffset) {
  Command c = make(tick, CommandType::PlaceBuilding);
  c.slot = slot;
  c.id = buildingIndex;
  c.value = aimOffset;
  return c;
}
inline Command sellBuilding(uint32_t tick, int32_t slot) {
  Command c = make(tick, CommandType::SellBuilding);
  c.slot = slot;
  return c;
}
inline Command setAim(uint32_t tick, int32_t slot, float aimOffset) {
  Command c = make(tick, CommandType::SetAim);
  c.slot = slot;
  c.value = aimOffset;
  return c;
}
inline Command setTargeting(uint32_t tick, int32_t slot, uint8_t mode) {
  Command c = make(tick, CommandType::SetTargeting);
  c.slot = slot;
  c.mode = mode;
  return c;
}
inline Command startWave(uint32_t tick) { return make(tick, CommandType::StartWave); }
inline Command setTimeScale(uint32_t tick, float scale, float easeSeconds = 0.0f) {
  Command c = make(tick, CommandType::SetTimeScale);
  c.value = scale;
  c.value2 = easeSeconds;
  return c;
}
inline Command upgradeBuilding(uint32_t tick, int32_t slot, int32_t path) {  // M2.2
  Command c = make(tick, CommandType::UpgradeBuilding);
  c.slot = slot;
  c.id = path;
  return c;
}
inline Command activateBuilding(uint32_t tick, int32_t slot) {  // M2.6
  Command c = make(tick, CommandType::ActivateBuilding);
  c.slot = slot;
  return c;
}
inline Command debugDamageEnemyPlanet(uint32_t tick, int32_t index, float amount) {  // M4.2
  Command c = make(tick, CommandType::DebugDamageEnemyPlanet);
  c.slot = index;
  c.value = amount;
  return c;
}
inline Command collectMote(uint32_t tick, uint32_t moteId) {  // light motes
  Command c = make(tick, CommandType::CollectMote);
  c.id = static_cast<int32_t>(moteId);
  return c;
}
inline Command placeSatellite(uint32_t tick, int32_t orbitSlot, int32_t satellite) {  // M6.1
  Command c = make(tick, CommandType::PlaceSatellite);
  c.slot = orbitSlot;
  c.id = satellite;
  return c;
}
inline Command sellSatellite(uint32_t tick, int32_t orbitSlot) {  // M6.1
  Command c = make(tick, CommandType::SellSatellite);
  c.slot = orbitSlot;
  return c;
}
inline Command scoutEnemyPlanet(uint32_t tick, int32_t index) {  // M4.3
  Command c = make(tick, CommandType::ScoutEnemyPlanet);
  c.slot = index;
  return c;
}
inline Command continueEndless(uint32_t tick) { return make(tick, CommandType::ContinueEndless); }  // M4.4
inline Command selectWeapon(uint32_t tick, int32_t weapon) {  // M5.1
  Command c = make(tick, CommandType::SelectWeapon);
  c.id = weapon;
  return c;
}
inline Command fireWeapon(uint32_t tick, float bearing = 0.0f, float power = 1.0f) {  // M5.1, M5.2 power
  Command c = make(tick, CommandType::FireWeapon);
  c.value = bearing;
  c.value2 = power;
  return c;
}
inline Command unlockWeaponNode(uint32_t tick, int32_t branch, int32_t node) {  // M5.1
  Command c = make(tick, CommandType::UnlockWeaponNode);
  c.slot = branch;
  c.id = node;
  return c;
}
inline Command debugGrantSkillPoints(uint32_t tick, int32_t points) {  // M5.1
  Command c = make(tick, CommandType::DebugGrantSkillPoints);
  c.id = points;
  return c;
}
inline Command markTarget(uint32_t tick, float x, float y, int32_t tolerance) {  // M5.8
  Command c = make(tick, CommandType::MarkTarget);
  c.value = x;
  c.value2 = y;
  c.id = tolerance;
  return c;
}
inline Command setWeaponAltitude(uint32_t tick, float altitude) {  // M5.9
  Command c = make(tick, CommandType::SetWeaponAltitude);
  c.value = altitude;
  return c;
}
inline Command fireWeaponAt(uint32_t tick, float x, float y, int32_t tolerance) {  // M5.9
  Command c = make(tick, CommandType::FireWeaponAt);
  c.value = x;
  c.value2 = y;
  c.id = tolerance;
  return c;
}
inline Command pickCard(uint32_t tick, int32_t choice, int32_t expectCard = -1) {  // M5.6
  Command c = make(tick, CommandType::PickCard);
  c.slot = expectCard;
  c.id = choice;
  return c;
}
inline Command selectAbility(uint32_t tick, int32_t ability) {  // M5.4
  Command c = make(tick, CommandType::SelectAbility);
  c.id = ability;
  return c;
}
inline Command activateAbility(uint32_t tick) { return make(tick, CommandType::ActivateAbility); }  // M5.4
inline Command activateAbilityAt(uint32_t tick, float x, float y) {  // M5.5: a targeted ability (Meteor)
  Command c = make(tick, CommandType::ActivateAbility);
  c.mode = 1;
  c.value = x;
  c.value2 = y;
  return c;
}
}  // namespace cmd

// Pending commands ordered by tick; commands with equal ticks keep push order.
// Not thread-safe: the binding hands commands over on the sim thread.
struct CommandQueue {
  std::vector<Command> items;  // items[head..] are pending, sorted by tick
  uint32_t head = 0;

  void reserve(uint32_t capacity) { items.reserve(capacity); }
  uint32_t pending() const { return static_cast<uint32_t>(items.size()) - head; }
  void push(const Command& c);
  // Pops the next command due at or before `tick` into `out`; false when none is due.
  bool popDue(uint32_t tick, Command& out);
  void clear() {
    items.clear();
    head = 0;
  }
};

}  // namespace orbitfall
