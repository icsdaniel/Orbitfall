class_name ForecastStrip
extends PanelContainer
## M1.9 / BRIEF §4.8: strip of upcoming waves from SimServer.get_forecast().
## Next wave exact (icons with counts, lane bearing, shadow-casters marked, light
## level as a sun icon fill); +2/+3 icons without counts; beyond: light level only.
## It shows exactly what get_forecast returns; it never guesses.
## M2.10: volley entries (falling objects, enemy -1) show the falling object's icon
## with a fall streak and the bearing it lands on; bombers that drop bombs get a dot.
## M4.5: a veiled planet's lane (entry "hidden") is one "?" icon with no bearing;
## a boss entry gets a gold crown over its star.
## M4.6: a Shipyard's big launch has an orange "BIG" frame (and always its count);
## a Comet's lane, which turns over the wave, gets a curved arrow by its bearing.


## One enemy group in a wave card: shape icon, count, lane bearing, caster mark.
class EntryIcon:
	extends Control
	var shape: int = 0
	var color: Color = Color.WHITE
	var count: int = -1
	var bearing: float = 0.0
	var shadow_caster: bool = false
	## Far waves: icon and lane arrow only (no count, no degrees).
	var compact: bool = false
	## M2.10: a volley of falling objects rather than a lane of enemies.
	var volley: bool = false
	## M2.10: the enemy drops falling objects (a bomber).
	var drops: bool = false
	## M2.5: trait bits (BatchRenderer.TRAIT_*), drawn as the same cues as in the
	## world and the codex, so a Spore and a Splitter of one colour tell apart.
	var traits: int = 0
	## M4.3: the enemy planet that sends it (name and colour dot); "" for none.
	var source_name: String = ""
	var source_color: Color = Color.WHITE
	## M4.5: a veiled lane not scouted yet: "?" and no bearing.
	var veiled: bool = false
	## M4.5: the entry is a planet's boss (crown over the icon).
	var boss: bool = false
	## M4.6: a Shipyard big launch (orange frame, "BIG"), and a Comet lane's turn (rad).
	var big_launch: bool = false
	var sweep: float = 0.0

	func _init() -> void:
		custom_minimum_size = Vector2(70.0, 56.0)
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var font: Font = ThemeDB.fallback_font
		var centre: Vector2 = Vector2(18.0, 18.0)
		if veiled:  # M4.5 Veil: nothing about what comes, nor from where
			draw_circle(centre, 13.0, Color(source_color, 0.25))
			draw_arc(centre, 13.0, 0.0, TAU, 24, Color(source_color, 0.8), 1.5, true)
			draw_string(font, centre + Vector2(-6.0, 8.0), "?", HORIZONTAL_ALIGNMENT_LEFT, -1.0, 22, Palette.TEXT)
			if source_name != "":
				draw_circle(Vector2(4.0, 4.0), 4.5, source_color)
			draw_string(font, Vector2(8.0, 51.0), "? °", HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15, Palette.TEXT_DIM)
			return
		if shadow_caster:
			# Shadow-casters: violet halo and a dark shadow wedge under the icon.
			draw_circle(centre, 17.0, Color(Palette.SHADED, 0.55))
			draw_colored_polygon(PackedVector2Array([
				centre + Vector2(-9.0, 10.0), centre + Vector2(9.0, 10.0),
				centre + Vector2(14.0, 30.0), centre + Vector2(-14.0, 30.0)]),
				Color(0.0, 0.0, 0.0, 0.75))
		if volley:  # M2.10: fall streak behind the icon
			draw_line(centre + Vector2(-16.0, -14.0), centre, Color(color, 0.55), 4.0, true)
		CodexPanel.draw_cued_shape(self, shape, centre, 12.0, color, traits & ~BatchRenderer.TRAIT_LAYERED)
		if big_launch:  # M4.6: an orange frame and "BIG" over the icon
			var orange: Color = Palette.named("big_launch")
			draw_rect(Rect2(Vector2(2.0, 1.0), Vector2(size.x - 4.0, 36.0)), orange, false, 2.0)
			draw_string(font, Vector2(size.x - 30.0, 12.0), "BIG", HORIZONTAL_ALIGNMENT_LEFT, -1.0, 11, orange)
		if boss:  # M4.5: a crown over the boss's star
			ForecastStrip.draw_boss_crown(self, centre + Vector2(0.0, -15.0), 7.0)
		if drops:  # M2.10: bomb dot under a bomber
			draw_circle(centre + Vector2(11.0, 11.0), 4.5, Palette.named("falling.bomb"))
		if source_name != "":  # M4.3: a dot in the source planet's colour
			draw_circle(Vector2(4.0, 4.0), 4.5, source_color)
			draw_arc(Vector2(4.0, 4.0), 4.5, 0.0, TAU, 12, Color(0.0, 0.0, 0.0, 0.8), 1.0, true)
		if count >= 0:
			draw_string(font, Vector2(36.0, 25.0), "x%d" % count,
				HORIZONTAL_ALIGNMENT_LEFT, -1.0, 20, Palette.TEXT)
		# Lane bearing: arrow flying toward the planet from that bearing, plus degrees.
		var dir: Vector2 = Vector2.from_angle(bearing)
		var c: Vector2 = Vector2(14.0, 45.0)
		var arrow: Color = Palette.named("falling.meteor") if volley else Palette.THREAT
		draw_line(c + dir * 9.0, c - dir * 5.0, arrow, 2.0, true)
		draw_colored_polygon(PackedVector2Array([
			c - dir * 9.0, c - dir * 2.0 + dir.orthogonal() * 4.5,
			c - dir * 2.0 - dir.orthogonal() * 4.5]), arrow)
		if absf(sweep) > 0.001:  # M4.6 Comet: the lane turns this way over the wave
			var a0: float = -PI * 0.5
			var a1: float = a0 + (1.6 if sweep > 0.0 else -1.6)
			draw_arc(c, 12.0, minf(a0, a1), maxf(a0, a1), 10, Palette.THREAT, 1.5, true)
			var end: Vector2 = c + Vector2.from_angle(a1) * 12.0
			var tangent: Vector2 = Vector2.from_angle(a1 + (PI * 0.5 if sweep > 0.0 else -PI * 0.5))
			draw_colored_polygon(PackedVector2Array([end + tangent * 4.0,
				end - tangent * 1.0 + tangent.orthogonal() * 3.0,
				end - tangent * 1.0 - tangent.orthogonal() * 3.0]), Palette.THREAT)
		if not compact and not UiKit.touch_device():  # touch pass: the arrow says enough
			draw_string(font, Vector2(30.0, 51.0),
				"%d°" % roundi(wrapf(rad_to_deg(bearing), 0.0, 360.0)),
				HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15, Palette.TEXT_DIM)


