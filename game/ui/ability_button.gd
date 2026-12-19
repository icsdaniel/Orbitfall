class_name AbilityButton
extends Button
## M5.4 the run's planet ability on the HUD: one big round button drawn in
## code like the quick-bar entries (M5.3): a disc with the ability's glyph,
## its cooldown ring (gold while the lit panels speed the recharge, blue-grey
## in the dark, green when ready), seconds left (cooldown, or effect time in
## the ability's colour while it runs), the recharge speed ("x1.6") with a sun
## dot while lit, its name under it and the key in the corner. Fires only from
## the player (Q2): a tap / click, or R. Bottom right, above START WAVE (right
## thumb; the weapon sits on the left thumb). Hidden until an ability is picked.
## M5.5: a targeted ability (Meteor Call) needs a point: a tap / click on the
## button arms it ("TAP TARGET") and the next tap on the world fires there
## (the game calls activate_at); R fires at the mouse cursor (aim_requested).

signal activate_requested
signal aim_requested  ## M5.5: R on a targeted ability: fire at the cursor

const SIZE: float = 104.0
const KEY_TEXT: String = "R"

var sim: Node
var ability_name: String = ""
var color: Color = Color.WHITE
var cooldown: float = 0.0  ## seconds left at 1x
var full: float = 1.0  ## the ability's cooldown
var running: float = 0.0  ## seconds of effect left
var rate: float = 1.0  ## cooldown speed now (1 .. light_mult)
var in_wave: bool = false
var targeted: bool = false  ## M5.5: fires at a point (activate_at)
var armed: bool = false  ## M5.5: waiting for the target tap


func _init() -> void:
	name = "AbilityButton"
	flat = true
	focus_mode = Control.FOCUS_NONE
	visible = false
	custom_minimum_size = Vector2(SIZE, SIZE + 24.0)
	for state: StringName in [&"normal", &"hover", &"pressed", &"disabled", &"focus"]:
		add_theme_stylebox_override(state, StyleBoxEmpty.new())
	pressed.connect(_on_pressed)


## Pulls SimServer.get_ability() into the widget.
func refresh() -> void:
	if sim == null or not sim.has_method(&"get_ability"):
		visible = false
		return
	var info: Dictionary = sim.get_ability()
	visible = int(info.get("index", -1)) >= 0
	if not visible:
		return
	ability_name = str(info.get("name", ""))
	color = Palette.NAMED.get(str(info.get("color", "")), Palette.TEXT)
	cooldown = maxf(float(info.get("cooldown", 0.0)), 0.0)
	full = maxf(float(info.get("cooldown_max", 1.0)), 0.001)
	running = maxf(float(info.get("active", 0.0)), 0.0)
	rate = float(info.get("rate", 1.0))
	in_wave = int(sim.get_phase()) == 1
	targeted = bool(info.get("targeted", false))
	if not targeted or not in_wave or not is_ready():
		armed = false
	tooltip_text = ability_name
	queue_redraw()


func is_ready() -> bool:
	return cooldown <= 0.0


## True while lit panels speed the recharge.
func is_lit() -> bool:
	return rate > 1.001


## Charged share of the cooldown, 0 just fired .. 1 ready.
func charge() -> float:
	return 1.0 - clampf(cooldown / full, 0.0, 1.0)


## Sends ActivateAbility (refusals come back as toasts).
func activate() -> void:
	if sim != null and sim.has_method(&"activate_ability"):
		sim.activate_ability()


## M5.5: fires a targeted ability at world point `point`.
func activate_at(point: Vector2) -> void:
	armed = false
	queue_redraw()
	if sim != null and sim.has_method(&"activate_ability_at"):
		sim.activate_ability_at(point.x, point.y)


## Tap / click: fires, or for a targeted ability arms (a second tap disarms).
## A targeted ability that is not ready fires anyway so the refusal toasts.
func _on_pressed() -> void:
	if targeted and is_ready() and in_wave:
		armed = not armed
		queue_redraw()
	else:
		activate_requested.emit()


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo or not visible:
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	if code == KEY_R:
		if targeted and is_ready() and in_wave:
			aim_requested.emit()
		else:
			activate_requested.emit()
		get_viewport().set_input_as_handled()


