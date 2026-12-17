extends ClientTestBase
## M5.6 level-up cards: the pick-1-of-3 panel (touch / click / keys 1-2-3 +
## Enter, LATER and the HUD's LEVEL UP button, card text always visible), the
## XP bar, the panel blocking the planet's gestures, and the real SimServer's
## XP / card API end to end.

const CARD_CONTENT: String = "user://card_panel_content"


func _make_game() -> Game:
	var game: Game = auto_free(Game.new())
	game.force_mock = true
	game.planet_picker_enabled = false
	add_child(game)
	var sim: MockSimServer = game.sim as MockSimServer
	sim.auto_advance = false
	sim.clear_calls()
	return game


func _offer(game: Game, cards: Array[int], pending: int = 0) -> MockSimServer:
	var sim: MockSimServer = game.sim as MockSimServer
	sim.debug_set_card_offer(cards, 3, pending)
	game.hud.refresh()
	return sim


func _picks(sim: MockSimServer) -> Array[Array]:
	return sim.calls_to(&"pick_card")


func test_no_offer_no_panel_and_the_xp_bar_shows_the_level() -> void:
	var game: Game = _make_game()
	game.hud.refresh()
	assert_bool(game.hud.card_panel.visible).is_false()
	assert_bool(game.hud.xp_bar.visible).is_true()
	assert_str(game.hud.xp_bar.level_label.text).is_equal("Lv 1")
	assert_bool(game.hud.xp_bar.level_up.visible).is_false()


func test_an_offer_between_waves_opens_three_cards_with_their_text() -> void:
	var game: Game = _make_game()
	_offer(game, [0, 1, 3], 1)
	var panel: CardPanel = game.hud.card_panel
	assert_bool(panel.visible).is_true()
	assert_int(panel.card_count()).is_equal(3)
	assert_str(panel.card(0).name).is_equal("Card_rapid_fire")
	assert_str(panel.card(2).name).is_equal("Card_bullet_storm")
	# Text without hover: every card carries its effect and stacks.
	var text: Label = panel.card(1).find_child("Text", true, false) as Label
	assert_str(text.text).contains("Solar panels")
	var stacks: Label = panel.card(0).find_child("Stacks", true, false) as Label
	assert_str(stacks.text).is_equal("0 / 5 -> 1 / 5")
	assert_str(game.hud.xp_bar.level_label.text).is_equal("Lv 3")
	# Big touch targets, and the panel blocks the planet's gestures while open.
	assert_float(panel.card(0).custom_minimum_size.y).is_greater_equal(UiKit.MIN_TOUCH)
	assert_float(panel.take_button().custom_minimum_size.y).is_greater_equal(UiKit.MIN_TOUCH)
	panel.size = SCREEN
	assert_bool(game.hud.is_point_over_ui(Vector2(640.0, 360.0))).is_true()


func test_keys_select_and_enter_takes_the_card() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = _offer(game, [0, 1, 2])
	var panel: CardPanel = game.hud.card_panel
	panel._input(key(KEY_2, true))
	assert_int(panel.selected_index()).is_equal(1)
	assert_int(_picks(sim).size()).is_equal(0)
	panel._input(key(KEY_ENTER, true))
	assert_array(_picks(sim)).is_equal([[1]])
	game.hud.refresh()
	assert_bool(panel.visible).is_false()  # the mock has nothing queued
	assert_int(int(sim.get_card_defs()[1]["stacks"])).is_equal(1)


func test_tap_selects_and_a_second_tap_or_take_picks() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = _offer(game, [0, 1, 2], 1)
	var panel: CardPanel = game.hud.card_panel
	panel.card(2).pressed.emit()
	assert_int(panel.selected_index()).is_equal(2)
	assert_int(_picks(sim).size()).is_equal(0)
	panel.card(2).pressed.emit()
	assert_array(_picks(sim)).is_equal([[2]])
	# The next queued offer opens at once, with the selection back on card 1.
	game.hud.refresh()
	assert_bool(panel.visible).is_true()
	assert_int(panel.selected_index()).is_equal(0)
	panel.take_button().pressed.emit()
	assert_array(_picks(sim)).is_equal([[2], [0]])


