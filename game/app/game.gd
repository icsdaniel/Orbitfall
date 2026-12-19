class_name Game
extends Node2D
## M1 client root (CONTRACT.md scene layout). Owns the SimServer (real GDExtension
## node, or MockSimServer when the binding is missing or `--mock` is passed), the
## OrbitCamera, PlanetView, EntityView (BatchRenderer), InputRouter, BandController
## and the HUD, and turns UI intents into SimServer commands.
## User args (after `--`): --mock, --seed=N, --band=surface|orbit|map, --demo (scripted
## mid-wave state on the mock), --demo-placement (M2.1 layout), --demo-drills (M2.7), --select=SITE, --debug, --end=won|lost (mock),
## --demo-satellites[=select] (M6.1: one of each satellite; =select opens an empty orbit slot),
## --screenshot PATH. Playtest bot (see autoplay.gd): --play=sensible|towers|none keeps
## playing live; with --ff-wave=N [--ff-seconds=S], --ff-shadow, --ff-beam=bright|dim (M2.6) or --ff-end the run is
## first fast-forwarded to that moment (wave N running for S seconds, or its
## intermission when S < 0; the first enemy shadow on the planet; the end screen).
## M2.8: a home planet picker opens before the first run and after Restart;
## --planet=small|medium|large skips it (screenshots, bots), and so do --play and --demo.
## M2.10: --waves=ID runs that wave set (e.g. m2_storm, the meteor-storm demo; on
## the web build also ?waves=ID); it skips the picker and plays on the set's planet.
## M3.1: --stress=NAME (web: ?stress=NAME) runs a core_bench load instead of a game
## (late-wave, big-swarm) in the Orbit view with the
## debug overlay open: the in-engine stress scene.
## M4.1: --map-select=N starts with enemy planet N selected (Map screenshots).
## M5.1: a loadout panel (the weapon) follows the planet picker; --weapon=ID picks
## the weapon without it (web: ?weapon=ID), --loadout shows it even when the picker
## is skipped, --skills opens the skill tree, --skill-points=N grants N (debug),
## --fire presses FIRE once just before a --screenshot; --pull=P (M5.2) holds a
## slingshot pull preview of power P.
## M5.4: the loadout's second section is the planet ability; --ability=ID picks it
## without the loadout (web: ?ability=ID), --ability-fire fires it a few frames
## before a --screenshot; --loadout-ability opens the loadout on its ability section.
## M5.8: --ff-marks (after a fast-forward) launches a salvo at the nearest enemy in
## reach, then marks two more and puts the Tab focus on the next (screenshots).
## M5.9: --ff-orbital=ALT (after a fast-forward) sets the Orbital Gun's altitude,
## fires at the nearest enemy in its arc and starts a second slew (screenshots).

const PHASE_INTERMISSION: int = 0
const PHASE_WAVE: int = 1
const PHASE_WON: int = 2
const PHASE_LOST: int = 3
const FORECAST_REFRESH_SECONDS: float = 0.25
const SCREENSHOT_FRAME: int = 24

var sim: Node
var is_mock: bool = false
var config: ClientConfig
var camera: OrbitCamera
var planet_view: PlanetView
var entity_view: EntityView
var weak_assist: WeakPointAssist  # M2.4
var siege_assist: SiegeAssist  # M4.4
var sky_threats: SkyThreats  # M2.10
## Light motes (Daniele 2026-12-19): sparks in the sun beam a tap collects.
var mote_view: MoteView
var orbit_view: OrbitView  # M6.1 space layer
## M6.1: the orbit slot whose menu is open (-1 = none); exclusive with selected_slot.
var selected_orbit: int = -1
var _last_satellite: int = -1
var _demo_satellites: String = ""  # M6.1 --demo-satellites[=select] (screenshots)
var input_router: InputRouter
var bands: BandController
var hud: Hud
var run_seed: int = 0

var selected_slot: int = -1
## Layer of the selection: 0 ground, 1 elevated (M2.1).
var selected_layer: int = 0
var _last_building: int = -1
var _phase: int = -1
var _forecast_timer: float = 0.0
var _frame: int = 0
## Set before the node enters the tree (or pass --mock) to skip the real SimServer.
var force_mock: bool = false
var _demo: bool = false
## --demo-drills (M2.7, with --demo): six drills and a cooler on the night side,
## so the heat rings, an overheated drill and the instability meter show.
var _demo_drills: bool = false
## --demo-placement: an M2.1 layout for screenshots (elevated towers; on the
## mock also a wide building and an aura building, which M1 content lacks).
var _demo_placement: bool = false
var _start_band: String = ""
var _tap_switched_view: bool = false
var _upgrade_key: String = ""  # M2.2: what the open upgrade panel was built from
## M2.11: mount steps and focus numbers (get_aim_rules), and the mount the next
## aim-mounted building is placed with.
var _aim_rules: Dictionary = {}
var _build_aim: float = 0.0
var _select_arg: int = -1
var _map_select_arg: int = -1
var _map_scout: bool = false
var _debug_arg: bool = false
var _end_arg: String = ""
var _screenshot_path: String = ""
var _codex_arg: bool = false
var _slot_pick_px: float = 44.0
## Touch pass: whether the last tap acted (see _tap), and how far (screen px)
## a Watch-view tap snaps to a tower with an active.
var _last_tap_acted: bool = false
const ACTIVE_SNAP_PX: float = 48.0
## Touch pass: Build-view taps pick a slot by angle from this share of the
## planet radius out to this many px past the outer ring.
var _slot_pick_inner_frac: float = 0.45
var _slot_pick_outer_px: float = 90.0
var _play: String = ""
var _autoplay: Autoplay
var _ff_wave: int = 0
var _ff_seconds: float = 0.0
var _ff_shadow: bool = false
var _ff_end: bool = false
## M4.4 screenshots: --ff-siege stops at the first Siege Cannon shell in flight
## while the cannon is LOCKED; --ff-endless plays to victory, presses Continue
## (endless) and stops --ff-seconds (default 6) into the first endless wave.
var _ff_siege: bool = false
## M5.6 screenshots: --ff-cards stops at the first card offer between waves
## (at or after --ff-wave when given); the playtest bot leaves it unpicked.
var _ff_cards: bool = false
## M5.6 screenshots on the mock: --demo-cards opens an offer with an evolution.
var _demo_cards: bool = false
var _demo_cards_long: bool = false  ## M5.7: --demo-cards=long offers the longest card texts
var _ff_endless: bool = false
var _ff_actives: bool = false  # M5.3: fire some tower actives before the screenshot
var _ff_marks: bool = false  # M5.8
var _ff_orbital: float = -1.0  # M5.9: altitude for the --ff-orbital shot (< 0 = off)
## M2.6 screenshots: --ff-beam=bright|dim stops at the first Sun Lens beam at
## full power (panels lit) or dimmed by a shadow on the planet.
var _ff_beam: String = ""
## M2.8 home planets. Set planet_picker_enabled before the node enters the tree
## to start straight away (tests). planet_id "" = the wave set's own planet.
var planet_picker_enabled: bool = true
var planet_id: String = ""
var planet_picker: PlanetPicker
## M5.3: tower actives (quick-bar, number keys, tap a tower in the Watch view).
var actives: ActivesController
var _planet_arg: String = ""
## M2.10: index of the wave set to play (get_wave_sets); 0 = the default set.
## M2.4: the debug overlay's wave set button cycles it (e.g. "trial_bulwark").
var wave_set: int = 0
var _waves_arg: String = ""
var _stress_arg: String = ""  # M3.1
var _demo_shield_bearing: float = NAN
## M5.1 weapons: the weapon id sent with every new run ("" = none yet).
var weapon_id: String = ""
var loadout: LoadoutPanel
var weapon_view: WeaponView
var marks: MarkController  # M5.8
var orbital: OrbitalController  # M5.9
var _loadout_arg: bool = false
var _pull_arg: float = -1.0  # M5.2 --pull=P: hold a pull preview (screenshots)
var _weapon_preset: bool = false  # --weapon / ?weapon: no loadout unless --loadout
## M5.4 planet ability: the id sent with every new run ("" = none yet).
var ability_id: String = ""
var ability_view: AbilityView
var _ability_fire_arg: bool = false
var _loadout_ability_arg: bool = false
var _skills_arg: bool = false
var _fire_arg: bool = false
var _skill_points_arg: int = 0


func _ready() -> void:
	_parse_args()
	config = ClientConfig.load_default()
	_slot_pick_px = config.num("input", "slotPickPx", _slot_pick_px)
	_slot_pick_inner_frac = config.num("input", "slotPickInnerFrac", _slot_pick_inner_frac)
	_slot_pick_outer_px = config.num("input", "slotPickOuterPx", _slot_pick_outer_px)
	_create_sim()
	_build_scene()
	if _planet_arg != "":
		planet_id = _planet_arg
	if _planet_arg != "" or _play != "" or _demo:
		planet_picker_enabled = false
	_resolve_wave_set()  # M2.10
	_resolve_stress()  # M3.1
	if weapon_id == "" and OS.has_feature("web"):  # M5.1: ?weapon=ID
		var query: Variant = JavaScriptBridge.eval("new URLSearchParams(location.search).get('weapon') || ''")
		weapon_id = str(query) if query != null else ""
	if ability_id == "" and OS.has_feature("web"):  # M5.4: ?ability=ID
		var query_ability: Variant = JavaScriptBridge.eval("new URLSearchParams(location.search).get('ability') || ''")
		ability_id = str(query_ability) if query_ability != null else ""
	_weapon_preset = weapon_id != "" or ability_id != ""  # either flag skips the loadout
	_start_run(run_seed)
	var start_band: String = _start_band if _start_band != "" else config.text("bands", "startBand", "surface")
	var start_bands: Dictionary[String, int] = {
		"orbit": BandController.Band.ORBIT, "map": BandController.Band.MAP}  # M4.1
	bands.snap_to(start_bands.get(start_band, BandController.Band.SURFACE))
	if _map_select_arg >= 0:
		hud.map_overlay.selected_index = _map_select_arg
		if _map_scout and sim.has_method(&"scout_enemy_planet"):  # M4.3 screenshots
			sim.scout_enemy_planet(_map_select_arg)
	if _start_band != "":
		bands.auto_switch = false  # screenshots and bots ask for a fixed view
	if _demo:
		_setup_demo()
	if _demo_cards and sim.has_method(&"debug_set_card_offer"):  # M5.6
		sim.debug_set_card_offer([4, 6, 5] if _demo_cards_long else [0, 3, 1], 5, 1)
	if _demo_placement and _play == "":
		_setup_placement_demo()
	if _play != "":
		_autoplay = Autoplay.new()
		_autoplay.setup(sim, _play)
		_fast_forward()
		if _demo_placement:
			_build_above_bot_towers()
	if _select_arg >= 0:
		planet_view.sync()
		_select_site(_select_arg)  # M2.1: a site, so slot + N selects the elevated ring
	if _debug_arg or _stress_arg != "":
		hud.set_debug_visible(true)
		hud.debug_button.visible = true
	if _skill_points_arg > 0 and sim.has_method(&"debug_grant_skill_points"):  # M5.1
		sim.debug_grant_skill_points(_skill_points_arg)
	_open_planet_picker()
	if not planet_picker.visible:
		_open_loadout(_loadout_arg)


