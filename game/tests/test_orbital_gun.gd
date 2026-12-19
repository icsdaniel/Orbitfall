extends ClientTestBase
## M5.9 Orbital Gun in the client, on the real SimServer: the ALT slider and
## the altitude keys move the satellite (and its sweep / reach / damage), a tap
## on an enemy or on sky inside the gun's arc fires in the Watch (Orbit) and
## Map (System) views, taps outside the arc do not, Tab / T fire from the
## keyboard, and nothing fires without input.


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	game.weapon_id = "orbital_gun"
	add_child(game)
	assert_bool(game.sim is SimServer).is_true()
	game.sim.step_ticks(1)
	return game


func _count(events: Array, type: String) -> int:
	var n: int = 0
	for e: Dictionary in events:
		n += 1 if str(e["type"]) == type else 0
	return n


## Enemies inside the gun's arc and reach (with a margin).
func _in_arc(game: Game) -> Array[Dictionary]:
	return game.marks.enemies().filter(func(e: Dictionary) -> bool:
		var w: Dictionary = game.sim.get_weapon()
		var sat: Vector2 = Vector2(float(w["sat_x"]), float(w["sat_y"]))
		var to: Vector2 = (e["pos"] as Vector2) - sat
		var off: float = absf(wrapf(to.angle() - float(w["sat_angle"]), -PI, PI))
		return to.length() < float(w["reach"]) - 40.0 and off < 0.35 * float(w["arc"]))


## Runs the first wave, turning the planet, until an enemy sits well inside the arc.
func _wave_with_enemy_in_arc(game: Game) -> Dictionary:
	var sim: SimServer = game.sim as SimServer
	sim.set_weapon_altitude(1000.0)  # the top: the longest reach
	sim.start_wave()
	for k: int in 30 * 90:
		sim.rotate_input(1.0)
		sim.step_ticks(1)
		if not _in_arc(game).is_empty():
			sim.rotate_input(0.0)
			for j: int in 30:  # let the spin settle
				sim.step_ticks(1)
			var inside: Array[Dictionary] = _in_arc(game)
			if not inside.is_empty():
				return inside[0]
	return {}


func test_slider_and_keys_set_the_altitude_and_its_stats() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	var w: Dictionary = sim.get_weapon()
	assert_bool(bool(w["orbit"])).is_true()
	game.hud.refresh()
	var hud: WeaponHud = game.hud.weapon_hud
	assert_bool(hud.altitude_row.visible).is_true()
	assert_float(hud.altitude_slider.min_value).is_equal_approx(float(w["altitude_min"]), 0.01)
	assert_float(hud.altitude_slider.max_value).is_equal_approx(float(w["altitude_max"]), 0.01)
	# Slider to the bottom: fast sweep, short reach, strong shots.
	hud.altitude_slider.value = hud.altitude_slider.min_value
	sim.step_ticks(1)
	var low: Dictionary = sim.get_weapon()
	assert_float(float(low["altitude"])).is_equal_approx(float(w["altitude_min"]), 0.01)
	# To the top: the other way round.
	hud.altitude_slider.value = hud.altitude_slider.max_value
	sim.step_ticks(1)
	var high: Dictionary = sim.get_weapon()
	assert_float(float(high["altitude"])).is_equal_approx(float(w["altitude_max"]), 0.01)
	assert_float(float(high["sweep"])).is_less(float(low["sweep"]))
	assert_float(float(high["reach"])).is_greater(float(low["reach"]))
	assert_float(float(high["orbit_damage"])).is_less(float(low["orbit_damage"]))
	# The satellite sits at that altitude.
	var sat: Vector2 = Vector2(float(high["sat_x"]), float(high["sat_y"]))
	assert_float(sat.length()).is_equal_approx(float(sim.get_planet_radius()) + float(high["altitude"]), 0.5)
	# Keys: Page Down / G lower it, Page Up / H raise it.
	game.orbital._unhandled_key_input(key(KEY_PAGEDOWN, true))
	sim.step_ticks(1)
	var a1: float = float(sim.get_weapon()["altitude"])
	assert_float(a1).is_equal_approx(float(high["altitude"]) - OrbitalController.ALTITUDE_STEP, 0.01)
	game.orbital._unhandled_key_input(key(KEY_G, true))
	sim.step_ticks(1)
	game.orbital._unhandled_key_input(key(KEY_H, true))
	sim.step_ticks(1)  # each key steps from the altitude the sim reports
	game.orbital._unhandled_key_input(key(KEY_PAGEUP, true))
	sim.step_ticks(1)
	assert_float(float(sim.get_weapon()["altitude"])).is_equal_approx(float(high["altitude"]), 0.01)
	# The slider follows the sim; the stats line shows the altitude's numbers.
	game.hud.refresh()
	assert_float(hud.altitude_slider.value).is_equal_approx(float(high["altitude"]), 0.01)
	assert_str(hud._orbit_stats.text).contains("Reach %d" % roundi(float(high["reach"])))


func _tap_fires_in_band(band: int) -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	var enemy: Dictionary = _wave_with_enemy_in_arc(game)
	assert_bool(enemy.is_empty()).is_false()
	game.bands.snap_to(band)
	assert_int(game.bands.band).is_equal(band)
	sim.drain_events()
	# Nothing fires on its own.
	sim.step_ticks(30)
	assert_int(_count(sim.drain_events(), "WeaponFired")).is_equal(0)
	assert_int(int(sim.get_weapon()["shots_fired"])).is_equal(0)
	enemy = _in_arc(game)[0]
	game._on_tapped(game.world_to_screen(enemy["pos"]))
	var fired: int = 0
	for k: int in 60:
		sim.step_ticks(1)
		fired += _count(sim.drain_events(), "WeaponFired")
		if fired > 0:
			break
	assert_int(fired).is_equal(1)
	assert_int(int(sim.get_weapon()["shots_fired"])).is_equal(1)


