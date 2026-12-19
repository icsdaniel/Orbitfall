class_name CardPanel
extends ColorRect
## M5.6 level-up card panel: pick 1 of 3. Big cards side by side (landscape),
## each with its key number, name, what it does (always visible, no hover) and
## the stacks held; evolutions wear a gold frame.
## Touch / click: tap a card to select it, tap it again or press TAKE.
## Keyboard: 1 / 2 / 3 (or Left / Right) select, Enter / Space takes it,
## Escape (or LATER) hides the panel until the HUD's LEVEL UP button reopens it.
## Built in code; the HUD feeds it SimServer.get_level_state() every frame.

signal card_chosen(choice: int)
signal dismissed

const CARD_SIZE: Vector2 = Vector2(300.0, 330.0)
const SELECTED_BORDER: Color = Color(1.0, 0.86, 0.45)
const EVOLUTION_BORDER: Color = Color(1.0, 0.70, 0.20)

var _offer: Array[Dictionary] = []
var _key: String = ""
var _cards: Array[Button] = []
var _selected: int = -1
var _row: HBoxContainer
var _title: Label
var _take: Button
var _later: Button


func _init() -> void:
	name = "CardPanel"
	add_to_group(&"modal")  # M5.6: owns number keys while open; the quick-bar's 1-9 stay off (game._quick_keys_allowed)
	color = Color(0.0, 0.0, 0.03, 0.72)
	visible = false
	mouse_filter = Control.MOUSE_FILTER_STOP
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var centre: CenterContainer = CenterContainer.new()
	centre.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	centre.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(centre)
	var box: VBoxContainer = VBoxContainer.new()
	box.alignment = BoxContainer.ALIGNMENT_CENTER
	box.add_theme_constant_override(&"separation", 16)
	centre.add_child(box)
	_title = UiKit.label("Level up! Pick a card", 38, Palette.SUN_WARM)
	_title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(_title)
	_row = HBoxContainer.new()
	_row.alignment = BoxContainer.ALIGNMENT_CENTER
	_row.add_theme_constant_override(&"separation", 22)
	box.add_child(_row)
	var hint: Label = UiKit.label("Tap a card twice" + UiKit.key_hint(", or press 1 / 2 / 3 then Enter"), 20, Palette.TEXT_DIM)
	hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(hint)
	var buttons: HBoxContainer = HBoxContainer.new()
	buttons.alignment = BoxContainer.ALIGNMENT_CENTER
	buttons.add_theme_constant_override(&"separation", 22)
	box.add_child(buttons)
	_later = UiKit.button("LATER", Vector2(200.0, 80.0), Color(0.20, 0.22, 0.32))
	_later.name = "Later"
	_later.pressed.connect(dismiss)
	buttons.add_child(_later)
	_take = UiKit.button("TAKE", Vector2(300.0, 80.0), Color(0.14, 0.46, 0.26))
	_take.name = "Take"
	_take.add_theme_font_size_override(&"font_size", 30)
	_take.pressed.connect(confirm)
	buttons.add_child(_take)


## Shows `offer` (get_level_state().offer) with `pending` more picks queued.
## Rebuilds the cards only when the offer changes, keeping the selection.
func set_offer(offer: Array, pending: int = 0) -> void:
	var key: String = ""
	for c: Variant in offer:
		var d: Dictionary = c
		key += "%d:%d," % [int(d.get("index", -1)), int(d.get("stacks", 0))]
	_set_title(pending)
	if key == _key:
		return
	_key = key
	_offer = []
	for c: Variant in offer:
		_offer.append(c as Dictionary)
	for card: Button in _cards:
		card.queue_free()
	_cards = []
	for i: int in _offer.size():
		var card: Button = _make_card(i, _offer[i])
		_row.add_child(card)
		_cards.append(card)
	_selected = -1
	select(0)


func offer_key() -> String:
	return _key


func card_count() -> int:
	return _cards.size()


func card(index: int) -> Button:
	return _cards[index]


func take_button() -> Button:
	return _take


func later_button() -> Button:
	return _later


func selected_index() -> int:
	return _selected


func select(index: int) -> void:
	if index < 0 or index >= _cards.size():
		return
	_selected = index
	for i: int in _cards.size():
		_style_card(_cards[i], i == _selected, bool(_offer[i].get("evolution", false)))


