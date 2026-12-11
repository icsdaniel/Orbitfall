extends ClientTestBase
## M4.3 in the client: the Map card's threat timeline (next 3 waves of the
## selected planet: the next exact, +2/+3 icons only until Scout, then with
## counts), favoured-enemy icons under each planet, and forecast strip entries
## naming their source planet. On the mock and on the real SimServer (m4_sector).


func _mock_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.force_mock = true
	game.planet_picker_enabled = false
	add_child(game)
	(game.sim as MockSimServer).auto_advance = false
	game.bands.auto_switch = false
	return game


func _open_card(game: Game, index: int) -> void:
	game.bands.snap_to(BandController.Band.MAP)
	game.hud.map_overlay.selected_index = index
	game.hud.map_overlay.refresh()
	game._refresh_forecast()
	game.hud.refresh()


func test_card_timeline_shows_three_waves_icons_only_until_scouted() -> void:
	var game: Game = _mock_game()
	var sim: MockSimServer = game.sim as MockSimServer
	_open_card(game, 0)
	var timeline: PlanetTimeline = game.hud.map_timeline
	assert_bool(game.hud.map_card.visible).is_true()
	assert_int(timeline.rows.size()).is_equal(3)
	assert_bool(timeline.row_has_counts(0)).is_true()
	assert_bool(timeline.row_has_counts(1)).is_false()
	assert_bool(timeline.row_has_counts(2)).is_false()
	for k: int in 3:
		assert_int((timeline.rows[k]["entries"] as Array).size()).is_greater(0)
		assert_int(int(timeline.rows[k]["wave"])).is_equal(k + 1)
	var before: float = sim.get_stardust()
	assert_bool(game.hud.scout_button.visible).is_true()
	assert_str(game.hud.scout_button.text).contains("30")
	game.hud.scout_button.pressed.emit()
	_open_card(game, 0)
	assert_float(sim.get_stardust()).is_equal_approx(before - 30.0, 0.001)
	assert_bool(timeline.row_has_counts(1)).is_true()
	assert_bool(timeline.row_has_counts(2)).is_true()
	assert_bool(game.hud.scout_button.disabled).is_true()
	assert_str(game.hud.scout_button.text).contains("W3")
	# Only that planet: the other one's far waves stay icons only.
	_open_card(game, 1)
	assert_bool(timeline.row_has_counts(1)).is_false()


func test_favoured_icons_are_drawn_under_each_living_planet() -> void:
	var game: Game = _mock_game()
	game.bands.snap_to(BandController.Band.MAP)
	var overlay: MapOverlay = game.hud.map_overlay
	overlay.refresh()
	overlay.queue_redraw()
	await get_tree().process_frame
	await get_tree().process_frame
	var expected: int = 0
	for p: Dictionary in game.sim.get_enemy_planets():
		expected += (p["favored"] as PackedStringArray).size()
	assert_int(expected).is_greater(0)
	assert_int(overlay.favored_drawn).is_equal(expected)


func test_forecast_strip_names_the_source_planet() -> void:
	var game: Game = _mock_game()
	game._refresh_forecast()
	var names: PackedStringArray = PackedStringArray()
	for card: int in game.hud.forecast.card_count():
		for icon: ForecastStrip.EntryIcon in game.hud.forecast.entries_of(card):
			names.append(icon.source_name)
	assert_bool(names.has("Forge")).override_failure_message(str(names)).is_true()
	assert_bool(names.has("Hive")).is_true()


func test_real_sim_m4_sector_timeline_and_scout() -> void:
	if not Game.real_sim_available():
		push_warning("real SimServer not available: skipped")
		return
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	add_child(game)
	game.bands.auto_switch = false
	game.sim.set_threaded(false)
	game.wave_set = Array(game.sim.get_wave_sets()).find("m4_sector")
	assert_int(game.wave_set).is_greater_equal(0)
	game.restart()
	game.sim.step_ticks(2)
	game.hud.map_overlay.refresh()
	_open_card(game, 1)  # Hive
	var timeline: PlanetTimeline = game.hud.map_timeline
	assert_int(timeline.rows.size()).is_equal(3)
	assert_bool(timeline.row_has_counts(0)).is_true()
	assert_bool(timeline.row_has_counts(1)).is_false()
	assert_bool(timeline.row_has_counts(2)).is_false()
	# The strip names the source of wave 1's entries.
	var names: PackedStringArray = PackedStringArray()
	for icon: ForecastStrip.EntryIcon in game.hud.forecast.entries_of(0):
		names.append(icon.source_name)
	assert_bool(names.has("Forge")).is_true()
	assert_bool(names.has("Hive")).is_true()
	# Scout Hive (start stardust covers it): waves 2 and 3 show counts, Forge's stay icons.
	game.hud.scout_button.pressed.emit()
	game.sim.step_ticks(2)
	game.hud.map_overlay.refresh()
	_open_card(game, 1)
	assert_int(int(game.sim.get_enemy_planets()[1]["scouted_through"])).is_equal(2)
	assert_bool(timeline.row_has_counts(1)).is_true()
	assert_bool(timeline.row_has_counts(2)).is_true()
	_open_card(game, 0)
	assert_bool(timeline.row_has_counts(1)).is_false()
	# The counts shown are what wave 2 sends: sum of Hive's entries = its budget (12).
	_open_card(game, 1)
	var total: int = 0
	for e: Dictionary in timeline.rows[1]["entries"]:
		total += int(e["count"])
	assert_int(total).is_equal(12)
