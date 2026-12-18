#pragma once
// M5.6 XP, level-ups and the pick-1-of-3 cards (PLAN M5.6, DECISIONS §3).
//
// XP: a kill by damage pays the enemy's `xp` x rules.xp.killMult, a destroyed
// enemy planet rules.xp.planetKill. Level L -> L + 1 needs xpToNext(L); the
// excess carries over. Each level-up calls the M5.1 hook weaponLevelUp (a skill
// point every rules.weapons.skillPointEveryLevels-th level-up, kept in
// World::weapon), emits LevelUp (a = new level, b = skill points it earned)
// and queues one offer.
//
// Offers are drawn only between waves (the sim is frozen there, DECISIONS Q4):
// kCardOfferSize distinct eligible cards by weight from World::cardRng, a
// stream of its own seeded from the run seed. Eligible = below maxStacks and,
// for a card with prerequisites, unlocked (they were all met at some point:
// card stacks held and buildings standing). The PickCard command takes one;
// the next queued offer opens at once. Starting a wave with an offer open is
// allowed: it stays open (and pickable) and queued level-ups wait for the
// next intermission.
#include <cstdint>

#include "content/content.h"
#include "sim/world.h"

namespace orbitfall {

// XP needed to go from `level` (1-based) to the next; 0 = levelling is off.
float xpToNext(const XpRulesDef& rules, uint32_t level);

// Adds XP (kills, planets), times the xpGain card stat; level-ups happen in
// the levels system.
inline void gainXp(World& world, float amount) { world.xp += amount * world.cardMods.xpGainMult; }

// --- M5.7 card-modified numbers (every reader of these goes through here) ---
// The lit recharge speed-up of actives, shields, weapons and siege guns.
inline float lightChargeMult(const World& world) {
  return world.content != nullptr ? world.content->rules.lightChargeMult * world.cardMods.lightChargeMult : 1.0f;
}
// A Shield's arc width and full energy.
inline float shieldWidth(const World& world, const BuildingDef& def) {
  return def.shield.width * world.cardMods.shieldWidthMult;
}
inline float shieldEnergy(const World& world, const BuildingDef& def) {
  return def.shield.energy * world.cardMods.shieldEnergyMult;
}
// The planet's top spin speed and acceleration (M5.5: times a running Spin
// planet ability, Spin Overdrive).
inline float planetRotMaxSpeed(const World& world) {
  return world.planet != nullptr
             ? world.planet->rotMaxSpeed * world.cardMods.rotSpeedMult * world.ability.spinSpeedMult
             : 0.0f;
}
inline float planetRotAccel(const World& world) {
  return world.planet != nullptr
             ? world.planet->rotAccel * world.cardMods.rotSpeedMult * world.ability.spinAccelMult
             : 0.0f;
}
// Stardust a scout costs.
inline float scoutCost(const World& world) {
  return world.content != nullptr ? world.content->rules.scoutCost * world.cardMods.scoutCostMult : 0.0f;
}

// System (after waves): planetRegen heals the planet while a wave runs.
void cardRegen(World& world, float dt);

// Called when a wave is cleared: pays the interest card stat (a share of the
// banked stardust, at most rules.cards.interestCap). Returns the amount paid.
float payInterest(World& world);

// System (after abilities): level-ups, evolution unlocks (CardUnlocked, a =
// card), and the next offer while in an intermission (CardOffered, a = cards
// on offer, b = level-ups still queued).
void levels(World& world, float dt);

// PickCard: takes card `choice` (0-based) of the open offer. `expectCard`
// (a card index, or -1) guards against a stale client: the pick is refused
// when the offer holds another card there. Emits CardPicked (a = card, b =
// stacks now) or CommandRejected (NoCardOffer: none open; InvalidChoice).
bool pickCard(World& world, int32_t choice, int32_t expectCard);

// Recomputes World::cardMods from the stacks (recomputeLayout covers the
// building stats). Called on pick and at run start.
void recomputeCardMods(World& world);

// Multiplies one site's derived multipliers by the building-stat card
// effects that match its building. Called by recomputeLayout.
void applyCardBuildingMods(const World& world, BuildingSlot& b);

// True when every prerequisite of card `card` holds right now.
bool cardRequirementsMet(const World& world, int card);

}  // namespace orbitfall

