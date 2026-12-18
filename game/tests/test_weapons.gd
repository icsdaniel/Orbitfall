extends ClientTestBase
## M5.1 active weapon framework in the client, on the real SimServer: the
## binding block (defs, select / fire / unlock commands, get_weapon,
## get_weapon_tree), the manual-fire rule, the pre-run loadout (touch and
## keys) that persists the pick for the run, the weapon HUD (FIRE, X, a free
## weapon's tap to aim), and the skill tree panel (K, taps, 1 / 2 / 3).

const METHODS: Array[String] = [
	"get_weapon_defs", "select_weapon", "fire_weapon", "unlock_weapon_node",
	"debug_grant_skill_points", "get_weapon", "get_weapon_tree"]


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


func _make_game(picker: bool = false, preset: String = "") -> Game:
	var game: Game = auto_free(Game.new())
	game.planet_picker_enabled = picker
	game.weapon_id = preset
	add_child(game)
	assert_bool(game.sim is SimServer).is_true()
	game.sim.step_ticks(1)
	return game


func test_binding_has_the_weapon_block_and_three_weapons() -> void:
	var server: SimServer = _server()
	for method: String in METHODS:
		assert_bool(server.has_method(method)).override_failure_message("SimServer lacks " + method).is_true()
	var defs: Array[Dictionary] = server.get_weapon_defs()
	assert_int(defs.size()).is_equal(3)
	for id: String in ["slingshot", "target_missiles", "orbital_gun"]:
		var def: Dictionary = defs[_index(defs, id)]
		var branches: Array = def["branches"]
		assert_int(branches.size()).is_equal(3)
		for branch: Dictionary in branches:
			assert_int((branch["nodes"] as Array).size()).is_equal(4)
		assert_float(float(def["stats"]["cooldown"])).is_greater(0.0)
	assert_str(str(defs[_index(defs, "slingshot")]["aim"])).is_equal("mount")
	assert_int(int(server.get_weapon()["index"])).is_equal(-1)
	assert_array(server.get_weapon_tree()).is_empty()


func test_no_weapon_fires_without_a_command_and_the_pick_lasts_the_run() -> void:
	var server: SimServer = _server()
	var defs: Array[Dictionary] = server.get_weapon_defs()
	var sling: int = _index(defs, "slingshot")
	server.select_weapon(_index(defs, "orbital_gun"))
	server.select_weapon(sling)  # a change of mind before the first wave
	server.step_ticks(1)
	var weapon: Dictionary = server.get_weapon()
	assert_int(int(weapon["index"])).is_equal(sling)
	assert_int(int(weapon["charges"])).is_equal(int(weapon["charges_max"]))
	server.fire_weapon(0.0)  # between waves: refused
	server.start_wave()
	server.step_ticks(30 * 15)
	var events: Array[Dictionary] = server.drain_events()
	assert_int(_count(events, "WeaponFired")).is_equal(0)
	assert_int(_count(events, "WeaponSelected")).is_equal(2)
	assert_bool(bool(server.get_weapon()["locked"])).is_true()
	server.select_weapon(_index(defs, "orbital_gun"))  # too late
	server.fire_weapon(0.0)
	server.step_ticks(1)
	events = server.drain_events()
	assert_int(_count(events, "WeaponFired")).is_equal(1)
	assert_int(int(server.get_weapon()["index"])).is_equal(sling)
	assert_int(int(server.get_weapon()["shots_fired"])).is_equal(1)


func test_skill_points_unlock_nodes_that_change_stats() -> void:
	var server: SimServer = _server()
	var defs: Array[Dictionary] = server.get_weapon_defs()
	server.select_weapon(_index(defs, "slingshot"))
	server.debug_grant_skill_points(2)
	server.step_ticks(1)
	var tree: Array[Dictionary] = server.get_weapon_tree()
	assert_int(tree.size()).is_equal(12)
	var first: Dictionary = tree[0]
	assert_bool(bool(first["next"])).is_true()
	assert_bool(bool(first["can_unlock"])).is_true()
	assert_bool(bool(tree[1]["can_unlock"])).is_false()  # in order only
	var change: Dictionary = (first["changes"] as Array)[0]
	var before: float = float(server.get_weapon()["stats"][str(change["stat"])])
	assert_float(float(change["before"])).is_equal_approx(before, 0.001)
	server.unlock_weapon_node(0, 0)
	server.step_ticks(1)
	var weapon: Dictionary = server.get_weapon()
	assert_float(float(weapon["stats"][str(change["stat"])])).is_equal_approx(float(change["after"]), 0.001)
	assert_int(int(weapon["skill_points"])).is_equal(1)
	assert_int((weapon["nodes"] as PackedInt32Array)[0]).is_equal(1)
	assert_bool(bool(server.get_weapon_tree()[0]["unlocked"])).is_true()