func _draw() -> void:
	var c: Vector2 = Vector2(size.x * 0.5, SIZE * 0.5)
	var r: float = SIZE * 0.5 - 3.0
	var ready: bool = is_ready()
	var light: Color = Palette.LIT if is_lit() else Palette.UNLIT
	draw_circle(c, r, Color(Palette.PANEL_BG, 0.92))
	if running > 0.0:
		draw_circle(c, r * 0.86, Color(color, 0.35))
	draw_arc(c, r - 3.0, 0.0, TAU, 64, Color(light, 0.22), 7.0, true)
	if ready:
		draw_arc(c, r - 3.0, 0.0, TAU, 64, Palette.GOOD if in_wave else Color(Palette.GOOD, 0.5), 7.0, true)
	elif charge() > 0.0:
		draw_arc(c, r - 3.0, -PI * 0.5, -PI * 0.5 + TAU * charge(), 64, light, 7.0, true)
	# Glyph: the planet with a wave going out from it.
	var glyph: Color = color if ready else color.darkened(0.6)
	draw_circle(c, r * 0.22, glyph)
	draw_arc(c, r * 0.42, 0.0, TAU, 40, glyph, 3.0, true)
	draw_arc(c, r * 0.6, -PI * 0.8, -PI * 0.2, 20, glyph, 3.0, true)
	draw_arc(c, r * 0.6, PI * 0.2, PI * 0.8, 20, glyph, 3.0, true)
	var font: Font = get_theme_default_font()
	if running > 0.0:
		draw_string(font, c + Vector2(-r, 9.0), str(ceili(running)), HORIZONTAL_ALIGNMENT_CENTER, 2.0 * r, 28,
			color.lightened(0.5))
	elif not ready:
		draw_string(font, c + Vector2(-r, 9.0), str(ceili(cooldown)), HORIZONTAL_ALIGNMENT_CENTER, 2.0 * r, 28,
			Palette.TEXT)
	# Light badge (top right): a sun dot, with the recharge speed while lit.
	draw_circle(c + Vector2(r * 0.74, -r * 0.74), 8.0, light)
	if is_lit() and not ready:
		draw_string(font, c + Vector2(-r - 2.0, -r + 12.0), QuickBarEntry.mult_text(rate),
			HORIZONTAL_ALIGNMENT_LEFT, 44.0, 16, Palette.LIT)
	draw_string(font, c + Vector2(-r, r - 2.0), UiKit.key_hint(KEY_TEXT), HORIZONTAL_ALIGNMENT_LEFT, 20.0, 16, Palette.TEXT_DIM)
	var label: String = "TAP TARGET" if armed else ability_name
	draw_string(font, Vector2(0.0, SIZE + 18.0), label, HORIZONTAL_ALIGNMENT_CENTER, size.x, 17,
		Palette.TEXT if armed else color)
	if armed:  # M5.5: a crosshair over the glyph
		draw_arc(c, r * 0.86, 0.0, TAU, 48, Palette.TEXT, 3.0, true)
		for k: int in 4:
			var dir: Vector2 = Vector2.from_angle(k * PI * 0.5)
			draw_line(c + dir * r * 0.7, c + dir * r * 1.0, Palette.TEXT, 3.0, true)


## Loadout option cards for SimServer.get_ability_defs().
static func options(defs: Array[Dictionary], light_mult: float = 2.0) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for def: Dictionary in defs:
		var lines: PackedStringArray = []
		lines.append(LoadoutPanel.pitch(str(def.get("description", ""))))
		var duration: float = float(def.get("duration", 0.0))
		for effect: Dictionary in def.get("effects", []):
			lines.append(effect_text(effect, duration))
		lines.append("Cooldown %ss" % WeaponHud.num(float(def.get("cooldown", 0.0))))
		if bool(def.get("light_charged", true)):
			lines.append("Up to %sx faster with lit panels" % WeaponHud.num(light_mult))
		out.append({"id": str(def.get("id", "")), "name": str(def.get("name", "")), "lines": lines,
			"color": Palette.NAMED.get(str(def.get("color", "")), Palette.TEXT)})
	return out


## "Ring: 3 energy out to 220", "Slows 60% for 6 s, falling too", ... for one
## effect {kind, reach, damage, damage_type, amount, falling}.
static func effect_text(effect: Dictionary, duration: float) -> String:
	var reach: float = float(effect.get("reach", 0.0))
	var where: String = "within %s" % WeaponHud.num(reach) if reach > 0.0 else "everywhere"
	match str(effect.get("kind", "")):
		"ring":
			return "Ring: %s %s damage out to %s" % [WeaponHud.num(float(effect.get("damage", 0.0))),
				str(effect.get("damage_type", "")), WeaponHud.num(reach)]
		"slow":
			return "Slows %d%% for %ss, %s%s" % [roundi(float(effect.get("amount", 0.0)) * 100.0),
				WeaponHud.num(duration), where, ", falling objects too" if bool(effect.get("falling", false)) else ""]
		"push":
			return "Pushes enemies %s out, %s" % [WeaponHud.num(float(effect.get("amount", 0.0))), where]
		"stripShields":
			return "Strips shields %s" % where
		"spin":  # M5.5
			return "Spins %sx as fast (%sx acceleration) for %ss" % [WeaponHud.num(float(effect.get("amount", 1.0))),
				WeaponHud.num(float(effect.get("accel", 1.0))), WeaponHud.num(duration)]
		"meteor":
			return "%d meteors: %s %s damage each in %s, where you aim" % [int(effect.get("count", 0)),
				WeaponHud.num(float(effect.get("damage", 0.0))), str(effect.get("damage_type", "")),
				WeaponHud.num(float(effect.get("radius", 0.0)))]
		"lightArc":
			return "Lit arc %s deg wider on each side for %ss" % [
				WeaponHud.num(snappedf(rad_to_deg(float(effect.get("amount", 0.0))), 1.0)), WeaponHud.num(duration)]
	return str(effect.get("kind", ""))


## Toast for a refused ability command, "" for other commands (names from the
## binding's CommandRejected events).
static func reject_text(command: String, reason: String) -> String:
	if command != "ActivateAbility" and command != "SelectAbility":
		return ""
	match reason:
		"NoAbility":
			return "No planet ability picked"
		"ActiveNotReady":
			return "Ability recharging"
		"WrongPhase":
			return "Abilities fire during a wave" if command == "ActivateAbility" else "The ability is set for this run"
		"NoTarget":  # M5.5
			return "Tap a target for the ability"
	return "Can't use the ability now"
