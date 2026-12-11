extends ClientTestBase
## M4.4: Siege Cannon and endless through the real SimServer and the Game client:
## the aim hint appears for a Siege Cannon (and says LOCKED when lined up), the
## Won screen's Continue (button or E) sends ContinueEndless and the HUD then
## shows the loop.


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	add_child(game)
	assert_bool(game.sim is SimServer).is_true()
	game.wave_set = Array(game.sim.get_wave_sets()).find("m4_sector")
	assert_int(game.wave_set).is_greater_equal(0)
	game._start_run(11)
	game.sim.step_ticks(1)
	return game


func _siege_index(sim: Node) -> int:
	for def: Dictionary in sim.get_building_defs():
		if bool(def.get("siege", false)):
			return int(def["index"])
	return -1


func _win(game: Game) -> void:
	game.sim.debug_damage_enemy_planet(0, 100000.0)
	game.sim.debug_damage_enemy_planet(1, 100000.0)
	game.sim.step_ticks(2)
	game._process(0.016)


func test_siege_hint_appears_for_a_siege_cannon() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	game.siege_assist.sync()
	assert_bool(game.siege_assist.is_active()).is_false()  # no cannon yet
	var siege: int = _siege_index(sim)
	assert_int(siege).is_greater_equal(0)
	sim.debug_damage_enemy_planet(0, 100000.0)  # the Forge's reward pays for the cannon
	sim.step_ticks(1)
	assert_float(sim.get_stardust()).is_greater_equal(200.0)
	sim.place_building(9, siege, 0.0)
	sim.step_ticks(1)
	game.siege_assist.sync()
	assert_bool(game.siege_assist.is_active()).is_true()
	var hint: Dictionary = game.siege_assist.hint
	for k: String in ["site", "planet", "bearing", "turn", "window", "locked", "pos"]:
		assert_bool(hint.has(k)).override_failure_message("missing " + k).is_true()
	assert_int(int(hint["site"])).is_equal(9)
	assert_int(int(hint["planet"])).is_equal(1)  # the Hive: the only living planet
	assert_float(float(hint["window"])).is_equal_approx(deg_to_rad(5.0), 0.0001)
	var text: String = game.siege_assist.label_text()
	assert_bool(text.ends_with("° >") or text.begins_with("< ")).is_true()
	# Lined up, the label turns into LOCKED.
	game.siege_assist.hint = {"active": true, "locked": true, "turn": 0.01, "bearing": 1.0}
	assert_str(game.siege_assist.label_text()).is_equal("LOCKED")


func test_continue_button_sends_the_command_and_the_hud_shows_the_loop() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	_win(game)
	assert_int(sim.get_phase()).is_equal(Game.PHASE_WON)
	var end: EndScreen = game.hud.end_screen
	assert_bool(end.visible).is_true()
	assert_str(end.title_text()).is_equal("VICTORY")
	assert_str(end.detail_text()).contains("All 2 enemy planets destroyed")
	assert_bool(end.continue_button().visible).is_true()
	end.continue_button().pressed.emit()
	sim.step_ticks(1)
	game._process(0.016)
	assert_bool(sim.is_endless()).is_true()
	assert_int(sim.get_wave_loop()).is_equal(1)
	assert_int(sim.get_phase()).is_equal(Game.PHASE_INTERMISSION)
	assert_bool(end.visible).is_false()
	game.hud.refresh()
	assert_str(game.hud._wave.text).is_equal("Endless · loop 1")
	# The forecast reads the scaled loop.
	var forecast: Array[Dictionary] = sim.get_forecast(1)
	assert_int(int(forecast[0]["loop"])).is_equal(1)


func test_continue_key_and_no_continue_after_a_loss() -> void:
	var game: Game = _make_game()
	var end: EndScreen = game.hud.end_screen
	var asked: Array[int] = [0]
	end.continue_requested.connect(func() -> void: asked[0] += 1)
	end.show_result(true, 1, 6, 6, true)
	end._unhandled_key_input(key(KEY_E, true))
	assert_int(asked[0]).is_equal(1)
	end.show_result(false, 1, 3, 6, true)
	assert_bool(end.continue_button().visible).is_false()
	end._unhandled_key_input(key(KEY_ENTER, true))
	assert_int(asked[0]).is_equal(1)
	# The sim refuses the command outside the Won screen.
	game.sim.continue_endless()
	game.sim.step_ticks(1)
	assert_bool(game.sim.is_endless()).is_false()


func test_wave_label_texts() -> void:
	var game: Game = _make_game()
	assert_str(Hud.wave_text(game.sim, 1, 6)).is_equal("Wave 2 / 6")
	assert_str(Hud.wave_text(null, 1, 6)).is_equal("Wave 2 / 6")


func test_wide_forecast_stops_short_of_the_stats_bar() -> void:
	var game: Game = _make_game()
	var sim: SimServer = game.sim as SimServer
	var strip: ForecastStrip = auto_free(ForecastStrip.new())
	add_child(strip)
	strip.set_enemy_defs(sim.get_enemy_defs())
	strip.show_forecast(sim.get_forecast(5))
	assert_int(strip.card_count()).is_equal(5)
	var full: int = strip.entry_count()
	strip.max_width = 10.0  # nothing fits: the first card still shows
	strip.show_forecast(sim.get_forecast(4))
	assert_int(strip.card_count()).is_equal(1)
	assert_int(strip.entry_count()).is_less(full)
	assert_int(strip.entry_count()).is_equal(strip.entries_of(0).size())
	# In the real HUD the strip ends left of the DBG button and right of the stats bar.
	game.hud.show_forecast(sim.get_forecast(5))
	assert_float(game.hud.forecast.max_width).is_less(game.hud.root.size.x)
