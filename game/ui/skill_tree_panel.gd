class_name SkillTreePanel
extends PanelContainer
## M5.1 the picked weapon's skill tree: three branches side by side, four
## nodes each, unlocked in order for skill points. Every node shows its name,
## cost, state (UNLOCKED / next / locked) and its stat change as text, e.g.
## "Damage 8 > 10" (no hover-only info). Tap a node (or press 1 / 2 / 3 for
## the next node of that branch) to unlock it; K, Escape or CLOSE closes.
## Touch pass: the wave pauses while it is open (Game sets BandController.auto_paused).

signal unlock_requested(branch: int, node: int)

const NODE_SIZE: Vector2 = Vector2(250.0, 104.0)
const UNLOCKED: Color = Color(0.18, 0.34, 0.24)
const NEXT: Color = Color(0.22, 0.26, 0.44)
const LOCKED: Color = Color(0.10, 0.11, 0.16)

var sim: Node
var _title: Label
var _columns: HBoxContainer
var _buttons: Array[Button] = []  # branch * 4 + node
var _key: String = ""


func _init() -> void:
	name = "SkillTreePanel"
	add_to_group(&"modal")  # M5.1: owns number keys while open; the quick-bar's 1-9 stay off (game._quick_keys_allowed)
	add_theme_stylebox_override(&"panel", UiKit.panel_style(Color(0.04, 0.05, 0.10, 0.95)))
	visible = false
	var box: VBoxContainer = VBoxContainer.new()
	box.add_theme_constant_override(&"separation", 10)
	add_child(box)
	var head: HBoxContainer = HBoxContainer.new()
	box.add_child(head)
	_title = UiKit.label("", 28)
	_title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	head.add_child(_title)
	var close_button: Button = UiKit.button("CLOSE", Vector2(120.0, 56.0), Color(0.24, 0.20, 0.26))
	close_button.name = "Close"
	close_button.pressed.connect(close)
	head.add_child(close_button)
	_columns = HBoxContainer.new()
	_columns.add_theme_constant_override(&"separation", 14)
	box.add_child(_columns)
	var hint: Label = UiKit.label("Tap a node" + UiKit.key_hint(" or press 1 / 2 / 3") + " to unlock the next node of a branch",
		18, Palette.TEXT_DIM)
	box.add_child(hint)


func toggle() -> void:
	if visible:
		close()
	else:
		open()


func open() -> void:
	if sim == null or not sim.has_method(&"get_weapon_tree") or sim.get_weapon_tree().is_empty():
		return
	_key = ""
	refresh()
	visible = true


func close() -> void:
	visible = false


func node_button(branch: int, node: int) -> Button:
	return _buttons[branch * 4 + node] if branch * 4 + node < _buttons.size() else null


## Rebuilds the nodes when the tree or the points changed.
func refresh() -> void:
	if sim == null or not sim.has_method(&"get_weapon_tree"):
		return
	var weapon: Dictionary = sim.get_weapon()
	var tree: Array[Dictionary] = sim.get_weapon_tree()
	var key: String = "%s|%s|%d" % [str(weapon.get("id", "")), str(weapon.get("nodes", [])),
		int(weapon.get("skill_points", 0))]
	if key == _key:
		return
	_key = key
	_title.text = "%s skills  -  %d point%s" % [str(weapon.get("name", "")), int(weapon.get("skill_points", 0)),
		"" if int(weapon.get("skill_points", 0)) == 1 else "s"]
	for child: Node in _columns.get_children():
		child.queue_free()
	_buttons = []
	var column: VBoxContainer = null
	for entry: Dictionary in tree:
		if int(entry.get("node", 0)) == 0:
			column = VBoxContainer.new()
			column.add_theme_constant_override(&"separation", 8)
			_columns.add_child(column)
			column.add_child(UiKit.label("%d  %s" % [int(entry.get("branch", 0)) + 1, str(entry.get("branch_name", ""))],
				24, Palette.TEXT))
		var b: Button = _node_button(entry)
		column.add_child(b)
		_buttons.append(b)


func _process(_delta: float) -> void:
	if visible:
		refresh()


func _node_button(entry: Dictionary) -> Button:
	var unlocked: bool = bool(entry.get("unlocked", false))
	var next: bool = bool(entry.get("next", false))
	var bg: Color = UNLOCKED if unlocked else (NEXT if next else LOCKED)
	var b: Button = UiKit.button("", NODE_SIZE, bg)
	b.name = "Node_%d_%d" % [int(entry.get("branch", 0)), int(entry.get("node", 0))]
	b.disabled = not bool(entry.get("can_unlock", false))
	var box: VBoxContainer = VBoxContainer.new()
	box.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	box.offset_left = 10.0
	box.offset_right = -10.0
	box.offset_top = 6.0
	box.offset_bottom = -6.0
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	b.add_child(box)
	var state: String = "UNLOCKED" if unlocked else ("%d pt" % int(entry.get("cost", 1)) if next else
		"locked, %d pt" % int(entry.get("cost", 1)))
	box.add_child(UiKit.label("%s   %s" % [str(entry.get("name", "")), state], 19,
		Palette.GOOD if unlocked else Palette.TEXT))
	var changes: Array = entry.get("changes", [])
	for change: Dictionary in changes:
		box.add_child(UiKit.label(WeaponHud.change_text(change), 20, Palette.LIT if not unlocked else Palette.TEXT_DIM))
	b.pressed.connect(func() -> void:
		unlock_requested.emit(int(entry.get("branch", 0)), int(entry.get("node", 0))))
	return b


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo or not visible:
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	var branch: int = -1
	match code:
		KEY_1, KEY_KP_1:
			branch = 0
		KEY_2, KEY_KP_2:
			branch = 1
		KEY_3, KEY_KP_3:
			branch = 2
		KEY_ESCAPE:
			close()
			get_viewport().set_input_as_handled()
			return
		_:
			return
	var nodes: PackedInt32Array = sim.get_weapon().get("nodes", PackedInt32Array())
	if branch < nodes.size():
		unlock_requested.emit(branch, nodes[branch])
	get_viewport().set_input_as_handled()
