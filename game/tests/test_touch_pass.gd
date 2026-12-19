extends ClientTestBase
## Touch pass: rim-wide slot picking, two quick taps on the ring, stepping the
## selection with the menu's < >, icon tiles in the build menu, keyboard hints
## dropped on touch devices, and the open menu on top of the right-thumb buttons.


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.force_mock = true
	game.planet_picker_enabled = false
	add_child(game)
	var sim: MockSimServer = game.sim as MockSimServer
	sim.auto_advance = false
	game.planet_view.view_zoom = game.camera.get_zoom_value()
	game.planet_view.sync()
	sim.clear_calls()
	return game


func after_test() -> void:
	UiKit.force_touch = false


## Screen point on the line through `slot`, `dist` world units from the centre.
func _along(game: Game, slot: int, dist: float) -> Vector2:
	return game.world_to_screen(Vector2.from_angle(game.planet_view.slot_world_angle(slot)) * dist)


func _tap_at(game: Game, pos: Vector2) -> void:
	game.input_router.advance(1.0)  # never a double-tap with the previous one
	tap(game.input_router, pos)


func test_a_tap_anywhere_in_a_slots_wedge_picks_it() -> void:
	var game: Game = _make_game()
	var view: PlanetView = game.planet_view
	var r: float = view.radius
	var zoom: float = game.camera.get_zoom_value()
	# Inside the rim, on the marker and well past it: all the same slot.
	for dist: float in [r * 0.6, r * 0.9, view.marker_radius(0), view.marker_radius(0) + 60.0 / zoom]:
		game.clear_selection()
		_tap_at(game, _along(game, 7, dist))
		assert_int(game.selected_slot).override_failure_message("dist %.1f" % dist).is_equal(7)
	# The planet's core and far sky pick nothing.
	game.clear_selection()
	_tap_at(game, _along(game, 7, r * 0.2))
	assert_int(game.selected_slot).is_equal(-1)
	_tap_at(game, _along(game, 7, view.marker_radius(0) + 200.0 / zoom))
	assert_int(game.selected_slot).is_equal(-1)


func test_site_near_picks_the_elevated_ring_only_where_it_can_be_used() -> void:
	var game: Game = _make_game()
	var view: PlanetView = game.planet_view
	if view.layer_count < 2:
		return
	var n: int = view.slot_count
	var outer: Vector2 = Vector2.from_angle(view.slot_world_angle(4)) * (view.marker_radius(1) + 2.0)
	assert_int(view.site_near(outer, 0.45, 40.0)).is_equal(4)  # nothing below: ground
	game.sim.place_building(4, 0, 0.0)
	game.sim.step_ticks(1)
	view.sync()
	assert_int(view.site_near(outer, 0.45, 40.0)).is_equal(4 + n)


func test_two_quick_taps_on_the_ring_pick_twice_and_keep_the_view() -> void:
	var game: Game = _make_game()
	var left: int = game.planet_view.slot_count / 2  # clear of the menu on the right
	_tap_at(game, game.slot_screen_position(left))
	assert_int(game.selected_slot).is_equal(left)
	game.input_router.advance(0.1)
	tap(game.input_router, game.slot_screen_position(left + 1))
	assert_int(game.bands.band).is_equal(BandController.Band.SURFACE)
	assert_int(game.selected_slot).is_equal(left + 1)


func test_menu_arrows_step_the_selection_and_wrap() -> void:
	var game: Game = _make_game()
	var menu: BuildMenu = game.hud.build_menu
	var n: int = game.planet_view.slot_count
	_tap_at(game, game.slot_screen_position(0))
	(menu.find_child("SlotNext", true, false) as Button).pressed.emit()
	assert_int(game.selected_slot).is_equal(1)
	assert_int(menu.slot).is_equal(1)
	(menu.find_child("SlotPrev", true, false) as Button).pressed.emit()
	(menu.find_child("SlotPrev", true, false) as Button).pressed.emit()
	assert_int(game.selected_slot).is_equal(n - 1)
	assert_bool(menu.is_open()).is_true()


