class_name LoadoutPanel
extends ColorRect
## M5.1 pre-run loadout: one row of option cards per section (M5.1: the
## weapon; M5.4 adds the planet ability as a second section), then LAUNCH.
## Touch / click: tap a card to select it, LAUNCH (or a second tap on the
## selected card of the last section) to confirm. Keyboard: 1-9 or Left / Right
## select in the active section, Up / Down (or Tab) change section, Enter /
## Space confirms. Every card shows its whole text (no hover-only info).
## M5.4: with more than one section only the active section's cards show (two
## rows of full cards do not fit a landscape phone); a tab per section above
## them names the current pick ("Weapon: Slingshot") and a tap on it switches
## to it. A second tap on the selected card goes to the next section.
## M5.5: a row wider than the screen (six abilities) scrolls sideways (drag,
## wheel; the selected card is scrolled into view, so 1-9 and the arrows reach
## every card).
## Built in code; Game opens it after the planet picker and after Restart.

signal confirmed(choices: Dictionary)  # section key -> chosen option id

const CARD_SIZE: Vector2 = Vector2(320.0, 330.0)
const SELECTED_BORDER: Color = Color(1.0, 0.86, 0.45)
const CARD_GAP: float = 18.0
const SIDE_MARGIN: float = 24.0  # M5.5: room left on each side of a scrolled row

var _box: VBoxContainer
var _tabs: HBoxContainer  # M5.4: one tab per section, shown with two or more
var _launch: Button
## Sections in order: {key, title, options: Array[Dictionary], cards: Array[Button], selected}.
var _sections: Array[Dictionary] = []
var _active: int = 0


func _init() -> void:
	name = "LoadoutPanel"
	add_to_group(&"modal")  # M5.1: owns number keys while open; the quick-bar's 1-9 stay off (game._quick_keys_allowed)
	color = Color(0.0, 0.0, 0.03, 0.78)
	visible = false
	mouse_filter = Control.MOUSE_FILTER_STOP
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var centre: CenterContainer = CenterContainer.new()
	centre.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	centre.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(centre)
	_box = VBoxContainer.new()
	_box.alignment = BoxContainer.ALIGNMENT_CENTER
	_box.add_theme_constant_override(&"separation", 14)
	centre.add_child(_box)
	var title: Label = UiKit.label("Loadout", 40)
	title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_box.add_child(title)
	_tabs = HBoxContainer.new()
	_tabs.name = "Tabs"
	_tabs.alignment = BoxContainer.ALIGNMENT_CENTER
	_tabs.add_theme_constant_override(&"separation", 14)
	_tabs.visible = false
	_box.add_child(_tabs)
	_launch = UiKit.button("LAUNCH", Vector2(300.0, 80.0), Color(0.14, 0.46, 0.26))
	_launch.name = "Launch"
	_launch.add_theme_font_size_override(&"font_size", 30)
	_launch.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	_launch.pressed.connect(confirm)
	_box.add_child(_launch)


## Removes every section (before rebuilding for a new run).
func clear() -> void:
	for section: Dictionary in _sections:
		(section["row"] as Node).queue_free()
		(section["tab"] as Node).queue_free()
	_sections = []
	_active = 0


## Adds a section of option cards. Each option: {id, name, lines: PackedStringArray,
## color: Color}. `current` (an id) is preselected, else the first option.
func add_section(key: String, title: String, options: Array[Dictionary], current: String = "") -> void:
	var row: VBoxContainer = VBoxContainer.new()
	row.name = "Section_%s" % key
	row.add_theme_constant_override(&"separation", 8)
	var head: Label = UiKit.label(title, 26, Palette.TEXT_DIM)
	head.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	row.add_child(head)
	var cards_row: HBoxContainer = HBoxContainer.new()
	cards_row.alignment = BoxContainer.ALIGNMENT_CENTER
	cards_row.add_theme_constant_override(&"separation", int(CARD_GAP))
	var scroll: ScrollContainer = ScrollContainer.new()  # M5.5: wide rows scroll sideways
	scroll.name = "Scroll"
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	scroll.add_child(cards_row)
	row.add_child(scroll)
	_box.add_child(row)
	_box.move_child(row, _launch.get_index())
	var index: int = _sections.size()
	var tab: Button = UiKit.button(title, Vector2(300.0, 56.0), Color(0.12, 0.15, 0.26))
	tab.name = "Tab_%s" % key
	tab.add_theme_font_size_override(&"font_size", 22)
	tab.pressed.connect(show_section.bind(index))
	_tabs.add_child(tab)
	var section: Dictionary = {"key": key, "title": title, "options": options, "cards": [], "selected": 0,
		"row": row, "head": head, "tab": tab, "scroll": scroll}
	var cards: Array[Button] = []
	for i: int in options.size():
		var card: Button = _make_card(index, i, options[i])
		cards_row.add_child(card)
		cards.append(card)
	section["cards"] = cards
	_sections.append(section)
	var pick: int = 0
	for i: int in options.size():
		if str(options[i].get("id", "")) == current:
			pick = i
	select(index, pick)


