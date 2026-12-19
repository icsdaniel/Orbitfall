class_name OrbitalController
extends Node
## M5.9 input for the Orbital Gun (a weapon with "orbit" in get_weapon): a
## satellite that turns with the planet at an altitude the player sets.
## - Altitude: the WeaponHud slider (touch drag, mouse drag or wheel over it),
##   or Page Up / H (higher) and Page Down / G (lower), any phase.
## - Fire (during a wave, Watch and Map views): a tap / click on an enemy fires
##   at it (TAP_PX tolerance in screen pixels, sent in world units); a tap on
##   empty sky inside the gun's arc and reach fires at that point. The barrel
##   slews onto the target at the altitude's sweep speed, then fires.
## - Keyboard: Tab cycles a focus through the enemies inside the arc and reach
##   (nearest to the satellite first); T or X fires at it (no focus: at the
##   mouse cursor when it is inside the arc, else along the barrel).
## Nothing fires without one of these inputs (no auto-fire, Q2).

const TAP_PX: float = 48.0
const ALTITUDE_STEP: float = 20.0

var sim: Node
var game: Node  # Game: camera, bands, marks (enemy lookups)
var focus_index: int = -1
var focus_pos: Vector2 = Vector2.INF


func _init(sim_node: Node = null, game_node: Node = null) -> void:
	name = "OrbitalController"
	sim = sim_node
	game = game_node


## The picked weapon is an orbit weapon (any phase).
func picked() -> bool:
	return sim != null and sim.has_method(&"fire_weapon_at") and bool(sim.get_weapon().get("orbit", false))


## An orbit weapon is picked and a wave runs.
func active() -> bool:
	return picked() and int(sim.get_phase()) == 1


func _world_per_px() -> float:
	return 1.0 / maxf(float(game.camera.get_zoom_value()), 0.0001)


## Satellite position (world) from get_weapon().
func satellite() -> Vector2:
	var w: Dictionary = sim.get_weapon()
	return Vector2(float(w.get("sat_x", 0.0)), float(w.get("sat_y", 0.0)))


## `world` lies inside the gun's arc and within its reach (+ `pad`).
func in_arc(world: Vector2, pad: float = 0.0) -> bool:
	var w: Dictionary = sim.get_weapon()
	var sat: Vector2 = Vector2(float(w.get("sat_x", 0.0)), float(w.get("sat_y", 0.0)))
	var to: Vector2 = world - sat
	if to.length() > float(w.get("reach", 0.0)) + pad:
		return false
	var off: float = absf(wrapf(to.angle() - float(w.get("sat_angle", 0.0)), -PI, PI))
	return off <= 0.5 * float(w.get("arc", 0.0))


## Altitude by `delta` world units (clamped by the sim).
func nudge_altitude(delta: float) -> void:
	if not picked():
		return
	sim.set_weapon_altitude(float(sim.get_weapon().get("altitude", 0.0)) + delta)


## A tap in the Watch / Map view. True when it was used to fire.
func tap(screen_pos: Vector2) -> bool:
	if not active():  # touch pass: Build view too (Game asks only outside the slot ring)
		return false
	var world: Vector2 = game.camera.screen_to_world(screen_pos)
	var tol: float = TAP_PX * _world_per_px()
	if world.length() <= float(sim.get_planet_radius()) + tol:
		return false  # the planet itself keeps its meaning (Build view)
	if game.marks.enemy_at(screen_pos) >= 0 or in_arc(world):
		sim.fire_weapon_at(world, tol)
		return true
	return false


## Tab: the next enemy inside the arc and reach, nearest to the satellite first.
func cycle_focus() -> void:
	var sat: Vector2 = satellite()
	var inside: Array[Dictionary] = game.marks.enemies().filter(
		func(e: Dictionary) -> bool: return in_arc(e["pos"], float(e["radius"])))
	if inside.is_empty():
		focus_index = -1
		focus_pos = Vector2.INF
		return
	inside.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return (a["pos"] as Vector2).distance_to(sat) < (b["pos"] as Vector2).distance_to(sat))
	var at: int = -1
	for k: int in inside.size():
		if int(inside[k]["index"]) == focus_index:
			at = k
	var next: Dictionary = inside[(at + 1) % inside.size()]
	focus_index = int(next["index"])
	focus_pos = next["pos"]


## T / X: at the focus, else at the cursor inside the arc, else along the barrel.
func fire_key() -> void:
	if not picked():
		return
	if focus_index >= 0 and focus_pos != Vector2.INF:
		sim.fire_weapon_at(focus_pos, 2.0)
		return
	var cursor: Vector2 = game.camera.screen_to_world(get_viewport().get_mouse_position())
	if in_arc(cursor):
		sim.fire_weapon_at(cursor, TAP_PX * _world_per_px())
	else:
		sim.fire_weapon(0.0)


func _process(_delta: float) -> void:
	if focus_index < 0:
		return
	if not active():
		focus_index = -1
		focus_pos = Vector2.INF
		return
	var best: Dictionary = {}
	var best_d: float = 40.0
	for e: Dictionary in game.marks.enemies():
		var d: float = focus_pos.distance_to(e["pos"])
		if d < best_d:
			best_d = d
			best = e
	if best.is_empty() or not in_arc(best["pos"], float(best["radius"])):
		focus_index = -1
		focus_pos = Vector2.INF
		return
	focus_index = int(best["index"])
	focus_pos = best["pos"]


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or not picked() or UiKit.modal_open(get_tree()):
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	if code == KEY_PAGEUP or code == KEY_H:
		nudge_altitude(ALTITUDE_STEP)
		get_viewport().set_input_as_handled()
	elif code == KEY_PAGEDOWN or code == KEY_G:
		nudge_altitude(-ALTITUDE_STEP)
		get_viewport().set_input_as_handled()
	elif key.echo or not active():
		return
	elif code == KEY_TAB:
		cycle_focus()
		get_viewport().set_input_as_handled()
	elif code == KEY_T:
		fire_key()
		get_viewport().set_input_as_handled()
