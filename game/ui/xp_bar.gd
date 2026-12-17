class_name XpBar
extends HBoxContainer
## M5.6 HUD XP bar under the HP bar: "Lv N", the XP toward the next level, and a
## LEVEL UP button while a card offer waits behind a hidden card panel (tap /
## click, or L, reopens it). Fed get_level_state() by the HUD.

signal reopen_requested

var level_label: Label
var bar: ProgressBar
var level_up: Button


func _init() -> void:
	name = "XpBar"
	add_theme_constant_override(&"separation", 8)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	level_label = UiKit.label("Lv 1", 20, Palette.SUN_WARM)
	level_label.custom_minimum_size = Vector2(62.0, 0.0)
	add_child(level_label)
	bar = ProgressBar.new()
	bar.name = "Xp"
	bar.custom_minimum_size = Vector2(160.0, 14.0)
	bar.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	bar.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	bar.show_percentage = false
	bar.max_value = 1.0
	bar.step = 0.0
	bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var fill: StyleBoxFlat = StyleBoxFlat.new()
	fill.bg_color = Palette.SUN_WARM
	fill.set_corner_radius_all(4)
	var back: StyleBoxFlat = StyleBoxFlat.new()
	back.bg_color = Color(1.0, 1.0, 1.0, 0.10)
	back.set_corner_radius_all(4)
	bar.add_theme_stylebox_override(&"fill", fill)
	bar.add_theme_stylebox_override(&"background", back)
	add_child(bar)
	level_up = UiKit.button("LEVEL UP", Vector2(130.0, 56.0), Color(0.46, 0.34, 0.10))
	level_up.name = "LevelUp"
	level_up.add_theme_font_size_override(&"font_size", 18)
	level_up.visible = false
	level_up.pressed.connect(func() -> void: reopen_requested.emit())
	add_child(level_up)


## `offer_waiting`: an offer is open but the panel is hidden.
func show_state(state: Dictionary, offer_waiting: bool) -> void:
	var text: String = "Lv %d" % int(state.get("level", 1))
	if level_label.text != text:
		level_label.text = text
	bar.value = clampf(float(state.get("xp_frac", 0.0)), 0.0, 1.0)
	var picks: int = int(state.get("pending", 0)) + (1 if not (state.get("offer", []) as Array).is_empty() else 0)
	level_up.visible = offer_waiting
	var label: String = "LEVEL UP" if picks <= 1 else "LEVEL UP x%d" % picks
	if level_up.text != label:
		level_up.text = label


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo or not level_up.is_visible_in_tree():
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	if code == KEY_L:
		reopen_requested.emit()
		get_viewport().set_input_as_handled()
