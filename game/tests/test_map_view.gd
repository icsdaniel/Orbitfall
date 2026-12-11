extends ClientTestBase
## M4.1 Map view on the mock sector (M4.2 contract): cycling Build -> Watch -> Map
## by button, key, wheel and pinch; framing on phone and desktop aspect ratios;
## picking a planet and its card; edge markers in Watch; Debug "Damage planet";
## and a run without a sector.

const SIZES: Array[Vector2] = [
	Vector2(1600.0, 900.0), Vector2(2400.0, 1080.0), Vector2(1024.0, 768.0)]


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.force_mock = true
	game.planet_picker_enabled = false
	add_child(game)
	(game.sim as MockSimServer).auto_advance = false
	game.bands.auto_switch = false
	return game


func _finish_glide(game: Game) -> void:
	for i: int in 60:
		game.camera.advance(1.0 / 30.0)
	game.bands.update()


func test_mock_sector_follows_the_contract() -> void:
	var sim: MockSimServer = make_sim()
	var planets: Array[Dictionary] = sim.get_enemy_planets()
	assert_int(planets.size()).is_equal(2)
	for key: String in ["index", "id", "name", "x", "y", "radius", "hp", "hp_max", "shield",
			"shield_max", "alive", "lane", "dim", "color_key", "favored"]:
		assert_bool(planets[0].has(key)).override_failure_message(key).is_true()
	var d: float = Vector2(planets[1]["x"], planets[1]["y"]).length()
	assert_float(d).is_between(3000.0, 4000.0)
	assert_float(sim.get_beam_dimming()).is_equal_approx(0.85 * 0.85, 0.0001)
	assert_float(sim.get_sector_radius()).is_greater(d)


func test_damage_takes_shield_then_hp_and_death_restores_light() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var strength: float = sim.get_beam_strength()
	game.hud.map_overlay.selected_index = -1  # none selected: planet 0
	game.hud.debug_overlay.damage_selected_planet()
	var p: Dictionary = sim.get_enemy_planets()[0]
	assert_float(float(p["shield"])).is_equal_approx(75.0, 0.001)
	assert_float(float(p["hp"])).is_equal_approx(float(p["hp_max"]), 0.001)
	for i: int in 20:
		game.hud.debug_overlay.damage_selected_planet()
	p = sim.get_enemy_planets()[0]
	assert_bool(bool(p["alive"])).is_false()
	assert_float(sim.get_beam_dimming()).is_equal_approx(0.85, 0.0001)
	assert_float(sim.get_beam_strength()).is_equal_approx(strength / 0.85, 0.0001)


func test_view_button_cycles_build_watch_map() -> void:
	var game: Game = _make_game()
	var expected: Array[int] = [BandController.Band.ORBIT, BandController.Band.MAP,
		BandController.Band.SURFACE]
	var names: PackedStringArray = ["MAP", "BUILD", "WATCH"]
	for i: int in expected.size():
		game.hud.view_button.pressed.emit()
		assert_int(game.bands.band).is_equal(expected[i])
		_finish_glide(game)
		game.hud.refresh()
		assert_str(game.hud.view_button.text).is_equal(names[i])


func test_keys_cycle_and_toggle_map() -> void:
	var game: Game = _make_game()
	var router: InputRouter = game.input_router
	router.handle_event(key(KEY_M, true))
	assert_int(game.bands.band).is_equal(BandController.Band.MAP)
	router.handle_event(key(KEY_M, true))
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)
	router.handle_event(key(KEY_V, true))
	assert_int(game.bands.band).is_equal(BandController.Band.MAP)
	router.handle_event(key(KEY_V, true))
	assert_int(game.bands.band).is_equal(BandController.Band.SURFACE)


