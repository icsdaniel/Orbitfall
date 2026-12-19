class_name WeaponHud
extends Control
## Touch pass: the weapon lives under the right thumb. A round FIRE button sits
## in the bottom-right corner during a wave (START WAVE takes the spot between
## waves) with its recharge ring around it; the Orbital Gun's ALT column (big
## up / down steps) sits to its left, the status line (name, charges, light)
## above WATCH, and SKILLS under the top bar. The node itself is a zero-size
## anchor at the corner; only its buttons take touches (touch_controls()).
## M5.1 the run's weapon on the HUD: name, charge pips, the recharge bar (with
## "2x LIT" while the mount is in the light), FIRE and SKILLS (with the unspent
## skill points). A weapon fires only from the player (Q2): FIRE or X. A
## "mount" weapon fires along its mount at once (rotation aims it); a "free"
## weapon arms on FIRE and fires at the next tap on the screen (mouse: X fires
## at the cursor). K or SKILLS opens the skill tree. Hidden until a weapon is picked.
## M5.8: a marking weapon (Target Missiles) shows its marks left as pips and
## FIRE becomes LAUNCH (with the marks waiting and the seconds to the salvo);
## marks themselves come from taps on enemies (MarkController).
## M5.2 pull-powered weapons (the Slingshot): hold X to draw (power rises to
## full in `charge_seconds`), release to fire; FIRE fires a full pull; touch
## and mouse pull from the planet's core (InputRouter).
## M5.9 orbit weapons (the Orbital Gun): an ALT slider (touch / mouse drag,
## wheel over it; Page Up / Down and H / G in OrbitalController) sets the
## satellite's altitude, with the sweep, reach and damage it gives; FIRE / X
## fires at the Tab focus or the cursor inside the arc, else along the barrel;
## taps in the sky fire too (OrbitalController).

signal fire_requested  # a mount weapon, or X with no cursor
signal skills_requested

const FIRE_SIZE: float = 112.0
const RING_WIDTH: float = 7.0
## Gap between FIRE and the column left of it (ALT, or the status line).
const GAP: float = 24.0
const ALT_WIDTH: float = 64.0
## The status line and the ALT column end this far above the corner, so START
## WAVE (between waves) and WATCH stay clear.
const ABOVE_START: float = 112.0
## ALT up / down: a tap moves this share of the altitude range.
const ALT_TAP_FRAC: float = 0.125

var sim: Node
## True while a free-aim weapon waits for the tap that names its target.
var armed: bool = false
## M5.2: X held on a pull-powered weapon: the power drawn so far.
var key_charging: bool = false
var key_power: float = 0.0
var charge_seconds: float = 0.8

var _name: Label
var _pips: Label
var _lit: Label
var _hint: Label
var _status: VBoxContainer
var fire_button: Button
var skills_button: Button
## M5.6: gold "+N" badge on SKILLS while a skill point is unspent.
var skills_badge: Label
var _info: Dictionary = {}
## The recharge ring around FIRE: 0..1 and whether the mount is lit.
var _recharge: float = 1.0
var _lit_now: bool = false
## M5.9: the orbit weapon's altitude column and its stats line. The slider is
## the altitude's value holder (hidden); the up / down buttons step it.
var altitude_row: VBoxContainer
var altitude_slider: HSlider
var altitude_up: Button
var altitude_down: Button
var _altitude_value: Label
var _orbit_stats: Label
var _syncing: bool = false  # refresh() moves the slider: no command


