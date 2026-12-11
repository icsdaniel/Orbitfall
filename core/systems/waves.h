#pragma once
// M1.9 waves (sim part): the run flow and the forecast.
//
// Flow: a run on a wave set starts in Phase::Intermission. The sim is frozen
// there (no sun drift, enemies, shots or income) but still accepts build,
// sell, aim and rotate. StartWave begins wave `waveIndex`; its spawns are
// spread evenly over spawnSeconds per entry. When everything has spawned and
// no enemy is left the wave is cleared: WaveCleared, then the next
// intermission, or Victory after the last wave.
#include <cstdint>
#include <vector>

#include "sim/commands.h"
#include "sim/world.h"

namespace orbitfall {

// Starts the next wave. False (nothing happens) outside an intermission.
bool startWave(World& world);

// Sim time into the wave at which unit `k` (0-based) of a spawn entry with
// `count` units appears. The spawner and the forecast both use this.
inline float spawnTime(const WaveDef& wave, int count, int k) {
  return count > 0 ? wave.spawnSeconds * static_cast<float>(k) / static_cast<float>(count) : 0.0f;
}

// --- forecast (BRIEF §4.8; "the forecast never lies") ---

struct ForecastEntry {
  int lane = kNoIndex;       // lane index on the planet (kNoIndex for a volley)
  int source = kNoIndex;     // M4.3: index into World::enemyPlanets that sends it (kNoIndex: none)
  float laneBearing = 0.0f;  // rad, world angle the lane (or volley) comes in from
  int enemy = kNoIndex;      // index into ContentDB::enemies (kNoIndex for a volley)
  int count = 0;             // -1 when this wave is not shown exactly (and its planet is not scouted)
  bool shadowCaster = false;
  // M2.10: a volley of falling objects has falling >= 0 (index into
  // ContentDB::falling) and its bearing spread; an enemy that drops falling
  // objects (Bomber) names them in `drops`.
  int falling = kNoIndex;
  float spread = 0.0f;  // rad, +- around laneBearing
  int drops = kNoIndex;
  // M4.5: a veiled planet's lane before it is scouted: one entry per wave for
  // the whole lane, enemy kNoIndex, count -1 (the client shows "?" and no
  // bearing). `boss` marks an entry whose enemy is a boss.
  bool hidden = false;
  bool boss = false;
  // M4.6: a Shipyard's big launch (its count is always shown: it is not
  // rolled), and for a Comet's lane the turn its bearing makes over the
  // wave's spawn window (laneBearing is where it starts).
  bool bigLaunch = false;
  float laneSweep = 0.0f;
};

struct WaveForecast {
  int wave = 0;  // 1-based wave number
  int loop = 0;  // M4.4: wave-set loop it belongs to (0 = first pass; counts are scaled for it)
  // M4.7: enrage steps of this wave (0 = calm; its budget counts include them)
  // and the toughness its enemies get (loop x enrage; damage taken is divided by it).
  int enrage = 0;
  float toughness = 1.0f;
  float lightMult = 1.0f;
  bool exact = false;                  // counts and ghost arcs are given
  std::vector<ForecastEntry> entries;  // empty beyond the icon range: light level only
  // Pairs of world angles [a0, a1]: where each hovering shadow caster of an
  // exact wave is expected to park its shadow, from the sun's path up to its
  // arrival and the panels as they stand now.
  std::vector<float> eclipserGhostArcs;
};

// The forecast of wave `index` (0-based): its spawns (from World::rolledSpawns)
// on open lanes and its volleys when `icons`; counts when `exact` or, per entry,
// when its planet is scouted through that wave (M4.3); ghost arcs when `ghosts`.
// M4.4: `loopsAhead` = how many wave-set loops past the current one it lies;
// counts are scaled for that loop (systems/endless.h).
WaveForecast forecastWave(const World& world, size_t index, bool exact, bool icons, bool ghosts,
                          uint32_t loopsAhead = 0);

// Up to `count` upcoming waves: from the next wave in an intermission, from
// the one after the current wave during a wave. Reads the same WaveDef data as
// the spawner. How far ahead waves are exact / icons comes from the first
// upcoming wave's forecast block.
std::vector<WaveForecast> forecast(const World& world, int count);

// M2.10: one forecast entry per volley of `wave` (count -1 unless `exact`).
void appendVolleyEntries(const WaveDef& wave, bool exact, std::vector<ForecastEntry>& out);

// M4.5: units spawn entry `spawn` of wave `index` sends `loopsAhead` loops past
// the current one: the M4.4 loop scaling, then (budget entries only) its
// planet's Hive spawn multiplier: the one fixed at wave start when `live` (the
// wave in flight), else the one its HP gives now (what the next wave start
// will fix), times the M4.7 enrage count multiplier of that wave.
int entryCount(const World& world, const SpawnDef& spawn, size_t index, uint32_t loopsAhead, bool live);

// --- M4.3 weighted spawn tables ---

// Draws one unit from `def`'s spawn table: the index of the table row,
// chosen with probability weight / total weight. -1 for an empty table.
int rollSpawnTable(const EnemyPlanetDef& def, Rng& rng);

// Fills World::rolledSpawns for the run's wave set: authored entries copied,
// each "fromPlanet" budget rolled unit by unit from its planet's table with a
// stream seeded from `seed` (so world.rng and every older run are untouched).
void rollWaveSpawns(World& world, uint32_t seed);

// --- replay ---

// Runs a fresh world on `config` with `log` for `ticks` ticks and returns the
// state hash. With world.commandLog of a finished run this reproduces its hash.
uint64_t replayHash(const SimConfig& config, const std::vector<Command>& log, uint32_t ticks);

}  // namespace orbitfall
