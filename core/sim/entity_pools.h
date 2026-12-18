#pragma once
// The entity pools that live in World. Field meanings are engine-level only:
// `type` is an index into loaded content (never a content id).
#include <cstdint>

#include "pools/pool.h"

namespace orbitfall {

// Enemies, in world space.
#define ORBITFALL_ENEMY_FIELDS(F)                              \
  F(float, posX)                                               \
  F(float, posY)                                               \
  F(float, velX)                                               \
  F(float, velY)                                               \
  F(float, hp)        /* hit points left on this layer */      \
  F(float, timer)     /* behaviour timer, seconds */           \
  F(float, shield)    /* M2.3: shield points left */           \
  F(float, slow)      /* M2.6: speed fraction taken off */     \
  F(float, slowTime)  /* M2.6: seconds the slow still lasts */ \
  F(float, calm)      /* M2.5: seconds since it last took damage */ \
  F(uint32_t, traits) /* trait bits */                         \
  F(uint16_t, type)   /* enemy definition index */             \
  F(uint16_t, flags)  /* EnemyFlag bits and behaviour state */ \
  F(uint16_t, lane)   /* planet lane it spawned on */       \
  F(uint16_t, spawnType) /* M2.5: type it spawned as (regrow cap) */
ORBITFALL_DECLARE_POOL(EnemyPool, ORBITFALL_ENEMY_FIELDS)

// Projectiles, in world space.
#define ORBITFALL_PROJECTILE_FIELDS(F)                         \
  F(float, posX)                                               \
  F(float, posY)                                               \
  F(float, velX)                                               \
  F(float, velY)                                               \
  F(float, damage)                                             \
  F(float, life)     /* seconds left before it expires */      \
  F(float, range)    /* M2.2: the firing tower's range */      \
  F(float, splash)   /* M2.2: blast radius, 0 = none */        \
  F(float, slow)     /* M2.6: slow applied on hit */           \
  F(float, shieldMult) /* M2.6: x damage dealt to shields */   \
  F(uint32_t, lastHit) /* M2.6: enemy pierced last, skip it */ \
  F(uint16_t, pierce) /* M2.6: enemies it may still pass */    \
  F(float, origin)   /* M2.4: firing tower's world angle */    \
  F(uint16_t, type)  /* projectile definition index */         \
  F(uint16_t, site)  /* M2.11: firing site (focus feeders) */   \
  F(uint16_t, flags) /* per-entity state bits */
ORBITFALL_DECLARE_POOL(ProjectilePool, ORBITFALL_PROJECTILE_FIELDS)
// M5.2: projectile flag bits. kProjectileWeapon marks a player weapon's shot:
// `type` is then a weapon definition index (not a building), `site` is unused.
inline constexpr uint16_t kProjectileWeapon = 1u << 0;
// M5.8: a marking weapon's homing missile (systems/weapons.cpp steers it and
// blows it up; collisions leave it alone). For these `type` is the weapon
// index, `lastHit` the enemy it homes on (kInvalidIndex = a point), `range` /
// `origin` the x / y it flies to, `damage` / `splash` / `life` as usual.
inline constexpr uint16_t kProjectileMissile = 1u << 1;

// M2.10: falling objects (meteors, bombs), in world space. They fall straight
// down a fixed world bearing, so `dist` (from the planet centre) and `bearing`
// say everything; pos/vel are kept for rendering.
#define ORBITFALL_FALLING_FIELDS(F)                              \
  F(float, posX)                                                 \
  F(float, posY)                                                 \
  F(float, velX)                                                 \
  F(float, velY)                                                 \
  F(float, bearing) /* rad, world angle it comes down on */      \
  F(float, dist)    /* distance from the planet centre */        \
  F(uint16_t, type) /* falling definition index */               \
  F(uint16_t, flags) /* FallingFlag bits */
ORBITFALL_DECLARE_POOL(FallingPool, ORBITFALL_FALLING_FIELDS)

}  // namespace orbitfall
