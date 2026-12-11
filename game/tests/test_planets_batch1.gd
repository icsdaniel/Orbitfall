extends ClientTestBase
## M4.5 in the client: Carrier and boss HP bars (child pips, boss crown and a
## taller bar), the Veil hidden in the forecast strip, the Map card timeline and
## the Map itself until scouted, and the info card's gimmick lines. On the real
## SimServer (m4_sector4) where it matters, helpers on the mock.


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


func _planet_index(game: Game, id: String) -> int:
	for p: Dictionary in game.sim.get_enemy_planets():
		if str(p["id"]) == id:
			return int(p["index"])
	return -1


func test_carrier_and_boss_bars_show_children_and_the_crown() -> void:
	var carrier: Dictionary = EntityView.hp_bar_layout({
		"pos": Vector2.ZERO, "radius": 26.0, "hp_frac": 0.5, "segments": 6,
		"children": 3, "children_max": 8}, 1.0)
	assert_int((carrier["pips"] as PackedVector2Array).size()).is_equal(8)
	assert_int(int(carrier["children"])).is_equal(3)
	assert_bool(bool(carrier["boss"])).is_false()
	var boss: Dictionary = EntityView.hp_bar_layout({
		"pos": Vector2.ZERO, "radius": 34.0, "hp_frac": 1.0, "segments": 10, "boss": true,
		"children": 18, "children_max": 18}, 1.0)
	assert_bool(bool(boss["boss"])).is_true()
	assert_float((boss["fill"] as Rect2).size.y).is_greater((carrier["fill"] as Rect2).size.y)
	assert_float((boss["fill"] as Rect2).size.x).is_greater_equal(68.0)
	# Through the mock (content JSON): a Carrier and a boss both get bars; drifters none.
	var sim: MockSimServer = make_sim()
	sim.debug_spawn("carrier", Vector2(400.0, 0.0))
	sim.debug_spawn("hive_queen", Vector2(-400.0, 0.0))
	sim.debug_spawn("drifter_red", Vector2(300.0, 40.0))
	var units: Array[Dictionary] = sim.get_large_units()
	assert_int(units.size()).is_equal(2)
	var bosses: int = 0
	for u: Dictionary in units:
		bosses += 1 if bool(u["boss"]) else 0
		assert_int(int(u["children_max"])).is_greater(0)
	assert_int(bosses).is_equal(1)
	# The view draws them without errors.
	var view: EntityView = auto_free(EntityView.new())
	add_child(view)
	view.sim = sim
	view.sync()
	await get_tree().process_frame


func test_real_sim_large_units_carry_children_and_boss() -> void:
	if not Game.real_sim_available():
		push_warning("real SimServer not available: skipped")
		return
	var server: SimServer = auto_free(SimServer.new())
	assert_array(server.load_content("res://content")).is_empty()
	var carrier: Dictionary = {}
	var queen: Dictionary = {}
	for def: Dictionary in server.get_enemy_defs():
		if str(def["id"]) == "carrier":
			carrier = def
		elif str(def["id"]) == "hive_queen":
			queen = def
	assert_bool(bool(carrier["hp_bar"])).is_true()
	assert_int(int((carrier["launches"] as Dictionary)["total"])).is_equal(8)
	assert_bool(bool(carrier["boss"])).is_false()
	assert_bool(bool(queen["boss"])).is_true()
	assert_bool(bool(queen["hp_bar"])).is_true()
	assert_str(str(queen["name"])).is_equal("Hive Queen")
	# The codex names it a boss and says what it launches.
	var codex: CodexPanel = auto_free(CodexPanel.new())
	add_child(codex)
	codex.build_from(server)
	assert_str(str(codex.enemy_text["hive_queen"])).contains("BOSS")
	assert_str(str(codex.enemy_text["carrier"])).contains("launches 2")


