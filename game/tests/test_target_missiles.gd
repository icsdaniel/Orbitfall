extends ClientTestBase
## M5.8 Target Missiles in the client, on the real SimServer: taps on an enemy
## mark it in the Watch (Orbit) and Map (System) views with a tap tolerance in
## screen pixels (so in world units it grows as the view zooms out), a tap on
## empty sky places a point mark, Tab / T mark from the keyboard, LAUNCH / X
## sends the salvo, the HUD and the reticles follow, and nothing is marked
## without input.


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	game.weapon_id = "target_missiles"
	add_child(game)
	assert_bool(game.sim is SimServer).is_true()
	game.sim.step_ticks(1)
	return game


func _count(events: Array, type: String) -> int:
	var n: int = 0
	for e: Dictionary in events:
		n += 1 if str(e["type"]) == type else 0
	return n


## Runs the first wave until an enemy is well inside the weapon's reach.
func _wave_with_enemy_in_reach(game: Game) -> Dictionary:
	var sim: SimServer = game.sim as SimServer
	sim.start_wave()
	for k: int in 30 * 60:
		sim.step_ticks(1)
		var inside: Array[Dictionary] = game.marks.enemies().filter(
			func(e: Dictionary) -> bool: return (e["pos"] as Vector2).length() < game.marks.reach() - 80.0)
		if not inside.is_empty():
			return inside[0]
	return {}


func _marked(events: Array) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for e: Dictionary in events:
		if str(e["type"]) == "MarkPlaced":
			out.append(e)
	return out


func _mark_enemy_in_band(band: int) -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	assert_bool(bool(sim.get_weapon()["marking"])).is_true()
	var enemy: Dictionary = _wave_with_enemy_in_reach(game)
	assert_bool(enemy.is_empty()).is_false()
	game.bands.snap_to(band)
	assert_int(game.bands.band).is_equal(band)
	sim.drain_events()
	# Nothing gets marked on its own.
	sim.step_ticks(30)
	assert_int(int(sim.get_weapon()["marks"])).is_equal(0)
	enemy = game.marks.enemies().filter(func(e: Dictionary) -> bool: return int(e["index"]) == int(enemy["index"]))[0]
	# A tap just off the enemy's disc (within the pixel tolerance) marks it.
	var zoom: float = game.camera.get_zoom_value()
	var edge_px: float = float(enemy["radius"]) * zoom + MarkController.TAP_PX * 0.6
	var tap_at: Vector2 = game.world_to_screen(enemy["pos"]) + Vector2(edge_px, 0.0)
	assert_int(game.marks.enemy_at(tap_at)).is_greater_equal(0)  # it, or a neighbour as close when zoomed out
	game._on_tapped(tap_at)
	sim.step_ticks(1)
	var placed: Array[Dictionary] = _marked(sim.drain_events())
	assert_int(placed.size()).is_equal(1)
	assert_int(int(placed[0]["b"])).is_greater_equal(0)  # an enemy, not a point
	assert_int(int(sim.get_weapon()["marks"])).is_equal(1)
	var marks: Array[Dictionary] = sim.get_weapon_marks()
	assert_int(int(marks[0]["enemy"])).is_greater_equal(0)
	# The HUD offers LAUNCH; the view draws the reticle.
	game.hud.refresh()
	assert_str(game.hud.weapon_hud.fire_button.text).starts_with("LAUNCH 1")
	assert_bool(game.hud.weapon_hud.fire_button.disabled).is_false()
	game.weapon_view._process(0.0)
	assert_int(game.weapon_view.mark_count()).is_equal(1)
	# LAUNCH (touch) sends the salvo at once.
	game.hud.weapon_hud.fire_button.pressed.emit()
	sim.step_ticks(1)
	assert_int(_count(sim.drain_events(), "SalvoLaunched")).is_equal(1)
	assert_int(int(sim.get_weapon()["marks"])).is_equal(0)


func test_tapping_an_enemy_marks_it_in_the_watch_view() -> void:
	_mark_enemy_in_band(BandController.Band.ORBIT)


