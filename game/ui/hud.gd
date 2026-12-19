class_name Hud
extends CanvasLayer
## HUD built in code (BRIEF §4.1, §4.8, §8.3): stardust and income, planet HP, wave
## counter, Start Wave (bottom right), rotate buttons (bottom left), forecast strip,
## build menu, intermission hint, win/lose screen, debug overlay and tuning panel.
## It reads SimServer snapshot getters every frame and never simulates.

signal restart_requested
signal continue_requested  # M4.4: endless after victory
signal debug_toggle_requested
## Touch pass: the pause button.
signal pause_toggle_requested

const PHASE_INTERMISSION: int = 0
const PHASE_WAVE: int = 1
const PHASE_WON: int = 2
const PHASE_LOST: int = 3

var sim: Node
var bands: BandController
var router: InputRouter

var root: Control
var forecast: ForecastStrip
var build_menu: BuildMenu
var end_screen: EndScreen
var debug_overlay: DebugOverlay
var tuning_panel: TuningPanel
var edge_indicators: EdgeIndicators
var start_button: Button
var rotate_left: Button
var rotate_right: Button
## M1.12: toggles the Build (close) and Watch (wide) views.
## M4.1: cycles Build -> Watch -> Map and names the next one.
var view_button: Button
## M4.1: the Map view's drawing and the selected enemy planet's card.
var map_overlay: MapOverlay
var map_card: PanelContainer
var _map_card_text: Label
## M4.3: the card's threat timeline (next 3 waves of the planet) and Scout button.
var map_timeline: PlanetTimeline
var scout_button: Button
var _enemy_defs: Array[Dictionary] = []
var _enemy_names: Dictionary[String, String] = {}
var debug_button: Button
## Touch pass: pause (top right) and the banner shown while paused.
var pause_button: Button
var pause_banner: Label
## M2.3: enemy codex and trait legend, one tap away.
var codex_button: Button
var codex: CodexPanel
## M2.7: instability meter under the HP bar (shown once a drill or cooler stands).
var instability: InstabilityMeter
## M5.3: tower actives quick-bar (bottom centre, above the hint).
var quick_bar: QuickBar
## M5.1: the run's weapon (FIRE, charges, SKILLS) and its skill tree.
var weapon_hud: WeaponHud
var ability_button: AbilityButton  # M5.4
var skill_tree: SkillTreePanel
## M5.6: XP bar (with LEVEL UP while an offer waits) and the pick-1-of-3 card panel.
var xp_bar: XpBar
var card_panel: CardPanel
var _cards_hidden: bool = false  # the player chose LATER (or a wave started) for this offer
var _cards_phase: int = -1

var _stardust: Label
var _income: Label
var _hp_bar: ProgressBar
var _hp_text: Label
var _wave: Label
var _hint: Label
var _toast_seconds: float = 0.0
var _top_bar: PanelContainer
var _interactive: Array[Control] = []


func _init() -> void:
	layer = 10
	root = Control.new()
	root.name = "Root"
	root.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	root.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(root)