func _process(delta: float) -> void:
	_frame += 1
	if _autoplay != null and _screenshot_path == "":
		_autoplay.act()
	var zoom: float = camera.get_zoom_value()
	planet_view.view_zoom = zoom
	planet_view.surface_weight = bands.surface_weight
	entity_view.view_zoom = zoom
	weak_assist.view_zoom = zoom
	siege_assist.view_zoom = zoom  # M4.4
	sky_threats.view_zoom = zoom  # M2.10
	mote_view.view_zoom = zoom
	orbit_view.view_zoom = zoom  # M6.1
	orbit_view.surface_weight = bands.surface_weight
	sky_threats.surface_weight = bands.surface_weight
	input_router.planet_centre = world_to_screen(Vector2.ZERO)
	input_router.planet_radius_px = float(sim.get_planet_radius()) * zoom
	# Touch pass: the codex and the skill tree pause the wave while open.
	bands.auto_paused = hud.codex.visible or hud.skill_tree.visible
	_handle_events()
	_track_phase()
	_refresh_upgrades()
	actives.refresh(_quick_keys_allowed())  # M5.3
	_forecast_timer -= delta
	if _forecast_timer <= 0.0:
		_refresh_forecast()
	if _codex_arg and _frame == 2 and not hud.codex.visible:
		hud.toggle_codex()
	weapon_view.view_zoom = zoom  # M5.1
	_update_pull_preview()  # M5.2
	if _fire_arg and _frame == SCREENSHOT_FRAME - 3:
		_on_weapon_fire_requested()
	ability_view.view_zoom = zoom  # M5.4
	if _ability_fire_arg and _frame == SCREENSHOT_FRAME - 12:
		if hud.ability_button.targeted:  # M5.5: a targeted one aims above the planet
			hud.ability_button.activate_at(Vector2(0.0, -float(sim.get_planet_radius()) - 140.0))
		else:
			hud.ability_button.activate()
	if _demo_satellites != "" and _frame == SCREENSHOT_FRAME - 20:  # M6.1
		_place_demo_satellites()
	if _skills_arg and _frame == 3 and not hud.skill_tree.visible:
		hud.skill_tree.open()
	if _screenshot_path != "" and _frame == SCREENSHOT_FRAME:
		_save_screenshot()


## True when the real GDExtension SimServer with the M1 contract is available.
static func real_sim_available() -> bool:
	return ClassDB.class_exists(&"SimServer") and ClassDB.class_has_method(&"SimServer", &"get_phase")


## Screen (viewport) position of a world point with the current camera.
func world_to_screen(world: Vector2) -> Vector2:
	return ((world - camera.global_position) * camera.get_zoom_value()
		+ get_viewport().get_visible_rect().size * 0.5)


## Screen position of a slot's marker (where a tap selects it).
func slot_screen_position(slot: int) -> Vector2:
	planet_view.sync()
	var r: float = (planet_view.radius + PlanetView.BUILDING_OFFSET
		+ planet_view.building_radius() - PlanetView.BUILDING_RADIUS)
	return world_to_screen(Vector2.from_angle(planet_view.slot_world_angle(slot)) * r)


## Screen position of a site's marker (M2.1; site = slot + layer * slot count).
func site_screen_position(site: int) -> Vector2:
	planet_view.sync()
	return world_to_screen(planet_view.site_position(site))


## M2.4: wave set ids in index order (["m1"] when the sim cannot list them).
func wave_set_ids() -> PackedStringArray:
	if sim.has_method(&"get_wave_sets"):
		return sim.get_wave_sets()
	return PackedStringArray(["m1"])


## M2.4: restart on the next wave set (debug overlay button).
func cycle_wave_set() -> void:
	var ids: PackedStringArray = wave_set_ids()
	wave_set = (wave_set + 1) % maxi(ids.size(), 1)
	hud.toast("Waves: %s" % (ids[wave_set] if wave_set < ids.size() else "?"))
	restart()


func restart() -> void:
	_start_run(_new_seed())
	_open_planet_picker()
	if not planet_picker.visible:
		_open_loadout()


## M5.1: the pre-run loadout (the weapon; M5.4 adds the planet ability). Opens
## with the planet picker's flow; `force` opens it even when the picker is off.
func _open_loadout(force: bool = false) -> void:
	if not force and (not planet_picker_enabled or _weapon_preset):
		return
	if not sim.has_method(&"get_weapon_defs"):
		return
	var defs: Array[Dictionary] = sim.get_weapon_defs()
	if defs.is_empty():
		return
	loadout.clear()
	var light_mult: float = float(sim.get_weapon().get("light_mult", 2.0))
	loadout.add_section("weapon", "Weapon", LoadoutPanel.weapon_options(defs, light_mult), weapon_id)
	if sim.has_method(&"get_ability_defs"):  # M5.4: the planet ability, one per run
		var abilities: Array[Dictionary] = sim.get_ability_defs()
		if not abilities.is_empty():
			loadout.add_section("ability", "Planet ability", AbilityButton.options(abilities, light_mult), ability_id)
	loadout.open()
	if _loadout_ability_arg:
		loadout.show_section(1)


func _on_loadout_confirmed(choices: Dictionary) -> void:
	weapon_id = str(choices.get("weapon", weapon_id))
	ability_id = str(choices.get("ability", ability_id))
	_select_weapon()
	_select_ability()


## M5.4: sends SelectAbility for ability_id (accepted before the first wave
## only; the pick then lasts the run).
func _select_ability() -> void:
	if ability_id == "" or not sim.has_method(&"get_ability_defs"):
		return
	for def: Dictionary in sim.get_ability_defs():
		if str(def.get("id", "")) == ability_id:
			sim.select_ability(int(def.get("index", -1)))
			return
	push_warning("unknown ability '%s'" % ability_id)


## Sends SelectWeapon for weapon_id (a run setup command: accepted before the
## first wave only, then the pick lasts the run).
func _select_weapon() -> void:
	if weapon_id == "" or not sim.has_method(&"get_weapon_defs"):
		return
	for def: Dictionary in sim.get_weapon_defs():
		if str(def.get("id", "")) == weapon_id:
			sim.select_weapon(int(def.get("index", -1)))
			return
	push_warning("unknown weapon '%s'" % weapon_id)


## M5.1: FIRE / X. A mount weapon fires along its mount; a free weapon at the
## bearing under the mouse cursor (touch arms it and fires on the next tap).
func _on_weapon_fire_requested() -> void:
	if hud.weapon_hud.is_orbit():  # M5.9: at the focus / cursor in the arc, else along the barrel
		orbital.fire_key()
	elif hud.weapon_hud.is_marking():  # M5.8: X = LAUNCH the waiting marks
		hud.weapon_hud.fire_at(0.0)
	elif hud.weapon_hud.is_free_aim():
		var world: Vector2 = camera.screen_to_world(get_viewport().get_mouse_position())
		hud.weapon_hud.fire_at(world.angle())
	else:
		hud.weapon_hud.fire_at(0.0)


## M5.2: a drag that starts on the planet's core pulls the weapon while a
## pull-powered weapon is picked, a wave runs and no modal panel is open;
## otherwise it spins the planet as always (M1.12).
func _pull_enabled() -> bool:
	var wh: WeaponHud = hud.weapon_hud
	return wh.visible and wh.has_power() and int(sim.get_phase()) == 1 and not UiKit.modal_open(get_tree())


## M5.2: the trajectory preview follows the finger's pull, X held, or --pull=P.
func _update_pull_preview() -> void:
	if input_router.pulling:
		weapon_view.pull_power = input_router.pull_power
		weapon_view.pull_world = camera.screen_to_world(input_router.pull_point)
	elif hud.weapon_hud.key_charging:
		weapon_view.pull_power = hud.weapon_hud.key_power
		weapon_view.pull_world = Vector2.INF
	elif _pull_arg >= 0.0 and hud.weapon_hud.has_power():  # screenshots: a finger held below the core
		var radius: float = float(sim.get_planet_radius())
		var down: Vector2 = -Vector2.from_angle(float(sim.get_weapon().get("mount_angle", 0.0)))
		weapon_view.pull_power = _pull_arg
		weapon_view.pull_world = down * radius * (0.2 + 0.8 * _pull_arg)
	else:
		weapon_view.pull_power = -1.0


## M2.8: the picker sits over a fresh run on the last planet; picking another
## planet restarts the run there with the same seed.
func _open_planet_picker() -> void:
	if not planet_picker_enabled or not sim.has_method(&"get_planet_defs"):
		return
	var defs: Array[Dictionary] = sim.get_planet_defs()
	if defs.size() < 2:
		return
	clear_selection()
	planet_picker.open(defs, _current_planet_id())


func _current_planet_id() -> String:
	if sim.has_method(&"get_planet_id"):
		return str(sim.get_planet_id())
	return planet_id


func _on_planet_chosen(chosen: String) -> void:
	if chosen == "" or chosen == _current_planet_id():
		planet_id = chosen if chosen != "" else planet_id
	else:
		planet_id = chosen
		_start_run(run_seed)
	_open_loadout()  # M5.1


