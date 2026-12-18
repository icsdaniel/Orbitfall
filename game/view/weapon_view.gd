class_name WeaponView
extends Node2D
## M5.1 the player weapon in world space: a barrel on the rim at the weapon
## mount (it turns with the planet; lit gold while it charges faster in the
## light), a dashed aim line out to the weapon's range for "mount" weapons
## (rotation aims them, Q9), and a short tracer for each WeaponFired event.
## Constant line widths on screen; placeholder shapes only.
## M5.2: projectile weapons (stats.speed > 0) get no tracer (their stones are
## drawn with the projectiles); while the player pulls (pull_power >= 0) a
## trajectory preview runs from the mount along its aim out to the range that
## power gives (one line per volley shot, fanned by `spread`), with the band
## from the mount to the finger (pull_world, when a finger pulls).

const TRACER_SECONDS: float = 0.35
const DARK: Color = Color(0.62, 0.68, 0.80)

var sim: Node
var view_zoom: float = 1.0
var _weapon: Dictionary = {}
var _radius: float = 100.0
var _tracers: Array[Dictionary] = []  # {from: Vector2, to: Vector2, t: float}
## M5.2 pull preview: power in [0, 1], < 0 = none; the finger in world space
## (Vector2.INF for the keyboard draw).
var pull_power: float = -1.0
var pull_world: Vector2 = Vector2.INF


func _process(delta: float) -> void:
	refresh()
	for t: Dictionary in _tracers:
		t["t"] = float(t["t"]) - delta
	_tracers = _tracers.filter(func(t: Dictionary) -> bool: return float(t["t"]) > 0.0)
	queue_redraw()


## Pulls SimServer.get_weapon() (every frame; public for tests).
func refresh() -> void:
	if sim != null and sim.has_method(&"get_weapon"):
		_weapon = sim.get_weapon()
		_radius = float(sim.get_planet_radius())


## Called by the game for each WeaponFired event (x/y = the end of the shot).
func add_tracer(event: Dictionary) -> void:
	if float((_weapon.get("stats", {}) as Dictionary).get("speed", 0.0)) > 0.0:
		return  # M5.2: a real projectile, drawn by the entity batches
	var end: Vector2 = Vector2(float(event.get("x", 0.0)), float(event.get("y", 0.0)))
	var from: Vector2 = end.normalized() * _radius if end.length() > 0.0 else Vector2.ZERO
	_tracers.append({"from": from, "to": end, "t": TRACER_SECONDS})


func tracer_count() -> int:
	return _tracers.size()


## M5.2: the preview's reach (world px from the rim) at the current pull, -1 without one.
func preview_reach() -> float:
	if pull_power < 0.0 or not bool(_weapon.get("has_power", false)):
		return -1.0
	return lerpf(float(_weapon.get("range_min", 0.0)), float(_weapon.get("range_max", 0.0)), clampf(pull_power, 0.0, 1.0))


## M5.2: preview end points (world), one per volley shot; empty without a pull.
func preview_ends() -> Array[Vector2]:
	var out: Array[Vector2] = []
	var reach: float = preview_reach()
	if reach < 0.0:
		return out
	var mount: float = float(_weapon.get("mount_angle", 0.0))
	var base: Vector2 = Vector2.from_angle(mount) * _radius
	var shots: int = maxi(int((_weapon.get("stats", {}) as Dictionary).get("shots", 1.0)), 1)
	var spread: float = float(_weapon.get("spread", 0.0))
	for j: int in shots:
		var a: float = mount + (float(j) - 0.5 * float(shots - 1)) * spread
		out.append(base + Vector2.from_angle(a) * reach)
	return out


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
		_draw_pull(base, ready, px)


func _draw_pull(base: Vector2, ready: bool, px: float) -> void:
	var ends: Array[Vector2] = preview_ends()
	if ends.is_empty():
		return
	var col: Color = Palette.LIT if ready else Color(DARK, 0.6)
	if pull_world.is_finite():  # the band, pulled to the finger
		var side: Vector2 = Vector2.from_angle(float(_weapon.get("mount_angle", 0.0))).orthogonal() * 10.0 * px
		draw_line(base + side, pull_world, Color(col, 0.7), 2.0 * px, true)
		draw_line(base - side, pull_world, Color(col, 0.7), 2.0 * px, true)
		draw_circle(pull_world, 6.0 * px, Color(col, 0.8))
	for end: Vector2 in ends:
		draw_line(base, end, col, 3.0 * px, true)
		draw_arc(end, 9.0 * px, 0.0, TAU, 20, col, 2.0 * px, true)
