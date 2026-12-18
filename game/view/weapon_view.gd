class_name WeaponView
extends Node2D
## M5.1 the player weapon in world space: a barrel on the rim at the weapon
## mount (it turns with the planet; lit gold while it charges faster in the
## light), a dashed aim line out to the weapon's range for "mount" weapons
## (rotation aims them, Q9), and a short tracer for each WeaponFired event.
## Constant line widths on screen; placeholder shapes only.
## M5.8 marking weapons: a faint ring at the weapon's reach, a reticle on each
## waiting mark (bracket corners, a ring that empties as the salvo countdown
## runs), a dashed reticle on the keyboard focus (Tab), and a blast ring per
## missile detonation. All canvas draw calls, no node per mark.
## M5.2: projectile weapons (stats.speed > 0) get no tracer (their stones are
## drawn with the projectiles); while the player pulls (pull_power >= 0) a
## trajectory preview runs from the mount along its aim out to the range that
## power gives (one line per volley shot, fanned by `spread`), with the band
## from the mount to the finger (pull_world, when a finger pulls).

## M5.9 orbit weapons (the Orbital Gun): a faint orbit ring at the
## satellite's altitude, the firing arc as a wedge out to its reach, the
## satellite (body and two panels, gold while it sits in the light, else
## blue-grey) with its barrel, the Tab focus reticle; tracers start at the
## satellite. Replaces the rim mount barrel.

const TRACER_SECONDS: float = 0.35
const DARK: Color = Color(0.62, 0.68, 0.80)

var sim: Node
var view_zoom: float = 1.0
var _weapon: Dictionary = {}
var _radius: float = 100.0
var _tracers: Array[Dictionary] = []  # {from: Vector2, to: Vector2, t: float}
var marks: MarkController  # M5.8: keyboard focus
var orbital: OrbitalController  # M5.9: keyboard focus
var _marks: Array[Dictionary] = []  # get_weapon_marks()
var _blasts: Array[Dictionary] = []  # {at: Vector2, r: float, t: float}
const MARK: Color = Color(1.0, 0.42, 0.30)
## M5.2 pull preview: power in [0, 1], < 0 = none; the finger in world space
## (Vector2.INF for the keyboard draw).
var pull_power: float = -1.0
var pull_world: Vector2 = Vector2.INF


func _process(delta: float) -> void:
	refresh()
	for b: Dictionary in _blasts:
		b["t"] = float(b["t"]) - delta
	_blasts = _blasts.filter(func(b: Dictionary) -> bool: return float(b["t"]) > 0.0)
	for t: Dictionary in _tracers:
		t["t"] = float(t["t"]) - delta
	_tracers = _tracers.filter(func(t: Dictionary) -> bool: return float(t["t"]) > 0.0)
	queue_redraw()


## Pulls SimServer.get_weapon() (every frame; public for tests).
func refresh() -> void:
	if sim != null and sim.has_method(&"get_weapon"):
		_weapon = sim.get_weapon()
		_radius = float(sim.get_planet_radius())
		_marks = sim.get_weapon_marks() if sim.has_method(&"get_weapon_marks") else []  # M5.8


## Called by the game for each WeaponFired event (x/y = the end of the shot).
func add_tracer(event: Dictionary) -> void:
	if float((_weapon.get("stats", {}) as Dictionary).get("speed", 0.0)) > 0.0:
		return  # M5.2: a real projectile, drawn by the entity batches
	var end: Vector2 = Vector2(float(event.get("x", 0.0)), float(event.get("y", 0.0)))
	if bool(_weapon.get("marking", false)):  # M5.8: a missile blew up there
		var splash: float = float((_weapon.get("stats", {}) as Dictionary).get("splash", 0.0))
		_blasts.append({"at": end, "r": maxf(splash, 6.0), "t": TRACER_SECONDS * 1.5})
		return
	var from: Vector2 = end.normalized() * _radius if end.length() > 0.0 else Vector2.ZERO
	if bool(_weapon.get("orbit", false)):  # M5.9: from the satellite
		from = Vector2(float(_weapon.get("sat_x", 0.0)), float(_weapon.get("sat_y", 0.0)))
	_tracers.append({"from": from, "to": end, "t": TRACER_SECONDS})


func tracer_count() -> int:
	return _tracers.size()


func blast_count() -> int:
	return _blasts.size()


func mark_count() -> int:
	return _marks.size()


