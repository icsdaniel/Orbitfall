class_name MarkController
extends Node
## M5.8 marking input for Target Missiles (a weapon with "marking" in
## get_weapon). During a wave, in the Watch (Orbit) and Map (System) views:
## - tap / click an enemy: MarkTarget on it (tap tolerance TAP_PX screen
##   pixels, sent to the sim in world units, so it scales with the zoom);
## - tap / click empty sky that no other control wants: a point mark there;
## - keyboard: Tab cycles a focus through the enemies in reach, nearest to the
##   planet first; T marks the focused enemy (no focus: the enemy or point
##   under the mouse cursor). X / LAUNCH sends the waiting salvo at once.
## Nothing is ever marked without one of these inputs (no auto-targeting, Q2).
## Reticles are drawn by WeaponView from get_weapon_marks() and `focus_pos`.

const TAP_PX: float = 48.0
const FLOATS: int = 16  # per enemy instance in get_enemy_buffer()

var sim: Node
var game: Node  # Game: camera, world_to_screen, bands
## Enemy index the keyboard focus is on (-1 = none) and where it is.
var focus_index: int = -1
var focus_pos: Vector2 = Vector2.INF


func _init(sim_node: Node = null, game_node: Node = null) -> void:
	name = "MarkController"
	sim = sim_node
	game = game_node


## The picked weapon marks targets and a wave runs.
func active() -> bool:
	if sim == null or not sim.has_method(&"mark_target"):
		return false
	return bool(sim.get_weapon().get("marking", false)) and int(sim.get_phase()) == 1


## World units per screen pixel now.
func _world_per_px() -> float:
	return 1.0 / maxf(float(game.camera.get_zoom_value()), 0.0001)


## Enemies as [{index, pos, radius}] from the render buffer.
func enemies() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	var buf: PackedFloat32Array = sim.get_enemy_buffer()
	var n: int = buf.size() / FLOATS
	for i: int in n:
		var o: int = i * FLOATS
		out.append({
			"index": i, "pos": Vector2(buf[o + 3], buf[o + 7]),
			"radius": Vector2(buf[o], buf[o + 4]).length()})
	return out


## Reach of the weapon from the planet centre (world units).
func reach() -> float:
	var stats: Dictionary = sim.get_weapon().get("stats", {})
	return float(sim.get_planet_radius()) + float(stats.get("range", 0.0))


## Enemy index whose disc is within TAP_PX of `screen_pos`, or -1.
func enemy_at(screen_pos: Vector2) -> int:
	var world: Vector2 = game.camera.screen_to_world(screen_pos)
	var tol: float = TAP_PX * _world_per_px()
	var best: int = -1
	var best_gap: float = tol
	for e: Dictionary in enemies():
		var gap: float = world.distance_to(e["pos"]) - float(e["radius"])
		if gap <= best_gap:
			best_gap = gap
			best = int(e["index"])
	return best


## A tap on an enemy marks it. True when the tap was used.
## Touch pass: in the Build view too (Game asks only outside the slot ring).
func tap_enemy(screen_pos: Vector2) -> bool:
	if not active():
		return false
	if enemy_at(screen_pos) < 0:
		return false
	mark_at_screen(screen_pos)
	return true


## A tap on empty sky (nothing else wanted it): a point mark. True when used.
func tap_point(screen_pos: Vector2) -> bool:
	if not active() or game.bands.band == BandController.Band.SURFACE:
		return false
	mark_at_screen(screen_pos)
	return true


func mark_at_screen(screen_pos: Vector2) -> void:
	mark_world(game.camera.screen_to_world(screen_pos), TAP_PX * _world_per_px())


func mark_world(world: Vector2, tolerance: float) -> void:
	sim.mark_target(world, tolerance)


## Tab: the next enemy in reach, nearest to the planet first (wraps).
func cycle_focus() -> void:
	var limit: float = reach()
	var inside: Array[Dictionary] = enemies().filter(
		func(e: Dictionary) -> bool: return (e["pos"] as Vector2).length() <= limit)
	if inside.is_empty():
		focus_index = -1
		focus_pos = Vector2.INF
		return
	inside.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return (a["pos"] as Vector2).length() < (b["pos"] as Vector2).length())
	var at: int = -1
	for k: int in inside.size():
		if int(inside[k]["index"]) == focus_index:
			at = k
	var next: Dictionary = inside[(at + 1) % inside.size()]
	focus_index = int(next["index"])
	focus_pos = next["pos"]


## T: mark the focused enemy, else whatever is under the mouse cursor.
func mark_focus_or_cursor() -> void:
	if focus_index >= 0 and focus_pos != Vector2.INF:
		mark_world(focus_pos, 2.0)
		return
	mark_at_screen(get_viewport().get_mouse_position())


func _process(_delta: float) -> void:
	if focus_index < 0:
		return
	if not active():
		focus_index = -1
		focus_pos = Vector2.INF
		return
	# Follow the focused enemy (the nearest one to where it was: pool indices
	# move when enemies die); drop the focus when it is gone or out of reach.
	var best: Dictionary = {}
	var best_d: float = 40.0
	for e: Dictionary in enemies():
		var d: float = focus_pos.distance_to(e["pos"])
		if d < best_d:
			best_d = d
			best = e
	if best.is_empty() or (best["pos"] as Vector2).length() > reach():
		focus_index = -1
		focus_pos = Vector2.INF
		return
	focus_index = int(best["index"])
	focus_pos = best["pos"]


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo or not active() or UiKit.modal_open(get_tree()):
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	if code == KEY_TAB:
		cycle_focus()
		get_viewport().set_input_as_handled()
	elif code == KEY_T:
		mark_focus_or_cursor()
		get_viewport().set_input_as_handled()
