class_name WeaponHud
extends PanelContainer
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

signal fire_requested  # a mount weapon, or X with no cursor
signal skills_requested

var sim: Node
## True while a free-aim weapon waits for the tap that names its target.
var armed: bool = false
## M5.2: X held on a pull-powered weapon: the power drawn so far.
var key_charging: bool = false
var key_power: float = 0.0
var charge_seconds: float = 0.8

var _name: Label
var _pips: Label
var _bar: ProgressBar
var _lit: Label
var _hint: Label
var fire_button: Button
var skills_button: Button
## M5.6: gold "+N" badge on SKILLS while a skill point is unspent.
var skills_badge: Label
var _info: Dictionary = {}


func _init() -> void:
	name = "WeaponHud"
	add_theme_stylebox_override(&"panel", UiKit.panel_style())
	visible = false
	var box: VBoxContainer = VBoxContainer.new()
	box.add_theme_constant_override(&"separation", 4)
	add_child(box)
	var head: HBoxContainer = HBoxContainer.new()
	head.add_theme_constant_override(&"separation", 10)
	box.add_child(head)
	_name = UiKit.label("", 22)
	head.add_child(_name)
	_pips = UiKit.label("", 22, Palette.LIT)
	head.add_child(_pips)
	_lit = UiKit.label("", 18, Palette.LIT)
	head.add_child(_lit)
	_bar = ProgressBar.new()
	_bar.show_percentage = false
	_bar.custom_minimum_size = Vector2(220.0, 10.0)
	_bar.max_value = 1.0
	_bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(_bar)
	_hint = UiKit.label("", 16, Palette.TEXT_DIM)  # M5.2: how to pull
	_hint.visible = false
	box.add_child(_hint)
	var row: HBoxContainer = HBoxContainer.new()
	row.add_theme_constant_override(&"separation", 10)
	box.add_child(row)
	fire_button = UiKit.button("FIRE  X", Vector2(130.0, 64.0), Color(0.50, 0.22, 0.16))
	fire_button.name = "Fire"
	fire_button.pressed.connect(_on_fire_pressed)
	row.add_child(fire_button)
	skills_button = UiKit.button("SKILLS  K", Vector2(150.0, 64.0), Color(0.20, 0.24, 0.42))
	skills_button.name = "Skills"
	skills_button.add_theme_font_size_override(&"font_size", 20)
	skills_button.pressed.connect(func() -> void: skills_requested.emit())
	row.add_child(skills_button)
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
	_name.text = str(_info.get("name", ""))
	_name.add_theme_color_override(&"font_color", Palette.NAMED.get(str(_info.get("color", "")), Palette.TEXT))
	_pips.text = "●".repeat(charges) + "○".repeat(maxi(most - charges, 0))
	_bar.value = float(_info.get("recharge_frac", 1.0)) if charges < most else 1.0
	_lit.text = ("%sx LIT" % num(float(_info.get("light_mult", 2.0)))) if bool(_info.get("lit", false)) else "dark"
	_lit.add_theme_color_override(&"font_color", Palette.LIT if bool(_info.get("lit", false)) else Palette.TEXT_DIM)
	fire_button.disabled = charges <= 0 or int(sim.get_phase()) != 1
	if is_marking():  # M5.8: LAUNCH the waiting marks now
		var waiting: int = int(_info.get("marks", 0))
		fire_button.disabled = waiting <= 0 or int(sim.get_phase()) != 1
		fire_button.text = ("LAUNCH %d · %ss" % [waiting, num(snappedf(float(_info.get("salvo_in", 0.0)), 0.1))]) \
				if waiting > 0 else "TAP ENEMY"
		armed = false
	else:
		if fire_button.disabled:
			armed = false
		fire_button.text = "TAP TARGET" if armed else "FIRE  X"
	_hint.visible = has_power()
	_hint.text = "Drag from the core, or hold X"
	if fire_button.disabled:
		key_charging = false
		key_power = 0.0
	var points: int = int(_info.get("skill_points", 0))
	skills_button.text = "SKILLS (%d)" % points if points > 0 else "SKILLS  K"
	# M5.6: level-ups earn the points; the badge says one waits to be spent.
	skills_badge.visible = points > 0
	skills_badge.text = "+%d" % points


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
	"salvo": "Missiles per mark", "delay": "Salvo delay"}  # M5.8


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
	if command == "UnlockWeaponNode":
		match reason:
			"Unaffordable":
				return "Not enough skill points"
			"NoWeapon":
				return "No weapon picked"
		return "Unlock the node before it first"
	return ""
