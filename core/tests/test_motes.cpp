// Light motes on tiny worlds: they spawn only while a wave runs, inside the
// sun beam at the rules' distance, never more than maxAlive at once, fade
// after their lifetime, and CollectMote pays their value once. Spawns draw
// from a stream of their own, so a run nobody collects in keeps its hash and
// world.rng; equal seeds and commands give equal motes.
#include <cmath>

#include "doctest/doctest.h"
#include "sim/sim.h"
#include "systems/motes.h"
#include "systems/sun.h"
#include "tiny_content.h"

using namespace orbitfall;
using namespace orbitfall_test;

namespace {

ContentDB moteContent(bool enabled = true) {
  ContentDB db = tinyContent();
  db.rules.motes.enabled = enabled;
  db.rules.motes.everyMin = 1.0f;
  db.rules.motes.everyMax = 2.0f;
  db.rules.motes.lifetime = 3.0f;
  db.rules.motes.value = 5.0f;
  db.rules.motes.distMin = 50.0f;
  db.rules.motes.distMax = 150.0f;
  db.rules.motes.maxAlive = 2;
  return db;
}

uint32_t alive(const World& w) {
  uint32_t n = 0;
  for (const Mote& m : w.motes) n += m.active ? 1u : 0u;
  return n;
}

void stepSeconds(Sim& sim, float seconds) {
  const int ticks = static_cast<int>(seconds * 30.0f);
  for (int t = 0; t < ticks; ++t) sim.step();
}

}  // namespace

TEST_CASE("light motes spawn in the beam, capped, and fade") {
  const ContentDB db = moteContent();
  Sim sim(sandboxConfig(db, 7));
  World& w = sim.world();
  REQUIRE(w.phase == Phase::Wave);
  uint32_t maxSeen = 0;
  uint32_t lastSerial = 0;
  for (int t = 0; t < 30 * 40; ++t) {
    sim.step();
    maxSeen = alive(w) > maxSeen ? alive(w) : maxSeen;
    for (const Mote& m : w.motes) {
      if (!m.active || m.id <= lastSerial) continue;
      // New this tick: in the beam, between the planet and the sun.
      const float dist = std::sqrt(m.x * m.x + m.y * m.y);
      CHECK(dist >= w.planet->radius + 0.0f);
      CHECK(dist <= w.planet->radius + 150.0f + w.beamWidth());
      const float along = m.x * std::cos(w.sunBearing) + m.y * std::sin(w.sunBearing);
      const float across = -m.x * std::sin(w.sunBearing) + m.y * std::cos(w.sunBearing);
      CHECK(along >= w.planet->radius + 50.0f - 1.0f);
      CHECK(std::fabs(across) <= 0.5f * w.beamWidth() + 0.01f);
      CHECK(m.value == doctest::Approx(5.0f));
      CHECK(m.ttl <= 3.0f);
    }
    lastSerial = w.moteSerial;
  }
  CHECK(w.moteSerial >= 10);  // ~one every 1.5 s over 40 s, less the capped ones
  CHECK(maxSeen == 2);
  // Every mote fades: none outlives its lifetime.
  for (const Mote& m : w.motes) CHECK((!m.active || m.ttl > 0.0f));
}

TEST_CASE("collecting a mote pays its value once") {
  const ContentDB db = moteContent();
  Sim sim(sandboxConfig(db, 3));
  World& w = sim.world();
  for (int t = 0; t < 30 * 10 && alive(w) == 0; ++t) sim.step();
  REQUIRE(alive(w) > 0);
  uint32_t id = 0;
  for (const Mote& m : w.motes)
    if (m.active) id = m.id;
  const float before = w.stardust;
  w.events.clear();
  sim.push(cmd::collectMote(w.tick, id));
  sim.step();
  CHECK(w.stardust >= before + 5.0f - 0.001f);
  CHECK(w.motesCollected == 1);
  bool event = false;
  for (const Event& e : w.events.items) event = event || (e.type == EventType::MoteCollected && e.a == static_cast<int32_t>(id));
  CHECK(event);
  for (const Mote& m : w.motes) CHECK((!m.active || m.id != id));
  // Twice, or an unknown id: refused, nothing paid.
  const float after = w.stardust;
  w.events.clear();
  sim.push(cmd::collectMote(w.tick, id));
  sim.push(cmd::collectMote(w.tick, 9999));
  sim.step();
  CHECK(w.stardust <= after + 0.5f);  // only the tick's income, never a mote
  int rejected = 0;
  for (const Event& e : w.events.items) rejected += e.type == EventType::CommandRejected ? 1 : 0;
  CHECK(rejected == 2);
}

TEST_CASE("motes only during waves, and not at all when disabled") {
  const ContentDB off = moteContent(false);
  Sim a(sandboxConfig(off, 5));
  stepSeconds(a, 20.0f);
  CHECK(a.world().moteSerial == 0);

  const ContentDB db = moteContent();
  Sim b(sandboxConfig(db, 5));
  stepSeconds(b, 10.0f);
  REQUIRE(b.world().moteSerial > 0);
  b.world().phase = Phase::Intermission;
  const uint32_t serial = b.world().moteSerial;
  b.step();
  CHECK(alive(b.world()) == 0);  // a wave's motes go with it
  b.world().phase = Phase::Intermission;
  stepSeconds(b, 10.0f);
  CHECK(b.world().moteSerial == serial);
}

TEST_CASE("motes keep the world's RNG and hash until one is collected; replays match") {
  const ContentDB on = moteContent(true);
  const ContentDB off = moteContent(false);
  Sim a(sandboxConfig(on, 11));
  Sim b(sandboxConfig(off, 11));
  stepSeconds(a, 15.0f);
  stepSeconds(b, 15.0f);
  CHECK(a.world().moteSerial > 0);
  CHECK(a.hash() == b.hash());  // nothing collected: same as a run without motes
  // Same seed, same commands: same motes, same hash after a collection.
  Sim c(sandboxConfig(on, 11));
  stepSeconds(c, 15.0f);
  uint32_t id = 0;
  for (const Mote& m : a.world().motes)
    if (m.active) id = m.id;
  if (id == 0) {
    for (int t = 0; t < 30 * 5 && id == 0; ++t) {
      a.step();
      c.step();
      for (const Mote& m : a.world().motes)
        if (m.active) id = m.id;
    }
  }
  REQUIRE(id > 0);
  a.push(cmd::collectMote(a.world().tick, id));
  c.push(cmd::collectMote(c.world().tick, id));
  stepSeconds(a, 2.0f);
  stepSeconds(c, 2.0f);
  CHECK(a.world().motesCollected == 1);
  CHECK(a.hash() == c.hash());
  CHECK(a.hash() != b.hash());
}