func test_stepping_skips_over_a_wide_building() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var view: PlanetView = game.planet_view
	var wide: int = sim.debug_add_building("wide", {"footprint": 3, "layer": 0, "cost": 0.0})
	view.building_defs = sim.get_building_defs()
	var at: int = view.slot_count / 2
	sim.place_building(at, wide)
	view.sync()
	assert_int(view.site_owner(at + 2)).is_equal(at)
	_tap_at(game, game.slot_screen_position(at - 1))
	game.step_selection(1)
	assert_int(game.selected_slot).is_equal(at)  # the wide building, at its anchor
	game.step_selection(1)
	assert_int(game.selected_slot).is_equal(at + 3)  # past its footprint
	game.step_selection(-1)
	assert_int(game.selected_slot).is_equal(at)


func test_building_tiles_show_shape_and_cost_and_name_the_preview() -> void:
	var game: Game = _make_game()
	var menu: BuildMenu = game.hud.build_menu
	_tap_at(game, game.slot_screen_position(2))
	var def: Dictionary = game.sim.get_building_defs()[0]
	var tile: Button = menu.building_button(int(def["index"]))
	assert_str(tile.text).is_equal("")
	assert_str(tile.tooltip_text).contains(str(def["name"]))
	assert_str((tile.get_node("Cost") as Label).text).is_equal(str(roundi(float(def["cost"]))))
	tile.pressed.emit()  # preview
	assert_str(menu.info_text()).contains(str(def["name"]))
	assert_float(tile.size.x).is_greater_equal(BuildMenu.BUTTON_WIDTH)
	assert_float(tile.size.y).is_greater_equal(BuildMenu.BUTTON_HEIGHT)


func test_keyboard_hints_drop_on_touch_devices() -> void:
	assert_str(UiKit.key_hint("  X")).is_equal("  X")
	UiKit.force_touch = true
	assert_bool(UiKit.touch_device()).is_true()
	assert_str(UiKit.key_hint("  X")).is_equal("")


func test_open_build_menu_is_above_the_right_thumb_buttons() -> void:
	var game: Game = _make_game()
	var menu: BuildMenu = game.hud.build_menu
	var ability: Control = game.hud.ability_button
	assert_object(menu.get_parent()).is_same(ability.get_parent())
	assert_int(menu.get_index()).is_greater(ability.get_index())


# --- touch pass, part 2 (review follow-ups) ---

func _missile_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	game.weapon_id = "target_missiles"
	add_child(game)
	game.sim.step_ticks(1)
	game.sim.start_wave()
	return game


## Steps the wave until an enemy outside the Build view's slot band is in reach.
func _enemy_off_the_ring(game: Game) -> Dictionary:
	for k: int in 30 * 60:
		game.sim.step_ticks(1)
		game.planet_view.sync()
		for e: Dictionary in game.marks.enemies():
			var pos: Vector2 = e["pos"]
			if pos.length() < game.marks.reach() - 60.0 \
					and game._site_for_tap(game.world_to_screen(pos)) < 0 \
					and not game.hud.is_point_over_ui(game.world_to_screen(pos)):
				return e
	return {}


func test_build_view_tap_on_an_enemy_off_the_ring_marks_it() -> void:
	var game: Game = _missile_game()
	game.bands.snap_to(BandController.Band.SURFACE)
	var enemy: Dictionary = _enemy_off_the_ring(game)
	assert_bool(enemy.is_empty()).is_false()
	game.sim.drain_events()
	game._on_tapped(game.world_to_screen(enemy["pos"]))
	game.sim.step_ticks(1)
	assert_int(int(game.sim.get_weapon()["marks"])).is_equal(1)
	assert_int(game.selected_slot).is_equal(-1)


func test_quick_second_tap_after_a_mark_marks_again_and_keeps_the_view() -> void:
	var game: Game = _missile_game()
	game.bands.snap_to(BandController.Band.ORBIT)
	var enemy: Dictionary = _enemy_off_the_ring(game)
	assert_bool(enemy.is_empty()).is_false()
	var at: Vector2 = game.world_to_screen(enemy["pos"])
	game.input_router.advance(1.0)
	tap(game.input_router, at)
	game.input_router.advance(0.1)
	tap(game.input_router, at + Vector2(4.0, 0.0))
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)
	game.sim.step_ticks(1)
	assert_int(int(game.sim.get_weapon()["marks"])).is_equal(2)


func test_double_tap_on_empty_space_still_toggles_the_view() -> void:
	var game: Game = _make_game()
	var far: Vector2 = game.world_to_screen(Vector2(-game.planet_view.radius * 3.0, 0.0))
	game.input_router.advance(1.0)
	tap(game.input_router, far)
	game.input_router.advance(0.1)
	tap(game.input_router, far)
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)