func clear_selection() -> void:
	selected_slot = -1
	selected_layer = 0
	_clear_orbit_selection()
	planet_view.selected_slot = -1
	planet_view.selected_layer = 0
	planet_view.ghost_building = -1
	planet_view.selected_stats = {}
	if hud.build_menu.is_open():
		hud.build_menu.close()


func _create_sim() -> void:
	if not force_mock and real_sim_available():
		sim = ClassDB.instantiate(&"SimServer") as Node
	if sim == null:
		sim = MockSimServer.new()
		is_mock = true
	sim.name = "SimServer"
	add_child(sim)
	var errors: PackedStringArray = sim.load_content("res://content")
	for message: String in errors:
		push_warning("content: " + message)
	if sim.has_method(&"set_palette"):
		# Instance colours for palette keys that are not colour tiers.
		sim.set_palette(Palette.NAMED)
	# Screenshots and scripted demos step the sim by hand, so keep it on this thread.
	var threaded: bool = config.flag("sim", "threaded", true) and not OS.has_feature("web")
	sim.set_threaded(threaded and not _demo and _screenshot_path == "" and _play == "")


func _build_scene() -> void:
	camera = OrbitCamera.new()
	camera.name = "OrbitCamera"
	camera.handle_input = false  # InputRouter owns gestures; the planet stays centred.
	add_child(camera)
	camera.make_current()

	planet_view = PlanetView.new()
	planet_view.name = "PlanetView"
	planet_view.sim = sim
	add_child(planet_view)

	entity_view = EntityView.new()
	entity_view.name = "EntityView"
	entity_view.sim = sim
	add_child(entity_view)
	entity_view.renderer.camera = camera

	weapon_view = WeaponView.new()  # M5.1: weapon mount, aim line, tracers
	weapon_view.name = "WeaponView"
	weapon_view.sim = sim
	add_child(weapon_view)
	ability_view = AbilityView.new()  # M5.4: the running ability's ring / pulse / field
	ability_view.name = "AbilityView"
	ability_view.sim = sim
	add_child(ability_view)

	weak_assist = WeakPointAssist.new()
	weak_assist.name = "WeakPointAssist"
	weak_assist.sim = sim
	add_child(weak_assist)
	siege_assist = SiegeAssist.new()  # M4.4: Siege Cannon aim and shells
	siege_assist.name = "SiegeAssist"
	siege_assist.sim = sim
	add_child(siege_assist)
	orbit_view = OrbitView.new()  # M6.1: orbit ring, satellite slots and satellites
	orbit_view.name = "OrbitView"
	orbit_view.sim = sim
	add_child(orbit_view)
	mote_view = MoteView.new()  # light motes: sparks in the beam, tap to collect
	mote_view.name = "MoteView"
	mote_view.sim = sim
	add_child(mote_view)
	sky_threats = SkyThreats.new()  # M2.10: shields, warnings, flashes over the entities
	sky_threats.name = "SkyThreats"
	sky_threats.sim = sim
	add_child(sky_threats)

	input_router = InputRouter.new()
	input_router.name = "InputRouter"
	input_router.sim = sim
	input_router.configure(config)
	add_child(input_router)

	bands = BandController.new()
	bands.name = "BandController"
	bands.sim = sim
	bands.camera = camera
	bands.configure(config)
	add_child(bands)

	hud = Hud.new()
	hud.name = "HUD"
	add_child(hud)
	hud.setup(sim, bands, input_router, config, camera)

	# M2.8: the planet picker sits on its own layer above the HUD and blocks the
	# planet's gestures while it is open.
	var picker_layer: CanvasLayer = CanvasLayer.new()
	picker_layer.name = "PlanetPickerLayer"
	picker_layer.layer = 20
	add_child(picker_layer)
	planet_picker = PlanetPicker.new()
	picker_layer.add_child(planet_picker)
	planet_picker.planet_chosen.connect(_on_planet_chosen)
	loadout = LoadoutPanel.new()  # M5.1: same layer as the planet picker
	picker_layer.add_child(loadout)
	loadout.confirmed.connect(_on_loadout_confirmed)
	hud.weapon_hud.fire_requested.connect(_on_weapon_fire_requested)
	hud.ability_button.aim_requested.connect(_on_ability_aim_requested)  # M5.5
	input_router.pull_enabled = _pull_enabled  # M5.2: drag from the core pulls the Slingshot
	input_router.ui_blocker = func(pos: Vector2) -> bool:
		return planet_picker.visible or loadout.visible or hud.is_point_over_ui(pos)

	input_router.tapped.connect(_on_tapped)
	input_router.long_pressed.connect(_on_long_pressed)
	input_router.double_tapped.connect(_on_double_tapped)
	input_router.zoom_requested.connect(_on_zoom_requested)
	input_router.pinch_ended.connect(bands.settle)
	input_router.view_step_requested.connect(bands.step)
	input_router.debug_toggled.connect(hud.toggle_debug)
	input_router.codex_toggled.connect(hud.toggle_codex)  # M2.3
	input_router.codex_close_requested.connect(hud.codex.close)
	input_router.layer_step_requested.connect(_on_layer_step_requested)  # M2.1
	input_router.view_cycle_requested.connect(bands.cycle)  # M4.1
	input_router.map_toggle_requested.connect(bands.toggle_map)
	bands.band_changed.connect(_on_band_changed)
	hud.debug_toggle_requested.connect(hud.toggle_debug)
	hud.restart_requested.connect(restart)
	hud.continue_requested.connect(continue_endless)  # M4.4
	hud.debug_overlay.wave_set_requested.connect(cycle_wave_set)  # M2.4
	hud.build_menu.preview_changed.connect(_on_preview_changed)
	hud.build_menu.build_requested.connect(_on_build_requested)
	hud.build_menu.sell_requested.connect(_on_sell_requested)
	hud.build_menu.build_above_requested.connect(_on_build_above_requested)
	hud.build_menu.upgrade_requested.connect(_on_upgrade_requested)
	hud.build_menu.activate_requested.connect(_on_activate_requested)  # M2.6
	hud.build_menu.aim_step_requested.connect(_on_aim_step_requested)  # M2.11
	hud.build_menu.closed.connect(_on_menu_closed)
	hud.build_menu.slot_step_requested.connect(step_selection)  # touch pass
	hud.pause_toggle_requested.connect(toggle_pause)
	input_router.pause_requested.connect(toggle_pause)
	input_router.press_changed.connect(_on_press_changed)
	hud.build_menu.tile_dragged.connect(_on_tile_dragged)
	hud.build_menu.layer_down_requested.connect(func() -> void: _on_layer_step_requested(-1))
	actives = ActivesController.new(sim, planet_view, hud.quick_bar)  # M5.3
	marks = MarkController.new(sim, self)  # M5.8: tap / Tab / T marking for Target Missiles
	add_child(marks)
	weapon_view.marks = marks
	orbital = OrbitalController.new(sim, self)  # M5.9: altitude keys, tap / Tab / T fire for the Orbital Gun
	add_child(orbital)
	weapon_view.orbital = orbital


func _start_run(new_seed: int) -> void:
	if bands != null and bands.user_paused:  # touch pass: a new run starts unpaused
		toggle_pause()
	run_seed = new_seed
	if _stress_arg != "" and sim.start_stress(_stress_arg, run_seed):  # M3.1
		pass
	elif planet_id != "":
		sim.new_run(run_seed, wave_set, planet_id)  # M2.8
	else:
		sim.new_run(run_seed, wave_set)  # M2.10: wave_set 0 unless --waves=
	_phase = -1
	_select_weapon()  # M5.1: the picked weapon goes with every new run
	_select_ability()  # M5.4: and the planet ability
	# M2.8: the views fit the planet, whose size may have changed.
	planet_view.sync()
	bands.snap_to(bands.band)
	bands.reset_time_scale()
	input_router.reset_stats()
	hud.debug_overlay.reset_stats()
	hud.hide_end()
	clear_selection()
	if orbit_view != null:
		orbit_view.reset()  # M6.1
	_refresh_forecast()


func _new_seed() -> int:
	return int(Time.get_unix_time_from_system()) % 1000000 + randi() % 1000


func _track_phase() -> void:
	var phase: int = sim.get_phase()
	if phase == _phase:
		return
	if bands.auto_switch and _phase >= 0:
		# M1.12: watch the wave come in, then come back close to build. M4.1: a
		# player who opened Map stays there when the wave starts.
		if phase == PHASE_WAVE and _phase == PHASE_INTERMISSION \
				and bands.band == BandController.Band.SURFACE:
			bands.go_to(BandController.Band.ORBIT)
		elif phase == PHASE_INTERMISSION and _phase == PHASE_WAVE:
			bands.go_to(BandController.Band.SURFACE)
	_phase = phase
	_refresh_aim()  # M2.11: re-aiming opens and closes with the waves
	_refresh_forecast()
	if phase == PHASE_WON or phase == PHASE_LOST:
		clear_selection()
		var wave_count: int = sim.get_wave_count()
		var survived: int = wave_count if phase == PHASE_WON else int(sim.get_wave_index())
		hud.show_end(phase == PHASE_WON, run_seed, survived, wave_count,
			sim.has_method(&"continue_endless"), _end_detail(phase == PHASE_WON))
	else:
		hud.hide_end()


## M4.4: the end screen's line: planets destroyed (sector runs), the endless loop
## reached, or "" for the M1 waves line.
func _end_detail(won: bool) -> String:
	if not sim.has_method(&"get_wave_loop"):
		return ""
	var loop: int = int(sim.get_wave_loop())
	if bool(sim.is_endless()):
		return "Endless: reached loop %d, wave %d" % [loop, int(sim.get_wave_index()) + 1]
	var planets: Array = sim.get_enemy_planets()
	if planets.is_empty():
		return ""
	var dead: int = 0
	for p: Dictionary in planets:
		dead += 0 if bool(p.get("alive", true)) else 1
	if won:
		return "All %d enemy planets destroyed" % planets.size()
	return "Enemy planets destroyed: %d / %d" % [dead, planets.size()]


## M4.4: Continue (endless) on the Won screen: a command; the phase change hides the screen.
func continue_endless() -> void:
	if sim.has_method(&"continue_endless") and int(sim.get_phase()) == PHASE_WON:
		sim.continue_endless()


