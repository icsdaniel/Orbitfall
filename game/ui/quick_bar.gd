class_name QuickBar
extends HFlowContainer
## M5.3 tower actives quick-bar: one round entry per built tower with an active
## (ring order, at most MAX_ENTRIES). Each entry shows the tower's shape, a
## cooldown ring that fills as it recharges, the seconds left, and its light:
## a sun dot and "x2" while its slot is lit (recharging lightChargeMult times
## faster), dim blue on the night side, violet when shaded. Tap / click an
## entry or press its number key (1-9) to fire the active; the sim refuses it
## while it cools down. Keys only work while `keys_enabled` (no modal open).

signal activate_requested(site: int)

const MAX_ENTRIES: int = 9
const ENTRY_PX: float = 64.0
const NUMBER_KEYS: Array[Key] = [KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9]
const PAD_KEYS: Array[Key] = [
	KEY_KP_1, KEY_KP_2, KEY_KP_3, KEY_KP_4, KEY_KP_5, KEY_KP_6, KEY_KP_7, KEY_KP_8, KEY_KP_9]

## Game sets this every frame: false while a modal or a panel that owns the
## number keys (planet picker, upgrade rows, card offer, end screen) is open.
var keys_enabled: bool = true
## Names the number keys on each entry (off on phones).
var show_keys: bool = true
var _entries: Array[QuickBarEntry] = []
var _sites: PackedInt32Array = PackedInt32Array()


func _init() -> void:
	name = "QuickBar"
	add_theme_constant_override(&"h_separation", 6)
	add_theme_constant_override(&"v_separation", 6)
	alignment = FlowContainer.ALIGNMENT_CENTER
	custom_minimum_size = Vector2(7.0 * (ENTRY_PX + 6.0), 0.0)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	visible = false
	show_keys = not (OS.has_feature("mobile") or OS.has_feature("web_android") or OS.has_feature("web_ios"))


## `states`: one per tower in bar order, {site, name, shape, color, cooldown
## (s left), full (s at activation), running (s left), lit, shaded,
## light_mult}.
## Entries are rebuilt only when the set of towers changes.
func show_states(states: Array[Dictionary]) -> void:
	var sites: PackedInt32Array = PackedInt32Array()
	for state: Dictionary in states:
		if sites.size() < MAX_ENTRIES:
			sites.append(int(state.get("site", -1)))
	if sites != _sites:
		_rebuild(sites)
	for i: int in _entries.size():
		_entries[i].set_state(states[i])
	visible = not _entries.is_empty()


func entry_count() -> int:
	return _entries.size()


func entry(index: int) -> QuickBarEntry:
	return _entries[index] if index >= 0 and index < _entries.size() else null


func site_at(index: int) -> int:
	return _sites[index] if index >= 0 and index < _sites.size() else -1


## Index of the entry under screen position `pos`, or -1.
func entry_at(pos: Vector2) -> int:
	if not is_visible_in_tree():
		return -1
	for i: int in _entries.size():
		if _entries[i].get_global_rect().has_point(pos):
			return i
	return -1


## Fires entry `index` (tap, click or number key).
func trigger(index: int) -> void:
	var site: int = site_at(index)
	if site >= 0:
		activate_requested.emit(site)


func _rebuild(sites: PackedInt32Array) -> void:
	for e: QuickBarEntry in _entries:
		remove_child(e)
		e.queue_free()
	_entries.clear()
	_sites = sites
	for i: int in sites.size():
		var e: QuickBarEntry = QuickBarEntry.new()
		e.name = "Entry%d" % (i + 1)
		e.key_text = str(i + 1) if show_keys else ""
		e.custom_minimum_size = Vector2(ENTRY_PX, ENTRY_PX)
		var index: int = i
		e.pressed.connect(func() -> void: trigger(index))
		add_child(e)
		_entries.append(e)


func _unhandled_key_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key == null or not key.pressed or key.echo or not keys_enabled or not is_visible_in_tree():
		return
	if key.shift_pressed or key.ctrl_pressed or key.alt_pressed or key.meta_pressed:
		return
	var code: Key = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	var index: int = NUMBER_KEYS.find(code)
	if index < 0:
		index = PAD_KEYS.find(code)
	if index >= 0 and index < _entries.size():
		trigger(index)
		get_viewport().set_input_as_handled()
