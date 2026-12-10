// core_bench: perf checks for the sim core (M3.1).
//
//   ./build/core_bench                      run everything, compare with baseline.json
//   ./build/core_bench --only late-wave     one scenario
//   ./build/core_bench --systems            per-system breakdown
//   ./build/core_bench --update-baseline    record the current numbers as the baseline
//   ./build/core_bench --json out.json      machine-readable results (CI artifact)
//
// Exits non-zero when a scenario is more than `tolerance` (10%) slower than its
// baseline, when a fixed budget is missed, or when two repetitions of a
// scenario end on different world hashes (the stress runs double as a
// determinism check).
//
// Each scenario's number is ms per tick: every repetition replays the same
// ticks, and the result is the mean over ticks of each tick's best time (sim
// only; the top-up between ticks is not timed). Milliseconds only compare on the
// same machine, so CI does not trust baseline.json: tools/bench-compare.sh
// builds the PR and its base, runs them interleaved on one runner and gates on
// that (baseline.json is the recorded reference, and the local check).
//
// This is the only place in core/ allowed to read a clock: it times the sim,
// it never feeds it.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "content/content_loader.h"
#include "sim/rng.h"
#include "sim/sim.h"
#include "sim/world.h"
#include "stress/stress.h"
#include "systems/shadows.h"
#include "third_party/json/mini_json.h"

using namespace orbitfall;