func _handle_events() -> void:
	var events: Array[Dictionary] = sim.drain_events()
	for event: Dictionary in events:
		var type: String = str(event.get("type", ""))
		if type == "CommandRejected":
			var weapon_text: String = WeaponHud.reject_text(str(event.get("command", "")), str(event.get("reason", "")))  # M5.1
			if weapon_text == "":  # M5.4
				weapon_text = AbilityButton.reject_text(str(event.get("command", "")), str(event.get("reason", "")))
			hud.toast(weapon_text if weapon_text != "" else _reject_text(int(event.get("b", 0)), str(event.get("reason", ""))))
		elif type == "MoteCollected":  # light motes
			mote_view.on_collected(event)
		elif type == "WeaponFired":  # M5.1
			weapon_view.add_tracer(event)
		elif type == "BuildingActivated":  # M5.3: the cooldown it started
			actives.on_activated(event)
		elif type == "BuildingUpgraded":  # M2.2
			planet_view.sync()
			_refresh_upgrades(true)
		elif type == "EnemyPlanetDestroyed":  # M4.4: the reward
			hud.toast("Enemy planet destroyed  +%d stardust" % roundi(float(event.get("value", 0.0))), 2.5)
		elif type == "WeakPointHit":  # M2.4
			weak_assist.flash(Vector2(float(event.get("x", 0.0)), float(event.get("y", 0.0))))
		elif sky_threats.handle_event(event):  # M2.10: impact / absorb flashes
			pass
		elif str(event.get("type", "")) == "ShieldOffline":  # M2.10
			hud.toast("Shield down - recharging")
		elif type == "LevelUp":  # M5.6: mid-wave, the card waits for the break
			if int(event.get("b", 0)) > 0 and hud.weapon_hud.visible:  # M5.1 skill point from this level-up
				hud.toast("Level %d: +1 skill point (SKILLS / K)" % int(event.get("a", 0)), 2.5)
			elif int(sim.get_phase()) == PHASE_WAVE:
				hud.toast("Level %d! Your card waits for the break" % int(event.get("a", 0)), 2.0)
		elif type == "CardUnlocked":  # M5.6
			hud.toast("Evolution unlocked: %s" % _card_name(int(event.get("a", -1))), 3.0)
		elif str(event.get("type", "")) == "AimChanged":  # M2.11
			planet_view.sync()
			_refresh_aim()


func _refresh_forecast() -> void:
	_forecast_timer = FORECAST_REFRESH_SECONDS
	var count: int = int(config.num("sim", "forecastCount", 5.0))
	var forecast: Array[Dictionary] = sim.get_forecast(count)
	planet_view.forecast = forecast
	sky_threats.forecast = forecast  # M2.10
	hud.map_overlay.forecast = forecast  # M4.1
	hud.show_forecast(forecast)


## M5.6: a card's display name by index.
func _card_name(index: int) -> String:
	if sim.has_method(&"get_card_defs"):
		for c: Dictionary in sim.get_card_defs():
			if int(c.get("index", -1)) == index:
				return str(c.get("name", "?"))
	return "?"


## Why the sim refused a command (RejectReason in core/sim/events.h). The
## real binding also names the reason (`reason_name`); later enumerators are
## matched by that name only.
func _reject_text(reason: int, reason_name: String = "") -> String:
	if reason_name == "NoCardOffer" or reason_name == "InvalidChoice":
		return "That card offer is gone"  # M5.6
	match reason:
		3:
			return "No room there"
		4:
			return "Not enough stardust"
		7:
			return "Not now: re-aim between waves"  # M2.11 (also any command after the run)
		8:
			return "Needs a building below"
		9:
			return "That can't be built on this layer"
		10:
			return "Sell the building above first"
	return "Can't do that"


func _slot_at_screen(screen_pos: Vector2) -> int:
	planet_view.sync()
	var world: Vector2 = camera.screen_to_world(screen_pos)
	return planet_view.slot_at(world, _slot_pick_px / maxf(camera.get_zoom_value(), 0.01))


## Touch pass: the site a Build-view tap means: anywhere in the wedge around a
## slot, from inside the planet's rim out past its outer ring (`site_near`).
func _site_for_tap(screen_pos: Vector2) -> int:
	planet_view.sync()
	var zoom: float = maxf(camera.get_zoom_value(), 0.01)
	return planet_view.site_near(camera.screen_to_world(screen_pos), _slot_pick_inner_frac,
		_slot_pick_outer_px / zoom)


## M2.1: the site (either ring) under a screen position, or -1.
func _site_at_screen(screen_pos: Vector2) -> int:
	planet_view.sync()
	var world: Vector2 = camera.screen_to_world(screen_pos)
	return planet_view.site_at(world, _slot_pick_px / maxf(camera.get_zoom_value(), 0.01))


func _select_slot(slot: int, layer: int = 0) -> void:
	planet_view.sync()
	if (slot < 0 or slot >= planet_view.slot_count or layer < 0
			or layer >= planet_view.layer_count or _phase >= PHASE_WON):
		clear_selection()
		return
	var site: int = planet_view.site_of(slot, layer)
	var owner: int = planet_view.site_owner(site)
	if owner >= 0:
		planet_view.ghost_building = -1
		var flags: int = planet_view.site_flags[owner]
		hud.build_menu.open_building(slot, planet_view.building_def(planet_view.site_building(owner)),
			(flags & PlanetView.FLAG_LIT) != 0, (flags & PlanetView.FLAG_SHADED) != 0,
			_building_extra(slot, layer, owner))
	else:
		hud.build_menu.open_empty(
			slot, planet_view.building_defs, float(sim.get_stardust()), _last_building,
			layer, planet_view.elevated_range_bonus)
	# open_* may have reset the selection through the menu's `closed` signal.
	selected_slot = slot
	selected_layer = layer
	planet_view.selected_slot = slot
	planet_view.selected_layer = layer
	_refresh_upgrades(true)
	_refresh_aim()  # M2.11


# ------------------------------------------------------------ M6.1 space layer

## Orbit slot under a screen position (thumb-sized), or -1.
func _orbit_slot_at(screen_pos: Vector2) -> int:
	orbit_view.sync()
	return orbit_view.slot_at(camera.screen_to_world(screen_pos), camera.get_zoom_value())


func _clear_orbit_selection() -> void:
	selected_orbit = -1
	if orbit_view != null:
		orbit_view.selected_slot = -1
		orbit_view.ghost_satellite = -1


## Satellite defs shaped for the build menu (layer 2 = the orbit list).
func _satellite_menu_defs() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for d: Dictionary in orbit_view.defs:
		var entry: Dictionary = d.duplicate()
		entry["layer"] = BuildMenu.ORBIT_LAYER
		out.append(entry)
	return out


## Opens the menu of orbit slot `k`: the satellite list when empty, else the
## satellite's info and Sell.
func _select_orbit(k: int) -> void:
	orbit_view.sync()
	if k < 0 or k >= orbit_view.slot_count or _phase >= PHASE_WON:
		clear_selection()
		return
	clear_selection()
	var sat: int = orbit_view.slot_satellite(k)
	if sat >= 0:
		var def: Dictionary = orbit_view.satellite_def(sat)
		var dark: float = float(def.get("dark_mult", 0.5))
		var dark_text: String = "idle" if dark <= 0.0 else "%d%% strength" % roundi(dark * 100.0)
		var notes: Array[String] = [str(def.get("description", ""))]
		hud.build_menu.open_building(k, def, orbit_view.slot_lit(k), false,
			{"layer": BuildMenu.ORBIT_LAYER, "notes": notes, "dark_text": dark_text})
	else:
		hud.build_menu.open_empty(k, _satellite_menu_defs(), float(sim.get_stardust()), _last_satellite,
			BuildMenu.ORBIT_LAYER)
	selected_orbit = k
	orbit_view.selected_slot = k
	orbit_view.ghost_satellite = hud.build_menu.previewed if sat < 0 else -1


## --demo-satellites: one of each satellite on the first orbit slots (the mock
## gets the stardust; the real sim places what the bank affords), then with
## "=select" the list of the next empty slot.
func _place_demo_satellites() -> void:
	if sim.has_method(&"debug_set_stardust"):
		sim.debug_set_stardust(2000.0)
	orbit_view.sync()
	var n: int = mini(orbit_view.defs.size(), orbit_view.slot_count)
	for k: int in n:
		sim.place_satellite(k, k)
	if sim.has_method(&"step_ticks"):
		sim.step_ticks(1)
	if _demo_satellites == "select" and n < orbit_view.slot_count:
		bands.snap_to(BandController.Band.SURFACE)
		_select_orbit(n)


## Drag a satellite tile onto an orbit slot: the ghost follows the finger onto
## the slot under it; on release over a free slot the satellite goes there.
func _on_satellite_dragged(satellite: int, screen_pos: Vector2, phase: int) -> void:
	var k: int = -1
	if bands.band == BandController.Band.SURFACE and not hud.is_point_over_ui(screen_pos):
		k = _orbit_slot_at(screen_pos)
	if phase < 2:
		orbit_view.selected_slot = k if k >= 0 else selected_orbit
		orbit_view.ghost_satellite = satellite
		return
	orbit_view.selected_slot = selected_orbit
	if k < 0 or orbit_view.slot_satellite(k) >= 0:
		return
	_last_satellite = satellite
	sim.place_satellite(k, satellite)
	clear_selection()
	hud.build_menu.open_free(_satellite_menu_defs(), float(sim.get_stardust()), satellite, BuildMenu.ORBIT_LAYER)


