class_name WeaponView
extends Node2D
## M5.1 the player weapon in world space: a barrel on the rim at the weapon
## mount (it turns with the planet; lit gold while it charges faster in the
## light), a dashed aim line out to the weapon's range for "mount" weapons
## (rotation aims them, Q9), and a short tracer for each WeaponFired event.
## Constant line widths on screen; placeholder shapes only.

const TRACER_SECONDS: float = 0.35
const DARK: Color = Color(0.62, 0.68, 0.80)

var sim: Node
var view_zoom: float = 1.0
var _weapon: Dictionary = {}
var _radius: float = 100.0
var _tracers: Array[Dictionary] = []  # {from: Vector2, to: Vector2, t: float}


func _process(delta: float) -> void:
	if sim != null and sim.has_method(&"get_weapon"):
		_weapon = sim.get_weapon()
		_radius = float(sim.get_planet_radius())
	for t: Dictionary in _tracers:
		t["t"] = float(t["t"]) - delta
	_tracers = _tracers.filter(func(t: Dictionary) -> bool: return float(t["t"]) > 0.0)
	queue_redraw()


## Called by the game for each WeaponFired event (x/y = the end of the shot).
func add_tracer(event: Dictionary) -> void:
	var end: Vector2 = Vector2(float(event.get("x", 0.0)), float(event.get("y", 0.0)))
	var from: Vector2 = end.normalized() * _radius if end.length() > 0.0 else Vector2.ZERO
	_tracers.append({"from": from, "to": end, "t": TRACER_SECONDS})


func tracer_count() -> int:
	return _tracers.size()


func _draw() -> void:
	var px: float = 1.0 / maxf(view_zoom, 0.01)
	for t: Dictionary in _tracers:
		var a: float = float(t["t"]) / TRACER_SECONDS
		draw_line(t["from"], t["to"], Color(1.0, 0.95, 0.75, a), 3.0 * px, true)
		draw_circle(t["to"], 6.0 * px, Color(1.0, 0.85, 0.5, a))
	if int(_weapon.get("index", -1)) < 0:
		return
	var dir: Vector2 = Vector2.from_angle(float(_weapon.get("mount_angle", 0.0)))
	var lit: bool = bool(_weapon.get("lit", false))
	var col: Color = Palette.LIT if lit else DARK
	var base: Vector2 = dir * _radius
	draw_line(base - dir * 4.0 * px, base + dir * 16.0 * px, col, 7.0 * px, true)
	draw_circle(base, 7.0 * px, col)
	if str(_weapon.get("aim", "")) == "mount":
		var stats: Dictionary = _weapon.get("stats", {})
		var reach: float = float(stats.get("range", 0.0))
		var ready: bool = int(_weapon.get("charges", 0)) > 0
		var line: Color = Color(col, 0.55 if ready else 0.22)
		draw_dashed_line(base + dir * 18.0 * px, base + dir * reach, line, 2.0 * px, 10.0 * px)