## Takes the selected card (a PickCard command, sent by whoever listens).
func confirm() -> void:
	if not visible or _selected < 0 or _selected >= _offer.size():
		return
	card_chosen.emit(int(_offer[_selected].get("choice", _selected)))


func dismiss() -> void:
	if visible:
		dismissed.emit()


func _input(event: InputEvent) -> void:
	if not visible:
		return
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo:
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	var handled: bool = true
	match code:
		KEY_1, KEY_KP_1:
			select(0)
		KEY_2, KEY_KP_2:
			select(1)
		KEY_3, KEY_KP_3:
			select(2)
		KEY_LEFT:
			select(maxi(_selected - 1, 0))
		KEY_RIGHT:
			select(mini(_selected + 1, _cards.size() - 1))
		KEY_ENTER, KEY_KP_ENTER, KEY_SPACE:
			confirm()
		KEY_ESCAPE:
			dismiss()
		_:
			handled = false
	if handled and is_inside_tree():
		get_viewport().set_input_as_handled()


func _on_card_pressed(index: int) -> void:
	if index == _selected:
		confirm()
	else:
		select(index)


func _set_title(pending: int) -> void:
	var text: String = "Level up! Pick a card" + ("   (+%d more)" % pending if pending > 0 else "")
	if _title.text != text:
		_title.text = text


## "2 / 5 -> 3 / 5", or "x2 -> x3" for a card without a cap.
static func stacks_text(c: Dictionary) -> String:
	var have: int = int(c.get("stacks", 0))
	var cap: int = int(c.get("max_stacks", 1))
	if cap <= 0:
		return "x%d -> x%d" % [have, have + 1]
	return "%d / %d -> %d / %d" % [have, cap, have + 1, cap]


func _make_card(index: int, c: Dictionary) -> Button:
	var b: Button = Button.new()
	b.name = "Card_%s" % str(c.get("id", index))
	b.custom_minimum_size = CARD_SIZE
	b.focus_mode = Control.FOCUS_NONE
	b.pressed.connect(_on_card_pressed.bind(index))
	var box: VBoxContainer = VBoxContainer.new()
	box.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	box.offset_left = 18.0
	box.offset_right = -18.0
	box.offset_top = 14.0
	box.offset_bottom = -14.0
	box.add_theme_constant_override(&"separation", 10)
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	b.add_child(box)
	var evolution: bool = bool(c.get("evolution", false))
	if evolution:  # touch pass: no "CARD n" line, the number is on the title (keyboard only)
		var tag: Label = UiKit.label("EVOLUTION", 20, EVOLUTION_BORDER)
		tag.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		box.add_child(tag)
	var head: Label = UiKit.label(UiKit.key_hint("%d  " % (index + 1)) + str(c.get("name", c.get("id", "?"))), 30)
	head.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	head.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	box.add_child(head)
	var text: Label = UiKit.label(str(c.get("text", "")), 22)
	text.name = "Text"
	text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	text.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	text.size_flags_vertical = Control.SIZE_EXPAND_FILL
	box.add_child(text)
	var needs: PackedStringArray = PackedStringArray()
	for n: Variant in c.get("requires", []):
		needs.append(str(n))
	if evolution and not needs.is_empty():
		var why: Label = UiKit.label("Unlocked by " + ", ".join(needs), 20, Palette.TEXT_DIM)
		why.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		why.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		box.add_child(why)
	var stacks: Label = UiKit.label(stacks_text(c), 20, Palette.TEXT_DIM)
	stacks.name = "Stacks"
	stacks.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(stacks)
	return b


func _style_card(b: Button, selected: bool, evolution: bool) -> void:
	for state: StringName in [&"normal", &"hover", &"pressed", &"focus"]:
		var bg: Color = Color(0.16, 0.20, 0.32) if selected else Color(0.10, 0.13, 0.22)
		if evolution:
			bg = bg.lerp(Color(0.30, 0.22, 0.08), 0.5)
		var style: StyleBoxFlat = UiKit.panel_style(bg)
		if state == &"hover":
			style.bg_color = style.bg_color.lightened(0.08)
		if selected or evolution:
			style.border_color = SELECTED_BORDER if selected else EVOLUTION_BORDER
			style.set_border_width_all(4 if selected else 2)
		b.add_theme_stylebox_override(state, style)