## M2.1 details for the menu of the building anchored on `owner`, tapped at
## `slot`: can something be built above this slot, is it a foundation in use,
## and which bonuses it has.
func _building_extra(slot: int, layer: int, owner: int) -> Dictionary:
	var notes: Array[String] = []
	var kind: String = str(planet_view.building_def(planet_view.site_building(owner)).get("kind", ""))
	for stat: int in PlanetView.STAT_NAMES.size():
		if (stat == 3) != (kind == "panel") or kind == "support" or kind == "shield":
			continue  # towers show range, fire rate, damage; panels show income
		var mult: float = planet_view.site_modifier(owner, stat)
		if absf(mult - 1.0) > 0.001:
			notes.append("%+d%% %s" % [roundi((mult - 1.0) * 100.0), PlanetView.STAT_NAMES[stat]])
	if bool(planet_view.building_def(planet_view.site_building(owner)).get("siege", false)):  # M4.4
		notes.append("Fires only at enemy planets (ignores enemies):\nturn the planet to line it up")
	if kind == "shield":  # M2.10: live energy and the recharge rule
		notes.append(BuildMenu.shield_note(planet_view.building_def(planet_view.site_building(owner)),
			_shield_state(owner)))
	# M2.7: a drill's heat or cooldown, a cooler's cooling right now.
	if kind == "drill":
		var drill: Dictionary = planet_view.drill_states.get(owner, {})
		if bool(drill.get("overheated", false)):
			notes.append("Overheated: restarts in %d s (no damage)" % ceili(float(drill.get("cooldown", 0.0))))
		else:
			notes.append("Drilling, heat %d%%" % roundi(float(drill.get("heat", 0.0)) * 100.0))
	elif kind == "cooler":
		var flags: int = planet_view.site_flags[owner] if owner < planet_view.site_flags.size() else 0
		var lit: bool = (flags & (PlanetView.FLAG_LIT | PlanetView.FLAG_SHADED)) == PlanetView.FLAG_LIT
		notes.append("Cools best in the dark" if lit else "Cooling at full strength (dark side)")
	# M2.6: auras that are not multipliers (Radar detection, Amplifier shield damage).
	var links: PackedInt32Array = planet_view.adjacency_links
	var seen: Dictionary[int, bool] = {}
	for i: int in range(0, links.size() - 2, 3):
		if links[i + 1] != owner or seen.has(links[i + 2]):
			continue
		seen[links[i + 2]] = true
		if links[i + 2] == 4:
			notes.append("Sees camo (Radar)")
		elif links[i + 2] == 5:
			notes.append("x2 against shields (Amplifier)")
	# M2.6: the Sun Lens shows the light it channels.
	if planet_view.building_def(planet_view.site_building(owner)).get("projectile_kind", -1) == 2 \
			and sim.has_method(&"get_channel"):
		notes.append("Channelling %d%% of the panels' light" % roundi(float(sim.get_channel()) * 100.0))
	var carrying: bool = false
	if layer == 0 and planet_view.layer_count > 1:
		var first: int = planet_view.site_slot(owner)
		for k: int in planet_view.site_width(owner):
			if planet_view.site_owner(planet_view.site_of(first + k, 1)) >= 0:
				carrying = true
	return {
		"layer": layer, "notes": notes, "carrying": carrying,
		"can_build_above": layer == 0 and planet_view.can_build_above(slot),
	}


## M2.10: get_shields entry of the shield on `site`, or {}.
func _shield_state(site: int) -> Dictionary:
	if not sim.has_method(&"get_shields"):
		return {}
	for shield: Dictionary in sim.get_shields():
		if int(shield.get("slot", -1)) == site:
			return shield
	return {}


func _select_site(site: int) -> void:
	if site < 0:
		clear_selection()
		return
	_select_slot(planet_view.site_slot(site), planet_view.site_layer(site))


## M5.5: R on a targeted ability fires it at the world point under the cursor.
func _on_ability_aim_requested() -> void:
	hud.ability_button.activate_at(camera.screen_to_world(get_viewport().get_mouse_position()))


func _on_tapped(screen_pos: Vector2) -> void:
	_last_tap_acted = _tap(screen_pos)


## Handles one tap; true when it fired, marked, aimed or picked something (an
## action a quick second tap may repeat), false when it only moved the view or
## the selection.
func _tap(screen_pos: Vector2) -> bool:
	if hud.ability_button.armed:  # M5.5: a targeted ability fires at the tapped point
		hud.ability_button.activate_at(camera.screen_to_world(screen_pos))
		return true
	if hud.weapon_hud.armed:  # M5.1: a free-aim weapon fires at the tapped bearing
		hud.weapon_hud.fire_at(camera.screen_to_world(screen_pos).angle())
		return true
	if _tap_mote(screen_pos):  # light motes: a spark under the finger wins (any view)
		return true
	if bands.band == BandController.Band.SURFACE:
		# Building happens in the Build view (BRIEF §4.1): the slot ring has the
		# first say; outside it, enemies are fair game for the weapon (touch pass).
		_tap_switched_view = false
		var orbit_slot: int = _orbit_slot_at(screen_pos)  # M6.1: satellite slots sit above the ring
		if orbit_slot >= 0:
			_select_orbit(orbit_slot)
			return false
		var site: int = _site_for_tap(screen_pos)
		if site < 0 and (marks.tap_enemy(screen_pos) or orbital.tap(screen_pos)):
			return true
		_pick_site(site)
		return false
	# In the Watch view a tap on or near the planet goes to the Build view;
	# elsewhere it only deselects.
	if marks.tap_enemy(screen_pos):  # M5.8: a tap on an enemy marks it
		return true
	if orbital.tap(screen_pos):  # M5.9: a tap on an enemy or inside the gun's arc fires
		return true
	if bands.band == BandController.Band.MAP:  # M4.1: pick an enemy planet
		clear_selection()
		hud.map_overlay.selected_index = hud.map_overlay.planet_at(screen_pos)
		if hud.map_overlay.selected_index >= 0:
			return true
		if screen_pos.distance_to(world_to_screen(Vector2.ZERO)) \
				<= float(sim.get_planet_radius()) * camera.get_zoom_value() + _slot_pick_px:
			bands.go_to(BandController.Band.SURFACE)
			_tap_switched_view = true
			return false
		return marks.tap_point(screen_pos)  # M5.8: empty sky: a point mark
	clear_selection()
	# M5.3: tap a tower to fire its active; touch pass: the nearest such tower
	# within reach of the finger, since the ring is tiny at this zoom.
	if actives.tap_site(_active_site_near(screen_pos)):
		return true
	var marker: int = hud.edge_indicators.planet_marker_at(screen_pos)  # M4.1
	if marker >= 0:
		hud.map_overlay.selected_index = marker
		bands.go_to(BandController.Band.MAP)
		return false
	var r: float = float(sim.get_planet_radius()) * camera.get_zoom_value()
	if screen_pos.distance_to(world_to_screen(Vector2.ZERO)) <= r * 1.6 + _slot_pick_px:
		bands.go_to(BandController.Band.SURFACE)
		_tap_switched_view = true
		return false
	return marks.tap_point(screen_pos)  # M5.8: empty sky: a point mark


## Touch pass: a Build-view tap on `site`. A tap on the building (or empty
## slot) already selected switches rings: up to the elevated slot when it holds
## a building or could, back down from it. Anything else selects `site`.
func _pick_site(site: int) -> void:
	if site >= 0 and selected_slot >= 0 and planet_view.layer_count > 1 \
			and planet_view.site_layer(site) == selected_layer:
		var current: int = planet_view.site_of(selected_slot, selected_layer)
		var owner: int = planet_view.site_owner(current)
		var same: bool = site == current or (owner >= 0 and planet_view.site_owner(site) == owner)
		if same:
			_on_layer_step_requested(-1 if selected_layer > 0 else 1)
			return
	_select_site(site)


## Light motes: collects the mote under `screen_pos`. True when it did.
func _tap_mote(screen_pos: Vector2) -> bool:
	if not sim.has_method(&"collect_mote"):
		return false
	mote_view.sync()
	var id: int = mote_view.mote_at(camera.screen_to_world(screen_pos), camera.get_zoom_value())
	if id < 0:
		return false
	sim.collect_mote(id)
	return true


## Touch pass: the acting part of a Watch / Map tap (mark or fire at an enemy,
## fire a tower's active, pick an enemy planet), never a view move. True when
## it acted.
func _tap_action_only(screen_pos: Vector2) -> bool:
	if _tap_mote(screen_pos):
		return true
	if marks.tap_enemy(screen_pos) or orbital.tap(screen_pos):
		return true
	if bands.band == BandController.Band.SURFACE:
		return false
	if bands.band == BandController.Band.MAP:
		var planet: int = hud.map_overlay.planet_at(screen_pos)
		if planet >= 0:
			hud.map_overlay.selected_index = planet
		return planet >= 0
	return actives.tap_site(_active_site_near(screen_pos))


## Touch pass: the anchor site of the tower with an active whose marker is
## nearest `screen_pos` within ACTIVE_SNAP_PX, or -1.
func _active_site_near(screen_pos: Vector2) -> int:
	planet_view.sync()
	var best: int = -1
	var best_d: float = ACTIVE_SNAP_PX
	for site: int in planet_view.site_buildings.size():
		if planet_view.site_owner(site) != site or not actives.has_active(site):
			continue
		var d: float = screen_pos.distance_to(site_screen_position(site))
		if d <= best_d:
			best_d = d
			best = site
	return best


func _on_long_pressed(screen_pos: Vector2) -> void:
	# Long-press inspects in any band.
	var site: int = _site_at_screen(screen_pos)
	if site >= 0:
		_select_site(site)


func _on_double_tapped(screen_pos: Vector2) -> void:
	# Touch pass: a quick second tap after one that acted (marked, fired,
	# picked a planet) acts again, and two quick taps on the slot ring are two
	# picks (a near miss and its correction). Only a double-tap on empty space
	# toggles the view.
	if _last_tap_acted and not _tap_switched_view:
		_last_tap_acted = _tap(screen_pos)
		return
	if bands.band == BandController.Band.SURFACE and not _tap_switched_view:
		var orbit_slot: int = _orbit_slot_at(screen_pos)  # M6.1
		if orbit_slot >= 0:
			_select_orbit(orbit_slot)
			return
		var site: int = _site_for_tap(screen_pos)
		if site >= 0:
			_pick_site(site)
			return
	if not _tap_switched_view and _tap_action_only(screen_pos):
		_last_tap_acted = true
		return
	_last_tap_acted = false
	clear_selection()
	if _tap_switched_view:
		# The first tap already took the Watch view to Build.
		_tap_switched_view = false
		return
	bands.toggle()


func _on_zoom_requested(factor: float, _screen_pos: Vector2) -> void:
	bands.zoom_by(factor)


func _on_band_changed(band: int) -> void:
	if band != BandController.Band.SURFACE and planet_view.ghost_building >= 0:
		clear_selection()


