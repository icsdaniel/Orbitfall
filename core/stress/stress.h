#pragma once
// M3.1 stress scenarios: `late-wave` and `big-swarm`, sized from the busiest
// moments of the shipped wave sets with headroom (Daniele, 2026-12-10: the
// PLAN's 100k+ loads will never happen in this game). Shared by core_bench
// (timed) and the binding's SimServer.start_stress (the in-engine stress scene).
//
// A scenario is a sandbox world on the loaded content held at a steady load:
// `stressTopUp`, called between ticks, refills the pools to their target
// counts, so every tick sees the same population however many enemies land or
// die. Stress worlds are not game runs: the planet cannot fall and there are
// no waves.
//
// Content is picked by kind and behaviour, never by id, so new content joins
// the mix without touching this file. The harness has its own RNG; the
// world's RNG is left to the systems, so a stress run is deterministic.
#include <cstdint>

#include "content/content.h"
#include "sim/rng.h"

namespace orbitfall {

struct World;
struct SimConfig;

struct StressSpec {
  const char* name;
  const char* what;       // one line for reports
  uint32_t enemies;       // live enemies kept by stressTopUp (lane enemies + hoverEnemies)
  uint32_t projectiles;   // injected shots kept in flight (tower shots come on top)
  uint32_t falling;       // live falling objects kept
  uint32_t hoverEnemies;  // Eclipsers / Bombers spawned once at setup
  bool buildings;         // fill every site with the loaded buildings
  bool laneMix;           // every lane enemy type (false: the cheapest one only)
};

extern const StressSpec kStressSpecs[];
extern const uint32_t kStressSpecCount;

// nullptr when there is no scenario called `name`.
const StressSpec* findStressSpec(const char* name);

struct StressState {
  const StressSpec* spec = nullptr;
  const ContentDB* db = nullptr;
  Rng rng;
  int laneTypes[64] = {};
  uint32_t laneTypeCount = 0;
  int hoverTypes[8] = {};
  uint32_t hoverTypeCount = 0;
  // Launchers (Carriers) and bosses: spawned once at setup with the hover
  // enemies, never by the top-up, so their children cannot grow the load as
  // content is added (the scenario measures a fixed population).
  int specialTypes[16] = {};
  uint32_t specialTypeCount = 0;
  int shotTypes[16] = {};  // buildings whose dot/shell shots are injected
  uint32_t shotTypeCount = 0;
  int fallingTypes[8] = {};
  uint32_t fallingTypeCount = 0;
};

// The sim config a scenario needs (sandbox, capacities sized to the spec).
SimConfig stressConfig(const StressSpec& spec, const ContentDB& db, uint32_t seed);

// Fills a world freshly initialised with stressConfig: buildings, enemies,
// shots and falling objects at their target counts.
void stressSetup(World& world, StressState& state, const StressSpec& spec, const ContentDB& db, uint32_t seed);

// Between ticks: refills the pools and drains the event queue.
void stressTopUp(World& world, StressState& state);

}  // namespace orbitfall
