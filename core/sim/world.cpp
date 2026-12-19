#include "sim/world.h"

#include "sim/hash.h"
#include "sim/mathx.h"
#include "systems/cards.h"
#include "systems/sectors.h"
#include "systems/sun.h"
#include "systems/waves.h"

namespace orbitfall {
namespace {
constexpr uint32_t kGridCellsPerSide = 64;
}

void World::emit(EventType type, int32_t a, int32_t b, float x, float y, float value) {
  Event e;
  e.tick = tick;
  e.type = type;
  e.a = a;
  e.b = b;
  e.x = x;
  e.y = y;
  e.value = value;
  events.push(e);
}

void initWorld(World& world, const SimConfig& config) {
  world.seed = config.seed;
  world.tick = 0;
  world.simTime = 0.0;
  world.dt = 0.0f;
  world.timeScale = 1.0f;
  world.timeScaleFrom = 1.0f;
  world.timeScaleTarget = 1.0f;
  world.easeTicksLeft = 0;
  world.easeTicksTotal = 0;
  world.rotateInput = 0.0f;
  world.content = config.content;
  world.planet = nullptr;
  world.sun = nullptr;
  world.sunPath = nullptr;
  world.waveSet = nullptr;
  if (const ContentDB* db = config.content) {
    const bool hasSet = config.waveSet >= 0 && config.waveSet < static_cast<int>(db->waveSets.size());
    int planet = hasSet ? db->waveSets[static_cast<size_t>(config.waveSet)].planet : config.planet;
    if (hasSet && config.planetOverride != kNoIndex && db->planet_fits_wave_set(config.waveSet, config.planetOverride)) {
      planet = config.planetOverride;  // M2.8: the player's home planet
    }
    if (planet >= 0 && planet < static_cast<int>(db->planets.size())) {
      world.planet = &db->planets[static_cast<size_t>(planet)];
      // M4.5: a wave set with extra lanes plays on its host copy of the planet.
      if (hasSet) world.planet = db->waveSets[static_cast<size_t>(config.waveSet)].host(db->planets, planet);
    }
    if (hasSet) world.waveSet = &db->waveSets[static_cast<size_t>(config.waveSet)];
    const int sun = hasSet ? db->waveSets[static_cast<size_t>(config.waveSet)].sun : config.sun;
    if (sun >= 0 && sun < static_cast<int>(db->suns.size())) {
      world.sun = &db->suns[static_cast<size_t>(sun)];
      world.sunPath = &sunPathFor(world.sun->type);
    }
  }
  world.sunBearing = world.sun ? wrapTau(world.sun->start) : 0.0f;
  world.lightMult = 1.0f;
  rollWaveSpawns(world, config.seed);  // M4.3: from its own seeded stream, not world.rng
  size_t maxSpawns = 0;
  if (world.waveSet != nullptr) {
    for (size_t w = 0; w < world.waveSet->waves.size(); ++w) {
      if (world.waveSpawns(w).size() > maxSpawns) maxSpawns = world.waveSpawns(w).size();
    }
    if (!world.waveSet->waves.empty()) world.lightMult = world.waveSet->waves[0].lightMult;
  }
  world.spawned.assign(maxSpawns, 0);
  size_t maxVolleys = 0;  // M2.10
  if (world.waveSet != nullptr) {
    for (const WaveDef& wave : world.waveSet->waves) {
      if (wave.volleys.size() > maxVolleys) maxVolleys = wave.volleys.size();
    }
  }
  world.volleysSpawned.assign(maxVolleys, 0);
  world.waveTime = 0.0f;
  world.intermissionTime = 0.0f;
  world.commandLog.clear();
  // The log grows with the player's actions, never per entity; reserving here
  // keeps a normal run free of allocations.
  world.commandLog.reserve(config.commandLogCapacity);
  world.beamStrength = world.sun ? world.sun->baseStrength : 0.0f;
  world.incomePerSecond = 0.0f;
  world.drillIncomePerSecond = 0.0f;  // M2.7
  world.instability = world.instabilityLoad = world.cooling = 0.0f;
  world.planetRotation = 0.0f;
  world.planetAngVel = 0.0f;
  world.planetHp = world.planet ? world.planet->hp : 0.0f;
  world.planetHpMax = world.planetHp;
  // A wave set starts between waves; a sandbox world just runs.
  world.phase = world.waveSet != nullptr ? Phase::Intermission : Phase::Wave;
  world.waveIndex = 0;
  world.enemiesSpawned = 0;
  world.weakPointHits = 0;
  world.bodyHits = 0;
  world.stardust = world.planet ? world.planet->startStardust : 0.0f;
  if (world.waveSet != nullptr && world.waveSet->startStardust >= 0.0f) world.stardust = world.waveSet->startStardust;
  world.slots.assign(world.planet ? static_cast<size_t>(world.planet->slots) : 0, BuildingSlot());
  world.elevated.assign(world.planet && world.planet->elevatedLayer ? world.slots.size() : 0,
                        BuildingSlot());
  world.slotTargets.assign(world.siteCount(), kInvalidIndex);
  world.auraLinks.clear();
  world.auraLinks.reserve(world.siteCount() * 4);
  world.beams.clear();
  world.beams.reserve(world.siteCount() * 2);  // M2.6: one beam per site (+ M2.11 merged beams)
  world.focus.clear();
  world.focus.reserve(kMaxFocusPoints);  // M2.11
  world.channel = 0.0f;
  world.rng.seed(config.seed);
  world.orbitClock = 0.0f;  // M4.6
  world.orbitSpan = 0.0f;
  initSector(world);  // M4.2: after the RNG is seeded (layout jitter draws from it)
  for (SiegeShell& shell : world.siegeShells) shell = SiegeShell();  // M4.4
  world.siegeShellsFired = 0;
  world.waveLoop = 0;
  world.endless = false;
  world.enemyToughness = 1.0f;
  world.weapon = WeaponState();  // M5.1
  world.ability = AbilityState();  // M5.4
  // M5.6 XP and cards: the offers draw from a stream of their own.
  world.xp = 0.0f;
  world.level = 1;
  world.pendingLevels = 0;
  world.cardOfferCount = 0;
  for (int16_t& o : world.cardOffer) o = -1;
  world.cardStacks.assign(config.content ? config.content->cards.size() : 0, 0);
  world.cardUnlocked.assign(world.cardStacks.size(), 0);
  world.cardRng.seed(config.seed ^ 0xCA4D5EEDu);
  for (OrbitSlot& o : world.orbit) o = OrbitSlot();  // M6.1
  world.orbitSlotCount = world.planet != nullptr
                             ? static_cast<uint32_t>(world.planet->orbitSlots < 0 ? 0 : world.planet->orbitSlots)
                             : 0u;
  if (world.orbitSlotCount > kMaxOrbitSlots) world.orbitSlotCount = kMaxOrbitSlots;
  world.satellitesPlaced = 0;
  world.satelliteIncomePerSecond = 0.0f;
  for (Mote& m : world.motes) m = Mote();  // light motes
  world.moteTimer = 0.0f;
  world.moteSerial = 0;
  world.motesCollected = 0;
  world.moteRng.seed(config.seed ^ 0x40735EEDu);
  recomputeCardMods(world);
  world.commandsApplied = 0;
  world.commandDigest = 0;
  // Re-reserve only when the capacity changes, so a restart does not allocate.
  if (world.enemies.capacity != config.enemyCapacity) world.enemies.reserve(config.enemyCapacity);
  world.enemies.clear();
  world.enemies.overflowCount = 0;
  if (world.projectiles.capacity != config.projectileCapacity) {
    world.projectiles.reserve(config.projectileCapacity);
  }
  world.projectiles.clear();
  world.projectiles.overflowCount = 0;
  if (world.falling.capacity != config.fallingCapacity) world.falling.reserve(config.fallingCapacity);  // M2.10
  world.falling.clear();
  world.falling.overflowCount = 0;
  // The grid covers the furthest spawn point; cells are a fixed fraction of it.
  world.maxEnemyRadius = 0.0f;
  float extent = world.planet ? world.planet->radius * 2.0f : 1.0f;
  if (const ContentDB* db = config.content) {
    if (db->rules.spawnRadius > extent) extent = db->rules.spawnRadius;
    for (const EnemyDef& def : db->enemies) {
      if (def.size > world.maxEnemyRadius) world.maxEnemyRadius = def.size;
      if (def.hasHover && def.hover.spawnRadius > extent) extent = def.hover.spawnRadius;
    }
  }
  const float halfExtent = extent * 1.05f;
  if (world.grid.items.size() != config.enemyCapacity || world.grid.cols != kGridCellsPerSide ||
      world.grid.minX != -halfExtent) {
    world.grid.configure(halfExtent, kGridCellsPerSide, config.enemyCapacity);
  }
  world.grid.count = 0;
  if (world.shade.size() != config.enemyCapacity) world.shade.assign(config.enemyCapacity, ShadeInterval());
  world.shadeCount = 0;
  world.commands.clear();
  world.commands.reserve(config.commandCapacity);
  world.events.clear();
  world.events.totalEmitted = 0;
  world.events.reserve(config.eventCapacity);
}

void initWorld(World& world, const ContentDB& content, uint32_t waveSet, uint64_t seed, int planet) {
  SimConfig config;
  config.seed = static_cast<uint32_t>(seed ^ (seed >> 32));
  config.content = &content;
  config.waveSet = static_cast<int>(waveSet);
  config.planetOverride = planet;
  initWorld(world, config);
}

uint64_t hashWorld(const World& world) {
  Hasher h;
  h.add(world.seed);
  h.add(world.tick);
  h.add(world.simTime);
  h.add(world.dt);
  h.add(world.timeScale);
  h.add(world.timeScaleFrom);
  h.add(world.timeScaleTarget);
  h.add(world.easeTicksLeft);
  h.add(world.easeTicksTotal);
  h.add(world.rotateInput);
  h.add(world.planetRotation);
  h.add(world.planetAngVel);
  h.add(world.sunBearing);
  h.add(world.lightMult);
  h.add(world.planetHp);
  h.add(world.phase);
  h.add(world.waveIndex);
  h.add(world.enemiesSpawned);
  h.add(world.weakPointHits);
  h.add(world.bodyHits);
  h.add(world.waveTime);
  h.add(world.intermissionTime);
  h.array(world.spawned.data(), world.spawned.size());
  h.array(world.volleysSpawned.data(), world.volleysSpawned.size());
  h.add(world.stardust);
  for (uint32_t s = 0; s < world.siteCount(); ++s) {
    const BuildingSlot& b = world.site(s);
    h.add(b.type);
    h.add(b.mode);
    h.add(b.flags);
    h.add(b.aimOffset);
    h.add(b.cooldown);
    h.add(b.anchor);
    for (const uint8_t t : b.tiers) h.add(t);  // M2.2
    h.add(b.energy);
    h.add(b.charge);
    h.add(b.heat);      // M2.7
    h.add(b.overheat);  // M2.7
    h.add(b.missAcc);  // M2.6
    h.add(b.ramp);
    h.add(b.beamTarget);
    h.add(b.activeCooldown);
    h.add(b.activeTime);
  }
  h.array(world.rng.s, 4);
  h.add(world.commandsApplied);
  h.add(world.commandDigest);
  h.add(world.events.totalEmitted);
  world.enemies.hashInto(h);
  world.projectiles.hashInto(h);
  world.falling.hashInto(h);
  // M4.2: only runs with a sector hash it, so other runs keep their hashes.
  if (world.enemyPlanetCount > 0) h.add(world.enemyPlanetCount);
  for (uint32_t i = 0; i < world.enemyPlanetCount; ++i) {
    const EnemyPlanetState& p = world.enemyPlanets[i];
    h.add(p.def);
    h.add(p.lane);
    h.add(p.x);
    h.add(p.y);
    h.add(p.hp);
    h.add(p.shield);
    h.add(p.alive);
    h.add(p.scoutedThrough);  // M4.3
    h.add(p.calm);  // M4.5
    h.add(p.spawnMult);
    // M4.6: only planets with moons hash them, so older sectors keep their hashes.
    if (world.content != nullptr && world.content->enemyPlanets[static_cast<size_t>(p.def)].moonCount > 0)
      for (const float m : p.moonHp) h.add(m);
  }
  bool orbits = false;  // M4.6: the orbit clock matters (and is hashed) only with a Comet
  for (uint32_t i = 0; i < world.enemyPlanetCount && world.content != nullptr; ++i)
    orbits = orbits || world.content->enemyPlanets[static_cast<size_t>(world.enemyPlanets[i].def)].orbitSpeed != 0.0f;
  if (orbits) {
    h.add(world.orbitClock);
    h.add(world.orbitSpan);
  }
  if (world.rolledFromTables) {  // M4.3: only runs with planet budgets, so other runs keep their hashes
    for (const SpawnDef& sp : world.rolledSpawns) {
      h.add(sp.lane);
      h.add(sp.enemy);
      h.add(sp.count);
    }
  }
  // M4.4: hashed only once a shell has flown or the waves have looped, so
  // older runs keep their hashes.
  if (world.motesCollected > 0) {  // light motes: hashed once one was collected
    h.add(world.motesCollected);
    h.add(world.moteSerial);
    h.add(world.moteTimer);
    h.array(world.moteRng.s, 4);
    for (const Mote& m : world.motes) {
      h.add(m.active);
      h.add(m.x);
      h.add(m.y);
      h.add(m.ttl);
      h.add(m.value);
      h.add(m.id);
    }
  }
  if (world.satellitesPlaced > 0) {  // M6.1: hashed once a satellite was placed
    h.add(world.satellitesPlaced);
    for (uint32_t k = 0; k < world.orbitSlotCount; ++k) {
      h.add(world.orbit[k].type);
      h.add(world.orbit[k].cooldown);
    }
  }
  if (world.siegeShellsFired > 0) {
    h.add(world.siegeShellsFired);
    for (const SiegeShell& shell : world.siegeShells) {
      if (!shell.active) continue;
      h.add(shell.x);
      h.add(shell.y);
      h.add(shell.vx);
      h.add(shell.vy);
      h.add(shell.damage);
      h.add(shell.planet);
    }
  }
  hashWeapon(world, h);  // M5.1
  hashAbility(world, h);  // M5.4
  // M5.6 XP and cards.
  h.add(world.xp);
  h.add(world.level);
  h.add(world.pendingLevels);
  h.add(world.cardOfferCount);
  for (const int16_t o : world.cardOffer) h.add(o);
  h.array(world.cardStacks.data(), world.cardStacks.size());
  h.array(world.cardUnlocked.data(), world.cardUnlocked.size());
  h.array(world.cardRng.s, 4);
  h.add(world.planetHpMax);
  if (world.waveLoop > 0 || world.endless) {
    h.add(world.waveLoop);
    h.add(world.endless);
  }
  return h.state;
}

}  // namespace orbitfall