func test_loadout_follows_the_planet_picker_and_sends_the_pick() -> void:
	var game: Game = _make_game(true)
	assert_bool(game.planet_picker.visible).is_true()
	assert_bool(game.loadout.visible).is_false()
	game.planet_picker.confirm()
	assert_bool(game.loadout.visible).is_true()
	assert_int(game.loadout.section_count()).is_equal(2)  # M5.4: weapon, planet ability
	game.loadout._input(key(KEY_2, true))  # keys: 2, then Enter
	var chosen: String = game.loadout.selected_id("weapon")
	game.loadout._input(key(KEY_ENTER, true))
	assert_bool(game.loadout.visible).is_false()
	assert_str(game.weapon_id).is_equal(chosen)
	game.sim.step_ticks(1)
	assert_str(str(game.sim.get_weapon()["id"])).is_equal(chosen)
	game.hud.refresh()
	assert_bool(game.hud.weapon_hud.visible).is_true()
	# Restart: the picker, then the loadout with the last pick preselected.
	game.restart()
	game.planet_picker.confirm()
	assert_bool(game.loadout.visible).is_true()
	assert_str(game.loadout.selected_id("weapon")).is_equal(chosen)
	game.loadout.card(0, 0).pressed.emit()  # touch: tap a card, then LAUNCH
	game.loadout.launch_button().pressed.emit()
	game.sim.step_ticks(1)
	assert_str(str(game.sim.get_weapon()["id"])).is_equal(game.loadout.selected_id("weapon"))


func test_weapon_flag_skips_the_loadout_and_fire_x_and_skills_k_work() -> void:
	var game: Game = _make_game(true, "slingshot")
	game.planet_picker.confirm()
	assert_bool(game.loadout.visible).is_false()
	var sim: SimServer = game.sim as SimServer
	assert_str(str(sim.get_weapon()["id"])).is_equal("slingshot")
	sim.start_wave()
	sim.step_ticks(2)
	game.hud.refresh()
	assert_bool(game.hud.weapon_hud.fire_button.disabled).is_false()
	sim.drain_events()
	game.hud.weapon_hud._unhandled_key_input(key(KEY_X, true))
	game.hud.weapon_hud._unhandled_key_input(key(KEY_X, false))  # M5.2: the Slingshot fires on release
	sim.step_ticks(1)
	assert_int(_count(sim.drain_events(), "WeaponFired")).is_equal(1)
	# K opens the skill tree; with points a tap and the 1 / 2 / 3 keys unlock.
	sim.debug_grant_skill_points(2)
	sim.step_ticks(1)
	game.hud.weapon_hud._unhandled_key_input(key(KEY_K, true))
	assert_bool(game.hud.skill_tree.visible).is_true()
	game.hud.skill_tree.refresh()
	game.hud.skill_tree.node_button(0, 0).pressed.emit()
	game.hud.skill_tree._unhandled_key_input(key(KEY_2, true))
	sim.step_ticks(1)
	var nodes: PackedInt32Array = sim.get_weapon()["nodes"]
	assert_int(nodes[0]).is_equal(1)
	assert_int(nodes[1]).is_equal(1)
	game.hud.skill_tree.close()
	game.hud.weapon_hud.skills_button.pressed.emit()  # touch
	assert_bool(game.hud.skill_tree.visible).is_true()


## M5.9: the Orbital Gun was the M5.1 free-aim stub; it no longer arms on FIRE:
## FIRE fires along its barrel from the satellite (taps in its arc aim it).
func test_fire_shoots_the_orbital_gun_along_its_barrel() -> void:
	var game: Game = _make_game(false, "orbital_gun")
	var sim: SimServer = game.sim as SimServer
	sim.start_wave()
	sim.step_ticks(2)
	game.hud.refresh()
	sim.drain_events()
	game.hud.weapon_hud.fire_button.pressed.emit()
	assert_bool(game.hud.weapon_hud.armed).is_false()
	sim.step_ticks(1)
	var shot: Dictionary = {}
	for e: Dictionary in sim.drain_events():
		if str(e["type"]) == "WeaponFired":
			shot = e
	assert_bool(shot.is_empty()).is_false()
	var w: Dictionary = sim.get_weapon()
	var sat: Vector2 = Vector2(float(w["sat_x"]), float(w["sat_y"]))
	var end: Vector2 = Vector2(float(shot["x"]), float(shot["y"]))
	assert_float(absf(angle_difference((end - sat).angle(), float(w["barrel_angle"])))).is_less(0.02)


func test_text_helpers() -> void:
	assert_str(WeaponHud.mod_text({"stat": "damage", "op": "mul", "value": 1.25})).is_equal("Damage +25%")
	assert_str(WeaponHud.mod_text({"stat": "charges", "op": "add", "value": 1.0})).is_equal("Charges +1")
	assert_str(WeaponHud.mod_text({"stat": "cooldown", "op": "mul", "value": 0.9})).is_equal("Reload -10%")
	assert_str(WeaponHud.change_text({"stat": "range", "before": 450.0, "after": 517.5})).is_equal("Range 450 > 517.5")
	assert_str(WeaponHud.reject_text("FireWeapon", "ActiveNotReady")).is_equal("Weapon reloading")
	assert_str(WeaponHud.reject_text("UnlockWeaponNode", "Unaffordable")).is_equal("Not enough skill points")
	assert_str(WeaponHud.reject_text("PlaceBuilding", "Unaffordable")).is_equal("")
