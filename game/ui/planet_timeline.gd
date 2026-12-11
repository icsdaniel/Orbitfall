class_name PlanetTimeline
extends Control
## M4.3: the threat timeline on a Map card: one row per upcoming wave (the first
## three of get_forecast) with the enemies this planet sends in it, drawn with
## the forecast's icons. Counts show where the forecast gives them (the next
## wave, or a scouted planet's waves); elsewhere "?" (icons only). It shows only
## what get_forecast returns, so it never lies.
## M4.6: a Shipyard big launch is ringed in orange.
## M4.5: a veiled lane's hidden entry is a "?" icon with "veiled"; a boss entry
## carries the crown.

const ROWS: int = 3
const ROW_H: float = 34.0
const LABEL_W: float = 96.0
const ICON_W: float = 62.0
const ICON_R: float = 10.0

## Filled by set_data(): [{wave: int, tag: String, entries: [{enemy, count}]}].
var rows: Array[Dictionary] = []
var _defs: Array[Dictionary] = []


func _init() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE


## The rows for enemy planet `index` from a get_forecast() result.
static func rows_for(forecast: Array[Dictionary], index: int, in_wave: bool) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for k: int in mini(ROWS, forecast.size()):
		var wave: Dictionary = forecast[k]
		var entries: Array[Dictionary] = []
		for entry: Dictionary in wave.get("entries", []):
			if int(entry.get("source", -1)) == index and not bool(entry.get("volley", false)):
				entries.append({"enemy": entry.get("enemy", -1), "count": int(entry.get("count", -1)),
					"hidden": bool(entry.get("hidden", false)), "boss": bool(entry.get("boss", false)),
					"big_launch": bool(entry.get("big_launch", false))})
		var tag: String = ("now" if in_wave else "next") if k == 0 else "in %d" % (k + 1)
		out.append({"wave": int(wave.get("wave", 0)), "tag": tag, "entries": entries})
	return out


func set_data(forecast: Array[Dictionary], index: int, in_wave: bool,
		enemy_defs: Array[Dictionary]) -> void:
	_defs = enemy_defs
	var next: Array[Dictionary] = rows_for(forecast, index, in_wave)
	if str(next) != str(rows):
		rows = next
		var widest: int = 1
		for row: Dictionary in rows:
			widest = maxi(widest, (row["entries"] as Array).size())
		custom_minimum_size = Vector2(LABEL_W + ICON_W * widest, ROW_H * maxi(rows.size(), 1))
		queue_redraw()


## True when every entry of row `k` shows its count.
func row_has_counts(k: int) -> bool:
	if k < 0 or k >= rows.size():
		return false
	for e: Dictionary in rows[k]["entries"]:
		if int(e["count"]) < 0:
			return false
	return not (rows[k]["entries"] as Array).is_empty()


## Enemy def for an index or id (forecast entries carry indices, favoured lists ids).
static func find_def(defs: Array[Dictionary], key: Variant) -> Dictionary:
	for def: Dictionary in defs:
		if key is String or key is StringName:
			if str(def.get("id", "")) == str(key):
				return def
		elif int(def.get("index", -1)) == int(key):
			return def
	return {}


## One enemy icon with the forecast's shape, colour and trait cues.
static func draw_enemy(canvas: CanvasItem, def: Dictionary, centre: Vector2, r: float) -> void:
	CodexPanel.draw_cued_shape(canvas, Palette.shape_of(def.get("shape", 0)), centre, r,
		Palette.color_of(def.get("color", Palette.tier(0))),
		int(def.get("traits", 0)) & ~BatchRenderer.TRAIT_LAYERED)


func _draw() -> void:
	var font: Font = ThemeDB.fallback_font
	for k: int in rows.size():
		var row: Dictionary = rows[k]
		var y: float = ROW_H * k
		draw_string(font, Vector2(0.0, y + 23.0), "W%d" % int(row["wave"]),
			HORIZONTAL_ALIGNMENT_LEFT, -1.0, 18, Palette.TEXT if k == 0 else Palette.TEXT_DIM)
		draw_string(font, Vector2(42.0, y + 23.0), str(row["tag"]),
			HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15, Palette.THREAT if k == 0 else Palette.TEXT_DIM)
		var entries: Array = row["entries"]
		if entries.is_empty():
			draw_string(font, Vector2(LABEL_W, y + 23.0), "quiet",
				HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15, Palette.TEXT_DIM)
			continue
		for i: int in entries.size():
			var e: Dictionary = entries[i]
			var x: float = LABEL_W + ICON_W * i
			if bool(e.get("hidden", false)):  # M4.5 Veil
				draw_arc(Vector2(x + ICON_R + 2.0, y + ROW_H * 0.5), ICON_R, 0.0, TAU, 20, Palette.TEXT_DIM, 1.5, true)
				draw_string(font, Vector2(x + ICON_R - 3.0, y + 23.0), "?", HORIZONTAL_ALIGNMENT_LEFT, -1.0, 17, Palette.TEXT)
				draw_string(font, Vector2(x + 2.0 * ICON_R + 6.0, y + 23.0), "veiled",
					HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15, Palette.TEXT_DIM)
				continue
			draw_enemy(self, find_def(_defs, e["enemy"]), Vector2(x + ICON_R + 2.0, y + ROW_H * 0.5), ICON_R)
			if bool(e.get("boss", false)):
				ForecastStrip.draw_boss_crown(self, Vector2(x + ICON_R + 2.0, y + 4.0), 6.0)
			if bool(e.get("big_launch", false)):  # M4.6 Shipyard: an orange ring marks the big launch
				draw_arc(Vector2(x + ICON_R + 2.0, y + ROW_H * 0.5), ICON_R + 3.0, 0.0, TAU, 20,
					Palette.named("big_launch"), 2.0, true)
			var count: int = int(e["count"])
			draw_string(font, Vector2(x + 2.0 * ICON_R + 6.0, y + 23.0),
				"x%d" % count if count >= 0 else "?", HORIZONTAL_ALIGNMENT_LEFT, -1.0, 17,
				Palette.TEXT if count >= 0 else Palette.TEXT_DIM)
