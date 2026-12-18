class_name AbilityView
extends Node2D
## M5.4 the running planet ability in world space, drawn from its effect kinds
## (never its id): a "ring" is a bright circle sweeping from the surface out to
## its reach over the duration; "push" / "stripShields" a fading shock ring
## that races out to the reach; "slow" a tinted field over its reach (the
## whole sky when reach is 0) that fades as it ends. Placeholder lines only.
## M5.5: "spin" chevrons racing round the planet in its spin direction;
## "meteor" a telegraph circle on every impact point with its meteor falling in
## from outside, then a fading blast ring; "lightArc" bright ridges on the
## surface past both edges of the beam (the extra lit arc).

const PULSE_SECONDS: float = 0.4
const FIELD_SKY: float = 700.0  # radius drawn for an "everywhere" field
const METEOR_FALL: float = 520.0  # world units a meteor falls per second (visual only)
const BLAST_SECONDS: float = 0.35

var sim: Node
var view_zoom: float = 1.0
var _info: Dictionary = {}
var _radius: float = 100.0
var _color: Color = Color.WHITE


func _process(_delta: float) -> void:
	if sim != null and sim.has_method(&"get_ability"):
		_info = sim.get_ability()
		_radius = float(sim.get_planet_radius())
		_color = Palette.NAMED.get(str(_info.get("color", "")), Palette.TEXT)
	queue_redraw()


func is_showing() -> bool:
	return float(_info.get("active", 0.0)) > 0.0


func _draw() -> void:
	if not is_showing():
		return
	var px: float = 1.0 / maxf(view_zoom, 0.01)
	var elapsed: float = float(_info.get("elapsed", 0.0))
	var duration: float = maxf(float(_info.get("duration", 0.0)), 0.001)
	var left: float = float(_info.get("active", 0.0))
	var t: float = clampf(elapsed / duration, 0.0, 1.0)
	for effect: Dictionary in _info.get("effects", []):
		var reach: float = float(effect.get("reach", 0.0))
		match str(effect.get("kind", "")):
			"ring":
				var r: float = _radius + reach * t
				draw_arc(Vector2.ZERO, r, 0.0, TAU, 128, Color(_color, 0.25), 14.0 * px, true)
				draw_arc(Vector2.ZERO, r, 0.0, TAU, 128, _color.lightened(0.4), 4.0 * px, true)
			"push", "stripShields":
				var p: float = clampf(elapsed / PULSE_SECONDS, 0.0, 1.0)
				var r: float = _radius + (reach if reach > 0.0 else FIELD_SKY) * p
				draw_arc(Vector2.ZERO, r, 0.0, TAU, 128, Color(_color, 0.9 * (1.0 - p)), 6.0 * px, true)
			"slow":
				var outer: float = _radius + (reach if reach > 0.0 else FIELD_SKY)
				var fade: float = clampf(left / 0.5, 0.0, 1.0)
				draw_circle(Vector2.ZERO, outer, Color(_color, 0.07 * fade))
				draw_arc(Vector2.ZERO, outer, 0.0, TAU, 128, Color(_color, 0.4 * fade), 2.0 * px, true)
				draw_arc(Vector2.ZERO, _radius + 6.0 * px, 0.0, TAU * (left / duration), 96,
					Color(_color, 0.8 * fade), 4.0 * px, true)
			"spin":
				_draw_spin(px, elapsed, left)
			"lightArc":
				_draw_ridges(float(effect.get("amount", 0.0)), px, left)
	_draw_meteors(px, elapsed)


## M5.5: chevrons round the planet, pointing (and moving) the way it spins.
func _draw_spin(px: float, elapsed: float, left: float) -> void:
	var vel: float = float(sim.get_planet_angular_velocity()) if sim.has_method(&"get_planet_angular_velocity") else 1.0
	var dir: float = -1.0 if vel < 0.0 else 1.0
	var fade: float = clampf(left / 0.5, 0.0, 1.0)
	var r: float = _radius + 22.0 * px
	var col: Color = Color(_color, 0.85 * fade)
	for k: int in 6:
		var a: float = k * TAU / 6.0 + dir * elapsed * 3.0
		var tip: Vector2 = Vector2.from_angle(a) * r
		var back: Vector2 = Vector2.from_angle(a - dir * 0.16)
		draw_line(tip, back * (r + 9.0 * px), col, 3.0 * px, true)
		draw_line(tip, back * (r - 9.0 * px), col, 3.0 * px, true)
	draw_arc(Vector2.ZERO, r, 0.0, TAU, 96, Color(_color, 0.18 * fade), 2.0 * px, true)


## M5.5: the extra lit arc on both sides of the beam, as raised bright ridges.
func _draw_ridges(amount: float, px: float, left: float) -> void:
	if not sim.has_method(&"get_sun_bearing"):
		return
	var bearing: float = float(sim.get_sun_bearing())
	var half: float = float(_info.get("lit_half_arc", 0.0))
	var fade: float = clampf(left / 0.5, 0.0, 1.0)
	var lit: Color = Color(Palette.LIT, 0.9 * fade)
	for side: float in [-1.0, 1.0]:
		var a0: float = bearing + side * half
		var a1: float = bearing + side * (half + amount)
		var from: float = minf(a0, a1)
		var to: float = maxf(a0, a1)
		draw_arc(Vector2.ZERO, _radius + 5.0 * px, from, to, 24, Color(_color, 0.8 * fade), 10.0 * px, true)
		draw_arc(Vector2.ZERO, _radius + 12.0 * px, from, to, 24, lit, 3.0 * px, true)
		# Ridge teeth along it.
		for k: int in 4:
			var a: float = lerpf(from, to, (k + 0.5) / 4.0)
			draw_line(Vector2.from_angle(a) * _radius, Vector2.from_angle(a) * (_radius + 16.0 * px),
				Color(_color, 0.9 * fade), 3.0 * px, true)


## M5.5: meteors falling onto their points, then a blast ring each.
func _draw_meteors(px: float, elapsed: float) -> void:
	for m: Dictionary in _info.get("meteors", []):
		var p: Vector2 = Vector2(float(m.get("x", 0.0)), float(m.get("y", 0.0)))
		var blast: float = float(m.get("radius", 0.0))
		var wait: float = float(m.get("at", 0.0)) - elapsed
		if not bool(m.get("struck", false)):
			draw_arc(p, blast, 0.0, TAU, 40, Color(_color, 0.55), 2.0 * px, true)
			draw_line(p + Vector2(-6.0, 0.0) * px, p + Vector2(6.0, 0.0) * px, Color(_color, 0.7), 2.0 * px)
			draw_line(p + Vector2(0.0, -6.0) * px, p + Vector2(0.0, 6.0) * px, Color(_color, 0.7), 2.0 * px)
			var out: Vector2 = p.normalized() if p.length() > 0.0 else Vector2.UP
			var rock: Vector2 = p + out * maxf(wait, 0.0) * METEOR_FALL
			draw_line(rock, rock + out * 46.0 * px, Color(_color, 0.35), 6.0 * px, true)
			draw_circle(rock, 7.0 * px, _color.lightened(0.3))
		elif -wait < BLAST_SECONDS:
			var t: float = clampf(-wait / BLAST_SECONDS, 0.0, 1.0)
			draw_circle(p, blast * t, Color(_color, 0.25 * (1.0 - t)))
			draw_arc(p, blast * (0.4 + 0.6 * t), 0.0, TAU, 40, Color(_color.lightened(0.4), 1.0 - t), 4.0 * px, true)