## M5.8: bracket reticle of radius `r` (world) around `at`.
func _reticle(at: Vector2, r: float, col: Color, px: float, dashed: bool) -> void:
	var arm: float = r * 0.45
	for k: int in 4:
		var c: Vector2 = Vector2(1.0 if k % 2 == 0 else -1.0, 1.0 if k < 2 else -1.0) * r
		if dashed:
			draw_dashed_line(at + c, at + c - Vector2(signf(c.x) * arm, 0.0), col, 2.0 * px, 4.0 * px)
			draw_dashed_line(at + c, at + c - Vector2(0.0, signf(c.y) * arm), col, 2.0 * px, 4.0 * px)
		else:
			draw_line(at + c, at + c - Vector2(signf(c.x) * arm, 0.0), col, 3.0 * px, true)
			draw_line(at + c, at + c - Vector2(0.0, signf(c.y) * arm), col, 3.0 * px, true)


func _draw_marking(px: float) -> void:
	var stats: Dictionary = _weapon.get("stats", {})
	var reach: float = _radius + float(stats.get("range", 0.0))
	draw_arc(Vector2.ZERO, reach, 0.0, TAU, 128, Color(MARK, 0.18), 1.5 * px, true)
	var delay: float = maxf(float(stats.get("delay", 0.0)), 0.01)
	var left: float = clampf(float(_weapon.get("salvo_in", 0.0)) / delay, 0.0, 1.0)
	for m: Dictionary in _marks:
		var at: Vector2 = Vector2(float(m["x"]), float(m["y"]))
		var r: float = maxf(float(m.get("size", 0.0)) + 6.0 * px, 14.0 * px)
		_reticle(at, r, MARK, px, false)
		draw_circle(at, 2.5 * px, MARK)
		if left > 0.0:  # the salvo countdown empties the ring
			draw_arc(at, r * 1.25, -PI * 0.5, -PI * 0.5 + TAU * left, 32, Color(MARK, 0.8), 2.0 * px, true)
	if marks != null and marks.focus_index >= 0 and marks.focus_pos != Vector2.INF:
		_reticle(marks.focus_pos, 20.0 * px, Color(1.0, 1.0, 1.0, 0.85), px, true)
	for b: Dictionary in _blasts:
		var a: float = float(b["t"]) / (TRACER_SECONDS * 1.5)
		draw_arc(b["at"], float(b["r"]) * (1.2 - 0.4 * a), 0.0, TAU, 32, Color(1.0, 0.7, 0.35, a), 3.0 * px, true)
		draw_circle(b["at"], float(b["r"]) * 0.5 * a, Color(1.0, 0.85, 0.5, 0.5 * a))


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
	if bool(_weapon.get("marking", false)):
		_draw_marking(px)
	if bool(_weapon.get("orbit", false)):
		_draw_orbit(px)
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


## M5.9: the satellite, its arc and barrel.
func _draw_orbit(px: float) -> void:
	var lit: bool = bool(_weapon.get("lit", false))
	var col: Color = Palette.LIT if lit else DARK
	var sat: Vector2 = Vector2(float(_weapon.get("sat_x", 0.0)), float(_weapon.get("sat_y", 0.0)))
	var normal: float = float(_weapon.get("sat_angle", 0.0))
	var half: float = 0.5 * float(_weapon.get("arc", 0.0))
	var reach: float = float(_weapon.get("reach", 0.0))
	var ready: bool = int(_weapon.get("charges", 0)) > 0
	draw_arc(Vector2.ZERO, sat.length(), 0.0, TAU, 128, Color(col, 0.16), 1.5 * px, true)
	var wedge: Color = Color(col, 0.30 if ready else 0.14)
	draw_line(sat, sat + Vector2.from_angle(normal - half) * reach, wedge, 1.5 * px, true)
	draw_line(sat, sat + Vector2.from_angle(normal + half) * reach, wedge, 1.5 * px, true)
	draw_arc(sat, reach, normal - half, normal + half, 48, Color(col, 0.45 if ready else 0.2), 2.0 * px, true)
	var barrel: Vector2 = Vector2.from_angle(float(_weapon.get("barrel_angle", normal)))
	draw_dashed_line(sat + barrel * 20.0 * px, sat + barrel * reach, Color(col, 0.35 if ready else 0.15),
			1.5 * px, 8.0 * px)
	draw_line(sat, sat + barrel * 18.0 * px, col, 5.0 * px, true)
	var side: Vector2 = Vector2.from_angle(normal).orthogonal()
	draw_line(sat - side * 17.0 * px, sat + side * 17.0 * px, Color(col, 0.85), 5.0 * px, true)  # panels
	draw_circle(sat, 7.0 * px, col)
	draw_circle(sat, 3.0 * px, Color(0.08, 0.09, 0.12))
	if orbital != null and orbital.focus_index >= 0 and orbital.focus_pos != Vector2.INF:
		_reticle(orbital.focus_pos, 20.0 * px, Color(1.0, 1.0, 1.0, 0.85), px, true)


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
