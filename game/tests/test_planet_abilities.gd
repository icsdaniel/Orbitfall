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
	assert_int(defs.size()).is_greater_equal(3)  # M5.5 adds three more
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


# --- M5.5 Spin Overdrive, Meteor Call, Terraform ------------------------------

func _activations(events: Array) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for e: Dictionary in events:
		if str(e["type"]) == "AbilityActivated":
			out.append(e)
	return out


func test_binding_has_the_m5_5_abilities_and_meteor_needs_a_target() -> void:
	var server: SimServer = _server()
	assert_bool(server.has_method("activate_ability_at")).is_true()
	var defs: Array[Dictionary] = server.get_ability_defs()
	assert_int(defs.size()).is_equal(6)
	for id: String in ["spin_overdrive", "meteor_call", "terraform"]:
		assert_int(_index(defs, id)).override_failure_message("no " + id).is_greater_equal(0)
	for def: Dictionary in defs:
		assert_bool(bool(def["targeted"])).is_equal(str(def["id"]) == "meteor_call")
	server.select_ability(_index(defs, "meteor_call"))
	server.start_wave()
	server.step_ticks(2)
	server.drain_events()
	server.activate_ability()  # no target
	server.step_ticks(1)
	var reasons: Array[String] = []
	for e: Dictionary in server.drain_events():
		if str(e["type"]) == "CommandRejected":
			reasons.append(str(e["reason"]))
	assert_array(reasons).contains(["NoTarget"])
	assert_str(AbilityButton.reject_text("ActivateAbility", "NoTarget")).is_equal("Tap a target for the ability")
	var radius: float = server.get_planet_radius()
	server.activate_ability_at(0.0, radius + 120.0)
	server.step_ticks(1)
	var fired: Array[Dictionary] = _activations(server.drain_events())
	assert_int(fired.size()).is_equal(1)
	var info: Dictionary = server.get_ability()
	assert_bool(bool(info["targeted"])).is_true()
	assert_vector(info["target"] as Vector2).is_equal_approx(Vector2(0.0, radius + 120.0), Vector2(0.01, 0.01))
	assert_int((info["meteors"] as Array).size()).is_equal(6)
	server.step_ticks(90)  # the meteors land
	assert_int(_count(server.drain_events(), "MeteorStruck")).is_equal(6)
	assert_int((server.get_ability()["meteors"] as Array).size()).is_equal(0)


func test_spin_overdrive_and_terraform_show_their_boosts() -> void:
	var server: SimServer = _server()
	var defs: Array[Dictionary] = server.get_ability_defs()
	server.select_ability(_index(defs, "spin_overdrive"))
	server.start_wave()
	server.step_ticks(2)
	server.activate_ability()
	server.step_ticks(2)
	assert_float(float(server.get_ability()["spin_mult"])).is_equal_approx(2.0, 0.001)

	var terra: SimServer = _server()
	terra.select_ability(_index(defs, "terraform"))
	terra.start_wave()
	terra.step_ticks(2)
	assert_float(float(terra.get_ability()["lit_arc_bonus"])).is_equal(0.0)
	terra.activate_ability()
	terra.step_ticks(2)
	var info: Dictionary = terra.get_ability()
	assert_float(float(info["lit_arc_bonus"])).is_equal_approx(0.26, 0.001)
	assert_float(float(info["lit_half_arc"])).is_greater(0.1)


func test_meteor_call_arms_on_tap_and_fires_at_the_next_tap_or_at_the_cursor_with_r() -> void:
	var game: Game = _make_game(true, "meteor_call")
	game.planet_picker.confirm()
	var sim: SimServer = game.sim as SimServer
	var button: AbilityButton = game.hud.ability_button
	sim.start_wave()
	sim.step_ticks(2)
	game.hud.refresh()
	assert_bool(button.targeted).is_true()
	sim.drain_events()
	# Touch: the button arms, the next tap on the world fires there.
	button.pressed.emit()
	assert_bool(button.armed).is_true()
	sim.step_ticks(1)
	assert_int(_activations(sim.drain_events()).size()).is_equal(0)  # armed only
	var radius: float = sim.get_planet_radius()
	var aim: Vector2 = Vector2(radius + 100.0, 0.0)
	game._on_tapped(game.world_to_screen(aim))
	assert_bool(button.armed).is_false()
	sim.step_ticks(1)
	var fired: Array[Dictionary] = _activations(sim.drain_events())
	assert_int(fired.size()).is_equal(1)
	assert_float(Vector2(float(fired[0]["x"]), float(fired[0]["y"])).distance_to(aim)).is_less(2.0)
	# A second press of the button disarms.
	button.armed = false
	button.cooldown = 0.0
	button.pressed.emit()
	button.pressed.emit()
	assert_bool(button.armed).is_false()

	# Keyboard: R fires at the world point under the mouse cursor (a fresh run).
	game.restart()
	game.planet_picker.confirm()
	sim = game.sim as SimServer
	sim.start_wave()
	sim.step_ticks(2)
	game.hud.refresh()
	sim.drain_events()
	button = game.hud.ability_button
	var hits: Array[Vector2] = []
	button.aim_requested.connect(func() -> void: hits.append(Vector2.ONE))
	button._unhandled_key_input(key(KEY_R, true))
	assert_int(hits.size()).is_equal(1)
	sim.step_ticks(1)
	assert_int(_activations(sim.drain_events()).size()).is_equal(1)


func test_option_text_reads_the_m5_5_kinds() -> void:
	assert_str(AbilityButton.effect_text({"kind": "spin", "amount": 2.0, "accel": 2.5}, 8.0)) \
		.is_equal("Spins 2x as fast (2.5x acceleration) for 8s")
	assert_str(AbilityButton.effect_text({"kind": "meteor", "count": 6, "damage": 4.0, "damage_type": "explosive",
		"radius": 40.0}, 2.0)).is_equal("6 meteors: 4 explosive damage each in 40, where you aim")
	assert_str(AbilityButton.effect_text({"kind": "lightArc", "amount": 0.26}, 12.0)) \
		.is_equal("Lit arc 15 deg wider on each side for 12s")


func test_loadout_row_of_six_abilities_fits_the_screen_and_scrolls_to_the_pick() -> void:
	var game: Game = _make_game(true)
	game.planet_picker.confirm()
	var loadout: LoadoutPanel = game.loadout
	loadout.show_section(1)
	await await_idle_frame()
	var width: float = game.get_viewport().get_visible_rect().size.x
	var row: Control = loadout.card(1, 0).get_parent().get_parent() as Control
	assert_float(row.size.x).is_less_equal(width)
	loadout._input(key(KEY_6, true))
	await await_idle_frame()
	assert_bool(loadout.card_in_view(1, 5)).is_true()
	assert_bool(loadout.card_in_view(1, 0)).is_false()
	loadout._input(key(KEY_1, true))
	await await_idle_frame()
	assert_bool(loadout.card_in_view(1, 0)).is_true()