## M4.5: the boss mark (forecast, timeline, codex): a small gold crown centred on `at`.
static func draw_boss_crown(canvas: CanvasItem, at: Vector2, w: float) -> void:
	var gold: Color = Palette.named("boss.crown")
	var pts: PackedVector2Array = PackedVector2Array([
		at + Vector2(-w, 3.0), at + Vector2(-w, -4.0), at + Vector2(-w * 0.5, 0.0),
		at + Vector2(0.0, -6.0), at + Vector2(w * 0.5, 0.0), at + Vector2(w, -4.0), at + Vector2(w, 3.0)])
	canvas.draw_colored_polygon(pts, gold)
	pts.append(pts[0])
	canvas.draw_polyline(pts, Color(0.0, 0.0, 0.0, 0.8), 1.0, true)


## Sun icon whose fill is the wave's light level.
class SunIcon:
	extends Control
	var light: float = 1.0

	func _init() -> void:
		custom_minimum_size = Vector2(30.0, 30.0)
		mouse_filter = Control.MOUSE_FILTER_IGNORE

	func _draw() -> void:
		var c: Vector2 = size * 0.5
		var r: float = 9.0
		for i: int in 8:
			var d: Vector2 = Vector2.from_angle(TAU * float(i) / 8.0)
			draw_line(c + d * (r + 2.0), c + d * (r + 5.5), Color(Palette.SUN_WARM, 0.8), 1.5, true)
		draw_circle(c, r, Color(0.16, 0.14, 0.10))
		var fill: float = clampf(light, 0.0, 1.0)
		if fill >= 0.999:
			draw_circle(c, r, Palette.SUN_WARM)
		elif fill > 0.0:
			var pts: PackedVector2Array = PackedVector2Array([c])
			for i: int in 25:
				pts.append(c + Vector2.from_angle(-PI * 0.5 + TAU * fill * float(i) / 24.0) * r)
			draw_colored_polygon(pts, Palette.SUN_WARM)
		draw_arc(c, r, 0.0, TAU, 24, Palette.SUN_WARM, 1.5, true)


