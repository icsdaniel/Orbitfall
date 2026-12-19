#pragma once
// Light motes (Daniele, 2026-12-19): small sparks of light pop up in the sky
// during waves and a tap collects one for a little stardust. They appear only
// inside the sun beam, between the planet and the sun, so they drift with the
// light like everything else (chase the light, PLAN §5.4). Numbers in
// rules.json "motes"; spawns draw from World::moteRng, a stream of their own,
// so a run without collections plays and hashes exactly as before.
#include <cstdint>

namespace orbitfall {

struct World;

// System: while a wave runs, counts down to the next spawn (everyMin..everyMax
// seconds), spawns a mote in the beam at distMin..distMax above the surface
// (at most maxAlive at once) and fades motes whose lifetime ran out. Between
// waves no mote is alive.
void motes(World& world, float dt);

// CollectMote: pays the mote's value in stardust, removes it and emits
// MoteCollected. False when no living mote has that id.
bool collectMote(World& world, uint32_t id);

}  // namespace orbitfall
