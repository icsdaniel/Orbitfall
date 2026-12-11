class_name EndScreen
extends ColorRect
## Win / lose screen: seed, waves survived, Restart (BRIEF §8.3).
## M4.4: after a victory, "Continue (endless)" (button, or Enter / E) asks the
## sim to keep the run going in endless mode.

signal restart_requested
signal continue_requested

var _title: Label
var _detail: Label
var _restart: Button
var _continue: Button


func _init() -> void:
	color = Color(0.0, 0.0, 0.03, 0.72)
	visible = false
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var centre: CenterContainer = CenterContainer.new()
	centre.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(centre)
	var panel: PanelContainer = UiKit.panel()
	centre.add_child(panel)
	var box: VBoxContainer = VBoxContainer.new()
	box.add_theme_constant_override(&"separation", 14)
	box.alignment = BoxContainer.ALIGNMENT_CENTER
	panel.add_child(box)
	_title = UiKit.label("", 54)
	_title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(_title)
	_detail = UiKit.label("", 26, Palette.TEXT_DIM)
	_detail.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(_detail)
	_restart = UiKit.button("Restart", Vector2(320.0, 88.0), Color(0.14, 0.42, 0.24))
	_restart.name = "Restart"
	_restart.pressed.connect(func() -> void: restart_requested.emit())
	box.add_child(_restart)
	_continue = UiKit.button("Continue (endless)", Vector2(320.0, 88.0), Color(0.42, 0.30, 0.10))
	_continue.name = "Continue"
	_continue.pressed.connect(func() -> void: continue_requested.emit())
	_continue.visible = false
	box.add_child(_continue)


## `can_continue` (M4.4) shows the endless button; `detail` replaces the waves line.
func show_result(won: bool, run_seed: int, waves_survived: int, wave_count: int,
		can_continue: bool = false, detail: String = "") -> void:
	_title.text = "VICTORY" if won else "PLANET LOST"
	_title.add_theme_color_override(&"font_color", Palette.GOOD if won else Palette.THREAT)
	var line: String = detail if detail != "" else "Waves survived: %d / %d" % [waves_survived, wave_count]
	_detail.text = "%s\nSeed: %d" % [line, run_seed]
	_continue.visible = won and can_continue
	visible = true


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo or not visible or not _continue.visible:
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	if code == KEY_ENTER or code == KEY_KP_ENTER or code == KEY_E:
		get_viewport().set_input_as_handled()
		continue_requested.emit()


func title_text() -> String:
	return _title.text


func detail_text() -> String:
	return _detail.text


func restart_button() -> Button:
	return _restart


func continue_button() -> Button:
	return _continue