func _on_preview_changed(building: int) -> void:
	if hud.build_menu.layer == BuildMenu.ORBIT_LAYER:  # M6.1: a satellite preview
		orbit_view.ghost_satellite = building
		return
	planet_view.ghost_building = building
	_refresh_aim()  # M2.11


func _on_build_requested(building: int) -> void:
	if selected_orbit >= 0:  # M6.1
		_last_satellite = building
		sim.place_satellite(selected_orbit, building)
		clear_selection()
		return
	if selected_slot < 0:
		return
	_last_building = building
	# M2.11: an aim-mounted building is placed with the mount chosen in the menu (free).
	var aim: float = _build_aim if bool(planet_view.building_def(building).get("aim_mount", false)) else 0.0
	if selected_layer > 0:
		sim.place_building(selected_slot, building, aim, selected_layer)
	else:
		sim.place_building(selected_slot, building, aim)
	clear_selection()


## Touch pass: drag to build. While a tile from the build menu is dragged the
## ghost follows the finger onto the slot under it (any slot, red where it
## does not fit); on release over a free slot the building goes there and
## the grid reopens with no slot picked, ready for the next drag.
func _on_tile_dragged(building: int, screen_pos: Vector2, phase: int) -> void:
	if hud.build_menu.layer == BuildMenu.ORBIT_LAYER:  # M6.1: satellites drop onto orbit slots
		_on_satellite_dragged(building, screen_pos, phase)
		return
	var site: int = -1
	if bands.band == BandController.Band.SURFACE and not hud.is_point_over_ui(screen_pos):
		site = _site_for_tap(screen_pos)
	if phase < 2:
		planet_view.selected_slot = planet_view.site_slot(site) if site >= 0 else -1
		planet_view.selected_layer = planet_view.site_layer(site) if site >= 0 else 0
		planet_view.ghost_building = building if site >= 0 else -1
		planet_view.queue_redraw()
		return
	# Dropped: put the menu's own selection back, then build if it fits.
	planet_view.selected_slot = selected_slot
	planet_view.selected_layer = selected_layer
	planet_view.ghost_building = building if selected_slot >= 0 else -1
	if site < 0 or not planet_view.ghost_fits(planet_view.site_slot(site), planet_view.site_layer(site), building):
		return
	_last_building = building
	var aim: float = _build_aim if bool(planet_view.building_def(building).get("aim_mount", false)) else 0.0
	var layer: int = planet_view.site_layer(site)
	if layer > 0:
		sim.place_building(planet_view.site_slot(site), building, aim, layer)
	else:
		sim.place_building(planet_view.site_slot(site), building, aim)
	clear_selection()
	hud.build_menu.open_free(planet_view.building_defs, float(sim.get_stardust()), building)


## M2.1: from a ground building's menu to the build list of the slot above it.
func _on_build_above_requested() -> void:
	var slot: int = selected_slot
	if slot < 0 or not planet_view.can_build_above(slot):
		return
	_select_slot(slot, 1)


## M2.1 keyboard path (W/Up, S/Down): up from the selected ground building to the
## elevated slot above it (same as "Build above"), down from an elevated site to
## its foundation.
func _on_layer_step_requested(direction: int) -> void:
	if selected_slot < 0 or not hud.build_menu.is_open():
		return
	if direction > 0 and selected_layer == 0:
		if planet_view.site_owner(planet_view.site_of(selected_slot, 1)) >= 0:
			_select_slot(selected_slot, 1)  # the building that stands above
		else:
			_on_build_above_requested()
	elif direction < 0 and selected_layer > 0:
		_select_slot(selected_slot, 0)


func _on_sell_requested() -> void:
	if selected_orbit >= 0:  # M6.1
		sim.sell_satellite(selected_orbit)
		clear_selection()
		return
	if selected_slot < 0:
		return
	sim.sell_building(planet_view.site_of(selected_slot, selected_layer))
	clear_selection()


## M2.2: keeps the open building's upgrade paths current (tiers, affordability,
## Build view only). Rebuilt only when something it shows changed.
func _refresh_upgrades(force: bool = false) -> void:
	_refresh_active()
	if selected_slot < 0 or not hud.build_menu.is_open() or not sim.has_method(&"get_slot_upgrades"):
		_upgrade_key = ""
		planet_view.selected_stats = {}
		return
	# M2.1: the selected site (either ring); any slot of a footprint means its building.
	var site: int = planet_view.site_of(selected_slot, selected_layer)
	if planet_view.site_owner(site) < 0:
		planet_view.selected_stats = {}
		return
	var build_view: bool = bands.band == BandController.Band.SURFACE
	var key: String = "%d|%s|%d|%s" % [
		site, str(sim.get_slot_tiers(site)), floori(float(sim.get_stardust())), build_view]
	if key == _upgrade_key and not force:
		return
	_upgrade_key = key
	var info: Dictionary = sim.get_slot_upgrades(site)
	planet_view.selected_stats = info.get("stats", {})
	hud.build_menu.show_upgrades(info, build_view)


func _on_upgrade_requested(path: int) -> void:
	if selected_slot < 0 or bands.band != BandController.Band.SURFACE:
		return
	sim.upgrade_building(planet_view.site_of(selected_slot, selected_layer), path)


## M2.6: keeps the open building's active button (Overcharge) current.
func _refresh_active() -> void:
	if selected_slot < 0 or not hud.build_menu.is_open() or not sim.has_method(&"get_site_actives"):
		return
	var owner: int = planet_view.site_owner(planet_view.site_of(selected_slot, selected_layer))
	if owner < 0:
		return
	var actives: PackedFloat32Array = sim.get_site_actives()
	if 2 * owner + 1 < actives.size():
		hud.build_menu.set_active_state(actives[2 * owner], actives[2 * owner + 1])


## M5.3: the quick-bar's number keys stay off while anything else owns the
## number keys or covers the game: the planet picker, the codex, the end
## screen, the build menu's upgrade rows (1/2), or any visible node in the
## "modal" group (the card offer, skill tree and loadout panels).
func _quick_keys_allowed() -> bool:
	if planet_picker != null and planet_picker.visible:
		return false
	if hud.codex.visible or hud.end_screen.visible:
		return false
	if hud.build_menu.is_open() and hud.build_menu.upgrades.is_visible_in_tree():
		return false
	return not UiKit.modal_open(get_tree())


## M2.6: tap the tower, then its active button (or F): Overcharge. Works in
## both views; the sim refuses it while it cools down.
func _on_activate_requested() -> void:
	if selected_slot < 0 or not sim.has_method(&"activate_building"):
		return
	sim.activate_building(planet_view.site_of(selected_slot, selected_layer))


# --- M2.11 bent aim (begin) ---

## Mount steps from the rules (rad); the Q33 default when the sim has none.
func _aim_offsets() -> PackedFloat32Array:
	if _aim_rules.is_empty() and sim.has_method(&"get_aim_rules"):
		_aim_rules = sim.get_aim_rules()
	var offsets: PackedFloat32Array = _aim_rules.get("offsets", PackedFloat32Array())
	if offsets.is_empty():
		for deg: float in [-60.0, -30.0, 0.0, 30.0, 60.0]:
			offsets.append(deg_to_rad(deg))
	return offsets


## Index of the step nearest `offset`.
static func nearest_step(offsets: PackedFloat32Array, offset: float) -> int:
	var best: int = 0
	for i: int in offsets.size():
		if absf(offsets[i] - offset) < absf(offsets[best] - offset):
			best = i
	return best


## Shows the menu's mount row for the selection: the ghost's mount on an
## empty slot (free), or the tower's aim with its re-aim price (between waves).
func _refresh_aim() -> void:
	_aim_offsets()  # fetches the rules once
	if selected_slot < 0 or not hud.build_menu.is_open():
		planet_view.ghost_aim = 0.0
		return
	var site: int = planet_view.site_of(selected_slot, selected_layer)
	var owner: int = planet_view.site_owner(site)
	if owner < 0:
		var def: Dictionary = planet_view.building_def(hud.build_menu.previewed)
		if bool(def.get("aim_mount", false)):
			planet_view.ghost_aim = _build_aim
			hud.build_menu.show_aim("Mount %+d°  (free now)" % roundi(rad_to_deg(_build_aim)), true)
		else:
			planet_view.ghost_aim = 0.0
			hud.build_menu.show_aim("", false)
		return
	var built: Dictionary = planet_view.building_def(planet_view.site_building(owner))
	if not bool(built.get("aim_mount", false)) or not sim.has_method(&"get_reaim_cost"):
		hud.build_menu.show_aim("", false)
		return
	var deg: int = roundi(rad_to_deg(planet_view.site_aim(owner)))
	var mid_wave: bool = _phase == PHASE_WAVE and bool(_aim_rules.get("between_waves_only", true))
	if mid_wave:
		hud.build_menu.show_aim("Aim %+d°  (re-aim between waves)" % deg, false)
	else:
		hud.build_menu.show_aim("Aim %+d°  re-aim %d" % [deg, ceili(float(sim.get_reaim_cost(owner)))], true)


## Touch (< >) and keyboard (, .) path: one mount step left or right.
func _on_aim_step_requested(direction: int) -> void:
	if selected_slot < 0:
		return
	var offsets: PackedFloat32Array = _aim_offsets()
	var site: int = planet_view.site_of(selected_slot, selected_layer)
	var owner: int = planet_view.site_owner(site)
	if owner < 0:
		var at: int = nearest_step(offsets, _build_aim)
		_build_aim = offsets[clampi(at + direction, 0, offsets.size() - 1)]
		_refresh_aim()
		return
	var now: int = nearest_step(offsets, planet_view.site_aim(owner))
	var next: int = clampi(now + direction, 0, offsets.size() - 1)
	if next != now and sim.has_method(&"set_aim"):
		sim.set_aim(owner, offsets[next])

# --- M2.11 bent aim (end) ---