var _row: HBoxContainer
var _signature: String = ""
var _enemy_defs: Array[Dictionary] = []
var _falling_defs: Array[Dictionary] = []  # M2.10
var _sources: Dictionary[int, Dictionary] = {}  # M4.3: enemy planet index -> {name, color}
var _cards: int = 0
var _entries: int = 0
## M4.4: widest the strip may grow (px); later cards that would not fit are left
## out (the first always shows), so the strip never covers the stats bar.
var max_width: float = INF


func _init() -> void:
	add_theme_stylebox_override(&"panel", UiKit.panel_style())
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	_row = HBoxContainer.new()
	_row.add_theme_constant_override(&"separation", 8)
	_row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_row)


func set_enemy_defs(defs: Array[Dictionary]) -> void:
	_enemy_defs = defs
	_signature = ""


## M2.10: falling object definitions (get_falling_defs) for volley entries.
func set_falling_defs(defs: Array[Dictionary]) -> void:
	_falling_defs = defs
	_signature = ""


## M4.3: enemy planets (get_enemy_planets) that entries name as their source.
func set_sources(planets: Array[Dictionary]) -> void:
	var next: Dictionary[int, Dictionary] = {}
	for p: Dictionary in planets:
		next[int(p.get("index", -1))] = {
			"name": str(p.get("name", "")), "color": Palette.named(str(p.get("color_key", "")))}
	if str(next) != str(_sources):
		_sources = next
		_signature = ""


## Number of wave cards currently shown.
func card_count() -> int:
	return _cards


## Number of enemy entry icons currently shown, over all cards.
func entry_count() -> int:
	return _entries


## Entry icons of one card (for tests).
func entries_of(card: int) -> Array[EntryIcon]:
	var out: Array[EntryIcon] = []
	if card < 0 or card >= _row.get_child_count():
		return out
	for node: Node in _row.get_child(card).find_children("*", "Control", true, false):
		if node is EntryIcon:
			out.append(node as EntryIcon)
	return out


## Rebuilds the strip when the forecast content changed.
func show_forecast(forecast: Array[Dictionary], in_wave: bool = false) -> void:
	var signature: String = _sign(forecast) + ("|now" if in_wave else "")
	if signature == _signature:
		return
	_signature = signature
	for child: Node in _row.get_children():
		_row.remove_child(child)
		child.queue_free()
	_cards = 0
	_entries = 0
	visible = not forecast.is_empty()
	for i: int in forecast.size():
		var card: Control = _make_card(forecast[i], i == 0, in_wave)
		_row.add_child(card)
		if i == 0 and get_combined_minimum_size().x > max_width:
			# M4.5: a four-lane wave is too wide even alone: drop the degrees.
			for node: Node in card.find_children("*", "Control", true, false):
				_entries -= 1 if node is EntryIcon else 0
			_row.remove_child(card)
			card.queue_free()
			card = _make_card(forecast[i], true, in_wave, true)
			_row.add_child(card)
		if i > 0 and get_combined_minimum_size().x > max_width:
			for node: Node in card.find_children("*", "Control", true, false):
				_entries -= 1 if node is EntryIcon else 0
			_row.remove_child(card)
			card.queue_free()
			break
		_cards += 1


