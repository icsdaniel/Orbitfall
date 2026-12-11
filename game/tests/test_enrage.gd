extends ClientTestBase
## M4.7: enrage (run pacing) through the real SimServer and the client: a sector
## run reports when it enrages, the forecast carries each wave's enrage steps,
## the Map card line reads them and an enraged forecast card says so.


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	add_child(game)
	assert_bool(game.sim is SimServer).is_true()
	game.wave_set = Array(game.sim.get_wave_sets()).find("m4_sector")
	assert_int(game.wave_set).is_greater_equal(0)
	game._start_run(5)
	game.sim.step_ticks(1)
	return game


func test_sector_run_reports_its_enrage_clock() -> void:
	var game: Game = _make_game()
	var info: Dictionary = game.sim.get_enrage()
	assert_int(int(info["after_waves"])).is_equal(18)
	assert_int(int(info["wave_number"])).is_equal(1)
	assert_int(int(info["steps"])).is_equal(0)
	assert_float(float(info["count_mult_per_wave"])).is_equal_approx(1.15, 0.0001)
	assert_str(Hud.enrage_text(info)).is_equal("Enrages from run wave 19 (in 18 waves)")
	for wave: Dictionary in game.sim.get_forecast(3):
		assert_int(int(wave.get("enrage", -1))).is_equal(0)
		assert_float(float(wave.get("toughness", 0.0))).is_equal_approx(1.0, 0.0001)


func test_non_sector_run_never_enrages() -> void:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = false
	add_child(game)
	game.wave_set = Array(game.sim.get_wave_sets()).find("m1")
	game._start_run(5)
	game.sim.step_ticks(1)
	assert_int(int(game.sim.get_enrage()["after_waves"])).is_equal(0)
	assert_str(Hud.enrage_text(game.sim.get_enrage())).is_equal("")


func test_enrage_text_counts_down_and_names_the_multipliers() -> void:
	var info: Dictionary = {"after_waves": 18, "wave_number": 19, "steps": 0,
		"count_mult_per_wave": 1.15, "toughness_mult_per_wave": 1.15}
	assert_str(Hud.enrage_text(info)).is_equal("Enrages from run wave 19 (next wave)")
	info["wave_number"] = 21
	info["steps"] = 3
	assert_str(Hud.enrage_text(info)).is_equal(
		"ENRAGED (W21): units ×1.52, toughness ×1.52, worse each wave")


func test_enraged_forecast_card_says_so() -> void:
	var strip: ForecastStrip = auto_free(ForecastStrip.new())
	add_child(strip)
	var calm: Array[Dictionary] = [{"wave": 1, "light_mult": 1.0, "exact": true, "enrage": 0, "entries": []}]
	strip.show_forecast(calm)
	assert_bool(_has_label(strip, "RAGE")).is_false()
	var raging: Array[Dictionary] = [{"wave": 2, "light_mult": 1.0, "exact": true, "enrage": 2, "entries": []}]
	strip.show_forecast(raging)
	assert_bool(_has_label(strip, "RAGE+2")).is_true()


func _has_label(root: Node, text: String) -> bool:
	for node: Node in root.find_children("*", "Label", true, false):
		if (node as Label).text.contains(text):
			return true
	return false
