class_name Palette
extends RefCounted
## Placeholder palette and small helpers that normalise loosely typed values coming
## from SimServer content dictionaries (colour as Color or key, shape as int or name,
## angles in radians or degrees).

const TIER_COLORS: Array[Color] = [
	Color(0.90, 0.22, 0.20), Color(0.22, 0.48, 0.95), Color(0.25, 0.78, 0.33),
	Color(0.98, 0.84, 0.22), Color(0.98, 0.50, 0.75), Color(0.10, 0.10, 0.12),
	Color(0.96, 0.96, 0.96), Color(0.80, 0.62, 0.42),
]
const TIER_NAMES: Array[String] = [
	"red", "blue", "green", "yellow", "pink", "black", "white", "ceramic"]
const NAMED: Dictionary[String, Color] = {
	"tower.cannon": Color(0.93, 0.55, 0.25),
	"tower.gatling": Color(0.45, 0.85, 0.95),
	"tower.lance": Color(0.92, 0.96, 1.0),  # M2.4: pale, thin, precise
	"weapon.slingshot": Color(0.95, 0.70, 0.40),  # M5.1 player weapons
	"weapon.target_missiles": Color(1.0, 0.45, 0.35),
	"weapon.orbital_gun": Color(0.55, 0.80, 1.0),
	"satellite.laser_sat": Color(1.0, 0.40, 0.55),  # M6.1 satellites
	"satellite.slow_field": Color(0.50, 0.90, 1.0),
	"satellite.solar_sail": Color(1.0, 0.82, 0.35),
	"ability.ring_laser": Color(1.0, 0.55, 0.85),  # M5.4 planet abilities
	"ability.time_dilation": Color(0.60, 0.75, 1.0),
	"ability.magnetic_pulse": Color(0.55, 1.0, 0.75),
	"ability.spin_overdrive": Color(0.45, 0.90, 1.0),  # M5.5
	"ability.meteor_call": Color(1.0, 0.60, 0.30),
	"ability.terraform": Color(0.80, 0.95, 0.45),
	# M2.6 towers batch 1
	"tower.flak": Color(0.95, 0.40, 0.30),
	"tower.railgun": Color(0.75, 0.80, 1.0),
	"tower.cryo": Color(0.55, 0.95, 1.0),
	"tower.radar": Color(0.45, 0.95, 0.55),
	"tower.amplifier": Color(0.90, 0.45, 0.95),
	"tower.sun_lens": Color(1.0, 0.86, 0.45),
	"building.solar_panel": Color(0.35, 0.55, 1.0),
	"building.drill": Color(0.78, 0.66, 0.48),  # M2.7: sandy, turns DRILL_HOT red as it heats
	"building.cooler": Color(0.55, 0.92, 1.0),  # M2.7: ice blue
	"planet.small": Color(0.22, 0.27, 0.36),  # M2.8
	"planet.medium": Color(0.17, 0.22, 0.33),
	"planet.large": Color(0.15, 0.20, 0.30),  # M2.8
	"enemy.eclipser": Color(0.24, 0.13, 0.34),  # dark violet: reads against the night sky
	"enemy.bulwark": Color(0.52, 0.58, 0.68),  # M2.4: steel plate; the weak side is a bright wedge
	"projectile": Color(1.0, 0.92, 0.55),
	"building.shield": Color(0.45, 0.85, 1.0),  # M2.10
	"falling.meteor": Color(1.0, 0.62, 0.32),  # M2.10
	"falling.bomb": Color(0.95, 0.30, 0.45),  # M2.10
	"enemy.bomber": Color(0.80, 0.45, 0.25),  # M2.10
	"enemy_planet.forge": Color(0.92, 0.38, 0.22),  # M4.1 mock sector
	"enemy_planet.hive": Color(0.70, 0.40, 0.95),
	"enemy_planet.veil": Color(0.55, 0.78, 0.92),  # M4.5: pale mist blue (drawn faint until scouted)
	"enemy_planet.garden": Color(0.42, 0.82, 0.38),  # M4.5
	"enemy.carrier": Color(0.62, 0.66, 0.74),  # M4.5: steel hull, children read against it
	"enemy.dreadnought": Color(0.48, 0.52, 0.62),  # M4.6: darker steel than the Carrier it launches
	"enemy_planet.shipyard": Color(0.86, 0.62, 0.30),  # M4.6: dock amber
	"enemy_planet.comet": Color(0.62, 0.92, 0.98),  # M4.6: icy cyan
	"enemy_planet.bastion": Color(0.66, 0.60, 0.52),  # M4.6: stone
	"big_launch": Color(1.0, 0.58, 0.16),  # M4.6: Shipyard big-launch marks (forecast, Map)
	"boss.crown": Color(1.0, 0.80, 0.25),  # M4.5: boss mark (forecast, HP bar, codex)
}
const SHAPE_NAMES: Dictionary[String, int] = {
	"circle": 0, "triangle": 1, "square": 2, "hexagon": 3, "star": 4,
	"diamond": 5, "disc": 6,
}