func setup(sim_node: Node, band_controller: BandController, input_router: InputRouter,
		config: ClientConfig, camera: OrbitCamera) -> void:
	sim = sim_node
	bands = band_controller
	router = input_router

	map_overlay = MapOverlay.new()  # M4.1
	map_overlay.name = "MapOverlay"
	map_overlay.sim = sim
	map_overlay.camera = camera
	map_overlay.bands = bands
	root.add_child(map_overlay)

	edge_indicators = EdgeIndicators.new()
	edge_indicators.sim = sim
	edge_indicators.camera = camera
	edge_indicators.bands = bands
	root.add_child(edge_indicators)

	_build_top_bar()
	forecast = ForecastStrip.new()
	forecast.set_enemy_defs(sim.get_enemy_defs())
	if sim.has_method(&"get_falling_defs"):  # M2.10
		forecast.set_falling_defs(sim.get_falling_defs())
	_pin(forecast, 1.0, 0.0, Vector2(-80.0, 10.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_END)

	# Touch pass: pause in the top-right corner, the codex under it; the debug
	# button under those, and only with a keyboard (or --debug): on a phone it
	# was a desktop leftover in the thumb's way.
	pause_button = UiKit.button("II", Vector2(60.0, 56.0), Color(0.22, 0.24, 0.32))
	pause_button.name = "Pause"
	pause_button.add_theme_font_size_override(&"font_size", 26)
	pause_button.pressed.connect(func() -> void: pause_toggle_requested.emit())
	_pin(pause_button, 1.0, 0.0, Vector2(-10.0, 10.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_END)
	debug_button = UiKit.button("DBG", Vector2(60.0, 56.0), Color(0.14, 0.16, 0.22))
	debug_button.name = "Debug"
	debug_button.add_theme_font_size_override(&"font_size", 16)
	debug_button.pressed.connect(func() -> void: debug_toggle_requested.emit())
	debug_button.visible = not UiKit.touch_device()
	_pin(debug_button, 1.0, 0.0, Vector2(-10.0, 134.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_END)

	# M2.3: codex button under the pause button; the panel is added last (on top).
	codex_button = UiKit.button("?", Vector2(60.0, 56.0), Color(0.20, 0.22, 0.38))
	codex_button.name = "Codex"
	codex_button.add_theme_font_size_override(&"font_size", 30)
	codex_button.pressed.connect(toggle_codex)
	_pin(codex_button, 1.0, 0.0, Vector2(-10.0, 72.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_END)

	start_button = UiKit.button("START WAVE", Vector2(250.0, 88.0), Color(0.14, 0.46, 0.26))
	start_button.name = "StartWave"
	start_button.add_theme_font_size_override(&"font_size", 30)
	start_button.pressed.connect(_on_start_pressed)
	_pin(start_button, 1.0, 1.0, Vector2(-16.0, -16.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_BEGIN)

	pause_banner = UiKit.label("PAUSED", 44)
	pause_banner.name = "PauseBanner"
	pause_banner.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	pause_banner.visible = false
	_pin(pause_banner, 0.5, 0.0, Vector2(0.0, 150.0), Control.GROW_DIRECTION_BOTH, Control.GROW_DIRECTION_END)
	_interactive.erase(pause_banner)

	view_button = UiKit.button("WATCH", Vector2(160.0, 88.0), Color(0.18, 0.24, 0.40))
	view_button.name = "ViewToggle"
	view_button.add_theme_font_size_override(&"font_size", 28)
	view_button.pressed.connect(func() -> void: bands.cycle())
	_pin(view_button, 1.0, 1.0, Vector2(-282.0, -16.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_BEGIN)

	var rotate_row: HBoxContainer = HBoxContainer.new()
	rotate_row.add_theme_constant_override(&"separation", 16)
	rotate_left = _rotate_button("<", -1.0)
	rotate_right = _rotate_button(">", 1.0)
	rotate_row.add_child(rotate_left)
	rotate_row.add_child(rotate_right)
	_pin(rotate_row, 0.0, 1.0, Vector2(16.0, -16.0), Control.GROW_DIRECTION_END, Control.GROW_DIRECTION_BEGIN)
	_interactive.erase(rotate_row)
	_interactive.append(rotate_left)
	_interactive.append(rotate_right)

	_hint = UiKit.label("", 22, Palette.TEXT_DIM)
	_hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_pin(_hint, 0.5, 1.0, Vector2(0.0, -18.0), Control.GROW_DIRECTION_BOTH, Control.GROW_DIRECTION_BEGIN)
	_interactive.erase(_hint)

	quick_bar = QuickBar.new()  # M5.3
	_pin(quick_bar, 0.5, 1.0, Vector2(0.0, -50.0), Control.GROW_DIRECTION_BOTH, Control.GROW_DIRECTION_BEGIN)
	_interactive.erase(quick_bar)  # only its entries block world taps (is_point_over_ui)

	build_menu = BuildMenu.new()
	_pin(build_menu, 1.0, 0.5, Vector2(-12.0, 10.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_BOTH)

	debug_overlay = DebugOverlay.new()
	debug_overlay.sim = sim
	debug_overlay.bands = bands
	debug_overlay.router = router
	debug_overlay.map = map_overlay
	_pin(debug_overlay, 0.0, 0.0, Vector2(12.0, 128.0), Control.GROW_DIRECTION_END, Control.GROW_DIRECTION_END)

	tuning_panel = TuningPanel.new()
	tuning_panel.sim = sim
	tuning_panel.build(config.tunables())
	_pin(tuning_panel, 0.0, 1.0, Vector2(350.0, -16.0), Control.GROW_DIRECTION_END, Control.GROW_DIRECTION_BEGIN)

	map_card = UiKit.panel()  # M4.1
	map_card.name = "MapCard"
	map_card.visible = false
	var card_box: VBoxContainer = VBoxContainer.new()
	card_box.add_theme_constant_override(&"separation", 6)
	map_card.add_child(card_box)
	_map_card_text = UiKit.label("", 20)
	card_box.add_child(_map_card_text)
	map_timeline = PlanetTimeline.new()  # M4.3
	map_timeline.name = "Timeline"
	card_box.add_child(map_timeline)
	scout_button = UiKit.button("SCOUT", Vector2(220.0, 52.0), Color(0.20, 0.30, 0.44))
	scout_button.name = "Scout"
	scout_button.add_theme_font_size_override(&"font_size", 20)
	scout_button.pressed.connect(_on_scout_pressed)
	card_box.add_child(scout_button)
	_pin(map_card, 0.0, 0.0, Vector2.ZERO, Control.GROW_DIRECTION_END, Control.GROW_DIRECTION_END)
	_enemy_defs = sim.get_enemy_defs()
	map_overlay.enemy_defs = _enemy_defs
	for def: Dictionary in _enemy_defs:
		_enemy_names[str(def.get("id", ""))] = str(def.get("name", def.get("id", "")))

	# Touch pass: the weapon is under the right thumb: round FIRE in the corner
	# (START WAVE's spot, which is hidden in a wave), the planet ability above it.
	weapon_hud = WeaponHud.new()  # M5.1
	weapon_hud.sim = sim
	_pin(weapon_hud, 1.0, 1.0, Vector2(-22.0, -22.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_BEGIN)
	_interactive.erase(weapon_hud)  # a zero-size anchor: only its buttons take touches
	_interactive.append_array(weapon_hud.touch_controls())
	ability_button = AbilityButton.new()  # M5.4: above FIRE / START WAVE (right thumb)
	ability_button.sim = sim
	ability_button.custom_minimum_size.x = 120.0
	_pin(ability_button, 1.0, 1.0, Vector2(-18.0, -160.0), Control.GROW_DIRECTION_BEGIN, Control.GROW_DIRECTION_BEGIN)
	ability_button.activate_requested.connect(ability_button.activate)
	# Touch pass: the open build menu sits over the right-thumb buttons, so it
	# must also take the touches there (later siblings get input first).
	root.move_child(build_menu, -1)
	skill_tree = SkillTreePanel.new()
	skill_tree.sim = sim
	_pin(skill_tree, 0.5, 0.5, Vector2.ZERO, Control.GROW_DIRECTION_BOTH, Control.GROW_DIRECTION_BOTH)
	weapon_hud.skills_requested.connect(skill_tree.toggle)
	skill_tree.unlock_requested.connect(func(branch: int, node: int) -> void:
		if sim.has_method(&"unlock_weapon_node"):
			sim.unlock_weapon_node(branch, node))

	codex = CodexPanel.new()
	codex.name = "CodexPanel"
	codex.build_from(sim)
	_pin(codex, 0.5, 0.5, Vector2.ZERO, Control.GROW_DIRECTION_BOTH, Control.GROW_DIRECTION_BOTH)

	card_panel = CardPanel.new()  # M5.6: over the HUD, under the end screen
	card_panel.card_chosen.connect(pick_card)
	card_panel.dismissed.connect(func() -> void: _cards_hidden = true)
	root.add_child(card_panel)
	_interactive.append(card_panel)
	xp_bar.reopen_requested.connect(func() -> void: _cards_hidden = false)

	end_screen = EndScreen.new()
	end_screen.restart_requested.connect(func() -> void: restart_requested.emit())
	end_screen.continue_requested.connect(func() -> void: continue_requested.emit())
	root.add_child(end_screen)
	_interactive.append(end_screen)


func _process(delta: float) -> void:
	_toast_seconds = maxf(_toast_seconds - delta, 0.0)
	refresh()


## Pulls the current snapshot into the widgets.
func refresh() -> void:
	if sim == null or _stardust == null:
		return
	var phase: int = sim.get_phase()
	var stardust: float = sim.get_stardust()
	var income: float = sim.get_income_per_second()
	weapon_hud.refresh()  # M5.1
	weapon_hud.place_skills(Vector2(10.0, _top_bar.get_global_rect().end.y + 8.0))
	ability_button.refresh()  # M5.4
	if sim.has_method(&"get_instability"):  # M2.7: drills earn too
		var info: Dictionary = sim.get_instability()
		income += float(info.get("drill_income", 0.0))
		instability.show_info(info)
	_set_text(_stardust, "%d" % floori(stardust))
	_set_text(_income, "+%.1f/s" % income)
	_income.add_theme_color_override(
		&"font_color", Palette.SUN_WARM if income > 0.0 else Palette.TEXT_DIM)
	var hp: float = sim.get_planet_hp()
	var hp_max: float = maxf(float(sim.get_planet_hp_max()), 1.0)
	_hp_bar.max_value = hp_max
	_hp_bar.value = hp
	_set_text(_hp_text, "HP %d / %d" % [ceili(hp), roundi(hp_max)])
	var wave_count: int = sim.get_wave_count()
	var wave_index: int = sim.get_wave_index()
	var wave_line: String = wave_text(sim, wave_index, wave_count)
	if wave_line != _wave.text:  # M4.4: loop texts are longer; keep the bar clear of the forecast
		_wave.add_theme_font_size_override(&"font_size", 22 if wave_line.length() <= 11 else 18)
	_set_text(_wave, wave_line)
	start_button.visible = phase == PHASE_INTERMISSION
	# The button names the view it goes to.
	var view_text: String = bands.view_name(bands.next_view()).to_upper()
	if view_button.text != view_text:
		view_button.text = view_text
	_refresh_map_card()
	_refresh_cards(phase)  # M5.6
	build_menu.set_stardust(stardust)
	if _toast_seconds <= 0.0:
		if phase == PHASE_INTERMISSION:
			_set_text(_hint, "Drag to spin, tap a slot to build")
		elif phase == PHASE_WAVE:
			var scale: float = sim.get_time_scale()
			_set_text(_hint, "Wave %d   time x%.2f" % [wave_index + 1, scale]
				if scale < 0.995 else "Wave %d" % (wave_index + 1))
		else:
			_set_text(_hint, "")


## M5.6: the XP bar and the card panel. A new offer opens the panel; LATER, or
## the wave starting, hides it (the offer stays open and pickable: LEVEL UP).
func _refresh_cards(phase: int) -> void:
	if not sim.has_method(&"get_level_state"):
		xp_bar.visible = false
		card_panel.visible = false
		return
	var state: Dictionary = sim.get_level_state()
	var offer: Array = state.get("offer", [])
	if phase != _cards_phase:
		if phase == PHASE_WAVE and _cards_phase == PHASE_INTERMISSION:
			_cards_hidden = true
		elif phase == PHASE_INTERMISSION:
			_cards_hidden = false  # a leftover offer shows again between waves
		_cards_phase = phase
	var before: String = card_panel.offer_key()
	card_panel.set_offer(offer, int(state.get("pending", 0)))
	if card_panel.offer_key() != before and not offer.is_empty() and phase == PHASE_INTERMISSION:
		_cards_hidden = false  # a fresh offer between waves shows itself
	var show: bool = not offer.is_empty() and not _cards_hidden and phase != PHASE_WON and phase != PHASE_LOST
	card_panel.visible = show
	xp_bar.show_state(state, not offer.is_empty() and not show and phase != PHASE_WON and phase != PHASE_LOST)


## M5.6: PickCard for `choice` of the open offer.
func pick_card(choice: int) -> void:
	if sim != null and sim.has_method(&"pick_card"):
		sim.pick_card(choice)


## M4.1: the selected enemy planet's card, in Map only.
func _refresh_map_card() -> void:
	var p: Dictionary = map_overlay.selected_planet() if bands.band == BandController.Band.MAP else {}
	map_card.visible = not p.is_empty()
	if p.is_empty():
		return
	var text: String = map_card_text(p)
	if bool(p.get("alive", true)) and sim.has_method(&"get_enrage"):  # M4.7
		var line: String = enrage_text(sim.get_enrage())
		if line != "":
			text += "\n" + line
	_set_text(_map_card_text, text)
	var index: int = int(p.get("index", -1))
	map_timeline.set_data(map_overlay.forecast, index, int(sim.get_phase()) == PHASE_WAVE, _enemy_defs)
	_refresh_scout_button(p)
	# Beside the planet, on the screen-centre side, clear of the top bar and buttons.
	var view: Vector2 = root.size
	var c: Vector2 = map_overlay.world_to_screen(MapOverlay.planet_world(p))
	var gap: float = map_overlay.disc_px(p) + 26.0
	var card: Vector2 = map_card.get_combined_minimum_size()
	# Beside it on the screen-centre side, else the far side, above, below or in a
	# screen corner: the spot (clamped on screen) that hides the least of the
	# planet (M4.6: and a Bastion's moons), then of home (M4.3: the card is tall),
	# then of the other planets.
	var home: Vector2 = map_overlay.world_to_screen(Vector2.ZERO)
	var home_rect: Rect2 = Rect2(home - Vector2(60.0, 30.0), Vector2(120.0, 80.0))  # disc and name
	var reach: float = gap + (40.0 if int(p.get("moon_count", 0)) > 0 else 0.0)
	var planet_rect: Rect2 = Rect2(c - Vector2(reach, reach), Vector2(reach, reach) * 2.0)
	var others: Array[Rect2] = []
	for q: Dictionary in map_overlay.planets:
		if int(q.get("index", -1)) != index:
			var qc: Vector2 = map_overlay.world_to_screen(MapOverlay.planet_world(q))
			var qr: float = map_overlay.disc_px(q) + 20.0
			others.append(Rect2(qc - Vector2(qr, qr), Vector2(qr, qr) * 2.0))
	var near_x: float = c.x + gap if c.x < view.x * 0.5 else c.x - gap - card.x
	var far_x: float = c.x - gap - card.x if c.x < view.x * 0.5 else c.x + gap
	var spots: Array[Vector2] = [
		Vector2(near_x, c.y - card.y * 0.5), Vector2(far_x, c.y - card.y * 0.5),
		Vector2(c.x - card.x * 0.5, c.y - reach - card.y if c.y > home.y else c.y + reach),
		Vector2(c.x - card.x * 0.5, c.y + reach if c.y > home.y else c.y - reach - card.y),
		Vector2(0.0, 0.0), Vector2(view.x, 0.0), Vector2(0.0, view.y), Vector2(view.x, view.y)]
	var at: Vector2 = Vector2.ZERO
	var best: float = INF
	for spot: Vector2 in spots:
		var cand: Vector2 = Vector2(clampf(spot.x, 12.0, maxf(12.0, view.x - card.x - 12.0)),
			clampf(spot.y, 150.0, maxf(150.0, view.y - card.y - 110.0)))
		var rect: Rect2 = Rect2(cand, card)
		var cost: float = rect.intersection(planet_rect).get_area() * 4.0 + rect.intersection(home_rect).get_area() * 2.0
		for o: Rect2 in others:
			cost += rect.intersection(o).get_area()
		if cost < best - 0.5:
			best = cost
			at = cand
	map_card.position = at


func map_card_text(p: Dictionary) -> String:
	var alive: bool = bool(p.get("alive", true))
	var lines: PackedStringArray = PackedStringArray([
		str(p.get("name", "?")) + ("" if alive else "  (destroyed)")])
	# M4.3: HP and shield share a line (room for the timeline).
	var hp: String = "HP %d / %d" % [ceili(float(p.get("hp", 0.0))), roundi(float(p.get("hp_max", 0.0)))]
	if float(p.get("shield_max", 0.0)) > 0.0:
		hp += "   Shield %d / %d" % [
			ceili(float(p.get("shield", 0.0))), roundi(float(p.get("shield_max", 0.0)))]
	lines.append(hp)
	lines.append("Sun ×%.2f while alive" % float(p.get("dim", 1.0)) if alive else "Light restored")
	var favored: PackedStringArray = PackedStringArray()
	for id: String in PackedStringArray(p.get("favored", PackedStringArray())):
		favored.append(_enemy_names.get(id, id))
	if bool(p.get("hidden", false)):
		lines.append("Favours ?")  # M4.5 Veil: unknown until scouted
	elif not favored.is_empty():
		lines.append("Favours " + ", ".join(favored))
	if alive:
		lines.append_array(gimmick_lines(p, _enemy_names))  # M4.5
	return "\n".join(lines)


## M4.7: the run pacing clock on the Map card (from get_enrage): when the
## planets enrage, or how hard they are raging now; "" when this run never does.
static func enrage_text(info: Dictionary) -> String:
	var after: int = int(info.get("after_waves", 0))
	if after <= 0:
		return ""
	var steps: int = int(info.get("steps", 0))
	if steps > 0:
		return "ENRAGED (W%d): units ×%.2f, toughness ×%.2f, worse each wave" % [
			int(info.get("wave_number", 0)),
			pow(float(info.get("count_mult_per_wave", 1.0)), steps),
			pow(float(info.get("toughness_mult_per_wave", 1.0)), steps)]
	var away: int = after + 1 - int(info.get("wave_number", 0))
	return "Enrages from run wave %d (%s)" % [after + 1, "next wave" if away <= 0 else "in %d waves" % away]


## M4.5: one line per planet gimmick (from get_enemy_planets) and its boss.
## `names` maps enemy ids to display names.
static func gimmick_lines(p: Dictionary, names: Dictionary) -> PackedStringArray:
	var out: PackedStringArray = PackedStringArray()
	if bool(p.get("spawn_curve", false)):
		var mult: float = float(p.get("spawn_mult", 1.0))
		out.append("Swarms grow as it is hurt: next wave ×%.2f" % mult)
	if bool(p.get("shell", false)):
		if bool(p.get("shelled", false)):
			out.append("Shell: hits ×%.2f until HP < %d%%" % [
				float(p.get("shell_mult", 1.0)), roundi(float(p.get("shell_above", 0.0)) * 100.0)])
		else:
			out.append("Shell broken: hits land in full")
	if bool(p.get("veiled", false)):
		out.append("Veiled: lane hidden until scouted" if bool(p.get("hidden", false))
			else "Veiled: scouted")
	if float(p.get("regrow_per_sec", 0.0)) > 0.0:
		out.append("Regrows %d HP/s after %d s unhit%s" % [
			roundi(float(p.get("regrow_per_sec", 0.0))), roundi(float(p.get("regrow_pause", 0.0))),
			"  (regrowing)" if bool(p.get("regrowing", false)) else ""])
	# M4.6 gimmicks: Shipyard countdown and its launch, Comet orbit, Bastion moons.
	var big: String = MapOverlay.big_launch_text(p)
	if int(p.get("big_launch_every", 0)) > 0:
		var parts: PackedStringArray = PackedStringArray()
		var ids: PackedStringArray = PackedStringArray(p.get("big_launch", PackedStringArray()))
		var counts: PackedInt32Array = PackedInt32Array(p.get("big_launch_counts", PackedInt32Array()))
		for i: int in ids.size():
			parts.append("%d %s" % [counts[i] if i < counts.size() else 1, str(names.get(ids[i], ids[i]))])
		out.append((big if big != "" else "Big launch") + ": " + ", ".join(parts))
		out.append("  every %d waves, quiet between" % int(p.get("big_launch_every", 0)))
	if float(p.get("orbit_speed", 0.0)) != 0.0:
		out.append("Orbits home %.1f°/s while waves spawn: lane at %d°" % [
			absf(rad_to_deg(float(p.get("orbit_speed", 0.0)))),
			roundi(wrapf(rad_to_deg(float(p.get("lane_bearing", 0.0))), 0.0, 360.0))])
	var moons: String = MapOverlay.moons_text(p)
	if moons != "":
		out.append(moons + (": shells hit a moon" if int(p.get("moons_alive", 0)) > 0 else ""))
	var boss: String = str(p.get("boss", ""))
	if boss != "":
		out.append("Boss: " + str(names.get(boss, boss)))
	return out


## M4.3: "SCOUT (30)" while it would reveal more; the window once scouted.
func _refresh_scout_button(p: Dictionary) -> void:
	var can: bool = sim.has_method(&"scout_enemy_planet") and bool(p.get("alive", true))
	scout_button.visible = can
	if not can:
		return
	var rules: Dictionary = sim.get_scout_rules()
	var cost: int = roundi(float(rules.get("cost", 0.0)))
	var through: int = int(p.get("scouted_through", -1))  # 0-based wave index
	var next: int = int(sim.get_wave_index()) + (1 if int(sim.get_phase()) == PHASE_WAVE else 0)
	var window_end: int = mini(next + int(rules.get("waves", 0)) - 1, int(sim.get_wave_count()) - 1)
	var text: String = "SCOUT  (%d)" % cost
	scout_button.disabled = through >= window_end or float(sim.get_stardust()) < float(cost) \
			or int(sim.get_phase()) > PHASE_WAVE
	if through >= window_end:
		text = "Scouted to W%d" % (through + 1)
	if scout_button.text != text:
		scout_button.text = text


func _on_scout_pressed() -> void:
	var index: int = map_overlay.selected_index
	if index >= 0 and sim.has_method(&"scout_enemy_planet"):
		sim.scout_enemy_planet(index)  # the forecast picks it up on its next refresh


## M4.4: "Wave 2 / 6", "W2/6 · loop 1" once a sector run's waves loop,
## "Endless · loop 2" in endless (the hint line names the wave).
static func wave_text(sim_node: Node, wave_index: int, wave_count: int) -> String:
	var text: String = "Wave %d / %d" % [mini(wave_index + 1, wave_count), wave_count]
	if sim_node == null or not sim_node.has_method(&"get_wave_loop"):
		return text
	var loop: int = int(sim_node.get_wave_loop())
	if bool(sim_node.is_endless()):
		return "Endless · loop %d" % loop
	if loop > 0:
		return "W%d/%d · loop %d" % [mini(wave_index + 1, wave_count), wave_count, loop]
	return text


func show_forecast(data: Array[Dictionary]) -> void:
	forecast.set_sources(MapOverlay.fetch_planets(sim))  # M4.3: the planet each entry comes from
	# M4.4: wide forecasts (spawn tables, endless loops) stop short of the stats bar.
	forecast.max_width = root.size.x - 80.0 - (_top_bar.position.x + _top_bar.size.x + 12.0) \
			if root.size.x > 0.0 else INF
	forecast.show_forecast(data, sim != null and int(sim.get_phase()) == PHASE_WAVE)


func show_end(won: bool, run_seed: int, waves_survived: int, wave_count: int,
		can_continue: bool = false, detail: String = "") -> void:
	build_menu.close()
	codex.close()
	end_screen.show_result(won, run_seed, waves_survived, wave_count, can_continue, detail)


func hide_end() -> void:
	end_screen.visible = false


## Short message in the hint line (e.g. a rejected command).
func toast(text: String, seconds: float = 1.6) -> void:
	_toast_seconds = seconds
	_set_text(_hint, text)


## M2.3: opens or closes the codex; it replaces the build menu while open.
func toggle_codex() -> void:
	if not codex.visible:
		build_menu.close()
	codex.toggle()


## Touch pass: shows the paused state (button text, banner).
func set_paused(on: bool) -> void:
	pause_button.text = "GO" if on else "II"
	pause_banner.visible = on


func toggle_debug() -> void:
	set_debug_visible(not debug_overlay.visible)


func set_debug_visible(on: bool) -> void:
	debug_overlay.visible = on
	tuning_panel.visible = on


## True when a screen position is over a visible interactive widget, so world
## gestures (rotate, tap a slot) must ignore the touch.
func is_point_over_ui(pos: Vector2) -> bool:
	for control: Control in _interactive:
		if control.is_visible_in_tree() and control.get_global_rect().has_point(pos):
			return true
	return quick_bar != null and quick_bar.entry_at(pos) >= 0  # M5.3


func _build_top_bar() -> void:
	_top_bar = UiKit.panel()
	_top_bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var box: VBoxContainer = VBoxContainer.new()
	box.add_theme_constant_override(&"separation", 4)
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_top_bar.add_child(box)
	var row: HBoxContainer = HBoxContainer.new()
	row.add_theme_constant_override(&"separation", 10)
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(row)
	row.add_child(ShapeIcon.new(BatchRenderer.Shape.STAR, Palette.SUN_WARM, 32.0))
	_stardust = UiKit.label("0", 32)
	row.add_child(_stardust)
	_income = UiKit.label("+0.0/s", 22, Palette.TEXT_DIM)
	row.add_child(_income)
	_wave = UiKit.label("Wave 1 / 8", 22)
	_wave.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_wave.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	row.add_child(_wave)
	_hp_bar = ProgressBar.new()
	_hp_bar.custom_minimum_size = Vector2(330.0, 30.0)
	_hp_bar.show_percentage = false
	_hp_bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var fill: StyleBoxFlat = StyleBoxFlat.new()
	fill.bg_color = Color(0.25, 0.75, 0.40)
	fill.set_corner_radius_all(5)
	var back: StyleBoxFlat = StyleBoxFlat.new()
	back.bg_color = Color(0.30, 0.10, 0.10)
	back.set_corner_radius_all(5)
	_hp_bar.add_theme_stylebox_override(&"fill", fill)
	_hp_bar.add_theme_stylebox_override(&"background", back)
	box.add_child(_hp_bar)
	instability = InstabilityMeter.new()
	instability.name = "Instability"
	box.add_child(instability)
	xp_bar = XpBar.new()  # M5.6
	box.add_child(xp_bar)
	_interactive.append(xp_bar.level_up)
	_hp_text = UiKit.label("HP", 20)
	_hp_text.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_hp_text.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_hp_text.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	_hp_bar.add_child(_hp_text)
	_pin(_top_bar, 0.0, 0.0, Vector2(10.0, 10.0), Control.GROW_DIRECTION_END, Control.GROW_DIRECTION_END)
	_interactive.erase(_top_bar)


func _rotate_button(text: String, value: float) -> Button:
	var b: Button = UiKit.button(text, Vector2(150.0, 140.0), Color(0.16, 0.20, 0.32, 0.8))
	b.add_theme_font_size_override(&"font_size", 64)
	b.button_down.connect(func() -> void: router.set_button_rotation(value))
	b.button_up.connect(func() -> void: router.set_button_rotation(0.0))
	return b


## Anchors a control at a fraction of the screen with a pixel offset, growing away
## from that corner as its content needs.
func _pin(control: Control, ax: float, ay: float, offset: Vector2, grow_h: int, grow_v: int) -> void:
	root.add_child(control)
	control.anchor_left = ax
	control.anchor_right = ax
	control.anchor_top = ay
	control.anchor_bottom = ay
	control.offset_left = offset.x
	control.offset_right = offset.x
	control.offset_top = offset.y
	control.offset_bottom = offset.y
	control.grow_horizontal = grow_h as Control.GrowDirection
	control.grow_vertical = grow_v as Control.GrowDirection
	_interactive.append(control)


func _on_start_pressed() -> void:
	if sim != null and int(sim.get_phase()) == PHASE_INTERMISSION:
		sim.start_wave()


func _set_text(label: Label, text: String) -> void:
	if label.text != text:
		label.text = text
