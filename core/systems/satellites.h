#pragma once
// M6.1 space layer (Daniele, 2026-12-19: "all of the content is on the
// planet"). The home planet has a ring of `orbitSlots` satellite slots above
// its surface (PlanetDef::orbitSlots, World::orbit). They turn with the planet
// (geostationary), so rotation places them: under a lane, in the sun beam, or
// in an Eclipser's shadow. Each satellite works at full strength while lit
// (pointLit at its own position, the M5.9 rule) and at `darkMult` otherwise,
// so the space layer chases the light like the ground (PLAN §5.4). The slot
// count is the satellite limit (DESIGN Q7 default: orbital capacity per
// planet). Satellites are never destroyed (Q32). Kinds: content.h SatelliteDef.
#include <cstdint>

namespace orbitfall {

struct World;

// PlaceSatellite: any phase before the run ends. Rejects InvalidSlot (no such
// orbit slot), InvalidBuilding (unknown satellite), Occupied, Unaffordable
// (value = cost). Pays the cost; emits SatellitePlaced.
bool placeSatellite(World& world, int32_t orbitSlot, int32_t satellite);
// SellSatellite: InvalidSlot, EmptySlot. Refunds cost x planet sellRefund;
// emits SatelliteSold.
bool sellSatellite(World& world, int32_t orbitSlot);

// Light state of orbit slot k's position right now.
bool orbitSlotLit(const World& world, uint32_t k);
// World position of orbit slot k.
void orbitSlotPosition(const World& world, uint32_t k, float& x, float& y);

// Pipeline system, after spatialRebuild: refreshes each satellite's light;
// during a wave Lasers recharge (x darkMult in the dark) and shoot the
// nearest enemy in reach, Fields slow every enemy inside them; Sails set
// World::satelliteIncomePerSecond (paid by `income`).
void satellites(World& world, float dt);

}  // namespace orbitfall
