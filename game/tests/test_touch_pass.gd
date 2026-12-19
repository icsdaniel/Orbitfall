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