func test_watch_tap_near_a_tower_snaps_to_its_active() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var cryo: int = -1
	for def: Dictionary in sim.get_building_defs():
		if str(def["id"]) == "cryo":
			cryo = int(def["index"])
	sim.place_building(4, cryo, 0.0, 0)
	game.bands.snap_to(BandController.Band.ORBIT)
	game.planet_view.view_zoom = game.camera.get_zoom_value()
	game.planet_view.sync()
	sim.clear_calls()
	# A finger two slots off (a near miss at this zoom) still fires it.
	game._on_tapped(game.site_screen_position(6))
	assert_int(sim.calls_to(&"activate_building").size()).is_equal(1)
	assert_int(sim.calls_to(&"activate_building")[0][0]).is_equal(4)
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)


func test_ring_taps_favour_the_ground_and_a_second_tap_climbs() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var view: PlanetView = game.planet_view
	if view.layer_count < 2:
		return
	var at: int = view.slot_count / 2
	sim.place_building(at, 0, 0.0)
	view.sync()
	# Halfway between the rings: still the ground.
	var mid: float = 0.5 * (view.marker_radius(0) + view.marker_radius(1))
	_tap_at(game, game.world_to_screen(Vector2.from_angle(view.slot_world_angle(at)) * mid))
	assert_int(game.selected_layer).is_equal(0)
	assert_int(game.selected_slot).is_equal(at)
	# Tap the selected building again: up to the slot above, and back down.
	_tap_at(game, game.slot_screen_position(at))
	assert_int(game.selected_layer).is_equal(1)
	assert_bool(game.hud.build_menu.find_child("GroundBelow", true, false).visible).is_true()
	(game.hud.build_menu.find_child("GroundBelow", true, false) as Button).pressed.emit()
	assert_int(game.selected_layer).is_equal(0)


func test_sell_needs_a_second_tap() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var at: int = game.planet_view.slot_count / 2
	sim.place_building(at, 0, 0.0)
	game.planet_view.sync()
	_tap_at(game, game.slot_screen_position(at))
	var menu: BuildMenu = game.hud.build_menu
	sim.clear_calls()
	menu.sell_button().pressed.emit()
	assert_int(sim.calls_to(&"sell_building").size()).is_equal(0)
	assert_bool(menu.sell_armed()).is_true()
	assert_str(menu.sell_button().text).starts_with("Sell?")
	menu.sell_button().pressed.emit()
	assert_int(sim.calls_to(&"sell_building").size()).is_equal(1)


func test_title_has_its_own_line_and_names_the_building() -> void:
	var game: Game = _make_game()
	var menu: BuildMenu = game.hud.build_menu
	_tap_at(game, game.slot_screen_position(game.planet_view.slot_count / 2))
	var title: Label = menu.find_child("Title", true, false) as Label
	assert_str(title.text).is_equal("Empty slot")
	assert_object(title.get_parent()).is_not_same(menu.find_child("SlotNext", true, false).get_parent())


func test_pause_freezes_time_and_resumes() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	sim.start_wave()
	game.bands.update()
	game.hud.pause_button.pressed.emit()
	assert_bool(game.bands.paused()).is_true()
	assert_float(sim.get_time_scale()).is_equal(0.0)
	assert_bool(game.hud.pause_banner.visible).is_true()
	game.hud.pause_button.pressed.emit()
	game.bands.update()
	assert_bool(game.bands.paused()).is_false()
	assert_float(sim.get_time_scale()).is_greater(0.0)


func test_codex_pauses_the_wave_while_open() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	sim.start_wave()
	game.hud.toggle_codex()
	game._process(0.016)
	game.bands.update()
	assert_float(sim.get_time_scale()).is_equal(0.0)
	game.hud.toggle_codex()
	game._process(0.016)
	game.bands.update()
	assert_float(sim.get_time_scale()).is_greater(0.0)


func test_press_lights_the_slot_under_the_finger() -> void:
	var game: Game = _make_game()
	var at: int = game.planet_view.slot_count / 2
	game.input_router.handle_event(touch(0, game.slot_screen_position(at), true))
	assert_int(game.planet_view.pressed_site).is_equal(at)
	game.input_router.handle_event(touch(0, game.slot_screen_position(at), false))
	assert_int(game.planet_view.pressed_site).is_equal(-1)