func test_tap_fires_in_the_watch_view() -> void:
	_tap_fires_in_band(BandController.Band.ORBIT)


func test_tap_fires_in_the_map_view() -> void:
	_tap_fires_in_band(BandController.Band.MAP)


func test_taps_outside_the_arc_do_not_fire() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	assert_bool(_wave_with_enemy_in_arc(game).is_empty()).is_false()
	game.bands.snap_to(BandController.Band.ORBIT)
	sim.drain_events()
	# Empty sky on the far side of the planet from the satellite.
	var w: Dictionary = sim.get_weapon()
	var spot: Vector2 = -Vector2.from_angle(float(w["sat_angle"])) * (float(sim.get_planet_radius()) * 2.5)
	assert_bool(game.orbital.in_arc(spot)).is_false()
	if game.marks.enemy_at(game.world_to_screen(spot)) < 0:
		assert_bool(game.orbital.tap(game.world_to_screen(spot))).is_false()
	# A refused FireWeaponAt reads as a toast.
	sim.fire_weapon_at(spot, 1.0)
	sim.step_ticks(1)
	var texts: Array[String] = []
	for e: Dictionary in sim.drain_events():
		if str(e["type"]) == "CommandRejected":
			texts.append(WeaponHud.reject_text(str(e["command"]), str(e["reason"])))
	assert_array(texts).contains_exactly(["Outside the gun's arc: turn the planet"])
	assert_int(int(sim.get_weapon()["shots_fired"])).is_equal(0)


func test_keyboard_tab_and_t_fire_at_the_focus() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	assert_bool(_wave_with_enemy_in_arc(game).is_empty()).is_false()
	sim.drain_events()
	game.orbital._unhandled_key_input(key(KEY_TAB, true))
	assert_int(game.orbital.focus_index).is_greater_equal(0)
	game.orbital._unhandled_key_input(key(KEY_T, true))
	var fired: int = 0
	for k: int in 60:
		sim.step_ticks(1)
		fired += _count(sim.drain_events(), "WeaponFired")
	assert_int(fired).is_equal(1)
	# The view draws the satellite with its focus; tracers start at the satellite.
	game.weapon_view._process(0.0)
	assert_str(WeaponHud.mod_text({"stat": "arc", "op": "add", "value": 40.0})).is_equal("Arc +40")


## Touch pass: the weapon sits under the right thumb. FIRE (round, bottom
## right) shows only in a wave, where START WAVE was; ALT up / down step the
## altitude in big taps; SKILLS moves under the top bar; only the buttons
## block world taps.
func test_weapon_controls_sit_under_the_right_thumb() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	var hud: WeaponHud = game.hud.weapon_hud
	game.hud.refresh()
	var screen: Vector2 = game.get_viewport().get_visible_rect().size
	assert_bool(hud.fire_button.visible).is_false()  # between waves: START WAVE's spot
	assert_bool(game.hud.start_button.visible).is_true()
	sim.start_wave()
	sim.step_ticks(1)
	game.hud.refresh()
	assert_bool(hud.fire_button.visible).is_true()
	assert_bool(game.hud.start_button.visible).is_false()
	var fire: Rect2 = hud.fire_button.get_global_rect()
	assert_float(fire.position.x).is_greater(screen.x * 0.75)
	assert_float(fire.end.y).is_greater(screen.y * 0.85)
	assert_bool(fire.intersects(game.hud.ability_button.get_global_rect())).is_false()
	assert_bool(fire.intersects(game.hud.view_button.get_global_rect())).is_false()
	for b: Control in [hud.altitude_up, hud.altitude_down]:
		var r: Rect2 = b.get_global_rect()
		assert_float(r.position.x).is_greater(screen.x * 0.5)
		assert_bool(r.intersects(game.hud.start_button.get_global_rect())).is_false()
		assert_bool(r.intersects(game.hud.view_button.get_global_rect())).is_false()
		assert_bool(r.intersects(game.hud.ability_button.get_global_rect())).is_false()
	assert_float(hud.skills_button.get_global_rect().position.x).is_less(screen.x * 0.25)
	assert_bool(game.hud.is_point_over_ui(fire.get_center())).is_true()
	# The empty space between the weapon's buttons still reaches the world.
	assert_bool(game.hud.is_point_over_ui(Vector2(fire.position.x - 8.0, fire.end.y - 4.0))).is_false()
	# ALT: one tap moves an eighth of the range.
	var w: Dictionary = sim.get_weapon()
	var span: float = float(w["altitude_max"]) - float(w["altitude_min"])
	var before: float = float(w["altitude"])
	hud.altitude_down.pressed.emit()
	sim.step_ticks(1)
	var after: float = float(sim.get_weapon()["altitude"])
	assert_float(after).is_less(before)
	assert_float(before - after).is_equal_approx(snappedf(span * WeaponHud.ALT_TAP_FRAC, 5.0), 5.01)
	game.hud.refresh()
	hud.altitude_up.pressed.emit()
	sim.step_ticks(1)
	assert_float(float(sim.get_weapon()["altitude"])).is_equal_approx(before, 5.01)
