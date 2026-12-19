#include "sim/hash.h"
#include "sim/mathx.h"
#include "sim/pipeline.h"
#include "sim/world.h"
#include "systems/motes.h"
#include "systems/satellites.h"
#include "systems/buildings.h"
#include "systems/cards.h"
#include "systems/endless.h"
#include "systems/sectors.h"
#include "systems/towers.h"
#include "systems/planet_abilities.h"
#include "systems/upgrades.h"
#include "systems/waves.h"
#include "systems/weapons.h"

namespace orbitfall {
namespace {

bool isFinite(float v) { return v - v == 0.0f; }  // false for NaN and infinities

void digest(World& world, const Command& c) {
  Hasher h;
  h.add(world.commandDigest);
  h.add(world.tick);  // the tick it actually applied on
  h.add(c.type);
  h.add(c.mode);
  h.add(c.slot);
  h.add(c.id);
  h.add(c.value);
  h.add(c.value2);
  world.commandDigest = h.state;
  ++world.commandsApplied;
}

// Build commands are refused once the run has ended.
bool runOver(World& world, const Command& c) {
  if (world.phase != Phase::Won && world.phase != Phase::Lost) return false;
  if (world.content != nullptr) {
    world.emit(EventType::CommandRejected, c.slot, static_cast<int32_t>(RejectReason::WrongPhase),
               static_cast<float>(static_cast<int>(c.type)));
  }
  return true;
}

void apply(World& world, const Command& c) {
  switch (c.type) {
    case CommandType::RotateInput:
      if (isFinite(c.value)) world.rotateInput = clampf(c.value, -1.0f, 1.0f);
      break;
    case CommandType::SetTimeScale: {
      if (!isFinite(c.value)) break;
      const float ease = isFinite(c.value2) ? clampf(c.value2, 0.0f, 60.0f) : 0.0f;
      world.timeScaleFrom = world.timeScale;
      world.timeScaleTarget = clampf(c.value, 0.0f, kMaxTimeScale);
      world.easeTicksTotal = static_cast<uint32_t>(ease * static_cast<float>(kTickRate) + 0.5f);
      world.easeTicksLeft = world.easeTicksTotal;
      if (world.easeTicksTotal == 0) world.timeScale = world.timeScaleTarget;
      break;
    }
    case CommandType::PlaceBuilding:
      if (!runOver(world, c)) placeBuilding(world, c.slot, c.id, c.value);
      break;
    case CommandType::PlaceSatellite:  // M6.1
      if (!runOver(world, c)) placeSatellite(world, c.slot, c.id);
      break;
    case CommandType::SellSatellite:  // M6.1
      if (!runOver(world, c)) sellSatellite(world, c.slot);
      break;
    case CommandType::SellBuilding:
      if (!runOver(world, c)) sellBuilding(world, c.slot);
      break;
    case CommandType::SetAim:
      if (!runOver(world, c)) setAim(world, c.slot, c.value);
      break;
    case CommandType::SetTargeting:
      if (!runOver(world, c)) setTargeting(world, c.slot, c.mode);
      break;
    case CommandType::UpgradeBuilding:  // M2.2
      if (!runOver(world, c)) upgradeBuilding(world, c.slot, c.id);
      break;
    case CommandType::ActivateBuilding:  // M2.6
      if (!runOver(world, c)) activateBuilding(world, c.slot);
      break;
    case CommandType::DebugDamageEnemyPlanet:  // M4.2
      if (!runOver(world, c) && c.slot >= 0 && isFinite(c.value))
        damageEnemyPlanet(world, static_cast<uint32_t>(c.slot), c.value);
      break;
    case CommandType::ScoutEnemyPlanet:  // M4.3 (refuses itself after the run)
      scoutEnemyPlanet(world, c.slot);
      break;
    case CommandType::ContinueEndless:  // M4.4: only from the Won screen
      if (world.content != nullptr && !continueEndless(world)) {
        world.emit(EventType::CommandRejected, -1, static_cast<int32_t>(RejectReason::WrongPhase),
                   static_cast<float>(static_cast<int>(c.type)));
      }
      break;
    case CommandType::SelectWeapon:  // M5.1 (refuses itself after the first wave)
      selectWeapon(world, c.id);
      break;
    case CommandType::FireWeapon:
      if (!runOver(world, c)) fireWeapon(world, isFinite(c.value) ? c.value : 0.0f, isFinite(c.value2) ? c.value2 : 0.0f);
      break;
    case CommandType::UnlockWeaponNode:
      if (!runOver(world, c)) unlockWeaponNode(world, c.slot, c.id);
      break;
    case CommandType::DebugGrantSkillPoints:
      if (world.content != nullptr && c.id > 0 && c.id <= 100) grantSkillPoints(world, static_cast<uint32_t>(c.id));
      break;
    case CommandType::MarkTarget:  // M5.8
      if (!runOver(world, c) && isFinite(c.value) && isFinite(c.value2))
        markTarget(world, c.value, c.value2, static_cast<float>(c.id > 0 ? c.id : 0));
      break;
    case CommandType::SetWeaponAltitude:  // M5.9
      if (!runOver(world, c) && isFinite(c.value)) setWeaponAltitude(world, c.value);
      break;
    case CommandType::FireWeaponAt:  // M5.9
      if (!runOver(world, c) && isFinite(c.value) && isFinite(c.value2))
        fireWeaponAt(world, c.value, c.value2, static_cast<float>(c.id > 0 ? c.id : 0));
      break;
    case CommandType::CollectMote:  // light motes
      if (!runOver(world, c) && !collectMote(world, static_cast<uint32_t>(c.id < 0 ? 0 : c.id))) {
        world.emit(EventType::CommandRejected, c.id, static_cast<int32_t>(RejectReason::NoTarget),
                   static_cast<float>(static_cast<int>(c.type)));
      }
      break;
    case CommandType::PickCard:  // M5.6
      if (!runOver(world, c)) pickCard(world, c.id, c.slot);
      break;
    case CommandType::SelectAbility:  // M5.4 (refuses itself after the first wave)
      selectAbility(world, c.id);
      break;
    case CommandType::ActivateAbility:
      if (!runOver(world, c)) {
        const bool aimed = c.mode == 1 && isFinite(c.value) && isFinite(c.value2);  // M5.5
        activateAbility(world, aimed, aimed ? c.value : 0.0f, aimed ? c.value2 : 0.0f);
      }
      break;
    case CommandType::StartWave:
      if (world.content != nullptr && !startWave(world)) {
        world.emit(EventType::CommandRejected, -1, static_cast<int32_t>(RejectReason::WrongPhase),
                   static_cast<float>(static_cast<int>(c.type)));
      }
      break;
    case CommandType::None:
    case CommandType::Count:
      break;
  }
}

}  // namespace

void applyCommands(World& world, float /*dt*/) {
  Command c;
  while (world.commands.popDue(world.tick, c)) {
    apply(world, c);
    digest(world, c);
    if (world.recordCommands) {
      c.tick = world.tick;  // the tick it really applied on
      world.commandLog.push_back(c);
    }
  }

  // Ease the time scale in real ticks (so it also works from and to pause), smoothstep.
  if (world.easeTicksLeft > 0) {
    --world.easeTicksLeft;
    if (world.easeTicksLeft == 0) {
      world.timeScale = world.timeScaleTarget;
    } else {
      const float t = 1.0f - static_cast<float>(world.easeTicksLeft) /
                                 static_cast<float>(world.easeTicksTotal);
      const float s = t * t * (3.0f - 2.0f * t);
      world.timeScale = world.timeScaleFrom + (world.timeScaleTarget - world.timeScaleFrom) * s;
    }
  }
  world.dt = kFixedDt * world.timeScale;
}

void advanceClock(World& world, float dt) { world.simTime += static_cast<double>(dt); }

}  // namespace orbitfall
