class_name AbilityView
extends Node2D
## M5.4 the running planet ability in world space, drawn from its effect kinds
## (never its id): a "ring" is a bright circle sweeping from the surface out to
## its reach over the duration; "push" / "stripShields" a fading shock ring
## that races out to the reach; "slow" a tinted field over its reach (the
## whole sky when reach is 0) that fades as it ends. Placeholder lines only.

const PULSE_SECONDS: float = 0.4
const FIELD_SKY: float = 700.0  # radius drawn for an "everywhere" field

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
