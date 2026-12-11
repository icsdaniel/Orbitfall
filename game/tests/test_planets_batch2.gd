extends ClientTestBase
## M4.6 in the client, on the real SimServer (m4_sector_b): the Comet moves in
## Map (and its orbit is drawn) while a wave spawns, the Bastion's moons are
## drawn with the card's "Moons first (n/3)" line, the Shipyard's countdown
## text, the forecast's big-launch mark, and a Dreadnought's HP bar.


func _real_game(wave_set: String) -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	add_child(game)
	game.bands.auto_switch = false
	game.sim.set_threaded(false)
	game.wave_set = Array(game.sim.get_wave_sets()).find(wave_set)
	assert_int(game.wave_set).is_greater_equal(0)
	game.restart()
	game.sim.step_ticks(2)
	return game


func _open_card(game: Game, index: int) -> void:
	game.bands.snap_to(BandController.Band.MAP)
	game.hud.map_overlay.selected_index = index
	game.hud.map_overlay.refresh()
	game._refresh_forecast()
	game.hud.refresh()


func _planet(game: Game, id: String) -> Dictionary:
	for p: Dictionary in game.sim.get_enemy_planets():
		if str(p["id"]) == id:
			return p
	return {}


func _redraw(overlay: MapOverlay) -> void:
	overlay.refresh()
	overlay.queue_redraw()
	await get_tree().process_frame
	await get_tree().process_frame


func test_shipyard_countdown_text() -> void:
	assert_str(MapOverlay.big_launch_text({"big_launch_every": 3, "big_launch_in": 2})).is_equal(
		"Big launch in 3 waves")
	assert_str(MapOverlay.big_launch_text({"big_launch_every": 3, "big_launch_in": 0})).is_equal(
		"Big launch next wave")
	assert_str(MapOverlay.big_launch_text({"big_launch_every": 3, "big_launch_now": true})).is_equal(
		"Big launch now")
	assert_str(MapOverlay.big_launch_text({"name": "Plain"})).is_equal("")
	if not Game.real_sim_available():
		push_warning("real SimServer not available: skipped")
		return
	var game: Game = _real_game("m4_sector_b")
	var yard: Dictionary = _planet(game, "shipyard")
	assert_int(int(yard["big_launch_every"])).is_equal(3)
	assert_int(int(yard["big_launch_in"])).is_equal(2)  # wave 3, seen before wave 1
	var names: Dictionary = {"dreadnought": "Dreadnought", "carrier": "Carrier"}
	var lines: String = "\n".join(Hud.gimmick_lines(yard, names))
	assert_str(lines).contains("Big launch in 3 waves: 1 Dreadnought")
	assert_str(lines).contains("every 3 waves")
	_open_card(game, int(yard["index"]))
	assert_str(game.hud.map_card_text(yard)).contains("Big launch in 3 waves")
	var overlay: MapOverlay = game.hud.map_overlay
	await _redraw(overlay)
	assert_int(overlay.countdowns_drawn).is_equal(1)
	# The forecast marks wave 3's big launch (with its counts) as soon as it is in reach.
	var forecast: Array[Dictionary] = game.sim.get_forecast(3)
	assert_int(forecast.size()).is_equal(3)
	var big: int = 0
	for entry: Dictionary in forecast[2]["entries"]:
		if bool(entry["big_launch"]):
			big += 1
			assert_int(int(entry["count"])).is_greater(0)
	assert_int(big).is_equal(1)  # a Dreadnought (M4.7: the Carrier beside it is gone)
	# The strip draws it with its mark.
	var strip: ForecastStrip = auto_free(ForecastStrip.new())
	add_child(strip)
	strip.set_enemy_defs(game.sim.get_enemy_defs())
	strip.set_sources(game.sim.get_enemy_planets())
	strip.show_forecast(forecast)
	var marked: int = 0
	for card: int in strip.card_count():
		for icon: ForecastStrip.EntryIcon in strip.entries_of(card):
			marked += 1 if icon.big_launch and icon.count > 0 else 0
	assert_int(marked).is_equal(1)