func open() -> void:
	_active = 0
	_restyle()
	visible = true


func close() -> void:
	visible = false


func section_count() -> int:
	return _sections.size()


## The section whose cards show and whose keys 1-9 select (M5.4).
func active_section() -> int:
	return _active


func show_section(section: int) -> void:
	if section < 0 or section >= _sections.size():
		return
	_active = section
	_restyle()


func tab(section: int) -> Button:
	return _sections[section]["tab"]


func card(section: int, index: int) -> Button:
	var cards: Array[Button] = _sections[section]["cards"]
	return cards[index]


func launch_button() -> Button:
	return _launch


func selected_id(key: String) -> String:
	for section: Dictionary in _sections:
		if str(section["key"]) == key:
			var options: Array[Dictionary] = section["options"]
			var i: int = int(section["selected"])
			return str(options[i].get("id", "")) if i >= 0 and i < options.size() else ""
	return ""


func select(section: int, index: int) -> void:
	if section < 0 or section >= _sections.size():
		return
	var options: Array[Dictionary] = _sections[section]["options"]
	if index < 0 or index >= options.size():
		return
	_sections[section]["selected"] = index
	_active = section
	_restyle()


## Emits the chosen ids and closes.
func confirm() -> void:
	if not visible:
		return
	var choices: Dictionary = {}
	for section: Dictionary in _sections:
		choices[str(section["key"])] = selected_id(str(section["key"]))
	close()
	confirmed.emit(choices)


## Touch pass: the first sentence of a description, so a card reads at a
## glance on a phone (the codex keeps the long form).
static func pitch(text: String) -> String:
	var cut: int = text.find(". ")
	return text.substr(0, cut + 1) if cut >= 0 else text


## Option cards for SimServer.get_weapon_defs(): name, aim and stats as text.
static func weapon_options(defs: Array[Dictionary], light_mult: float = 2.0) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for def: Dictionary in defs:
		var stats: Dictionary = def.get("stats", {})
		var lines: PackedStringArray = []
		lines.append(pitch(str(def.get("description", ""))))
		lines.append("Aim: %s" % ("turn the planet" if str(def.get("aim", "")) == "mount" else "tap a target"))
		# Touch pass: four short lines, so no card clips at phone size.
		var hit: String = "Damage %s %s, range %s" % [WeaponHud.num(float(stats.get("damage", 0.0))),
			str(def.get("damage_type", "")), WeaponHud.num(float(stats.get("range", 0.0)))]
		if float(stats.get("splash", 0.0)) > 0.0:
			hit += ", splash %s" % WeaponHud.num(float(stats.get("splash", 0.0)))
		lines.append(hit)
		lines.append("%d charge%s, %ss reload (x%s in sun)" % [int(stats.get("charges", 1)),
			"" if int(stats.get("charges", 1)) == 1 else "s", WeaponHud.num(float(stats.get("cooldown", 0.0))),
			WeaponHud.num(light_mult)])
		out.append({"id": str(def.get("id", "")), "name": str(def.get("name", "")), "lines": lines,
			"color": Palette.NAMED.get(str(def.get("color", "")), Palette.TEXT)})
	return out


func _input(event: InputEvent) -> void:
	if not visible or _sections.is_empty():
		return
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo:
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	var handled: bool = true
	var current: int = int(_sections[_active]["selected"])
	if code >= KEY_1 and code <= KEY_9:
		select(_active, code - KEY_1)
	elif code >= KEY_KP_1 and code <= KEY_KP_9:
		select(_active, code - KEY_KP_1)
	else:
		match code:
			KEY_LEFT:
				select(_active, maxi(current - 1, 0))
			KEY_RIGHT:
				select(_active, current + 1)
			KEY_UP:
				_active = maxi(_active - 1, 0)
				_restyle()
			KEY_DOWN, KEY_TAB:
				_active = (_active + 1) % _sections.size()
				_restyle()
			KEY_ENTER, KEY_KP_ENTER, KEY_SPACE:
				confirm()
			_:
				handled = false
	if handled and is_inside_tree():
		get_viewport().set_input_as_handled()


func _on_card_pressed(section: int, index: int) -> void:
	# A second tap on the selected card goes on: to the next section, or from
	# the last one to LAUNCH.
	if index == int(_sections[section]["selected"]) and section == _active:
		if section == _sections.size() - 1:
			confirm()
		else:
			show_section(section + 1)
	else:
		select(section, index)