## Touch pass: moves the selection to the neighbouring slot, +1 clockwise on
## screen (as the > rotate button turns the planet), -1 the other way, on the
## same ring when it can be used there, else on the ground. A wide building
## counts as one stop.
func step_selection(direction: int) -> void:
	if selected_orbit >= 0 and orbit_view.slot_count > 0 and direction != 0:  # M6.1: < > walk the orbit
		_select_orbit(posmod(selected_orbit + signi(direction), orbit_view.slot_count))
		return
	if selected_slot < 0 or planet_view.slot_count <= 0 or direction == 0:
		return
	var n: int = planet_view.slot_count
	var from: int = planet_view.site_owner(planet_view.site_of(selected_slot, selected_layer))
	var slot: int = selected_slot
	for _i: int in n:
		slot = posmod(slot + signi(direction), n)
		var owner: int = planet_view.site_owner(planet_view.site_of(slot, selected_layer))
		if from < 0 or owner != from:
			break
	var landed: int = planet_view.site_owner(planet_view.site_of(slot, selected_layer))
	if landed >= 0:  # any slot of a wide building selects it at its anchor
		slot = planet_view.site_slot(landed)
	var layer: int = selected_layer
	if layer > 0 and planet_view.site_owner(planet_view.site_of(slot, layer)) < 0 \
			and planet_view.site_owner(slot) < 0:
		layer = 0
	_select_slot(slot, layer)


## Touch pass: lights the slot under a still finger in the Build view, so the
## player sees what lifting will pick.
func _on_press_changed(screen_pos: Vector2, down: bool) -> void:
	var site: int = -1
	if down and bands.band == BandController.Band.SURFACE:
		site = _site_for_tap(screen_pos)
	if site != planet_view.pressed_site:
		planet_view.pressed_site = site
		planet_view.queue_redraw()


## Touch pass: the pause button. Pausing freezes the sim (time scale 0);
## the HUD and camera stay live, so the player can look and plan.
func toggle_pause() -> void:
	bands.user_paused = not bands.user_paused
	hud.set_paused(bands.user_paused)
	bands.update()


## Touch pass: the app left the screen (phone call, home button): pause.
func _notification(what: int) -> void:
	if what == NOTIFICATION_APPLICATION_PAUSED or what == NOTIFICATION_APPLICATION_FOCUS_OUT:
		if bands != null and not bands.user_paused and _phase == PHASE_WAVE:
			toggle_pause()


func _on_menu_closed() -> void:
	selected_slot = -1
	selected_layer = 0
	_clear_orbit_selection()
	planet_view.selected_slot = -1
	planet_view.selected_layer = 0
	planet_view.ghost_building = -1


func _parse_args() -> void:
	run_seed = _new_seed()
	var args: PackedStringArray = OS.get_cmdline_user_args()
	var i: int = 0
	while i < args.size():
		var arg: String = args[i]
		if arg == "--mock":
			force_mock = true
		elif arg == "--demo":
			_demo = true
		elif arg.begins_with("--demo-satellites"):  # M6.1: =select also opens an empty slot's list
			_demo_satellites = arg.get_slice("=", 1) if arg.contains("=") else "on"
		elif arg == "--demo-drills":  # M2.7
			_demo = true
			_demo_drills = true
		elif arg == "--demo-placement":
			_demo_placement = true
		elif arg == "--debug":
			_debug_arg = true
		elif arg.begins_with("--seed="):
			run_seed = arg.get_slice("=", 1).to_int()
		elif arg.begins_with("--stress="):  # M3.1: core_bench load
			_stress_arg = arg.get_slice("=", 1)
		elif arg.begins_with("--waves="):  # M2.10: wave set id
			_waves_arg = arg.get_slice("=", 1)
		elif arg.begins_with("--weapon="):  # M5.1: pick the weapon, skip the loadout
			weapon_id = arg.get_slice("=", 1)
		elif arg.begins_with("--ability="):  # M5.4: pick the planet ability, skip the loadout
			ability_id = arg.get_slice("=", 1)
		elif arg == "--loadout-ability":  # M5.4 screenshots: the loadout on its ability section
			_loadout_arg = true
			_loadout_ability_arg = true
		elif arg == "--ability-fire":  # M5.4 screenshots: fire the ability before the shot
			_ability_fire_arg = true
		elif arg == "--loadout":  # M5.1: show the loadout even without the picker
			_loadout_arg = true
		elif arg.begins_with("--pull="):  # M5.2 screenshots: show a pull of power P
			_pull_arg = clampf(arg.get_slice("=", 1).to_float(), 0.0, 1.0)
		elif arg == "--fire":  # M5.1 screenshots: one FIRE press a few frames before the shot
			_fire_arg = true
		elif arg == "--skills":  # M5.1: open the skill tree (screenshots)
			_skills_arg = true
		elif arg.begins_with("--skill-points="):  # M5.1 debug: grant skill points
			_skill_points_arg = int(arg.get_slice("=", 1))
		elif arg.begins_with("--planet="):  # M2.8: skip the picker
			_planet_arg = arg.get_slice("=", 1)
		elif arg.begins_with("--band="):
			_start_band = arg.get_slice("=", 1)
		elif arg.begins_with("--map-select="):
			_map_select_arg = arg.get_slice("=", 1).to_int()
		elif arg == "--map-scout":  # M4.3: scout the --map-select planet at start
			_map_scout = true
		elif arg.begins_with("--select="):
			_select_arg = arg.get_slice("=", 1).to_int()
		elif arg.begins_with("--play="):
			_play = arg.get_slice("=", 1)
		elif arg.begins_with("--ff-beam="):
			_ff_beam = arg.get_slice("=", 1)
		elif arg.begins_with("--ff-wave="):
			_ff_wave = arg.get_slice("=", 1).to_int()
		elif arg.begins_with("--ff-seconds="):
			_ff_seconds = arg.get_slice("=", 1).to_float()
		elif arg == "--ff-shadow":
			_ff_shadow = true
		elif arg == "--ff-end":
			_ff_end = true
		elif arg == "--ff-cards":  # M5.6
			_ff_cards = true
		elif arg == "--demo-cards" or arg == "--demo-cards=long":  # M5.6 (mock); M5.7 =long
			_demo_cards = true
			_demo_cards_long = arg == "--demo-cards=long"
		elif arg == "--ff-siege":  # M4.4
			_ff_siege = true
		elif arg == "--ff-endless":  # M4.4
			_ff_endless = true
		elif arg == "--ff-actives":  # M5.3
			_ff_actives = true
		elif arg == "--ff-marks":  # M5.8
			_ff_marks = true
		elif arg.begins_with("--ff-orbital="):  # M5.9: altitude, then a shot at the nearest enemy in the arc
			_ff_orbital = arg.get_slice("=", 1).to_float()
		elif arg.begins_with("--end="):
			_end_arg = arg.get_slice("=", 1)
		elif arg == "--touch":  # touch pass: the phone HUD (no keyboard hints) on desktop
			UiKit.force_touch = true
		elif arg == "--codex":  # M2.3: start with the codex open (screenshots)
			_codex_arg = true
		elif arg == "--screenshot" and i + 1 < args.size():
			i += 1
			_screenshot_path = args[i]
		i += 1


## M3.1: --stress=NAME or, on the web, ?stress=NAME. Needs the real SimServer;
## an unknown name (or the mock) falls back to a normal run.
func _resolve_stress() -> void:
	if _stress_arg == "" and OS.has_feature("web"):
		var query: Variant = JavaScriptBridge.eval("new URLSearchParams(location.search).get('stress') || ''")
		_stress_arg = str(query) if query != null else ""
	if _stress_arg == "":
		return
	if not sim.has_method(&"start_stress"):
		push_warning("--stress needs the GDExtension SimServer; playing a normal run")
		_stress_arg = ""
		return
	var names: PackedStringArray = sim.get_stress_scenarios()
	if not names.has(_stress_arg):
		push_warning("unknown stress scenario '%s' (have %s)" % [_stress_arg, ", ".join(names)])
		_stress_arg = ""
		return
	planet_picker_enabled = false
	if _start_band == "":
		_start_band = "orbit"


## M2.10: picks the wave set from --waves=ID or, on the web, ?waves=ID. A chosen
## set plays on its own planet, so the planet picker is skipped.
func _resolve_wave_set() -> void:
	var wanted: String = _waves_arg
	if wanted == "" and OS.has_feature("web"):
		var query: Variant = JavaScriptBridge.eval("new URLSearchParams(location.search).get('waves') || ''")
		wanted = str(query) if query != null else ""
	if wanted == "" or not sim.has_method(&"get_wave_sets"):
		return
	var sets: PackedStringArray = sim.get_wave_sets()
	var index: int = sets.find(wanted)
	if index < 0:
		push_warning("unknown wave set '%s' (have %s)" % [wanted, ", ".join(sets)])
		return
	wave_set = index
	planet_picker_enabled = false


## Scripted mid-wave state for screenshots: panels in the beam, towers on both
## lanes, a wave in flight. Uses contract commands; extras only on the mock.
func _setup_demo() -> void:
	var mock: MockSimServer = sim as MockSimServer
	if mock != null:
		mock.debug_set_stardust(2000.0)
	var defs: Array[Dictionary] = sim.get_building_defs()
	var panel: int = -1
	var towers: Array[int] = []
	var drill: int = -1
	var cooler: int = -1
	for def: Dictionary in defs:
		var kind: String = str(def.get("kind", ""))
		if kind == "panel":
			panel = int(def.get("index", -1))
		elif kind == "tower":
			towers.append(int(def.get("index", -1)))
		elif kind == "drill":
			drill = int(def.get("index", -1))
		elif kind == "cooler":
			cooler = int(def.get("index", -1))
	var n: int = sim.get_slot_count()
	_place_demo_shield(defs, n)  # M2.10
	if panel >= 0:
		for slot: int in [n - 3, n - 2, n - 1, 0, 1]:
			sim.place_building(slot, panel, 0.0)
	if not towers.is_empty():
		@warning_ignore("integer_division")
		var lane_slots: Array[int] = [2, 3, 4, n / 2 - 2, n / 2 - 1, n / 2]
		for k: int in lane_slots.size():
			sim.place_building(lane_slots[k], towers[k % towers.size()], 0.0)
	if _demo_drills and drill >= 0:
		@warning_ignore("integer_division")
		var night: int = n / 2 + n / 9
		for k: int in 6:
			sim.place_building(night + k, drill, 0.0)
		if cooler >= 0:
			sim.place_building(night + 6, cooler, 0.0)
	sim.step_ticks(2)
	sim.start_wave()
	sim.step_ticks(30 * 19)
	if mock != null:
		var sun: Vector2 = Vector2.from_angle(float(sim.get_sun_bearing()))
		mock.debug_spawn("eclipser", sun * 260.0 + sun.orthogonal() * 22.0)
		_spawn_demo_meteors(mock)  # M2.10
		if _end_arg == "won":
			mock.debug_set_phase(PHASE_WON)
		elif _end_arg == "lost":
			mock.debug_set_planet_hp(0.0)
			mock.debug_set_phase(PHASE_LOST)
	bands.update()