func _init() -> void:
	name = "WeaponHud"
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	visible = false
	fire_button = UiKit.button("FIRE" + UiKit.key_hint("\nX"), Vector2(FIRE_SIZE, FIRE_SIZE), Color(0.50, 0.22, 0.16))
	fire_button.name = "Fire"
	fire_button.add_theme_font_size_override(&"font_size", 22)
	for state: StringName in [&"normal", &"hover", &"pressed", &"disabled"]:
		var style: StyleBoxFlat = fire_button.get_theme_stylebox(state) as StyleBoxFlat
		if style != null:
			style.set_corner_radius_all(int(FIRE_SIZE * 0.5))
	fire_button.pressed.connect(_on_fire_pressed)
	add_child(fire_button)
	_place(fire_button, 0.0, 0.0)

	_status = VBoxContainer.new()
	_status.name = "Status"
	_status.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_status.alignment = BoxContainer.ALIGNMENT_END
	_status.add_theme_constant_override(&"separation", 2)
	add_child(_status)
	var head: HBoxContainer = HBoxContainer.new()
	head.alignment = BoxContainer.ALIGNMENT_END
	head.mouse_filter = Control.MOUSE_FILTER_IGNORE
	head.add_theme_constant_override(&"separation", 10)
	_status.add_child(head)
	_name = UiKit.label("", 22)
	head.add_child(_name)
	_pips = UiKit.label("", 22, Palette.LIT)
	head.add_child(_pips)
	_lit = UiKit.label("", 20, Palette.LIT)
	head.add_child(_lit)
	_orbit_stats = UiKit.label("", 20, Palette.TEXT_DIM)
	_orbit_stats.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	_orbit_stats.visible = false
	_status.add_child(_orbit_stats)
	_hint = UiKit.label("", 20, Palette.TEXT_DIM)  # M5.2: how to pull
	_hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	_hint.visible = false
	_status.add_child(_hint)

	altitude_row = VBoxContainer.new()  # M5.9
	altitude_row.name = "AltitudeRow"
	altitude_row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	altitude_row.add_theme_constant_override(&"separation", 4)
	altitude_row.visible = false
	add_child(altitude_row)
	var alt_label: Label = UiKit.label("ALT", 18, Palette.TEXT_DIM)
	alt_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	altitude_row.add_child(alt_label)
	altitude_up = UiKit.button("▲", Vector2(ALT_WIDTH, 56.0), Color(0.20, 0.26, 0.40))
	altitude_up.name = "AltitudeUp"
	altitude_up.pressed.connect(func() -> void: step_altitude(1))
	altitude_row.add_child(altitude_up)
	_altitude_value = UiKit.label("", 20)
	_altitude_value.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	altitude_row.add_child(_altitude_value)
	altitude_down = UiKit.button("▼", Vector2(ALT_WIDTH, 56.0), Color(0.20, 0.26, 0.40))
	altitude_down.name = "AltitudeDown"
	altitude_down.pressed.connect(func() -> void: step_altitude(-1))
	altitude_row.add_child(altitude_down)
	altitude_slider = HSlider.new()
	altitude_slider.name = "AltitudeSlider"
	altitude_slider.visible = false
	altitude_slider.step = 5.0
	altitude_slider.focus_mode = Control.FOCUS_NONE  # keys stay with the game
	altitude_slider.value_changed.connect(_on_altitude_changed)
	add_child(altitude_slider)
	_place(altitude_row, FIRE_SIZE + GAP, ABOVE_START)

	skills_button = UiKit.button("SKILLS" + UiKit.key_hint("  K"), Vector2(150.0, 56.0), Color(0.20, 0.24, 0.42))
	skills_button.name = "Skills"
	skills_button.top_level = true  # the HUD puts it under the top bar (place_skills)
	skills_button.add_theme_font_size_override(&"font_size", 20)
	skills_button.pressed.connect(func() -> void: skills_requested.emit())
	add_child(skills_button)
	skills_badge = UiKit.label("", 18, Color(0.08, 0.06, 0.02))
	skills_badge.name = "SkillsBadge"
	var badge_style: StyleBoxFlat = UiKit.panel_style(Palette.LIT)
	badge_style.set_corner_radius_all(12)
	badge_style.content_margin_left = 7.0
	badge_style.content_margin_right = 7.0
	badge_style.content_margin_top = 0.0
	badge_style.content_margin_bottom = 0.0
	skills_badge.add_theme_stylebox_override(&"normal", badge_style)
	skills_badge.mouse_filter = Control.MOUSE_FILTER_IGNORE
	skills_badge.visible = false
	skills_button.add_child(skills_badge)
	skills_badge.set_anchors_and_offsets_preset(Control.PRESET_TOP_RIGHT)
	skills_badge.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	skills_badge.position += Vector2(6.0, -8.0)


