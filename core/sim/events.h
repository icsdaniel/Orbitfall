#pragma once
// Events out: things the game layer reacts to (HUD, flow). Systems emit them
// through World::emit; the host drains the queue after each advance.
// Event is a flat POD so the GDExtension binding can marshal it directly.
#include <cstdint>
#include <type_traits>
#include <vector>

namespace orbitfall {

enum class EventType : uint8_t {
  None = 0,
  LayerPopped,
  EnemyKilled,
  PlanetHit,
  StardustChanged,
  WaveStarted,
  WaveCleared,
  ShadowChanged,
  GameOver,
  Victory,
  BuildingPlaced,   // a = slot (site index, see World), b = building index, value = cost paid
  BuildingSold,     // a = slot, b = building index, value = refund
  CommandRejected,  // a = slot, b = RejectReason, x = CommandType, value = cost (Unaffordable)
  BuildingUpgraded, // M2.2: a = slot, b = path, x = new tier of that path, value = cost paid
  // --- M2.10 falling objects and shields ---
  FallingWarning,  // a = falling type, b = slot of the shield covering it now (-1), x/y = impact point, value = seconds to impact
  FallingImpact,   // a = falling type, x/y = impact point, value = planet HP lost
  ShieldAbsorbed,  // a = slot, b = falling type, x/y = where, value = energy left
  ShieldOffline,   // a = slot
  ShieldOnline,    // a = slot (recharged, full)
  BuildingActivated, // M2.6: a = slot, b = building index, value = cooldown (s, before light)
  // M2.7 drills (nothing is damaged; only the drill's uptime changes):
  DrillOverheated,  // a = site, b = building index, x = instability level, value = shutdown seconds
  DrillRestarted,   // a = site, b = building index, x = instability level after the restart
  // M2.5 enemies batch 1:
  LayerRegrown,  // a = enemy type before, b = enemy type after (one layer up), x/y = where
  EnemySplit,    // a = enemy type that split, b = child type, x/y = where, value = children spawned
  AimChanged,       // M2.11: a = site, b = building index, x = new aim offset (rad), value = cost paid
  WeakPointHit,     // M2.4: a = enemy type, b = building index of the shot, x/y, value = damage
  EnemyPlanetDestroyed,  // M4.2: a = enemy planet index (World::enemyPlanets), b = its def, x/y = where
  EnemyPlanetScouted,    // M4.3: a = enemy planet index, b = last 0-based wave whose counts show
  ChildrenLaunched,      // M4.5: a = Carrier's enemy type, b = 1 when released on its death, x/y, value = children spawned
  EnemyMoonDestroyed,    // M4.6: a = enemy planet index, b = moon index, x/y = where, value = moons left
  ActivePulse,           // M5.3: a = site, b = building index, x/y = tower position, value = radius
  // M5.1 active weapons (systems/weapons.h):
  WeaponSelected,      // a = weapon index
  WeaponFired,         // a = weapon, b = enemy type hit (-1 = none), x/y = end of the shot, value = damage dealt
  WeaponNodeUnlocked,  // a = branch, b = node, x = weapon, value = skill points left
  SkillPointsGranted,  // a = unspent points, b = granted over the run, value = points just granted
  // M5.6 XP and cards (systems/cards.h):
  LevelUp,       // a = new level, b = skill points earned by it (M5.1 hook), value = XP to the next level
  CardOffered,   // a = cards on offer, b = level-ups still queued
  CardPicked,    // a = card index, b = stacks held now
  CardUnlocked,  // a = card index (its prerequisites were met: evolutions enter the draw)
  // M5.4 planet abilities (systems/planet_abilities.h):
  AbilitySelected,   // a = ability index
  AbilityActivated,  // a = ability, value = cooldown (s at 1x); M5.5: x/y = target point (targeted abilities)
  AbilityEnded,      // a = ability (its effects stopped)
  AbilityReady,      // a = ability (cooldown over)
  // M5.8 marking weapons (systems/weapons.h):
  MarkPlaced,     // a = mark slot, b = enemy type marked (-1 = a point), x/y = where, value = marks waiting
  SalvoLaunched,  // a = weapon, b = missiles launched, value = marks launched
  MeteorStruck,   // M5.5: a = ability, b = enemies hit, x/y = impact point, value = damage dealt
  MoteCollected,  // light motes: a = mote id, x/y = where, value = stardust gained
  SatellitePlaced,  // M6.1: a = orbit slot, b = satellite index, value = cost paid
  SatelliteSold,    // M6.1: a = orbit slot, b = satellite index, value = refund
  SatelliteFired,   // M6.1: a = orbit slot, b = enemy type hit, x/y = hit point, value = damage
  Count
};

// Why a command was refused (Event::b of CommandRejected).
enum class RejectReason : int32_t {
  None = 0,
  InvalidSlot,      // slot outside the ring
  InvalidBuilding,  // unknown building index
  Occupied,         // PlaceBuilding on a used slot
  Unaffordable,     // not enough stardust
  EmptySlot,        // sell / aim / targeting on an empty slot
  NotAllowed,       // the building has no aim mount or lacks that targeting mode
  WrongPhase,       // not accepted in the current phase (e.g. after the run ended)
  // M2.1
  NoFoundation,      // elevated slot without a building on the ground slot below
  WrongLayer,        // the building may not stand on that layer
  SupportsElevated,  // selling a foundation that carries an elevated building
  UpgradeBlocked,   // M2.2: no such path, top tier reached, or capped by the other path
  ActiveNotReady,   // M2.6: the active ability is running or cooling down
  NoWeapon,         // M5.1: a weapon command before a weapon was picked
  NoCardOffer,      // M5.6: PickCard with no offer open
  InvalidChoice,    // M5.6: PickCard choice outside the offer, or a stale offer (M5.4: unknown ability)
  NoAbility,        // M5.4: ActivateAbility before an ability was picked
  OutOfRange,       // M5.8: MarkTarget beyond the weapon's reach (M5.9: FireWeaponAt beyond the gun's reach)
  OutOfArc,         // M5.9: FireWeaponAt outside the orbit gun's firing arc
  NoTarget,         // M5.5: ActivateAbility without a target point for a targeted ability
};

// Generic payload; each emitting system documents which fields it fills.
struct Event {
  uint32_t tick = 0;
  EventType type = EventType::None;
  uint8_t reserved[3] = {0, 0, 0};
  int32_t a = 0;  // e.g. slot, wave number, enemy type index
  int32_t b = 0;
  float x = 0.0f;  // world position, when the event has one
  float y = 0.0f;
  float value = 0.0f;  // e.g. damage, new stardust total
};
static_assert(std::is_trivially_copyable<Event>::value, "Event must stay a POD");
static_assert(sizeof(Event) == 28, "Event layout is part of the binding contract");

struct EventQueue {
  std::vector<Event> items;
  uint64_t totalEmitted = 0;  // never reset by clear(); part of the state hash

  void reserve(uint32_t capacity) { items.reserve(capacity); }
  void push(const Event& e) {
    items.push_back(e);
    ++totalEmitted;
  }
  uint32_t size() const { return static_cast<uint32_t>(items.size()); }
  // Host calls this after reading the events; capacity is kept.
  void clear() { items.clear(); }
};

}  // namespace orbitfall