namespace {

double nowMs() {
  using clock = std::chrono::steady_clock;
  return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

struct Options {
  std::string only;
  std::string baselinePath = ORBITFALL_BENCH_BASELINE;
  std::string jsonPath;
  bool update = false;
  bool systems = false;
  int reps = 7;
  int warmup = 30;
  int ticks = 300;
  double tolerance = -1.0;  // < 0: the baseline's own (default 0.10)
};

// --- shadows micro-bench (BRIEF §6 / M1.8, absolute budget) ----------------

double benchShadows(uint32_t& checksum) {
  const uint32_t casters = 1000, slots = 36, rounds = 2000;
  const float radius = 100.0f;
  Rng rng;
  rng.seed(42);
  std::vector<float> px(casters), py(casters), pr(casters);
  for (uint32_t i = 0; i < casters; ++i) {
    const float a = rng.range(-1.2f, 1.2f), d = rng.range(150.0f, 900.0f);
    px[i] = d * std::cos(a);
    py[i] = d * std::sin(a);
    pr[i] = rng.range(0.5f, 6.0f);  // small discs so the merge keeps many intervals
  }
  std::vector<ShadeInterval> scratch(casters);
  uint32_t shadedTotal = 0;
  double best = 1e9;
  for (int attempt = 0; attempt < 5; ++attempt) {
    shadedTotal = 0;
    const double t0 = nowMs();
    for (uint32_t round = 0; round < rounds; ++round) {
      const float sigma = 0.0005f * static_cast<float>(round);
      const float sx = std::cos(sigma), sy = std::sin(sigma);
      uint32_t n = 0;
      for (uint32_t i = 0; i < casters; ++i) {
        if (casterInterval(px[i], py[i], pr[i], sx, sy, radius, scratch[n])) ++n;
      }
      const uint32_t merged = mergeIntervals(scratch.data(), n);
      for (uint32_t s = 0; s < slots; ++s) {
        const float phi = 6.2831853f * static_cast<float>(s) / static_cast<float>(slots);
        if (std::cos(phi - sigma) > 0.0f && isShaded(scratch.data(), merged, radius * std::sin(phi - sigma))) {
          ++shadedTotal;
        }
      }
    }
    best = std::min(best, (nowMs() - t0) / rounds);
  }
  checksum = shadedTotal;
  return best;
}

// --- scenarios -------------------------------------------------------------

struct Result {
  std::string name;
  double ms = 0.0;      // mean over ticks of each tick's best time over the repetitions
  double enemies = 0.0, projectiles = 0.0, falling = 0.0;  // mean live counts
  uint64_t hash = 0;
  bool deterministic = true;
  std::vector<double> systemMs;  // best repetition, per pipeline entry
  std::vector<std::string> systemNames;
};

// One tick, system by system, as Sim::step does it.
void timedStep(Sim& sim, std::vector<double>& perSystem) {
  World& w = sim.world();
  const Pipeline& p = sim.pipeline();
  for (uint32_t i = 0; i < p.count; ++i) {
    const double t0 = nowMs();
    p.systems[i].fn(w, w.dt);
    perSystem[i] += nowMs() - t0;
  }
  ++w.tick;
}

Result runScenario(const StressSpec& spec, const ContentDB& db, const Options& opt) {
  Result r;
  r.name = spec.name;
  double best = 1e30;
  const SimConfig config = stressConfig(spec, db, 1234u);
  auto sim = std::make_unique<Sim>(config);
  StressState state;
  // Every repetition replays the same ticks (same seed), so tick k does the
  // same work each time: its best time over the repetitions drops whatever
  // the machine was doing meanwhile. The result is the mean of those bests.
  std::vector<double> tickBest(static_cast<size_t>(opt.ticks), 1e30);
  for (int rep = 0; rep < opt.reps; ++rep) {
    sim->reset(config);
    stressSetup(sim->world(), state, spec, db, 1234u);
    const Pipeline& p = sim->pipeline();
    std::vector<double> perSystem(p.count, 0.0);
    for (int t = 0; t < opt.warmup; ++t) {
      stressTopUp(sim->world(), state);
      sim->step();
    }
    double total = 0.0, en = 0.0, pr = 0.0, fa = 0.0;
    for (int t = 0; t < opt.ticks; ++t) {
      stressTopUp(sim->world(), state);
      const World& w = sim->world();
      en += w.enemies.count;
      pr += w.projectiles.count;
      fa += w.falling.count;
      const double t0 = nowMs();
      timedStep(*sim, perSystem);
      const double dt = nowMs() - t0;
      total += dt;
      tickBest[static_cast<size_t>(t)] = std::min(tickBest[static_cast<size_t>(t)], dt);
    }
    const uint64_t hash = sim->hash();
    if (rep == 0) {
      r.hash = hash;
      r.enemies = en / opt.ticks;
      r.projectiles = pr / opt.ticks;
      r.falling = fa / opt.ticks;
    } else if (hash != r.hash) {
      r.deterministic = false;
    }
    const double mean = total / opt.ticks;
    if (mean < best) {
      best = mean;
      r.systemMs.assign(perSystem.size(), 0.0);
      r.systemNames.clear();
      for (uint32_t i = 0; i < p.count; ++i) {
        r.systemMs[i] = perSystem[i] / opt.ticks;
        r.systemNames.push_back(p.systems[i].name);
      }
    }
  }
  double sum = 0.0;
  for (double t : tickBest) sum += t;
  r.ms = sum / static_cast<double>(tickBest.size());
  return r;
}

// --- baseline --------------------------------------------------------------

struct Baseline {
  bool loaded = false;
  double tolerance = 0.10;
  struct Entry {
    std::string name;
    double ms = 0.0;
  };
  std::vector<Entry> entries;
  const Entry* find(const std::string& name) const {
    for (const Entry& e : entries)
      if (e.name == name) return &e;
    return nullptr;
  }
};

Baseline loadBaseline(const std::string& path) {
  Baseline b;
  std::ifstream in(path);
  if (!in) return b;
  std::stringstream ss;
  ss << in.rdbuf();
  mini_json::Value v;
  std::string err;
  if (!mini_json::parse(ss.str(), v, err)) {
    std::fprintf(stderr, "baseline %s: %s\n", path.c_str(), err.c_str());
    return b;
  }
  if (const mini_json::Value* t = v.find("tolerance"); t && t->is_number()) b.tolerance = t->number;
  if (const mini_json::Value* sc = v.find("scenarios"); sc && sc->is_object()) {
    for (const auto& kv : sc->object) {
      Baseline::Entry e;
      e.name = kv.first;
      if (const mini_json::Value* m = kv.second.find("ms"); m && m->is_number()) e.ms = m->number;
      b.entries.push_back(e);
    }
  }
  b.loaded = true;
  return b;
}

std::string resultsJson(const std::vector<Result>& results, double tolerance, bool withSystems) {
  std::string out = "{\n";
  char buf[256];
  std::snprintf(buf, sizeof buf, "  \"tolerance\": %.2f,\n", tolerance);
  out += buf;
  out += "  \"note\": \"ms = sim ms per tick (mean of each tick's best over the repetitions), on the machine that recorded it. Locally core_bench fails when a scenario is over baseline x (1 + tolerance); CI compares the PR with its base on one runner instead (tools/bench/compare.sh). Re-record with ./build/core_bench --update-baseline (Release build) and say why in the PR.\",\n";
  out += "  \"scenarios\": {\n";
  for (size_t i = 0; i < results.size(); ++i) {
    const Result& r = results[i];
    std::snprintf(buf, sizeof buf,
                  "    \"%s\": {\"ms\": %.3f, \"enemies\": %.0f, \"projectiles\": %.0f, \"falling\": %.0f",
                  r.name.c_str(), r.ms, r.enemies, r.projectiles, r.falling);
    out += buf;
    if (withSystems) {
      out += ", \"systems\": {";
      for (size_t k = 0; k < r.systemMs.size(); ++k) {
        std::snprintf(buf, sizeof buf, "%s\"%s\": %.4f", k ? ", " : "", r.systemNames[k].c_str(), r.systemMs[k]);
        out += buf;
      }
      out += "}";
    }
    out += i + 1 < results.size() ? "},\n" : "}\n";
  }
  out += "  }\n}\n";
  return out;
}

bool writeFile(const std::string& path, const std::string& text) {
  std::ofstream out(path);
  if (!out) return false;
  out << text;
  return static_cast<bool>(out);
}

bool parseArgs(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&](const char* what) -> const char* {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "%s needs a value\n", what);
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--only") o.only = next("--only");
    else if (a == "--baseline") o.baselinePath = next("--baseline");
    else if (a == "--json") o.jsonPath = next("--json");
    else if (a == "--update-baseline") o.update = true;
    else if (a == "--systems") o.systems = true;
    else if (a == "--reps") o.reps = std::max(1, std::atoi(next("--reps")));
    else if (a == "--ticks") o.ticks = std::max(1, std::atoi(next("--ticks")));
    else if (a == "--warmup") o.warmup = std::max(0, std::atoi(next("--warmup")));
    else if (a == "--tolerance") o.tolerance = std::atof(next("--tolerance"));
    else {
      std::fprintf(stderr,
                   "usage: core_bench [--only NAME] [--systems] [--json PATH] [--baseline PATH]\n"
                   "                  [--update-baseline] [--reps N] [--ticks N] [--warmup N] [--tolerance F]\n");
      return false;
    }
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parseArgs(argc, argv, opt)) return 2;
  bool ok = true;

#ifndef NDEBUG
  std::printf("warning: core_bench built without NDEBUG; numbers are not comparable to the baseline\n");
#endif

