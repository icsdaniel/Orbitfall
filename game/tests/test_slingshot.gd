extends ClientTestBase
## M5.2 the Slingshot in the client, on the real SimServer: a drag from the
## planet's core pulls (power by length) and its release launches a stone (a
## projectile, no tracer); the trajectory preview follows the pull; X held
## draws and its release fires; a drag from the rim still spins the planet.


func _game() -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	game.weapon_id = "slingshot"
	add_child(game)
	var sim: SimServer = game.sim as SimServer
	sim.step_ticks(1)
	sim.start_wave()
	sim.step_ticks(2)
	game.hud.refresh()
	game.weapon_view.refresh()
	sim.drain_events()
	return game


func _fired(events: Array) -> int:
	var n: int = 0
	for e: Dictionary in events:
		n += 1 if str(e["type"]) == "WeaponFired" else 0
	return n


func _projectiles(sim: SimServer) -> int:
	return int(sim.get_projectile_count()) if sim.has_method(&"get_projectile_count") else -1


func test_binding_reports_the_pull_and_the_new_stats() -> void:
	var game: Game = _game()
	var w: Dictionary = (game.sim as SimServer).get_weapon()
	assert_bool(bool(w["has_power"])).is_true()
	assert_float(float(w["range_min"])).is_less(float(w["range_max"]))
	assert_float(float(w["range_max"])).is_equal_approx(float(w["stats"]["range"]), 0.01)
	assert_float(float(w["stats"]["pierce"])).is_greater_equal(1.0)
	assert_float(float(w["stats"]["speed"])).is_greater(0.0)
	assert_bool(game.hud.weapon_hud.has_power()).is_true()
	assert_bool(game._pull_enabled()).is_true()


func test_drag_from_the_core_previews_and_launches_a_stone() -> void:
	var game: Game = _game()
	var sim: SimServer = game.sim as SimServer
	var router: InputRouter = game.input_router
	var c: Vector2 = router.planet_centre
	var full: float = maxf(router.pull_full_px, router.planet_radius_px)
	router.handle_event(touch(0, c, true))
	router.handle_event(drag(0, c + Vector2(0.0, full * 0.25)))
	game._update_pull_preview()
	var low: float = game.weapon_view.preview_reach()
	assert_float(low).is_greater(0.0)
	router.handle_event(drag(0, c + Vector2(0.0, full * 0.9)))
	game._update_pull_preview()
	var high: float = game.weapon_view.preview_reach()
	assert_float(high).is_greater(low)  # pulling further reaches further
	assert_int(game.weapon_view.preview_ends().size()).is_equal(1)
	router.handle_event(touch(0, c + Vector2(0.0, full * 0.9), false))
	game._update_pull_preview()
	assert_float(game.weapon_view.preview_reach()).is_equal(-1.0)  # preview gone on release
	sim.step_ticks(1)
	var events: Array[Dictionary] = sim.drain_events()
	assert_int(_fired(events)).is_equal(1)
	assert_int(int(sim.get_weapon()["charges"])).is_equal(0)
	assert_int(_projectiles(sim)).is_greater_equal(1)  # the stone is in the projectile pool
	for e: Dictionary in events:
		if str(e["type"]) == "WeaponFired":
			game.weapon_view.add_tracer(e)
	assert_int(game.weapon_view.tracer_count()).is_equal(0)  # a real stone, not a tracer
	# Reloading: the same gesture is still a pull (refused with a toast), not a spin.
	router.handle_event(touch(0, c, true))
	router.handle_event(drag(0, c + Vector2(0.0, full * 0.5)))
	assert_bool(router.pulling).is_true()
	router.handle_event(touch(0, c + Vector2(0.0, full * 0.5), false))


func test_rim_drag_spins_the_planet_during_a_wave() -> void:
	var game: Game = _game()
	var sim: SimServer = game.sim as SimServer
	var router: InputRouter = game.input_router
	var r: float = router.planet_radius_px * 1.2
	router.handle_event(touch(0, router.planet_centre + Vector2(r, 0.0), true))
	for i: int in 12:
		router.handle_event(drag(0, router.planet_centre + Vector2.from_angle(deg_to_rad(4.0 * (i + 1))) * r))
		router.advance(1.0 / 60.0)
	assert_bool(router.pulling).is_false()
	var before: float = float(sim.get_planet_rotation())
	sim.step_ticks(10)
	assert_float(absf(float(sim.get_planet_rotation()) - before)).is_greater(0.001)
	router.handle_event(touch(0, router.planet_centre + Vector2.from_angle(deg_to_rad(48.0)) * r, false))
	assert_int(_fired(sim.drain_events())).is_equal(0)


func test_hold_x_draws_power_and_release_fires() -> void:
	var game: Game = _game()
	var sim: SimServer = game.sim as SimServer
	var hud: WeaponHud = game.hud.weapon_hud
	hud._unhandled_key_input(key(KEY_X, true))
	assert_bool(hud.key_charging).is_true()
	hud.advance_charge(hud.charge_seconds * 0.5)
	game._update_pull_preview()
	assert_float(game.weapon_view.pull_power).is_equal_approx(0.5, 0.01)
	assert_float(game.weapon_view.preview_reach()).is_greater(0.0)
	sim.step_ticks(1)
	assert_int(_fired(sim.drain_events())).is_equal(0)  # nothing until the release
	hud._unhandled_key_input(key(KEY_X, false))
	assert_bool(hud.key_charging).is_false()
	sim.step_ticks(1)
	assert_int(_fired(sim.drain_events())).is_equal(1)
	assert_str(game.hud.weapon_hud._hint.text).contains("Drag from the core")


func test_pull_is_off_between_waves_and_under_a_modal() -> void:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	game.weapon_id = "slingshot"
	add_child(game)
	(game.sim as SimServer).step_ticks(1)
	game.hud.refresh()
	assert_bool(game._pull_enabled()).is_false()  # intermission: core drags spin
	var sim: SimServer = game.sim as SimServer
	sim.start_wave()
	sim.step_ticks(2)
	game.hud.refresh()
	assert_bool(game._pull_enabled()).is_true()
	game.hud.skill_tree.open()
	assert_bool(game._pull_enabled()).is_false()