const SKY: Color = Color(0.02, 0.02, 0.05)
const PLANET: Color = Color(0.17, 0.22, 0.33)
const PLANET_RIM: Color = Color(0.36, 0.44, 0.60)
const SUN_WARM: Color = Color(1.0, 0.86, 0.45)
const LIT: Color = Color(1.0, 0.80, 0.30)
const UNLIT: Color = Color(0.36, 0.42, 0.55)
const SHADED: Color = Color(0.45, 0.25, 0.75)
const SHADOW: Color = Color(0.0, 0.0, 0.02)
const THREAT: Color = Color(1.0, 0.35, 0.30)
const DRILL_HOT: Color = Color(1.0, 0.36, 0.10)  # M2.7: drill heat and the instability meter
const COOL: Color = Color(0.55, 0.92, 1.0)  # M2.7: cooler halo and a calm meter
const FOCUS: Color = Color(1.0, 0.85, 0.30)  # M2.11: focus reticles and the axes feeding them
const GOOD: Color = Color(0.35, 0.90, 0.50)
const TEXT: Color = Color(0.93, 0.95, 1.0)
const TEXT_DIM: Color = Color(0.62, 0.68, 0.80)
const PANEL_BG: Color = Color(0.06, 0.08, 0.14, 0.88)
# M2.3 trait cue colours (same as the SDF shader uniforms).
const SHIELD: Color = Color(0.45, 0.85, 1.0)
const ARMOR: Color = Color(0.62, 0.64, 0.68)
const HEAT: Color = Color(1.0, 0.55, 0.12)
const REGROW: Color = Color(0.45, 1.0, 0.55)
const WEAK: Color = Color(1.0, 0.93, 0.35)  # M2.4 weak-side wedge (shader weak_color)


static func tier(index: int) -> Color:
	return TIER_COLORS[clampi(index, 0, TIER_COLORS.size() - 1)]


static func named(key: String) -> Color:
	if NAMED.has(key):
		return NAMED[key]
	if key.begins_with("tier."):
		var i: int = TIER_NAMES.find(key.trim_prefix("tier."))
		if i >= 0:
			return TIER_COLORS[i]
	# Unknown key: a stable placeholder hue so new content is still distinguishable.
	return Color.from_hsv(float(absi(key.hash()) % 360) / 360.0, 0.55, 0.95)


## Colour from a Color, a palette key or anything else (white).
static func color_of(value: Variant) -> Color:
	if value is Color:
		return value as Color
	if value is String or value is StringName:
		return named(str(value))
	return Color.WHITE


## BatchRenderer.Shape id from an int or a shape name.
static func shape_of(value: Variant) -> int:
	if value is int or value is float:
		return int(value)
	if value is String or value is StringName:
		return int(SHAPE_NAMES.get(str(value), 0))
	return 0


## Angles from the sim are radians; anything above a full turn must be degrees.
static func angle_of(value: Variant) -> float:
	var a: float = float(value) if (value is float or value is int) else 0.0
	return deg_to_rad(a) if absf(a) > TAU + 0.001 else a