func test_later_hides_the_panel_and_level_up_brings_it_back() -> void:
	var game: Game = _make_game()
	_offer(game, [0, 1, 2])
	var panel: CardPanel = game.hud.card_panel
	panel.later_button().pressed.emit()
	game.hud.refresh()
	assert_bool(panel.visible).is_false()
	assert_bool(game.hud.xp_bar.level_up.visible).is_true()
	game.hud.xp_bar.level_up.pressed.emit()
	game.hud.refresh()
	assert_bool(panel.visible).is_true()
	# Escape is LATER too; L reopens.
	panel._input(key(KEY_ESCAPE, true))
	game.hud.refresh()
	assert_bool(panel.visible).is_false()
	game.hud.xp_bar._unhandled_key_input(key(KEY_L, true))
	game.hud.refresh()
	assert_bool(panel.visible).is_true()


func test_a_wave_start_tucks_the_offer_away_and_it_stays_pickable() -> void:
	var game: Game = _make_game()
	var sim: MockSimServer = _offer(game, [0, 1, 2])
	var panel: CardPanel = game.hud.card_panel
	sim.debug_set_phase(MockSimServer.PHASE_WAVE)
	game.hud.refresh()
	assert_bool(panel.visible).is_false()
	assert_bool(game.hud.xp_bar.level_up.visible).is_true()
	game.hud.xp_bar.level_up.pressed.emit()  # mid-wave pick
	game.hud.refresh()
	assert_bool(panel.visible).is_true()
	panel._input(key(KEY_1, true))
	panel._input(key(KEY_ENTER, true))
	assert_array(_picks(sim)).is_equal([[0]])
	# Back between waves an offer left open shows itself again.
	sim.debug_set_card_offer([1, 2, 0], 4)
	game.hud.refresh()
	panel.dismiss()
	game.hud.refresh()
	sim.debug_set_phase(MockSimServer.PHASE_WAVE)
	game.hud.refresh()
	sim.debug_set_phase(MockSimServer.PHASE_INTERMISSION)
	game.hud.refresh()
	assert_bool(panel.visible).is_true()


func test_evolution_cards_are_marked() -> void:
	var game: Game = _make_game()
	_offer(game, [0, 3, 1])
	var card: Button = game.hud.card_panel.card(1)
	var labels: Array[Node] = card.find_children("*", "Label", true, false)
	var texts: PackedStringArray = PackedStringArray()
	for l: Node in labels:
		texts.append((l as Label).text)
	assert_str(" | ".join(texts)).contains("EVOLUTION")
	assert_str(" | ".join(texts)).contains("Unlocked by Rapid Fire x5, Gatling built")


# ------------------------------------------------------------- real SimServer


func _write(path: String, text: String) -> void:
	var file: FileAccess = FileAccess.open(path, FileAccess.WRITE)
	file.store_string(text)
	file.close()