func test_tapping_an_enemy_marks_it_in_the_map_view() -> void:
	_mark_enemy_in_band(BandController.Band.MAP)


func test_tap_tolerance_is_in_screen_pixels() -> void:
	var game: Game = _make_game()
	var enemy: Dictionary = _wave_with_enemy_in_reach(game)
	assert_bool(enemy.is_empty()).is_false()
	# The same world offset is inside the tolerance when zoomed out (Map) and
	# outside it when zoomed in (Watch).
	game.bands.snap_to(BandController.Band.MAP)
	var map_tol: float = MarkController.TAP_PX / game.camera.get_zoom_value()
	game.bands.snap_to(BandController.Band.ORBIT)
	var watch_tol: float = MarkController.TAP_PX / game.camera.get_zoom_value()
	assert_float(map_tol).is_greater(watch_tol * 1.2)
	var offset: float = float(enemy["radius"]) + (map_tol + watch_tol) * 0.5
	var at: Vector2 = (enemy["pos"] as Vector2) + Vector2(0.0, offset)
	assert_int(game.marks.enemy_at(game.world_to_screen(at))).is_equal(-1)
	game.bands.snap_to(BandController.Band.MAP)
	assert_int(game.marks.enemy_at(game.world_to_screen(at))).is_equal(int(enemy["index"]))


func test_empty_sky_tap_places_a_point_mark_and_x_launches() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	assert_bool(_wave_with_enemy_in_reach(game).is_empty()).is_false()
	game.bands.snap_to(BandController.Band.ORBIT)
	sim.drain_events()
	# Empty sky within reach, far from every enemy and away from the planet.
	var spot: Vector2 = Vector2.ZERO
	for k: int in 36:
		var p: Vector2 = Vector2.from_angle(TAU * k / 36.0) * (game.marks.reach() - 60.0)
		if game.marks.enemy_at(game.world_to_screen(p)) < 0:
			spot = p
			break
	assert_bool(spot != Vector2.ZERO).is_true()
	game._on_tapped(game.world_to_screen(spot))
	sim.step_ticks(1)
	var placed: Array[Dictionary] = _marked(sim.drain_events())
	assert_int(placed.size()).is_equal(1)
	assert_int(int(placed[0]["b"])).is_equal(-1)
	# X launches.
	game.hud.refresh()
	game.hud.weapon_hud._unhandled_key_input(key(KEY_X, true))
	sim.step_ticks(1)
	assert_int(_count(sim.drain_events(), "SalvoLaunched")).is_equal(1)


func test_keyboard_tab_cycles_and_t_marks() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	assert_bool(_wave_with_enemy_in_reach(game).is_empty()).is_false()
	game.bands.snap_to(BandController.Band.MAP)
	sim.drain_events()
	game.marks._unhandled_key_input(key(KEY_TAB, true))
	assert_int(game.marks.focus_index).is_greater_equal(0)
	game.marks._unhandled_key_input(key(KEY_T, true))
	sim.step_ticks(1)
	var placed: Array[Dictionary] = _marked(sim.drain_events())
	assert_int(placed.size()).is_equal(1)
	assert_int(int(placed[0]["b"])).is_greater_equal(0)


func test_marks_cap_and_reject_text() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	var enemy: Dictionary = _wave_with_enemy_in_reach(game)
	var cap: int = int(sim.get_weapon()["charges_max"])
	sim.drain_events()
	for k: int in cap + 1:
		sim.mark_target(enemy["pos"], 10.0)
	sim.step_ticks(1)
	var events: Array[Dictionary] = sim.drain_events()
	assert_int(_marked(events).size()).is_equal(cap)
	var reasons: Array[String] = []
	for e: Dictionary in events:
		if str(e["type"]) == "CommandRejected":
			reasons.append(WeaponHud.reject_text(str(e["command"]), str(e["reason"])))
	assert_array(reasons).contains_exactly(["No marks left: recharging"])
	assert_str(WeaponHud.reject_text("MarkTarget", "OutOfRange")).is_equal("Out of missile range")
	assert_str(WeaponHud.mod_text({"stat": "salvo", "op": "add", "value": 1.0})).is_equal("Missiles per mark +1")