## Puts `control` with its bottom-right corner `right` / `bottom` pixels left of
## and above this node (the HUD pins it at the screen's bottom-right corner).
func _place(control: Control, right: float, bottom: float) -> void:
	control.set_anchors_preset(Control.PRESET_TOP_LEFT)
	control.offset_left = -right
	control.offset_right = -right
	control.offset_top = -bottom
	control.offset_bottom = -bottom
	control.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	control.grow_vertical = Control.GROW_DIRECTION_BEGIN


## The buttons that take touches (the HUD keeps world taps off them).
func touch_controls() -> Array[Control]:
	return [fire_button, skills_button, altitude_up, altitude_down]


## SKILLS sits under the top bar, whose height changes (drills add a row).
func place_skills(top_left: Vector2) -> void:
	skills_button.position = top_left


## Pulls SimServer.get_weapon() into the widget.
func refresh() -> void:
	if sim == null or not sim.has_method(&"get_weapon"):
		visible = false
		return
	_info = sim.get_weapon()
	var picked: bool = int(_info.get("index", -1)) >= 0
	visible = picked
	if not picked:
		armed = false
		return
	var charges: int = int(_info.get("charges", 0))
	var most: int = int(_info.get("charges_max", 1))
	var in_wave: bool = int(sim.get_phase()) == 1
	_name.text = str(_info.get("name", ""))
	_name.add_theme_color_override(&"font_color", Palette.NAMED.get(str(_info.get("color", "")), Palette.TEXT))
	_pips.text = "●".repeat(charges) + "○".repeat(maxi(most - charges, 0))
	_recharge = float(_info.get("recharge_frac", 1.0)) if charges < most else 1.0
	_lit_now = bool(_info.get("lit", false))
	_lit.text = ("%sx LIT" % num(float(_info.get("light_mult", 2.0)))) if _lit_now else "dark"
	_lit.add_theme_color_override(&"font_color", Palette.LIT if _lit_now else Palette.TEXT_DIM)
	# Between waves START WAVE takes the corner (weapons only fire in a wave).
	fire_button.visible = in_wave
	fire_button.disabled = charges <= 0 or not in_wave
	if is_marking():  # M5.8: LAUNCH the waiting marks now
		var waiting: int = int(_info.get("marks", 0))
		fire_button.disabled = waiting <= 0 or not in_wave
		fire_button.text = ("LAUNCH %d\n%ss" % [waiting, num(snappedf(float(_info.get("salvo_in", 0.0)), 0.1))]) \
				if waiting > 0 else "TAP\nENEMY"
		armed = false
	else:
		if fire_button.disabled:
			armed = false
		fire_button.text = "TAP\nTARGET" if armed else "FIRE" + UiKit.key_hint("\nX")
	_hint.visible = has_power()
	_hint.text = "Drag from the core" + UiKit.key_hint(", or hold X")
	_refresh_orbit()
	# The status line sits left of the ALT column, or of FIRE without one.
	_place(_status, FIRE_SIZE + GAP + (ALT_WIDTH + GAP if is_orbit() else 0.0), ABOVE_START)
	if fire_button.disabled:
		key_charging = false
		key_power = 0.0
	var points: int = int(_info.get("skill_points", 0))
	skills_button.text = "SKILLS (%d)" % points if points > 0 else "SKILLS" + UiKit.key_hint("  K")
	# M5.6: level-ups earn the points; the badge says one waits to be spent.
	skills_badge.visible = points > 0
	skills_badge.text = "+%d" % points
	queue_redraw()