func test_wheel_steps_one_view_per_flick() -> void:
	var game: Game = _make_game()
	var router: InputRouter = game.input_router
	for i: int in 6:  # one flick while gliding: one view
		router.handle_event(wheel(MOUSE_BUTTON_WHEEL_DOWN, Vector2(640.0, 360.0)))
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)
	_finish_glide(game)
	router.handle_event(wheel(MOUSE_BUTTON_WHEEL_DOWN, Vector2(640.0, 360.0)))
	assert_int(game.bands.band).is_equal(BandController.Band.MAP)
	_finish_glide(game)
	assert_float(game.camera.get_zoom_value()).is_equal_approx(game.bands.map_zoom(), 0.0001)
	assert_float(game.bands.map_weight).is_equal_approx(1.0, 0.0001)
	router.handle_event(wheel(MOUSE_BUTTON_WHEEL_UP, Vector2(640.0, 360.0)))
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)


func test_pinch_out_from_watch_goes_to_map_and_pinch_in_returns() -> void:
	var game: Game = _make_game()
	var bands: BandController = game.bands
	bands.snap_to(BandController.Band.ORBIT)
	bands.zoom_by(0.95)
	bands.settle()  # small: stays in Watch
	assert_int(bands.band).is_equal(BandController.Band.ORBIT)
	_finish_glide(game)
	bands.zoom_by(0.6)
	bands.settle()
	assert_int(bands.band).is_equal(BandController.Band.MAP)
	_finish_glide(game)
	bands.zoom_by(1.6)
	bands.settle()
	assert_int(bands.band).is_equal(BandController.Band.ORBIT)
	# The glide is timed: Map's own transitionSeconds, then exactly on Watch.
	for i: int in ceili(bands.map_transition_seconds * 60.0) + 1:
		game.camera.advance(1.0 / 60.0)
	bands.update()
	assert_float(game.camera.get_zoom_value()).is_equal_approx(bands.orbit_zoom(), 0.0001)
	assert_float(bands.map_weight).is_equal(0.0)


func test_map_frames_every_enemy_planet_on_phone_and_desktop() -> void:
	var game: Game = _make_game()
	var bands: BandController = game.bands
	var planets: Array[Dictionary] = game.sim.get_enemy_planets()
	for view: Vector2 in SIZES:
		bands.viewport_size_override = view
		var z: float = bands.map_zoom()
		assert_float(z).is_less(bands.orbit_zoom())
		var inset: Rect2 = Rect2(bands.map_inset_side_px, bands.map_inset_top_px,
			view.x - 2.0 * bands.map_inset_side_px,
			view.y - bands.map_inset_top_px - bands.map_inset_bottom_px).grow(1.0)
		for p: Dictionary in planets:
			var at: Vector2 = MapOverlay.planet_world(p)
			for corner: Vector2 in [Vector2(1, 1), Vector2(-1, -1), Vector2(1, -1), Vector2(-1, 1)]:
				var world: Vector2 = at + corner * float(p["radius"])
				var screen: Vector2 = (world - bands.map_centre()) * z + view * 0.5
				assert_bool(inset.has_point(screen)).override_failure_message(
					"%s at %s off frame on %s" % [p["name"], screen, view]).is_true()
		# Home is in the frame too.
		var home: Vector2 = (Vector2.ZERO - bands.map_centre()) * z + view * 0.5
		assert_bool(inset.has_point(home)).is_true()


func test_tapping_a_planet_in_map_selects_it_and_shows_its_card() -> void:
	var game: Game = _make_game()
	game.bands.snap_to(BandController.Band.MAP)
	var overlay: MapOverlay = game.hud.map_overlay
	overlay.refresh()
	var p: Dictionary = game.sim.get_enemy_planets()[1]
	game.input_router.advance(1.0)
	tap(game.input_router, overlay.world_to_screen(MapOverlay.planet_world(p)))
	assert_int(overlay.selected_index).is_equal(1)
	game.hud.refresh()
	assert_bool(game.hud.map_card.visible).is_true()
	assert_str(game.hud._map_card_text.text).contains(str(p["name"]))
	assert_str(game.hud._map_card_text.text).contains("Sun ×0.85")
	# Debug "Damage planet" hits the selected one.
	game.hud.debug_overlay.damage_selected_planet()
	assert_float(float(game.sim.get_enemy_planets()[1]["hp"])).is_less(float(p["hp"]))
	# A tap on empty space clears it.
	game.input_router.advance(1.0)
	tap(game.input_router, Vector2(640.0, 200.0))
	assert_int(overlay.selected_index).is_equal(-1)
	game.hud.refresh()
	assert_bool(game.hud.map_card.visible).is_false()