  if (opt.only.empty() || opt.only == "shadows-1k-casters") {
    uint32_t checksum = 0;
    const double ms = benchShadows(checksum);
    const double budget = 0.2;
    const bool pass = ms < budget;
    std::printf("shadows-1k-casters: %.4f ms per tick (budget %.2f ms, checksum %u) %s\n", ms, budget, checksum,
                pass ? "OK" : "OVER BUDGET");
    ok = ok && pass;
  }

  ContentDB db;
  std::vector<std::string> errors;
  if (!load_content(ORBITFALL_CONTENT_DIR, db, errors)) {
    for (const std::string& e : errors) std::fprintf(stderr, "content: %s\n", e.c_str());
    return 1;
  }

  const Baseline baseline = loadBaseline(opt.baselinePath);
  const double tolerance = opt.tolerance >= 0.0 ? opt.tolerance : baseline.tolerance;
  if (!baseline.loaded && !opt.update) std::printf("no baseline at %s: reporting only\n", opt.baselinePath.c_str());

  std::vector<Result> results;
  for (uint32_t i = 0; i < kStressSpecCount; ++i) {
    const StressSpec& spec = kStressSpecs[i];
    if (!opt.only.empty() && opt.only != spec.name) continue;
    Result r = runScenario(spec, db, opt);
    std::printf("%-18s %8.3f ms/tick  (%.0f enemies, %.0f shots, %.0f falling; hash %016llx)",
                r.name.c_str(), r.ms, r.enemies, r.projectiles, r.falling,
                static_cast<unsigned long long>(r.hash));
    if (!r.deterministic) {
      std::printf("  NONDETERMINISTIC");
      ok = false;
    }
    if (const Baseline::Entry* e = baseline.find(r.name); e && e->ms > 0.0 && !opt.update) {
      const double change = r.ms / e->ms - 1.0;
      const bool regressed = change > tolerance;
      std::printf("  %+.1f%% vs baseline %s", change * 100.0, regressed ? "REGRESSED" : "OK");
      ok = ok && !regressed;
    } else if (baseline.loaded && !opt.update) {
      std::printf("  (not in baseline)");
    }
    std::printf("\n");
    if (opt.systems) {
      std::vector<size_t> order(r.systemMs.size());
      for (size_t k = 0; k < order.size(); ++k) order[k] = k;
      std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return r.systemMs[a] > r.systemMs[b]; });
      double systemsTotal = 0.0;  // the best repetition's tick, for the shares
      for (double ms : r.systemMs) systemsTotal += ms;
      for (size_t k : order) {
        if (r.systemMs[k] < 0.0005) continue;
        std::printf("    %-20s %8.3f ms  %5.1f%%\n", r.systemNames[k].c_str(), r.systemMs[k],
                    systemsTotal > 0.0 ? 100.0 * r.systemMs[k] / systemsTotal : 0.0);
      }
    }
    results.push_back(std::move(r));
  }

  if (!opt.jsonPath.empty() && !writeFile(opt.jsonPath, resultsJson(results, tolerance, true))) {
    std::fprintf(stderr, "could not write %s\n", opt.jsonPath.c_str());
    ok = false;
  }
  if (opt.update) {
    if (!opt.only.empty()) {
      std::fprintf(stderr, "--update-baseline records every scenario; drop --only\n");
      return 2;
    }
    if (!writeFile(opt.baselinePath, resultsJson(results, tolerance, false))) {
      std::fprintf(stderr, "could not write %s\n", opt.baselinePath.c_str());
      return 1;
    }
    std::printf("baseline written to %s\n", opt.baselinePath.c_str());
  }
  std::printf("%s\n", ok ? "core_bench: OK" : "core_bench: FAILED");
  return ok ? 0 : 1;
}