## The recharge ring around FIRE: gold while the mount is lit, else blue-grey.
func _draw() -> void:
	if not fire_button.visible:
		return
	var c: Vector2 = Vector2(-FIRE_SIZE * 0.5, -FIRE_SIZE * 0.5)
	var r: float = FIRE_SIZE * 0.5 + RING_WIDTH
	draw_arc(c, r, 0.0, TAU, 64, Color(Palette.TEXT_DIM, 0.35), RING_WIDTH, true)
	if _recharge > 0.0:
		var tint: Color = Palette.LIT if _lit_now else Color(0.55, 0.65, 0.85)
		draw_arc(c, r, -PI * 0.5, -PI * 0.5 + TAU * clampf(_recharge, 0.0, 1.0), 64, tint, RING_WIDTH, true)


## M5.9: ALT up / down: steps the altitude by an eighth of its range.
func step_altitude(direction: int) -> void:
	var span: float = altitude_slider.max_value - altitude_slider.min_value
	altitude_slider.value = altitude_slider.value + float(direction) * maxf(span * ALT_TAP_FRAC, altitude_slider.step)


## M5.9: slider range and value, the altitude's stats, the barrel's wait.
func _refresh_orbit() -> void:
	var orbit: bool = is_orbit()
	altitude_row.visible = orbit
	_orbit_stats.visible = orbit
	if not orbit:
		return
	_syncing = true  # a new min / max clamps the value and would emit value_changed
	altitude_slider.min_value = float(_info.get("altitude_min", 0.0))
	altitude_slider.max_value = float(_info.get("altitude_max", 1.0))
	altitude_slider.set_value_no_signal(float(_info.get("altitude", 0.0)))
	_syncing = false
	_altitude_value.text = "%d" % roundi(float(_info.get("altitude", 0.0)))
	_orbit_stats.text = "Sweep %d°/s · Reach %d · Dmg %s" % [
		roundi(rad_to_deg(float(_info.get("sweep", 0.0)))), roundi(float(_info.get("reach", 0.0))),
		num(snappedf(float(_info.get("orbit_damage", 0.0)), 0.1))]


func _on_altitude_changed(value: float) -> void:
	if not _syncing and sim != null and sim.has_method(&"set_weapon_altitude"):
		sim.set_weapon_altitude(value)


## M5.9: the weapon is an orbit weapon (the Orbital Gun).
func is_orbit() -> bool:
	return bool(_info.get("orbit", false))


## M5.8: the weapon marks targets (taps mark, FIRE / X launches).
func is_marking() -> bool:
	return bool(_info.get("marking", false))


func is_free_aim() -> bool:
	return str(_info.get("aim", "mount")) == "free"


## M5.2: the weapon takes a pull power (the Slingshot).
func has_power() -> bool:
	return bool(_info.get("has_power", false))


## Fires at `bearing` (world rad); a mount weapon ignores it. `power` in
## [0, 1] is the pull (M5.2; weapons without a power block ignore it).
func fire_at(bearing: float, power: float = 1.0) -> void:
	armed = false
	if sim != null and sim.has_method(&"fire_weapon"):
		sim.fire_weapon(bearing, power)


func _process(delta: float) -> void:
	advance_charge(delta)


## M5.2: X held: the drawn power rises to 1 over charge_seconds. Public for tests.
func advance_charge(delta: float) -> void:
	if key_charging:
		key_power = minf(key_power + delta / maxf(charge_seconds, 0.01), 1.0)


