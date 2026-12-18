extends ClientTestBase
## M5.4 planet abilities in the client, on the real SimServer: the binding
## block (defs, select / activate, get_ability, event and reject names), the
## loadout's ability section (tabs, touch and keys) whose pick persists for the
## run, --ability presets, and the HUD ability button (tap and R, cooldown and
## light state).

const METHODS: Array[String] = ["get_ability_defs", "select_ability", "activate_ability", "get_ability"]


func _server() -> SimServer:
	var server: SimServer = auto_free(SimServer.new())
	assert_array(server.load_content("res://content")).is_empty()
	server.new_run(3)
	return server


func _index(defs: Array, id: String) -> int:
	for def: Dictionary in defs:
		if str(def["id"]) == id:
			return int(def["index"])
	return -1


func _count(events: Array, type: String) -> int:
	var n: int = 0
	for e: Dictionary in events:
		n += 1 if str(e["type"]) == type else 0
	return n


func _make_game(picker: bool = false, ability: String = "") -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = picker
	game.ability_id = ability
	add_child(game)
	assert_bool(game.sim is SimServer).is_true()
	game.sim.step_ticks(1)
	return game


func test_binding_has_the_ability_block_and_three_abilities() -> void:
	var server: SimServer = _server()
	for method: String in METHODS:
		assert_bool(server.has_method(method)).override_failure_message("SimServer lacks " + method).is_true()
	var defs: Array[Dictionary] = server.get_ability_defs()
	assert_int(defs.size()).is_equal(3)
	var kinds: Array[String] = []
	for def: Dictionary in defs:
		assert_float(float(def["cooldown"])).is_greater(0.0)
		for effect: Dictionary in def["effects"]:
			kinds.append(str(effect["kind"]))
	for kind: String in ["ring", "slow", "push", "stripShields"]:
		assert_bool(kind in kinds).override_failure_message("no %s effect" % kind).is_true()
	assert_int(int(server.get_ability()["index"])).is_equal(-1)

	server.activate_ability()  # nothing picked yet
	server.step_ticks(1)
	var events: Array[Dictionary] = server.drain_events()
	var reasons: Array[String] = []
	for e: Dictionary in events:
		if str(e["type"]) == "CommandRejected":
			reasons.append(str(e["reason"]))
			assert_str(str(e["command"])).is_equal("ActivateAbility")
	assert_array(reasons).contains(["NoAbility"])

	server.select_ability(_index(defs, "ring_laser"))
	server.step_ticks(1)
	assert_int(_count(server.drain_events(), "AbilitySelected")).is_equal(1)
	var info: Dictionary = server.get_ability()
	assert_str(str(info["id"])).is_equal("ring_laser")
	assert_bool(bool(info["ready"])).is_true()
	assert_bool(bool(info["locked"])).is_false()
	server.start_wave()
	server.step_ticks(1)
	server.activate_ability()
	server.step_ticks(2)
	events = server.drain_events()
	assert_int(_count(events, "AbilityActivated")).is_equal(1)
	info = server.get_ability()
	assert_bool(bool(info["locked"])).is_true()
	assert_float(float(info["active"])).is_greater(0.0)
	assert_float(float(info["cooldown"])).is_greater(0.0)
	assert_float(float(info["cooldown_frac"])).is_less(0.1)
	# Locked: a new pick is refused, the ability stays.
	server.select_ability(_index(defs, "time_dilation"))
	server.step_ticks(1)
	assert_str(str(server.get_ability()["id"])).is_equal("ring_laser")


