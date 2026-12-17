class_name QuickBarEntry
extends Button
## M5.3: one quick-bar entry (see QuickBar), drawn in code: a disc, the
## tower's shape, a cooldown ring, the light state and the number key.

var key_text: String = ""
var tower_name: String = ""
var shape: int = 0
var color: Color = Color.WHITE
var cooldown: float = 0.0  ## seconds left
var full: float = 1.0  ## the cooldown when it was fired
var running: float = 0.0  ## seconds of effect left
var lit: bool = false
var shaded: bool = false
var light_mult: float = 2.0  ## rules.lightChargeMult


func _init() -> void:
	flat = true
	focus_mode = Control.FOCUS_NONE
	for state: StringName in [&"normal", &"hover", &"pressed", &"disabled", &"focus"]:
		add_theme_stylebox_override(state, StyleBoxEmpty.new())


func set_state(state: Dictionary) -> void:
	tower_name = str(state.get("name", ""))
	shape = int(state.get("shape", 0))
	color = state.get("color", Color.WHITE) as Color
	cooldown = maxf(float(state.get("cooldown", 0.0)), 0.0)
	full = maxf(float(state.get("full", 1.0)), 0.001)
	running = maxf(float(state.get("running", 0.0)), 0.0)
	lit = bool(state.get("lit", false))
	shaded = bool(state.get("shaded", false))
	light_mult = float(state.get("light_mult", 2.0))
	tooltip_text = tower_name
	queue_redraw()


## "x2" for 2.0, "x1.5" for 1.5.
static func mult_text(mult: float) -> String:
	return "x%d" % roundi(mult) if is_equal_approx(mult, roundf(mult)) else "x%.1f" % mult


func is_ready() -> bool:
	return cooldown <= 0.0 and running <= 0.0


## Charged share of the cooldown, 0 just fired .. 1 ready.
func charge() -> float:
	return 1.0 - clampf(cooldown / full, 0.0, 1.0)


## True when the slot is in the beam and unshaded (recharging faster).
func in_light() -> bool:
	return lit and not shaded


func _draw() -> void:
	var c: Vector2 = size * 0.5
	var r: float = minf(size.x, size.y) * 0.5 - 3.0
	var ready: bool = is_ready()
	var light: Color = Palette.LIT if in_light() else (Palette.SHADED if shaded else Palette.UNLIT)
	draw_circle(c, r, Color(Palette.PANEL_BG, 0.92))
	if running > 0.0:  # the effect is on: a bright filled core
		draw_circle(c, r * 0.86, Color(color, 0.35))
	# Cooldown ring: the track, then the charged part in the slot's light colour.
	draw_arc(c, r - 2.0, 0.0, TAU, 48, Color(light, 0.22), 5.0, true)
	if ready:
		draw_arc(c, r - 2.0, 0.0, TAU, 48, Palette.GOOD, 5.0, true)
	elif charge() > 0.0:
		draw_arc(c, r - 2.0, -PI * 0.5, -PI * 0.5 + TAU * charge(), 48, light, 5.0, true)
	var icon: Color = color if ready else color.darkened(0.6)
	ShapeDraw.draw(self, shape, c, r * 0.42, 0.0, icon, 1.2)
	var font: Font = get_theme_default_font()
	if running > 0.0:  # effect seconds left, in the tower's colour
		draw_string(font, c + Vector2(-r, 8.0), str(ceili(running)), HORIZONTAL_ALIGNMENT_CENTER, 2.0 * r, 22,
			color.lightened(0.5))
	elif not ready:
		draw_string(font, c + Vector2(-r, 8.0), str(ceili(cooldown)), HORIZONTAL_ALIGNMENT_CENTER, 2.0 * r, 22,
			Palette.TEXT)
	# Light badge (top right): a sun dot while lit, with x2 when that speeds a recharge.
	var badge: Vector2 = c + Vector2(r * 0.72, -r * 0.72)
	draw_circle(badge, 7.0, light)
	if in_light() and not ready:
		draw_string(font, c + Vector2(-r - 2.0, -r + 10.0), mult_text(light_mult),
			HORIZONTAL_ALIGNMENT_LEFT, 30.0, 15, Palette.LIT)
	if key_text != "":
		draw_string(font, c + Vector2(-r, r - 2.0), key_text, HORIZONTAL_ALIGNMENT_LEFT, 20.0, 15, Palette.TEXT_DIM)