func _on_fire_pressed() -> void:
	if is_marking():
		fire_at(0.0)  # LAUNCH
	elif is_orbit():  # M5.9: focus / cursor in the arc, else the barrel (game)
		fire_requested.emit()
	elif is_free_aim():
		armed = not armed
	else:
		fire_requested.emit()


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or key.echo or not visible:
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	if code == KEY_X and has_power():  # M5.2: hold to draw, release to fire
		if key.pressed:
			key_charging = true
			key_power = 0.0
		elif key_charging:
			key_charging = false
			fire_at(0.0, key_power)
			key_power = 0.0
		get_viewport().set_input_as_handled()
		return
	if not key.pressed:
		return
	if code == KEY_X:
		fire_requested.emit()
		get_viewport().set_input_as_handled()
	elif code == KEY_K:
		skills_requested.emit()
		get_viewport().set_input_as_handled()


## Short number: 8, 1.5, 0.25.
static func num(v: float) -> String:
	if is_equal_approx(v, roundf(v)):
		return "%d" % roundi(v)
	return (("%.1f" if absf(v) >= 10.0 else "%.2f") % v).rstrip("0").rstrip(".")


const STAT_NAMES: Dictionary[String, String] = {
	"damage": "Damage", "cooldown": "Reload", "charges": "Charges", "range": "Range", "splash": "Splash",
	"pierce": "Pierce", "shots": "Shots", "speed": "Speed",  # M5.2
	"salvo": "Missiles per mark", "delay": "Salvo delay",  # M5.8
	"altitude": "Max altitude", "arc": "Arc", "sweep": "Sweep"}  # M5.9


## "Damage +25%", "Charges +1", "Reload -10%" for one {stat, op, value} modifier.
static func mod_text(mod: Dictionary) -> String:
	var stat: String = STAT_NAMES.get(str(mod.get("stat", "")), str(mod.get("stat", "")))
	var value: float = float(mod.get("value", 0.0))
	if str(mod.get("op", "")) == "mul":
		var pct: int = roundi((value - 1.0) * 100.0)
		return "%s %s%d%%" % [stat, "+" if pct >= 0 else "", pct]
	return "%s %s%s" % [stat, "+" if value >= 0.0 else "", num(value)]


## "Damage 8 > 10" for one {stat, before, after} change.
static func change_text(change: Dictionary) -> String:
	var stat: String = STAT_NAMES.get(str(change.get("stat", "")), str(change.get("stat", "")))
	return "%s %s > %s" % [stat, num(float(change.get("before", 0.0))), num(float(change.get("after", 0.0)))]


## Toast for a refused weapon command, "" for other commands. Takes the names
## the binding puts on CommandRejected events ("command", "reason": the
## CommandType and RejectReason enumerators), so enum renumbering is harmless.
static func reject_text(command: String, reason: String) -> String:
	if command == "FireWeapon":
		match reason:
			"NoWeapon":
				return "No weapon picked"
			"ActiveNotReady":
				return "Weapon reloading"
			"WrongPhase":
				return "Weapons fire during a wave"
			"NotAllowed":  # M5.8: LAUNCH with no mark waiting
				return "Tap an enemy to mark it first"
		return "Can't fire now"
	if command == "MarkTarget":  # M5.8
		match reason:
			"OutOfRange":
				return "Out of missile range"
			"ActiveNotReady":
				return "No marks left: recharging"
			"WrongPhase":
				return "Mark targets during a wave"
			"NoWeapon":
				return "No weapon picked"
		return "Can't mark more targets"
	if command == "FireWeaponAt":  # M5.9
		match reason:
			"OutOfArc":
				return "Outside the gun's arc: turn the planet"
			"OutOfRange":
				return "Out of the gun's reach: raise its orbit"
			"ActiveNotReady":
				return "Weapon reloading"
			"WrongPhase":
				return "Weapons fire during a wave"
			"NoWeapon":
				return "No weapon picked"
		return "Can't fire now"
	if command == "UnlockWeaponNode":
		match reason:
			"Unaffordable":
				return "Not enough skill points"
			"NoWeapon":
				return "No weapon picked"
		return "Unlock the node before it first"
	return ""