func _make_card(section: int, index: int, option: Dictionary) -> Button:
	var b: Button = Button.new()
	b.name = "Option_%s" % str(option.get("id", index))
	b.custom_minimum_size = CARD_SIZE
	b.focus_mode = Control.FOCUS_NONE
	b.mouse_filter = Control.MOUSE_FILTER_PASS  # M5.5: a drag over the cards scrolls a wide row
	b.pressed.connect(_on_card_pressed.bind(section, index))
	var box: VBoxContainer = VBoxContainer.new()
	box.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	box.offset_left = 14.0
	box.offset_right = -14.0
	box.offset_top = 10.0
	box.offset_bottom = -10.0
	box.add_theme_constant_override(&"separation", 4)
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	b.add_child(box)
	var head: Label = UiKit.label(UiKit.key_hint("%d  " % (index + 1)) + str(option.get("name", "?")), 28,
		option.get("color", Palette.TEXT))
	head.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(head)
	var lines: PackedStringArray = option.get("lines", PackedStringArray())
	for i: int in lines.size():
		var l: Label = UiKit.label(lines[i], 20, Palette.TEXT if i > 0 else Palette.TEXT_DIM)
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		l.custom_minimum_size = Vector2(CARD_SIZE.x - 28.0, 0.0)
		box.add_child(l)
	return b


## M5.5: each row as wide as its cards, at most the screen less the margins.
func _fit_rows() -> void:
	var room: float = maxf(get_viewport_rect().size.x - 2.0 * SIDE_MARGIN, CARD_SIZE.x) if is_inside_tree() \
		else INF
	for section: Dictionary in _sections:
		var n: int = (section["cards"] as Array).size()
		var want: float = n * CARD_SIZE.x + maxi(n - 1, 0) * CARD_GAP
		var scroll: ScrollContainer = section["scroll"]
		scroll.custom_minimum_size = Vector2(minf(want, room), CARD_SIZE.y + (16.0 if want > room else 0.0))
		scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_AUTO if want > room \
			else ScrollContainer.SCROLL_MODE_DISABLED


## True when card `index` of `section` lies wholly inside its row's view.
func card_in_view(section: int, index: int) -> bool:
	var scroll: ScrollContainer = _sections[section]["scroll"]
	var left: float = index * (CARD_SIZE.x + CARD_GAP) - float(scroll.scroll_horizontal)
	return left >= -0.5 and left + CARD_SIZE.x <= scroll.custom_minimum_size.x + 0.5


func _restyle() -> void:
	_fit_rows()
	var tabbed: bool = _sections.size() > 1
	_tabs.visible = tabbed
	for s: int in _sections.size():
		var cards: Array[Button] = _sections[s]["cards"]
		var head: Label = _sections[s]["head"]
		head.add_theme_color_override(&"font_color", Palette.TEXT if s == _active else Palette.TEXT_DIM)
		head.visible = not tabbed
		(_sections[s]["row"] as Control).visible = not tabbed or s == _active
		var options: Array[Dictionary] = _sections[s]["options"]
		var pick: int = int(_sections[s]["selected"])
		var tab_button: Button = _sections[s]["tab"]
		tab_button.text = "%s: %s" % [str(_sections[s]["title"]),
			str(options[pick].get("name", "")) if pick >= 0 and pick < options.size() else "-"]
		_style_card(tab_button, s == _active)
		for i: int in cards.size():
			_style_card(cards[i], i == int(_sections[s]["selected"]))
		if pick >= 0 and pick < cards.size():  # M5.5: keep the pick in view
			_scroll_to(_sections[s]["scroll"], pick)


func _scroll_to(scroll: ScrollContainer, index: int) -> void:
	var view: float = scroll.custom_minimum_size.x
	var left: float = index * (CARD_SIZE.x + CARD_GAP)
	if left < float(scroll.scroll_horizontal):
		scroll.scroll_horizontal = int(left)
	elif left + CARD_SIZE.x > float(scroll.scroll_horizontal) + view:
		scroll.scroll_horizontal = int(ceilf(left + CARD_SIZE.x - view))


func _style_card(b: Button, selected: bool) -> void:
	for state: StringName in [&"normal", &"hover", &"pressed", &"focus"]:
		var style: StyleBoxFlat = UiKit.panel_style(Color(0.10, 0.13, 0.22) if not selected else Color(0.16, 0.20, 0.32))
		if state == &"hover":
			style.bg_color = style.bg_color.lightened(0.08)
		if selected:
			style.border_color = SELECTED_BORDER
			style.set_border_width_all(4)
		b.add_theme_stylebox_override(state, style)