func test_real_sim_levels_up_offers_between_waves_and_picks() -> void:
	if not Game.real_sim_available():
		return
	# Shipped content, but one XP per level and a rich start: the first kills level up.
	ContentCopy.fresh_copy("res://content", CARD_CONTENT)  # wiped first
	var rules_path: String = CARD_CONTENT + "/rules.json"
	var rules: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(rules_path))
	rules["xp"] = {"killMult": 1, "planetKill": 40, "toNext": [1], "growth": 1.0}
	_write(rules_path, JSON.stringify(rules))
	var planet_path: String = CARD_CONTENT + "/planets/medium.json"
	var planet: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(planet_path))
	planet["startStardust"] = 2000
	_write(planet_path, JSON.stringify(planet))
	var server: SimServer = auto_free(SimServer.new())
	assert_array(server.load_content(CARD_CONTENT)).is_empty()
	var defs: Array[Dictionary] = server.get_card_defs()
	assert_int(defs.size()).is_greater_equal(6)
	server.new_run(11, 0)
	var state: Dictionary = server.get_level_state()
	assert_int(int(state["level"])).is_equal(1)
	assert_array(state["offer"] as Array).is_empty()
	server.pick_card(0)  # nothing on offer
	server.step_ticks(1)
	var events: Array[Dictionary] = server.drain_events()
	var rejected: bool = false
	for e: Dictionary in events:
		rejected = rejected or (str(e["type"]) == "CommandRejected" and str(e.get("reason", "")) == "NoCardOffer"
			and str(e.get("command", "")) == "PickCard")
	assert_bool(rejected).is_true()
	var gatling: int = -1
	for d: Dictionary in server.get_building_defs():
		if str(d["id"]) == "gatling":
			gatling = int(d["index"])
	for slot: int in [2, 3, 4, 16, 17, 18]:  # under lanes A (30 deg) and B (170 deg)
		server.place_building(slot, gatling, 0.0, 0)
	server.select_weapon(0)  # M5.1: level-ups pay its skill points
	server.start_wave()
	var levelled: bool = false
	for i: int in 3000:
		server.step_ticks(1)
		for e: Dictionary in server.drain_events():
			levelled = levelled or str(e["type"]) == "LevelUp"
		if int(server.get_phase()) != 1 and i > 10:
			break
	assert_bool(levelled).is_true()
	assert_int(int(server.get_phase())).is_equal(0)
	server.step_ticks(1)  # offers open between waves
	state = server.get_level_state()
	var offer: Array = state["offer"]
	assert_int(offer.size()).is_equal(3)
	assert_int(int(state["level"])).is_greater(1)
	# One skill-point counter (M5.1's): a point every 2nd level-up.
	var level: int = int(state["level"])
	assert_int(int(state["skill_points"])).is_equal((level - 1) / 2)
	assert_int(int(server.get_weapon()["skill_points"])).is_equal(int(state["skill_points"]))
	var first: Dictionary = offer[0]
	assert_str(str(first["text"])).is_not_empty()
	server.pick_card(0)
	server.step_ticks(1)
	var picked: bool = false
	for e: Dictionary in server.drain_events():
		picked = picked or (str(e["type"]) == "CardPicked" and int(e["a"]) == int(first["index"]))
	assert_bool(picked).is_true()
	var after: Array[Dictionary] = server.get_card_defs()
	assert_int(int(after[int(first["index"])]["stacks"])).is_equal(1)


func test_offer_skill_tree_and_loadout_are_modal_and_mute_the_quick_bar() -> void:
	var game: Game = _make_game()
	for panel: Control in [game.hud.card_panel, game.hud.skill_tree, game.loadout]:
		assert_bool(panel.is_in_group(&"modal")).is_true()
	game.hud.refresh()
	assert_bool(game._quick_keys_allowed()).is_true()
	_offer(game, [0, 1, 2])
	assert_bool(game.hud.card_panel.visible).is_true()
	assert_bool(game._quick_keys_allowed()).is_false()
	assert_bool(UiKit.modal_open(game.get_tree())).is_true()


func test_skills_badge_shows_unspent_points() -> void:
	var hud: WeaponHud = auto_free(WeaponHud.new())
	var stub: _WeaponStub = auto_free(_WeaponStub.new())
	hud.sim = stub
	add_child(hud)
	hud.refresh()
	assert_bool(hud.visible).is_true()
	assert_bool(hud.skills_badge.visible).is_false()
	stub.points = 2
	hud.refresh()
	assert_bool(hud.skills_badge.visible).is_true()
	assert_str(hud.skills_badge.text).is_equal("+2")


class _WeaponStub extends Node:
	var points: int = 0

	func get_weapon() -> Dictionary:
		return {"index": 0, "name": "Sling", "charges": 1, "charges_max": 1, "skill_points": points}

	func get_phase() -> int:
		return 0
