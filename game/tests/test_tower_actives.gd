extends ClientTestBase
## M5.3 tower actives in the client: the quick-bar (one entry per built tower
## with an active, tap / click / number keys, cooldown ring, lit state), keys
## off while something else owns them, tap a tower in the Watch view to fire,
## cooldown rings on the planet, and the SimServer block on the real binding
## and the mock.


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.force_mock = true
	game.planet_picker_enabled = false
	add_child(game)
	var sim: MockSimServer = game.sim as MockSimServer
	sim.auto_advance = false
	sim.debug_set_stardust(5000.0)
	game.planet_view.view_zoom = game.camera.get_zoom_value()
	game.planet_view.sync()
	sim.drain_events()
	sim.clear_calls()
	return game


func _index(defs: Array, id: String) -> int:
	for def: Dictionary in defs:
		if str(def["id"]) == id:
			return int(def["index"])
	return -1


func _refresh(game: Game) -> void:
	game.planet_view.sync()
	game.actives.refresh(game._quick_keys_allowed())


## A lit and an unlit ground slot of the mock's planet right now.
func _lit_and_dark(game: Game) -> Vector2i:
	game.planet_view.sync()
	var lit: int = -1
	var dark: int = -1
	for slot: int in game.planet_view.slot_count:
		var flags: int = game.planet_view.site_flags[slot]
		if lit < 0 and (flags & 3) == PlanetView.FLAG_LIT:
			lit = slot
		elif dark < 0 and (flags & PlanetView.FLAG_LIT) == 0:
			dark = slot
	return Vector2i(lit, dark)


func test_real_and_mock_sim_expose_actives() -> void:
	var server: SimServer = auto_free(SimServer.new())
	assert_array(server.load_content("res://content")).is_empty()
	server.new_run(3)
	var mock: MockSimServer = _make_game().sim as MockSimServer  # loads the shipped content
	for sim: Node in [server, mock]:
		assert_bool(sim.has_method(&"get_light_charge_mult")).is_true()
		assert_float(float(sim.get_light_charge_mult())).is_equal_approx(2.0, 0.0001)
		var defs: Array[Dictionary] = sim.get_building_defs()
		for id: String in ["gatling", "flak", "cryo", "sun_lens"]:
			var def: Dictionary = defs[_index(defs, id)]
			assert_bool(bool(def["has_active"])).override_failure_message(id + " has no active").is_true()
		assert_str(str(defs[_index(defs, "cryo")]["active"]["kind"])).is_equal("pulse")
		assert_str(str(defs[_index(defs, "gatling")]["active"]["kind"])).is_equal("boost")
		assert_bool(bool(defs[_index(defs, "railgun")]["has_active"])).is_false()


func test_quick_bar_lists_active_towers_and_fires_them() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var bar: QuickBar = game.hud.quick_bar
	_refresh(game)
	assert_bool(bar.visible).is_false()  # nothing built yet
	var defs: Array[Dictionary] = sim.get_building_defs()
	sim.place_building(9, _index(defs, "sun_lens"), 0.0, 0)
	sim.place_building(3, _index(defs, "gatling"), 0.0, 0)
	sim.place_building(6, _index(defs, "railgun"), 0.0, 0)  # no active: not listed
	_refresh(game)
	assert_bool(bar.visible).is_true()
	assert_int(bar.entry_count()).is_equal(2)
	assert_int(bar.site_at(0)).is_equal(3)  # ring order
	assert_int(bar.site_at(1)).is_equal(9)
	assert_bool(bar.entry(0).is_ready()).is_true()
	assert_float(bar.entry(0).charge()).is_equal(1.0)
	# Tap / click an entry.
	sim.clear_calls()
	bar.entry(1).pressed.emit()
	assert_int(sim.calls_to(&"activate_building").size()).is_equal(1)
	assert_int(sim.calls_to(&"activate_building")[0][0]).is_equal(9)
	_refresh(game)
	assert_bool(bar.entry(1).is_ready()).is_false()
	assert_float(bar.entry(1).running).is_greater(0.0)
	# The entries block world taps; the empty bar area does not.
	assert_bool(game.hud.is_point_over_ui(bar.entry(0).get_global_rect().get_center())).is_true()