func test_loadout_has_an_ability_section_and_the_pick_persists() -> void:
	var game: Game = _make_game(true)
	game.planet_picker.confirm()
	var loadout: LoadoutPanel = game.loadout
	assert_bool(loadout.visible).is_true()
	assert_int(loadout.section_count()).is_equal(2)
	assert_int(loadout.active_section()).is_equal(0)
	assert_bool(loadout.card(0, 0).is_visible_in_tree()).is_true()
	assert_bool(loadout.card(1, 0).is_visible_in_tree()).is_false()  # one section at a time
	# Touch: a second tap on the selected weapon goes on to the ability section.
	loadout.card(0, 1).pressed.emit()
	loadout.card(0, 1).pressed.emit()
	assert_int(loadout.active_section()).is_equal(1)
	assert_bool(loadout.card(1, 0).is_visible_in_tree()).is_true()
	assert_str(loadout.tab(0).text).starts_with("Weapon: ")
	# Keys: 3 picks the third ability; the tab names it; Enter launches.
	loadout._input(key(KEY_3, true))
	var chosen: String = loadout.selected_id("ability")
	assert_str(chosen).is_not_empty()
	assert_str(loadout.tab(1).text).starts_with("Planet ability: ")
	loadout._input(key(KEY_ENTER, true))
	assert_bool(loadout.visible).is_false()
	assert_str(game.ability_id).is_equal(chosen)
	game.sim.step_ticks(1)
	assert_str(str(game.sim.get_ability()["id"])).is_equal(chosen)
	# Up / tab switch back: a tap on a tab shows its section.
	game.restart()
	game.planet_picker.confirm()
	assert_str(loadout.selected_id("ability")).is_equal(chosen)  # last pick preselected
	loadout.tab(1).pressed.emit()
	assert_int(loadout.active_section()).is_equal(1)
	loadout.card(1, 0).pressed.emit()  # select, then LAUNCH
	loadout.launch_button().pressed.emit()
	game.sim.step_ticks(1)
	assert_str(str(game.sim.get_ability()["id"])).is_equal(loadout.selected_id("ability"))
	# The pick lasts the run: through a wave and into the next intermission.
	var picked: String = str(game.sim.get_ability()["id"])
	game.sim.start_wave()
	game.sim.step_ticks(2)
	assert_bool(bool(game.sim.get_ability()["locked"])).is_true()
	game.sim.select_ability(0 if picked != str(game.sim.get_ability_defs()[0]["id"]) else 1)
	game.sim.step_ticks(1)
	assert_str(str(game.sim.get_ability()["id"])).is_equal(picked)


func test_ability_flag_skips_the_loadout_and_the_button_fires_on_tap_and_r() -> void:
	var game: Game = _make_game(true, "magnetic_pulse")
	game.planet_picker.confirm()
	assert_bool(game.loadout.visible).is_false()
	var sim: SimServer = game.sim as SimServer
	assert_str(str(sim.get_ability()["id"])).is_equal("magnetic_pulse")
	var button: AbilityButton = game.hud.ability_button
	game.hud.refresh()
	assert_bool(button.visible).is_true()
	assert_bool(button.is_ready()).is_true()
	sim.start_wave()
	sim.step_ticks(2)
	sim.drain_events()
	button._unhandled_key_input(key(KEY_R, true))  # keyboard
	sim.step_ticks(1)
	assert_int(_count(sim.drain_events(), "AbilityActivated")).is_equal(1)
	game.hud.refresh()
	assert_bool(button.is_ready()).is_false()
	assert_float(button.charge()).is_less(0.1)
	button.pressed.emit()  # touch while cooling down: refused
	sim.step_ticks(1)
	var refused: int = 0
	for e: Dictionary in sim.drain_events():
		if str(e["type"]) == "CommandRejected" and str(e["reason"]) == "ActiveNotReady":
			refused += 1
	assert_int(refused).is_equal(1)
	assert_str(AbilityButton.reject_text("ActivateAbility", "ActiveNotReady")).is_equal("Ability recharging")
	assert_str(AbilityButton.reject_text("FireWeapon", "ActiveNotReady")).is_empty()


func test_option_text_reads_effect_kinds() -> void:
	var defs: Array[Dictionary] = [{"id": "x", "name": "X", "description": "d", "cooldown": 30.0, "duration": 6.0,
		"light_charged": true, "color": "ability.time_dilation",
		"effects": [{"kind": "slow", "reach": 0.0, "amount": 0.6, "falling": true},
			{"kind": "push", "reach": 160.0, "amount": 60.0}]}]
	var options: Array[Dictionary] = AbilityButton.options(defs, 2.0)
	var lines: PackedStringArray = options[0]["lines"]
	assert_str(lines[1]).is_equal("Slows 60% for 6s, everywhere, falling objects too")
	assert_str(lines[2]).is_equal("Pushes enemies 60 out, within 160")
	assert_str(lines[3]).is_equal("Cooldown 30s")
	assert_str(lines[4]).contains("2x faster with lit panels")
