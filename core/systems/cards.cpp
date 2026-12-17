// M5.6: XP, level-ups and level-up cards (see cards.h).
#include "systems/cards.h"

#include <cmath>

#include "systems/buildings.h"

namespace orbitfall {
namespace {

bool buildingStat(CardStat s) {
  return s == CardStat::Damage || s == CardStat::FireRate || s == CardStat::Range || s == CardStat::Income;
}

bool buildingStands(const World& world, int building) {
  const uint32_t n = world.siteCount();
  for (uint32_t s = 0; s < n; ++s)
    if (world.site(s).type == building) return true;
  return false;
}

bool eligible(const World& world, int card) {
  const CardDef& def = world.content->cards[static_cast<size_t>(card)];
  if (def.maxStacks > 0 && world.cardStacks[static_cast<size_t>(card)] >= def.maxStacks) return false;
  if (world.cardStacks[static_cast<size_t>(card)] >= kMaxCardStacks) return false;
  return !def.hasRequirements() || world.cardUnlocked[static_cast<size_t>(card)] != 0;
}

// Draws up to kCardOfferSize distinct eligible cards by weight. False when none is eligible.
bool drawOffer(World& world) {
  const std::vector<CardDef>& cards = world.content->cards;
  int16_t pool[kMaxCards];
  uint32_t count = 0;
  for (size_t c = 0; c < cards.size() && count < kMaxCards; ++c)
    if (eligible(world, static_cast<int>(c))) pool[count++] = static_cast<int16_t>(c);
  world.cardOfferCount = 0;
  for (int16_t& o : world.cardOffer) o = -1;
  for (int k = 0; k < kCardOfferSize && count > 0; ++k) {
    float total = 0.0f;
    for (uint32_t i = 0; i < count; ++i) total += cards[static_cast<size_t>(pool[i])].weight;
    float r = world.cardRng.nextFloat() * total;
    uint32_t pick = count - 1;  // rounding at the top end
    for (uint32_t i = 0; i < count; ++i) {
      r -= cards[static_cast<size_t>(pool[i])].weight;
      if (r < 0.0f) {
        pick = i;
        break;
      }
    }
    world.cardOffer[world.cardOfferCount++] = pool[pick];
    pool[pick] = pool[--count];  // without replacement (order is part of the stream, so deterministic)
  }
  return world.cardOfferCount > 0;
}

// Opens the next queued offer while the sim is between waves.
void refreshOffer(World& world) {
  while (world.cardOfferCount == 0 && world.pendingLevels > 0 && world.phase == Phase::Intermission) {
    --world.pendingLevels;
    if (drawOffer(world)) {
      world.emit(EventType::CardOffered, world.cardOfferCount, static_cast<int32_t>(world.pendingLevels));
    } else {
      world.pendingLevels = 0;  // nothing left to offer: the level-ups pay nothing
    }
  }
}

}  // namespace

float xpToNext(const XpRulesDef& rules, uint32_t level) {
  if (rules.toNext.empty() || level == 0) return 0.0f;
  const size_t n = rules.toNext.size();
  if (level - 1 < n) return rules.toNext[level - 1];
  return rules.toNext[n - 1] * std::pow(rules.growth, static_cast<float>(level - n));
}

bool cardRequirementsMet(const World& world, int card) {
  if (world.content == nullptr || card < 0 || static_cast<size_t>(card) >= world.content->cards.size()) return false;
  const CardDef& def = world.content->cards[static_cast<size_t>(card)];
  for (const CardDef::Need& need : def.requiresCards)
    if (world.cardStacks[static_cast<size_t>(need.card)] < need.stacks) return false;
  for (const int b : def.requiresBuildings)
    if (!buildingStands(world, b)) return false;
  return true;
}

void levels(World& world, float /*dt*/) {
  if (world.content == nullptr || world.cardStacks.size() != world.content->cards.size()) return;
  const XpRulesDef& rules = world.content->rules.xp;
  // Level-ups: the excess carries; a pathological XP lump still ends.
  for (int guard = 0; guard < 1000; ++guard) {
    const float need = xpToNext(rules, world.level);
    if (!(need > 0.0f) || world.xp < need) break;
    world.xp -= need;
    ++world.level;
    ++world.pendingLevels;
    const uint32_t ups = world.level - 1;
    const int32_t skill = rules.skillPointEvery > 0 && ups % static_cast<uint32_t>(rules.skillPointEvery) == 0 ? 1 : 0;
    world.skillPoints += static_cast<uint32_t>(skill);
    world.emit(EventType::LevelUp, static_cast<int32_t>(world.level), skill, 0.0f, 0.0f,
               xpToNext(rules, world.level));
  }
  // Evolutions (any card with prerequisites) unlock once and stay unlocked.
  for (size_t c = 0; c < world.content->cards.size(); ++c) {
    if (world.cardUnlocked[c] || !world.content->cards[c].hasRequirements()) continue;
    if (!cardRequirementsMet(world, static_cast<int>(c))) continue;
    world.cardUnlocked[c] = 1;
    world.emit(EventType::CardUnlocked, static_cast<int32_t>(c));
  }
  refreshOffer(world);
}

bool pickCard(World& world, int32_t choice, int32_t expectCard) {
  if (world.content == nullptr) return false;
  const float type = static_cast<float>(static_cast<int>(CommandType::PickCard));
  if (world.cardOfferCount == 0) {
    world.emit(EventType::CommandRejected, choice, static_cast<int32_t>(RejectReason::NoCardOffer), type);
    return false;
  }
  if (choice < 0 || choice >= world.cardOfferCount || (expectCard >= 0 && world.cardOffer[choice] != expectCard)) {
    world.emit(EventType::CommandRejected, choice, static_cast<int32_t>(RejectReason::InvalidChoice), type);
    return false;
  }
  const int card = world.cardOffer[choice];
  const CardDef& def = world.content->cards[static_cast<size_t>(card)];
  const uint8_t stacks = ++world.cardStacks[static_cast<size_t>(card)];
  world.cardOfferCount = 0;
  for (int16_t& o : world.cardOffer) o = -1;
  for (const CardEffect& fx : def.effects) {  // one-off effects of this pick
    if (fx.stat == CardStat::PlanetHp) {
      world.planetHpMax += fx.value;
      if (world.planetHpMax < 1.0f) world.planetHpMax = 1.0f;
      world.planetHp += fx.value;
      if (world.planetHp > world.planetHpMax) world.planetHp = world.planetHpMax;
      if (world.planetHp < 1.0f) world.planetHp = 1.0f;  // a card never kills the planet
    } else if (fx.stat == CardStat::Stardust) {
      addStardust(world, fx.value);
    }
  }
  recomputeCardMods(world);
  recomputeLayout(world);  // building-stat effects live in the slot multipliers
  world.emit(EventType::CardPicked, card, stacks);
  refreshOffer(world);
  return true;
}

void recomputeCardMods(World& world) {
  world.cardMods = World::CardMods();
  if (world.content == nullptr) return;
  for (size_t c = 0; c < world.cardStacks.size(); ++c) {
    const int stacks = world.cardStacks[c];
    if (stacks == 0) continue;
    for (const CardEffect& fx : world.content->cards[c].effects)
      if (fx.stat == CardStat::BeamWidth) world.cardMods.beamWidthMult *= std::pow(fx.value, static_cast<float>(stacks));
  }
}

void applyCardBuildingMods(const World& world, BuildingSlot& b) {
  if (world.content == nullptr || b.type < 0) return;
  const BuildingDef& def = world.content->buildings[static_cast<size_t>(b.type)];
  const uint32_t kindBit = 1u << static_cast<uint32_t>(def.kind);
  for (size_t c = 0; c < world.cardStacks.size(); ++c) {
    const int stacks = world.cardStacks[c];
    if (stacks == 0) continue;
    for (const CardEffect& fx : world.content->cards[c].effects) {
      if (!buildingStat(fx.stat)) continue;
      if (fx.building != kNoIndex ? fx.building != b.type : (fx.kinds & kindBit) == 0) continue;
      const float m = std::pow(fx.value, static_cast<float>(stacks));
      switch (fx.stat) {
        case CardStat::Damage: b.damageMult *= m; break;
        case CardStat::FireRate: b.fireRateMult *= m; break;
        case CardStat::Range: b.rangeMult *= m; break;
        case CardStat::Income: b.incomeMult *= m; break;
        default: break;
      }
    }
  }
}

}  // namespace orbitfall