func test_card_lists_favoured_enemies_by_name() -> void:
	var game: Game = _make_game()
	var text: String = game.hud.map_card_text(game.sim.get_enemy_planets()[0])
	assert_str(text).contains("Shield 100 / 100")
	assert_str(text).contains("Favours Dart")


func test_off_screen_planets_get_edge_markers_in_watch_only() -> void:
	var game: Game = _make_game()
	var edges: EdgeIndicators = game.hud.edge_indicators
	assert_int(edges.planet_markers().size()).is_equal(0)  # Build
	game.bands.snap_to(BandController.Band.ORBIT)
	var markers: Array[Dictionary] = edges.planet_markers()
	assert_int(markers.size()).is_equal(2)
	for marker: Dictionary in markers:
		assert_bool(Rect2(Vector2.ZERO, edges.size).has_point(marker["at"])).is_true()
	# Tapping a marker opens Map on that planet.
	var at: Vector2 = markers[1]["at"]
	var dir: Vector2 = markers[1]["dir"]
	game.input_router.advance(1.0)
	tap(game.input_router, at - dir * 10.0)
	assert_int(game.bands.band).is_equal(BandController.Band.MAP)
	assert_int(game.hud.map_overlay.selected_index).is_equal(int(markers[1]["index"]))
	game.bands.snap_to(BandController.Band.MAP)
	assert_int(edges.planet_markers().size()).is_equal(0)


func test_wave_start_in_map_stays_in_map_and_wave_end_goes_to_build() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	game.bands.auto_switch = true
	game._track_phase()
	game.bands.snap_to(BandController.Band.MAP)
	sim.start_wave()
	game._track_phase()
	assert_int(game.bands.band).is_equal(BandController.Band.MAP)
	sim.debug_skip_wave()
	game._track_phase()
	assert_int(game.bands.band).is_equal(BandController.Band.SURFACE)


func test_no_sector_still_cycles_and_frames_home_and_lanes() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	sim.debug_set_sector(false)
	assert_float(sim.get_beam_dimming()).is_equal(1.0)
	game.hud.view_button.pressed.emit()
	game.hud.view_button.pressed.emit()
	assert_int(game.bands.band).is_equal(BandController.Band.MAP)
	_finish_glide(game)
	var box: Rect2 = game.bands.map_bounds()
	assert_float(box.size.x).is_equal_approx(2.0 * game.bands.map_min_radius, 0.001)
	assert_int(game.hud.map_overlay.planet_at(Vector2(640.0, 200.0))).is_equal(-1)
	game.hud.debug_overlay.damage_selected_planet()  # harmless
	game.hud.refresh()
	assert_bool(game.hud.map_card.visible).is_false()
	game.bands.snap_to(BandController.Band.ORBIT)
	assert_int(game.hud.edge_indicators.planet_markers().size()).is_equal(0)


func test_real_sim_without_the_sector_contract_still_reaches_map() -> void:
	if not Game.real_sim_available():
		return
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	add_child(game)
	game.bands.auto_switch = false
	game.bands.toggle_map()
	assert_int(game.bands.band).is_equal(BandController.Band.MAP)
	assert_int(game.hud.map_overlay.planet_at(Vector2(640.0, 200.0))).is_equal(-1)
	game.hud.refresh()
	assert_bool(game.hud.map_card.visible).is_false()