func test_real_sim_veil_is_hidden_in_forecast_and_map_until_scouted() -> void:
	if not Game.real_sim_available():
		push_warning("real SimServer not available: skipped")
		return
	var game: Game = _real_game("m4_sector4")
	var veil: int = _planet_index(game, "veil")
	assert_int(veil).is_greater_equal(0)
	var p: Dictionary = game.sim.get_enemy_planets()[veil]
	assert_bool(bool(p["veiled"])).is_true()
	assert_bool(bool(p["hidden"])).is_true()
	assert_bool(MapOverlay.is_hidden(p)).is_true()
	# Forecast strip: the Veil's lane is one "?" icon per card, nothing else from it.
	game._refresh_forecast()
	var veiled: int = 0
	for card: int in game.hud.forecast.card_count():
		for icon: ForecastStrip.EntryIcon in game.hud.forecast.entries_of(card):
			if icon.source_name == "Veil":
				assert_bool(icon.veiled).is_true()
				veiled += 1
	assert_int(veiled).is_greater_equal(1)
	# Map: drawn faint with "?" (no favoured icons), and its card timeline is "veiled".
	_open_card(game, veil)
	var overlay: MapOverlay = game.hud.map_overlay
	overlay.queue_redraw()
	await get_tree().process_frame
	await get_tree().process_frame
	assert_int(overlay.veiled_drawn).is_equal(1)
	var timeline: PlanetTimeline = game.hud.map_timeline
	assert_bool(bool((timeline.rows[0]["entries"] as Array)[0]["hidden"])).is_true()
	assert_str(game.hud.map_card_text(p)).contains("Veiled: lane hidden until scouted")
	# Scout it: the lane, its icons and counts show; the Map draws it in full.
	game.hud.scout_button.pressed.emit()
	game.sim.step_ticks(2)
	_open_card(game, veil)
	p = game.sim.get_enemy_planets()[veil]
	assert_bool(bool(p["hidden"])).is_false()
	assert_bool(timeline.row_has_counts(0)).is_true()
	assert_bool(timeline.row_has_counts(1)).is_true()
	overlay.queue_redraw()
	await get_tree().process_frame
	await get_tree().process_frame
	assert_int(overlay.veiled_drawn).is_equal(0)
	for icon: ForecastStrip.EntryIcon in game.hud.forecast.entries_of(0):
		if icon.source_name == "Veil":
			assert_bool(icon.veiled).is_false()
			assert_int(icon.count).is_greater(0)


func test_real_sim_info_card_shows_gimmick_lines() -> void:
	if not Game.real_sim_available():
		push_warning("real SimServer not available: skipped")
		return
	var game: Game = _real_game("m4_sector4")
	var names: Dictionary = {"hive_queen": "Hive Queen", "forge_titan": "Forge Titan"}
	var forge: Dictionary = game.sim.get_enemy_planets()[_planet_index(game, "forge")]
	var forge_text: String = "\n".join(Hud.gimmick_lines(forge, names))
	assert_str(forge_text).contains("Shell: hits ×0.50 until HP < 50%")
	assert_str(forge_text).contains("Boss: Forge Titan")
	var hive_index: int = _planet_index(game, "hive")
	game.sim.debug_damage_enemy_planet(hive_index, 200.0)  # half HP: x1.5
	game.sim.step_ticks(2)
	var hive: Dictionary = game.sim.get_enemy_planets()[hive_index]
	assert_float(float(hive["spawn_mult"])).is_equal_approx(1.5, 0.001)
	assert_str("\n".join(Hud.gimmick_lines(hive, names))).contains("next wave ×1.50")
	var garden: Dictionary = game.sim.get_enemy_planets()[_planet_index(game, "garden")]
	assert_str("\n".join(Hud.gimmick_lines(garden, names))).contains("Regrows 3 HP/s after 6 s unhit")
	# The card itself carries them too.
	_open_card(game, hive_index)
	assert_str(game.hud.map_card_text(hive)).contains("Swarms grow as it is hurt")
	# Planets without gimmicks (m4_sector keeps none for the Veil) say nothing extra.
	assert_int(Hud.gimmick_lines({"name": "Plain"}, names).size()).is_equal(0)