func _make_card(wave: Dictionary, is_next: bool, in_wave: bool, narrow: bool = false) -> Control:
	var card: PanelContainer = PanelContainer.new()
	card.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var bg: Color = Color(0.16, 0.20, 0.32, 0.95) if is_next else Color(0.10, 0.12, 0.20, 0.9)
	var style: StyleBoxFlat = UiKit.panel_style(bg)
	style.set_content_margin_all(6.0)
	if is_next:
		style.border_color = Color(Palette.THREAT, 0.8)
		style.set_border_width_all(2)
	card.add_theme_stylebox_override(&"panel", style)
	var box: VBoxContainer = VBoxContainer.new()
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_theme_constant_override(&"separation", 2)
	card.add_child(box)
	var head: HBoxContainer = HBoxContainer.new()
	head.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(head)
	var number: int = int(wave.get("wave", 0))  # 1-based, as in the wave data
	var title: String = "W%d" % number
	if is_next:
		title = ("NOW  W%d" if in_wave else "NEXT  W%d") % number
	head.add_child(UiKit.label(title, 17,
		Palette.TEXT if is_next else Palette.TEXT_DIM))
	var sun: SunIcon = SunIcon.new()
	sun.light = float(wave.get("light_mult", 1.0))
	head.add_child(sun)
	if sun.light < 0.999:
		head.add_child(UiKit.label("%d%%" % roundi(sun.light * 100.0), 17, Palette.SUN_WARM))
	var rage: int = int(wave.get("enrage", 0))
	if rage > 0:  # M4.7: an enraged wave says so on its card (its counts already include it)
		head.add_child(UiKit.label("RAGE+%d" % rage, 15, Palette.THREAT))
	var entries: Array = wave.get("entries", [])
	if entries.is_empty():
		return card
	var icons: HBoxContainer = HBoxContainer.new()
	icons.mouse_filter = Control.MOUSE_FILTER_IGNORE
	icons.add_theme_constant_override(&"separation", 2)
	box.add_child(icons)
	for entry: Dictionary in entries:
		var icon: EntryIcon = EntryIcon.new()
		icon.veiled = bool(entry.get("hidden", false))  # M4.5 Veil
		icon.boss = bool(entry.get("boss", false))
		icon.big_launch = bool(entry.get("big_launch", false))  # M4.6
		icon.sweep = float(entry.get("lane_sweep", 0.0))
		icon.volley = bool(entry.get("volley", false))  # M2.10
		icon.drops = int(entry.get("drops", -1)) >= 0
		var def: Dictionary = (_find_def(_falling_defs, entry.get("falling")) if icon.volley
			else _enemy_def(entry.get("enemy")))
		icon.shape = Palette.shape_of(def.get("shape", 0))
		icon.color = Palette.color_of(def.get("color", Palette.tier(0)))
		icon.traits = 0 if icon.volley else int(def.get("traits", 0))  # M2.5
		icon.count = int(entry.get("count", -1))
		icon.bearing = Palette.angle_of(entry.get("lane_bearing", 0.0))
		icon.shadow_caster = bool(entry.get("shadow_caster", false))
		var source: Dictionary = _sources.get(int(entry.get("source", -1)), {})
		if not source.is_empty():  # M4.3
			icon.source_name = str(source["name"])
			icon.source_color = source["color"]
		icon.compact = narrow or not bool(wave.get("exact", is_next))
		if icon.veiled:
			icon.custom_minimum_size = Vector2(36.0, 56.0)
		elif icon.compact:
			# M4.3: a scouted planet's entries in a far wave show their count (no degrees).
			icon.custom_minimum_size = Vector2(62.0 if icon.count >= 0 else 32.0, 56.0)
		elif icon.count >= 100:
			icon.custom_minimum_size = Vector2(84.0, 56.0)  # room for three digits
		icons.add_child(icon)
		_entries += 1
	return card


func _enemy_def(key: Variant) -> Dictionary:
	return _find_def(_enemy_defs, key)


func _find_def(defs: Array[Dictionary], key: Variant) -> Dictionary:
	for def: Dictionary in defs:
		if key is String or key is StringName:
			if str(def.get("id", "")) == str(key):
				return def
		elif int(def.get("index", -1)) == int(key):
			return def
	return {}


func _sign(forecast: Array[Dictionary]) -> String:
	var parts: PackedStringArray = PackedStringArray()
	for wave: Dictionary in forecast:
		parts.append("%s:%s:%s:%s" % [wave.get("wave"), wave.get("light_mult"), wave.get("exact"),
			wave.get("enrage", 0)])
		var entries: Array = wave.get("entries", [])
		for entry: Dictionary in entries:
			parts.append("%s,%s,%s,%s,%s,%s" % [
				entry.get("lane_bearing"), entry.get("enemy"), entry.get("count"),
				entry.get("shadow_caster"), entry.get("falling"), entry.get("hidden")])
	return "|".join(parts)