# --- drag to build ---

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


func _drag_tile(game: Game, building: int, to: Vector2) -> void:
	var tile: Button = game.hud.build_menu.building_button(building)
	var from: Vector2 = tile.get_global_rect().get_center()
	tile.gui_input.emit(_mouse(from, true))
	tile.gui_input.emit(_motion(from.lerp(to, 0.5)))
	tile.gui_input.emit(_motion(to))
	tile.gui_input.emit(_mouse(to, false))


func test_dragging_a_tile_onto_a_slot_builds_there_and_keeps_the_grid_open() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var menu: BuildMenu = game.hud.build_menu
	var n: int = game.planet_view.slot_count
	sim.debug_set_stardust(10000.0)
	_tap_at(game, game.slot_screen_position(n / 2))
	var defs: Array[Dictionary] = sim.get_building_defs()
	var gatling: int = -1
	for def: Dictionary in defs:
		if str(def["id"]) == "gatling":
			gatling = int(def["index"])
	var target: int = n / 2 + 3
	sim.clear_calls()
	_drag_tile(game, gatling, game.slot_screen_position(target))
	var placed: Array[Array] = sim.calls_to(&"place_building")
	assert_int(placed.size()).is_equal(1)
	assert_int(placed[0][0]).is_equal(target)
	assert_int(placed[0][1]).is_equal(gatling)
	assert_bool(menu.is_open()).is_true()
	assert_int(menu.slot).is_equal(-1)
	assert_int(game.selected_slot).is_equal(-1)
	# The next drag builds again, straight from the open grid.
	_drag_tile(game, gatling, game.slot_screen_position(target + 2))
	assert_int(sim.calls_to(&"place_building").size()).is_equal(2)


func test_dropping_off_the_ring_or_on_a_building_builds_nothing() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var n: int = game.planet_view.slot_count
	sim.place_building(n / 2 + 1, 0, 0.0)
	game.planet_view.sync()
	_tap_at(game, game.slot_screen_position(n / 2))
	sim.clear_calls()
	_drag_tile(game, 0, game.world_to_screen(Vector2(-game.planet_view.radius * 4.0, 0.0)))
	_drag_tile(game, 0, game.slot_screen_position(n / 2 + 1))
	assert_int(sim.calls_to(&"place_building").size()).is_equal(0)
	assert_int(game.selected_slot).is_equal(n / 2)  # the menu's own pick is back


# --- light motes ---

func test_tapping_a_mote_collects_it_in_any_view() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var where: Vector2 = Vector2(0.0, -game.planet_view.radius - 120.0)
	for band: int in [BandController.Band.SURFACE, BandController.Band.ORBIT]:
		game.bands.snap_to(band)
		var id: int = sim.debug_add_mote(where)
		var before: float = float(sim.get_stardust())
		sim.clear_calls()
		# A thumb lands a little off the spark: still collected.
		_tap_at(game, game.world_to_screen(where) + Vector2(30.0, 0.0))
		assert_int(sim.calls_to(&"collect_mote").size()).is_equal(1)
		assert_int(sim.calls_to(&"collect_mote")[0][0]).is_equal(id)
		assert_float(float(sim.get_stardust())).is_equal_approx(before + 3.0, 0.001)
		assert_int(game.selected_slot).is_equal(-1)
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)


func test_real_sim_motes_appear_in_waves_and_a_tap_pays() -> void:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	game.weapon_id = "slingshot"
	add_child(game)
	var sim: SimServer = game.sim as SimServer
	sim.step_ticks(1)
	sim.start_wave()
	var motes: Array = []
	for k: int in 30 * 30:
		sim.step_ticks(1)
		motes = sim.get_motes()
		if not motes.is_empty():
			break
	assert_bool(motes.is_empty()).is_false()
	var m: Dictionary = motes[0]
	var before: float = float(sim.get_stardust())
	game.bands.snap_to(BandController.Band.ORBIT)
	game._on_tapped(game.world_to_screen(Vector2(float(m["x"]), float(m["y"]))))
	sim.step_ticks(1)
	assert_float(float(sim.get_stardust())).is_greater_equal(before + float(m["value"]) - 0.01)
	var collected: bool = false
	for e: Dictionary in sim.drain_events():
		collected = collected or str(e["type"]) == "MoteCollected"
	assert_bool(collected).is_true()