func test_comet_moves_in_map_and_its_orbit_is_drawn() -> void:
	if not Game.real_sim_available():
		push_warning("real SimServer not available: skipped")
		return
	var game: Game = _real_game("m4_sector_b")
	var comet: Dictionary = _planet(game, "comet")
	assert_float(float(comet["orbit_speed"])).is_greater(0.0)
	var before: Vector2 = MapOverlay.planet_world(comet)
	assert_float(before.length()).is_equal_approx(float(comet["orbit_distance"]), 1.0)
	_open_card(game, int(comet["index"]))
	assert_str(game.hud.map_card_text(comet)).contains("Orbits home 1.2°/s")
	var overlay: MapOverlay = game.hud.map_overlay
	await _redraw(overlay)
	assert_int(overlay.orbits_drawn).is_equal(1)
	# Between waves it rests; during the spawn window it moves, and so does its lane.
	game.sim.step_ticks(60)
	assert_vector(MapOverlay.planet_world(_planet(game, "comet"))).is_equal_approx(before, Vector2(0.5, 0.5))
	game.sim.start_wave()
	game.sim.step_ticks(30 * 5)
	comet = _planet(game, "comet")
	var after: Vector2 = MapOverlay.planet_world(comet)
	assert_float(rad_to_deg(before.angle_to(after))).is_between(5.0, 7.0)  # 1.2 deg/s for 5 s
	assert_float(after.length()).is_equal_approx(before.length(), 1.0)
	assert_float(angle_difference(float(comet["lane_bearing"]), after.angle())).is_between(-0.01, 0.01)
	# The forecast's wave in flight points the Comet's lane where it is now.
	game._refresh_forecast()
	var seen: bool = false
	for wave: Dictionary in game.sim.get_forecast(1).slice(0, 1):
		for entry: Dictionary in wave["entries"]:
			if int(entry["source"]) == int(comet["index"]):
				seen = true
				assert_float(angle_difference(float(entry["lane_bearing"]), after.angle())).is_between(-0.01, 0.01)
				assert_float(float(entry["lane_sweep"])).is_greater(0.0)
	assert_bool(seen).is_true()


func test_bastion_moons_drawn_and_card_line() -> void:
	assert_str(MapOverlay.moons_text({"moon_count": 3, "moons_alive": 2})).is_equal("Moons first (2/3)")
	assert_str(MapOverlay.moons_text({"moon_count": 3, "moons_alive": 0})).is_equal("Moons down: open to fire")
	assert_str(MapOverlay.moons_text({})).is_equal("")
	if not Game.real_sim_available():
		push_warning("real SimServer not available: skipped")
		return
	var game: Game = _real_game("m4_sector_b")
	var bastion: Dictionary = _planet(game, "bastion")
	var index: int = int(bastion["index"])
	assert_int(int(bastion["moon_count"])).is_equal(3)
	assert_int((bastion["moons"] as Array).size()).is_equal(3)
	_open_card(game, index)
	assert_str(game.hud.map_card_text(bastion)).contains("Moons first (3/3)")
	var overlay: MapOverlay = game.hud.map_overlay
	await _redraw(overlay)
	assert_int(overlay.moons_drawn).is_equal(3)
	# A hit from home takes down the facing moon, not the planet.
	game.sim.debug_damage_enemy_planet(index, 500.0)
	game.sim.step_ticks(2)
	bastion = _planet(game, "bastion")
	assert_int(int(bastion["moons_alive"])).is_equal(2)
	assert_float(float(bastion["hp"])).is_equal(float(bastion["hp_max"]))
	assert_str(game.hud.map_card_text(bastion)).contains("Moons first (2/3)")
	await _redraw(overlay)
	assert_int(overlay.moons_drawn).is_equal(2)


func test_dreadnought_has_a_big_hp_bar_with_child_pips() -> void:
	var sim: MockSimServer = make_sim()
	sim.debug_spawn("dreadnought", Vector2(400.0, 0.0))
	var units: Array[Dictionary] = sim.get_large_units()
	assert_int(units.size()).is_equal(1)
	var dread: Dictionary = EntityView.hp_bar_layout(units[0], 1.0)
	var carrier: Dictionary = EntityView.hp_bar_layout({
		"pos": Vector2.ZERO, "radius": 26.0, "hp_frac": 1.0, "segments": 6,
		"children": 8, "children_max": 8}, 1.0)
	assert_float((dread["fill"] as Rect2).size.x).is_greater((carrier["fill"] as Rect2).size.x)
	assert_bool(bool(dread["boss"])).is_false()
	if not Game.real_sim_available():
		return
	var server: SimServer = auto_free(SimServer.new())
	assert_array(server.load_content("res://content")).is_empty()
	for def: Dictionary in server.get_enemy_defs():
		if str(def["id"]) == "dreadnought":
			assert_bool(bool(def["hp_bar"])).is_true()
			assert_str(str(server.get_enemy_defs()[int((def["launches"] as Dictionary)["enemy"])]["id"])).is_equal(
				"carrier")
