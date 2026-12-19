extends ClientTestBase
## M6.1 space layer: orbit slot markers above the ring in the Build view, a tap
## opens the satellite list, Build / drag places a satellite, its menu sells
## it, < > walk the orbit, and the real SimServer runs the satellites.


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.force_mock = true
	game.planet_picker_enabled = false
	add_child(game)
	var sim: MockSimServer = game.sim as MockSimServer
	sim.auto_advance = false
	game.planet_view.view_zoom = game.camera.get_zoom_value()
	game.planet_view.sync()
	game.orbit_view.sync()
	sim.clear_calls()
	return game


func _tap_at(game: Game, pos: Vector2) -> void:
	game.input_router.advance(1.0)
	tap(game.input_router, pos)


func _orbit_screen(game: Game, k: int) -> Vector2:
	game.orbit_view.sync()
	return game.world_to_screen(game.orbit_view.slot_position(k))


## An orbit slot on the left half of the screen, clear of the menu on the right.
func _left_slot(game: Game) -> int:
	for k: int in game.orbit_view.slot_count:
		if _orbit_screen(game, k).x < game.world_to_screen(Vector2.ZERO).x:
			return k
	return 0


func _mouse(pos: Vector2, pressed: bool) -> InputEventMouseButton:
	var e: InputEventMouseButton = InputEventMouseButton.new()
	e.button_index = MOUSE_BUTTON_LEFT
	e.pressed = pressed
	e.position = pos
	e.global_position = pos
	return e


func _motion(pos: Vector2) -> InputEventMouseMotion:
	var e: InputEventMouseMotion = InputEventMouseMotion.new()
	e.button_mask = MOUSE_BUTTON_MASK_LEFT
	e.position = pos
	e.global_position = pos
	return e


func test_every_planet_has_orbit_slots_and_satellites() -> void:
	var game: Game = _make_game()
	assert_int(game.orbit_view.slot_count).is_greater_equal(3)
	assert_float(game.orbit_view.orbit_radius).is_greater(game.planet_view.radius * 1.3)
	assert_int(game.orbit_view.defs.size()).is_greater_equal(3)


func test_tapping_an_orbit_slot_opens_the_satellite_list_and_builds() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var menu: BuildMenu = game.hud.build_menu
	sim.debug_set_stardust(1000.0)
	var k: int = _left_slot(game)
	_tap_at(game, _orbit_screen(game, k) + Vector2(12.0, 8.0))  # a thumb a little off
	assert_int(game.selected_orbit).is_equal(k)
	assert_int(game.selected_slot).is_equal(-1)
	assert_bool(menu.is_open()).is_true()
	assert_int(menu.layer).is_equal(BuildMenu.ORBIT_LAYER)
	assert_str(menu.info_text()).contains("sun beam")
	var sat: int = menu.previewed
	assert_int(sat).is_greater_equal(0)
	assert_int(game.orbit_view.ghost_satellite).is_equal(sat)
	menu.build_button().pressed.emit()
	var placed: Array[Array] = sim.calls_to(&"place_satellite")
	assert_int(placed.size()).is_equal(1)
	assert_int(placed[0][0]).is_equal(k)
	assert_int(placed[0][1]).is_equal(sat)
	assert_int(game.selected_orbit).is_equal(-1)
	assert_int(sim.calls_to(&"place_building").size()).is_equal(0)


func test_a_built_satellite_opens_its_info_and_sells_on_a_second_tap() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var menu: BuildMenu = game.hud.build_menu
	sim.debug_set_stardust(1000.0)
	var k: int = _left_slot(game)
	sim.place_satellite(k, 0)
	_tap_at(game, _orbit_screen(game, k))
	assert_int(game.selected_orbit).is_equal(k)
	assert_str(menu.info_text()).contains("Orbit slot")
	assert_bool(menu.sell_button().visible).is_true()
	sim.clear_calls()
	menu.sell_button().pressed.emit()
	assert_int(sim.calls_to(&"sell_satellite").size()).is_equal(0)  # armed only
	menu.sell_button().pressed.emit()
	assert_int(sim.calls_to(&"sell_satellite").size()).is_equal(1)
	assert_int(sim.get_orbit_slots()[k]["satellite"]).is_equal(-1)


func test_dragging_a_satellite_tile_onto_an_orbit_slot_builds_there() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var menu: BuildMenu = game.hud.build_menu
	sim.debug_set_stardust(1000.0)
	var k: int = _left_slot(game)
	var other: int = posmod(k + 1, game.orbit_view.slot_count)
	_tap_at(game, _orbit_screen(game, k))
	sim.clear_calls()
	var tile: Button = menu.building_button(1)
	var from: Vector2 = tile.get_global_rect().get_center()
	var to: Vector2 = _orbit_screen(game, other)
	tile.gui_input.emit(_mouse(from, true))
	tile.gui_input.emit(_motion(from.lerp(to, 0.5)))
	tile.gui_input.emit(_motion(to))
	tile.gui_input.emit(_mouse(to, false))
	var placed: Array[Array] = sim.calls_to(&"place_satellite")
	assert_int(placed.size()).is_equal(1)
	assert_int(placed[0][0]).is_equal(other)
	assert_int(placed[0][1]).is_equal(1)
	assert_bool(menu.is_open()).is_true()  # ready for the next drag
	assert_int(menu.layer).is_equal(BuildMenu.ORBIT_LAYER)


func test_menu_arrows_walk_the_orbit() -> void:
	var game: Game = _make_game()
	var n: int = game.orbit_view.slot_count
	_tap_at(game, _orbit_screen(game, _left_slot(game)))
	var start: int = game.selected_orbit
	game.step_selection(1)
	assert_int(game.selected_orbit).is_equal(posmod(start + 1, n))
	game.step_selection(-1)
	game.step_selection(-1)
	assert_int(game.selected_orbit).is_equal(posmod(start - 1, n))


func test_ring_taps_still_pick_ground_slots() -> void:
	var game: Game = _make_game()
	var left: int = game.planet_view.slot_count / 2
	_tap_at(game, game.slot_screen_position(left))
	assert_int(game.selected_slot).is_equal(left)
	assert_int(game.selected_orbit).is_equal(-1)


func test_real_sim_laser_sat_shoots_in_a_wave() -> void:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	game.weapon_id = "slingshot"
	add_child(game)
	var sim: SimServer = game.sim as SimServer
	sim.step_ticks(1)
	assert_int(sim.get_orbit_slot_count()).is_greater_equal(3)
	var laser: int = -1
	for d: Dictionary in sim.get_satellite_defs():
		if str(d["kind"]) == "laser":
			laser = int(d["index"])
	assert_int(laser).is_greater_equal(0)
	# Slot 0 sits at 45 degrees, over lane A (30 degrees) where wave 1 comes in.
	sim.place_satellite(0, laser)
	sim.step_ticks(1)
	var placed: int = 0
	for s: Dictionary in sim.get_orbit_slots():
		placed += 1 if int(s["satellite"]) == laser else 0
	assert_int(placed).is_greater_equal(1)
	sim.start_wave()
	var fired: bool = false
	for t: int in 30 * 60:
		sim.step_ticks(1)
		for e: Dictionary in sim.drain_events():
			fired = fired or str(e["type"]) == "SatelliteFired"
		if fired:
			break
	assert_bool(fired).is_true()