## M2.10: a shield under the next wave's first volley (or a quarter turn round),
## so demo screenshots show a dome catching meteors; on the mock also two meteors,
## one over the shield and one that will hit the planet.
func _place_demo_shield(defs: Array[Dictionary], n: int) -> void:
	var shield: int = -1
	for def: Dictionary in defs:
		if str(def.get("kind", "")) == "shield":
			shield = int(def.get("index", -1))
	if shield < 0:
		return
	var bearing: float = PI * 0.5
	var forecast: Array[Dictionary] = sim.get_forecast(1)
	if not forecast.is_empty():
		for entry: Dictionary in forecast[0].get("entries", []):
			if bool(entry.get("volley", false)):
				bearing = Palette.angle_of(entry.get("lane_bearing", bearing))
				break
	var slot: int = posmod(roundi(bearing / TAU * float(n)), n)
	sim.place_building(slot, shield, 0.0)
	_demo_shield_bearing = bearing


## M2.10: on the mock, meteors in flight for the demo screenshot (after the demo
## has stepped the sim): one warned over the shield, one warned that will hit the
## planet, one still high up.
func _spawn_demo_meteors(mock: MockSimServer) -> void:
	if is_nan(_demo_shield_bearing):
		return
	var r: float = float(sim.get_planet_radius())
	mock.debug_spawn_falling("meteor", _demo_shield_bearing, r + 150.0)
	mock.debug_spawn_falling("meteor", _demo_shield_bearing + PI * 0.6, r + 120.0)
	mock.debug_spawn_falling("bomb", _demo_shield_bearing - PI * 0.4, r + 330.0)


## M2.1 screenshot layout, between waves: towers with towers above them, and on
## the mock a 3-slot building and an aura building with its links.
func _setup_placement_demo() -> void:
	var mock: MockSimServer = sim as MockSimServer
	if mock != null:
		mock.debug_set_stardust(3000.0)
	var panel: int = -1
	var towers: Array[int] = []
	for def: Dictionary in sim.get_building_defs():
		if str(def.get("kind", "")) == "panel":
			panel = int(def.get("index", -1))
		elif str(def.get("kind", "")) == "tower":
			towers.append(int(def.get("index", -1)))
	if towers.is_empty():
		return
	var n: int = sim.get_slot_count()
	for slot: int in [n - 2, n - 1, 0, 1]:
		if panel >= 0:
			sim.place_building(slot, panel, 0.0)
	for k: int in 5:
		sim.place_building(3 + k, towers[k % towers.size()], 0.0)
	for slot: int in [3, 4, 6]:
		sim.place_building(slot, towers[0], 0.0, 1)
	if mock != null:
		var amp: int = mock.debug_add_building("amplifier", {
			"cost": 80.0, "color": "building.amplifier",
			"auras": [{"stat": 0, "amount": 0.2, "radius": 2, "kinds": 1}]})
		var wide: int = mock.debug_add_building("depot", {
			"cost": 60.0, "footprint": 3, "layer": 0, "shape": 1, "color": "building.depot"})
		planet_view.building_defs = sim.get_building_defs()
		sim.place_building(8, amp, 0.0)
		sim.place_building(11, wide, 0.0)
		sim.place_building(12, towers[0], 0.0, 1)
		sim.place_building(16, towers[towers.size() - 1], 0.0)
	sim.step_ticks(2)
	bands.update()


## M2.1 screenshots on the real sim (with --play and --ff-*): after the bot's
## fast-forward, an elevated tower above each ground tower the stardust pays for.
func _build_above_bot_towers() -> void:
	var defs: Array[Dictionary] = sim.get_building_defs()
	var cheapest: int = -1
	for def: Dictionary in defs:
		if int(def.get("layer", 0)) != 0 and (cheapest < 0
				or float(def.get("cost", 0.0)) < float(defs[cheapest].get("cost", 0.0))):
			cheapest = int(def.get("index", -1))
	if cheapest < 0:
		return
	var slots: PackedInt32Array = sim.get_slot_buildings()
	var budget: float = float(sim.get_stardust())
	for slot: int in slots.size():
		var b: int = slots[slot]
		if b < 0 or str(defs[b].get("kind", "")) != "tower":
			continue
		if budget < float(defs[cheapest].get("cost", 0.0)):
			break
		budget -= float(defs[cheapest].get("cost", 0.0))
		sim.place_building(slot, cheapest, 0.0, 1)
	sim.step_ticks(2)
	sim.drain_events()
	bands.update()


## Plays the run with the playtest bot, as fast as the sim steps, up to the moment
## the --ff-* arguments ask for. Uses contract calls only.
func _fast_forward() -> void:
	if _ff_wave <= 0 and not _ff_shadow and not _ff_end and _ff_beam == "" and not _ff_siege and not _ff_endless \
			and not _ff_cards:
		return
	_autoplay.pick_cards = not _ff_cards
	for i: int in 40000:
		var phase: int = sim.get_phase()
		if _ff_cards and phase == PHASE_INTERMISSION and sim.has_method(&"get_level_state") \
				and not (sim.get_level_state().get("offer", []) as Array).is_empty() \
				and int(sim.get_wave_index()) >= _ff_wave - 1:
			break
		if _ff_cards and phase == PHASE_INTERMISSION and sim.has_method(&"get_level_state") \
				and int(sim.get_level_state().get("pending", 0)) > 0:
			sim.step_ticks(1)  # the offer opens on the next tick
			continue
		if phase == PHASE_WON and _ff_endless and not bool(sim.is_endless()):
			sim.continue_endless()  # M4.4
		elif phase >= PHASE_WON:
			break
		if _ff_endless and bool(sim.is_endless()) and phase == PHASE_WAVE \
				and float(sim.get_debug_stats().get("wave_time", 0.0)) >= maxf(_ff_seconds, 6.0):
			break
		if _ff_siege and bool(sim.get_siege_hint().get("locked", false)) and sim.get_siege_shells().size() >= 4:
			break
		if _ff_shadow and sim.get_shade_intervals().size() > 0:
			break
		if _ff_beam != "" and _beam_moment(_ff_beam == "dim"):
			break
		if _ff_wave > 0 and int(sim.get_wave_index()) == _ff_wave - 1 and not _ff_cards:
			if phase == PHASE_INTERMISSION and _ff_seconds < 0.0:
				break
			if phase == PHASE_WAVE and _ff_seconds >= 0.0 \
					and float(sim.get_debug_stats().get("wave_time", 0.0)) >= _ff_seconds:
				break
		_autoplay.act()
		sim.step_ticks(3)
	if _ff_siege:
		sim.rotate_input(0.0)  # M4.4: hold the aim for the screenshot
	if _ff_actives:  # M5.3: every other active fired 8 s ago, the last one just now
		planet_view.sync()
		var states: Array[Dictionary] = actives.states()
		for k: int in range(0, states.size(), 2):
			actives.activate(int(states[k]["site"]))
		sim.step_ticks(240)
		if states.size() > 1:
			actives.activate(int(states[states.size() - 1]["site"]))
		sim.step_ticks(2)
		for event: Dictionary in sim.drain_events():
			if str(event.get("type", "")) == "BuildingActivated":
				actives.on_activated(event)
	if _ff_orbital >= 0.0:  # M5.9: the barrel mid-slew toward a focus, a shot just fired
		sim.set_weapon_altitude(_ff_orbital)
		sim.step_ticks(1)
		for k: int in 300:  # turn the satellite toward the enemies (rotation aims it)
			orbital.cycle_focus()
			if orbital.focus_index >= 0:
				break
			sim.rotate_input(1.0)
			sim.step_ticks(1)
		sim.rotate_input(0.0)
		sim.step_ticks(10)
		orbital.focus_index = -1
		orbital.cycle_focus()
		if orbital.focus_index >= 0:
			sim.fire_weapon_at(orbital.focus_pos, 2.0)
			sim.step_ticks(4)
			for event: Dictionary in sim.drain_events():
				if str(event.get("type", "")) == "WeaponFired":
					weapon_view.add_tracer(event)
		orbital.cycle_focus()
		if orbital.focus_index >= 0:
			sim.fire_weapon_at(orbital.focus_pos, 2.0)
			sim.step_ticks(1)
	if _ff_marks:  # M5.8: missiles in flight, marks waiting, a focus
		for round: int in 2:
			for k: int in (1 if round == 0 else 2):
				marks.cycle_focus()
				if marks.focus_index >= 0:
					sim.mark_target(marks.focus_pos, 2.0)
			sim.step_ticks(1)
			if round == 0:
				sim.fire_weapon(0.0)
				sim.step_ticks(14)
		marks.cycle_focus()
		sim.step_ticks(1)
	sim.drain_events()
	bands.update()


## M2.6: a Sun Lens is firing at full power (`dim` false) or, with a shadow on
## the planet, at under half power.
func _beam_moment(dim: bool) -> bool:
	if not sim.has_method(&"get_beams"):
		return false
	var beams: PackedFloat32Array = sim.get_beams()
	for i: int in range(0, beams.size() - PlanetView.BEAM_FLOATS + 1, PlanetView.BEAM_FLOATS):
		var power: float = beams[i + 4]
		if dim and power < 0.5 and sim.get_shade_intervals().size() > 0 and sim.get_channel() < 0.5:
			return true
		if not dim and power > 0.9:
			return true
	return false


func _save_screenshot() -> void:
	await RenderingServer.frame_post_draw
	var image: Image = get_viewport().get_texture().get_image()
	var error: Error = image.save_png(_screenshot_path)
	if error != OK:
		push_error("screenshot failed: %s" % error_string(error))
	else:
		print("screenshot saved: ", _screenshot_path)
	get_tree().quit()
