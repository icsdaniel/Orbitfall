#pragma once
// M4.4 endless and wave-set loops. A run's waves loop over its wave set when
// they run out and the run is not won:
//   - in endless, after the player chose "Continue" on the Won screen
//     (ContinueEndless command);
//   - in a sector run (M4.2) whose enemy planets outlive the last wave: only
//     destroying every planet wins there.
// Loop n (0 = the first pass) scales every spawn entry's count by
// countMultPerLoop^n and the enemies' toughness by hpMultPerLoop^n
// (rules.endless). Toughness divides the damage an enemy takes (shield and
// every layer alike), so layer pops, landing damage and HP bars keep their
// meaning. The spawner and the forecast read the same helpers.
#include <cstdint>

#include "content/content.h"

namespace orbitfall {

struct World;

// countMultPerLoop^loop and hpMultPerLoop^loop (1 for loop 0).
float loopCountMult(const RulesDef& rules, uint32_t loop);
float loopHpMult(const RulesDef& rules, uint32_t loop);

// Units a spawn entry of `count` sends in loop `loop` (count itself in loop
// 0; otherwise rounded, at least 1, at most 65535).
int loopSpawnCount(const RulesDef& rules, int count, uint32_t loop);
// The same for the world's current loop.
int spawnCountNow(const World& world, int count);

// True when the waves start over after the last one instead of the run being
// won: in endless, or in a run with a sector.
bool wavesLoop(const World& world);

// Moves past the last wave into the next loop (waveIndex 0, waveLoop + 1,
// toughness updated, M4.3 scouting shifted back by one wave set). Emits nothing.
void nextLoop(World& world);

// --- M4.7 enrage (rules.enrage, run pacing) ---
// A sector run that outlasts its pacing target enrages: wave number n of the
// run (1-based, every loop counted) is enraged by max(0, n - afterWaves)
// steps while enemy planets live (never in endless, never without a sector,
// never when afterWaves is 0). Each step multiplies the living planets'
// budget counts by countMultPerWave and enemy toughness by
// toughnessMultPerWave. The forecast and the spawner read the same helpers.

// The run's 1-based wave number of wave `index`, `loopsAhead` loops past the
// current one.
uint32_t runWaveNumber(const World& world, size_t index, uint32_t loopsAhead = 0);
// Waves after which this run enrages (0 = never).
int enrageAfterWaves(const World& world);
// Enrage steps of wave `index`, `loopsAhead` loops on (0 = not enraged).
uint32_t enrageSteps(const World& world, size_t index, uint32_t loopsAhead = 0);
// countMultPerWave^steps and toughnessMultPerWave^steps.
float enrageCountMult(const RulesDef& rules, uint32_t steps);
float enrageToughnessMult(const RulesDef& rules, uint32_t steps);
// Toughness of wave `index` in the current loop: the loop's times its enrage.
float waveToughness(const World& world, size_t index);

// M4.4 win: called when an enemy planet dies. With every planet of the sector
// dead the run is Won (Victory, a = wave index) whatever wave it is.
void checkSectorVictory(World& world);

// ContinueEndless: only from Phase::Won. Clears what was left in the sky,
// starts the next loop in endless and returns to the intermission. False
// (nothing happens) in any other phase.
bool continueEndless(World& world);

}  // namespace orbitfall