func test_number_keys_fire_entries_only_without_a_modal() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var bar: QuickBar = game.hud.quick_bar
	var defs: Array[Dictionary] = sim.get_building_defs()
	sim.place_building(3, _index(defs, "gatling"), 0.0, 0)
	sim.place_building(9, _index(defs, "flak"), 0.0, 0)
	_refresh(game)
	sim.clear_calls()
	bar._unhandled_key_input(key(KEY_2, true))
	assert_int(sim.calls_to(&"activate_building").size()).is_equal(1)
	assert_int(sim.calls_to(&"activate_building")[0][0]).is_equal(9)
	bar._unhandled_key_input(key(KEY_5, true))  # no 5th entry
	assert_int(sim.calls_to(&"activate_building").size()).is_equal(1)
	# A modal (e.g. M5.6's card offer) takes the number keys.
	var modal: Control = auto_free(Control.new())
	modal.add_to_group(&"modal")
	game.hud.root.add_child(modal)
	_refresh(game)
	assert_bool(bar.keys_enabled).is_false()
	bar._unhandled_key_input(key(KEY_1, true))
	assert_int(sim.calls_to(&"activate_building").size()).is_equal(1)
	modal.visible = false
	_refresh(game)
	assert_bool(bar.keys_enabled).is_true()
	# The Build view's upgrade rows own 1/2 while a tower's menu is open.
	game.bands.snap_to(BandController.Band.SURFACE)
	game._select_slot(3)
	_refresh(game)
	assert_bool(game.hud.build_menu.upgrades.is_visible_in_tree()).is_true()
	assert_bool(bar.keys_enabled).is_false()
	game.clear_selection()
	_refresh(game)
	assert_bool(bar.keys_enabled).is_true()


func test_lit_entry_shows_light_and_recharges_faster() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var bar: QuickBar = game.hud.quick_bar
	var slots: Vector2i = _lit_and_dark(game)
	assert_int(slots.x).is_greater_equal(0)
	assert_int(slots.y).is_greater_equal(0)
	var gatling: int = _index(sim.get_building_defs(), "gatling")
	sim.place_building(slots.x, gatling, 0.0, 0)
	sim.place_building(slots.y, gatling, 0.0, 0)
	sim.activate_building(slots.x)
	sim.activate_building(slots.y)
	sim.debug_set_phase(1)  # the mock runs timers during a wave
	sim.step_ticks(30)
	game._handle_events()  # BuildingActivated gives each ring its full cooldown
	_refresh(game)
	var lit_i: int = 0 if bar.site_at(0) == slots.x else 1
	var lit: QuickBarEntry = bar.entry(lit_i)
	var dark: QuickBarEntry = bar.entry(1 - lit_i)
	assert_bool(lit.in_light()).is_true()
	assert_bool(dark.in_light()).is_false()
	assert_float(lit.charge()).is_greater(dark.charge())
	var lit_spent: float = lit.full - lit.cooldown
	var dark_spent: float = dark.full - dark.cooldown
	assert_float(lit_spent / dark_spent).is_equal_approx(sim.get_light_charge_mult(), 0.05)
	# The planet draws the same charge as a ring on each tower.
	assert_bool(game.planet_view.active_charge.has(slots.x)).is_true()
	assert_float(game.planet_view.active_charge[slots.x]).is_equal_approx(lit.charge(), 0.0001)


func test_tap_tower_in_watch_view_fires_its_active() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = game.sim as MockSimServer
	var defs: Array[Dictionary] = sim.get_building_defs()
	sim.place_building(4, _index(defs, "cryo"), 0.0, 0)
	sim.place_building(12, _index(defs, "railgun"), 0.0, 0)
	game.bands.snap_to(BandController.Band.ORBIT)
	game.planet_view.view_zoom = game.camera.get_zoom_value()
	game.planet_view.sync()
	sim.clear_calls()
	game._on_tapped(game.site_screen_position(4))
	assert_int(sim.calls_to(&"activate_building").size()).is_equal(1)
	assert_int(sim.calls_to(&"activate_building")[0][0]).is_equal(4)
	assert_int(game.bands.band).is_equal(BandController.Band.ORBIT)  # stayed in Watch
	# A tower without an active keeps the old rule (to the Build view).
	game._on_tapped(game.site_screen_position(12))
	assert_int(sim.calls_to(&"activate_building").size()).is_equal(1)
