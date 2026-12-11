class_name EdgeIndicators
extends Control
## Arrows at the screen edge for large units (shadow-casters first) that are outside
## the view, so a threat to the light is never invisible in the Surface band.
## M2.10: also a diamond with the seconds to impact for each warned falling object
## (inside the warning lead, ~3 s) that is still off screen: red when it will hit
## the planet, cyan when a shield covers it.
## M4.1: in the Watch view, a disc in each off-screen enemy planet's colour with its
## name and light share; tapping one opens Map on it (Game, planet_marker_at).

var sim: Node
var camera: OrbitCamera
var bands: BandController
const INSET: float = 34.0
const PLANET_PICK_PX: float = 34.0
## Enemy planet markers stay clear of the top bar, forecast and bottom buttons.
const PLANET_INSET_TOP: float = 175.0
const PLANET_INSET_BOTTOM: float = 150.0


func _init() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)


func _process(_delta: float) -> void:
	queue_redraw()


## Screen position of a world point with the current camera.
func world_to_screen(world: Vector2) -> Vector2:
	return (world - camera.global_position) * camera.get_zoom_value() + size * 0.5


## Point on the inset rectangle along the ray from the centre toward `screen`.
func edge_point(screen: Vector2) -> Vector2:
	var inner: Rect2 = Rect2(Vector2.ZERO, size).grow(-INSET)
	var centre: Vector2 = size * 0.5
	var dir: Vector2 = (screen - centre).normalized()
	var t: float = minf(
		(inner.size.x * 0.5) / maxf(absf(dir.x), 0.0001),
		(inner.size.y * 0.5) / maxf(absf(dir.y), 0.0001))
	return centre + dir * t


## M2.10: warned falling objects that are off screen: [{at, dir, color, eta}].
func falling_markers() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	if sim == null or camera == null or not sim.has_method(&"get_falling_warnings"):
		return out
	var inner: Rect2 = Rect2(Vector2.ZERO, size).grow(-INSET)
	var warnings: Array[Dictionary] = sim.get_falling_warnings()
	for warning: Dictionary in warnings:
		var screen: Vector2 = world_to_screen(warning.get("pos", Vector2.ZERO))
		if inner.has_point(screen):
			continue
		out.append({
			"at": edge_point(screen), "dir": (screen - size * 0.5).normalized(),
			"color": SkyThreats.warning_color(warning), "eta": float(warning.get("eta", 0.0)),
		})
	return out


## M4.1: off-screen enemy planets while in Watch: [{index, at, dir, planet}].
func planet_markers() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	if sim == null or camera == null or bands == null:
		return out
	if bands.band != BandController.Band.ORBIT or bands.map_weight > 0.5:
		return out
	var inner: Rect2 = Rect2(Vector2.ZERO, size).grow(-INSET)
	var clear: Rect2 = Rect2(INSET, PLANET_INSET_TOP,
		size.x - 2.0 * INSET, size.y - PLANET_INSET_TOP - PLANET_INSET_BOTTOM)
	for p: Dictionary in MapOverlay.fetch_planets(sim):
		var screen: Vector2 = world_to_screen(MapOverlay.planet_world(p))
		if inner.has_point(screen):
			continue
		var dir: Vector2 = (screen - size * 0.5).normalized()
		out.append({"index": int(p.get("index", -1)),
			"at": MapOverlay.ray_to_rect(clear.get_center(), dir, clear), "dir": dir, "planet": p})
	return out


## Index of the enemy planet whose edge marker is under a screen point, or -1.
func planet_marker_at(screen: Vector2) -> int:
	for marker: Dictionary in planet_markers():
		var at: Vector2 = marker["at"]
		var dir: Vector2 = marker["dir"]
		if screen.distance_to(at - dir * 10.0) <= PLANET_PICK_PX:
			return int(marker["index"])
	return -1


func _draw() -> void:
	if sim == null or camera == null:
		return
	_draw_planets()  # M4.1
	_draw_falling()  # M2.10
	var units: Array[Dictionary] = sim.get_large_units()
	var inner: Rect2 = Rect2(Vector2.ZERO, size).grow(-INSET)
	var centre: Vector2 = size * 0.5
	for unit: Dictionary in units:
		var pos: Vector2 = unit.get("pos", Vector2.ZERO)
		var screen: Vector2 = world_to_screen(pos)
		if inner.has_point(screen):
			continue
		var dir: Vector2 = (screen - centre).normalized()
		# Clamp along the ray from the centre to the inset rectangle.
		var t: float = minf(
			(inner.size.x * 0.5) / maxf(absf(dir.x), 0.0001),
			(inner.size.y * 0.5) / maxf(absf(dir.y), 0.0001))
		var at: Vector2 = centre + dir * t
		var side: Vector2 = dir.orthogonal()
		var color: Color = Palette.SHADED if bool(unit.get("shadow", false)) else Palette.THREAT
		draw_circle(at - dir * 8.0, 15.0, Color(0.0, 0.0, 0.0, 0.85))
		draw_arc(at - dir * 8.0, 15.0, 0.0, TAU, 24, color, 2.5, true)
		draw_colored_polygon(PackedVector2Array(
			[at + dir * 20.0, at + dir * 6.0 + side * 10.0, at + dir * 6.0 - side * 10.0]), color)


func _draw_planets() -> void:
	var font: Font = ThemeDB.fallback_font
	var labels: Array[Vector2] = []  # M4.6: a Comet can pass another planet: stack their labels
	for marker: Dictionary in planet_markers():
		var at: Vector2 = marker["at"]
		var dir: Vector2 = marker["dir"]
		var p: Dictionary = marker["planet"]
		var alive: bool = bool(p.get("alive", true))
		var color: Color = Palette.named(str(p.get("color_key", "")))
		if not alive:
			color = color.darkened(0.6)
		var c: Vector2 = at - dir * 10.0
		var side: Vector2 = dir.orthogonal()
		draw_circle(c, 17.0, Color(0.0, 0.0, 0.0, 0.85))
		draw_circle(c, 12.0, color)
		draw_colored_polygon(PackedVector2Array(
			[at + dir * 16.0, at + dir * 6.0 + side * 8.0, at + dir * 6.0 - side * 8.0]), color)
		# M4.5: beside the lane, not on it, so units coming down the lane (a Carrier,
		# a boss and their HP bars) are never under the label.
		var label_at: Vector2 = c + Vector2(-80.0, 40.0 if dir.y >= 0.0 else -26.0)
		var view: Rect2 = get_viewport_rect()
		label_at.x = clampf(label_at.x, 4.0, view.size.x - 164.0)
		label_at.y = clampf(label_at.y, 20.0, view.size.y - 6.0)
		for guard: int in 4:
			var clash: bool = false
			for other: Vector2 in labels:
				clash = clash or (absf(other.x - label_at.x) < 150.0 and absf(other.y - label_at.y) < 17.0)
			if not clash:
				break
			label_at.y += -18.0 if label_at.y > view.size.y * 0.5 else 18.0
		labels.append(label_at)
		draw_string(font, label_at, "%s  %s" % [str(p.get("name", "?")), MapOverlay.dim_text(p)],
			HORIZONTAL_ALIGNMENT_CENTER, 160.0, 15, Palette.TEXT if alive else Palette.TEXT_DIM)


func _draw_falling() -> void:
	var font: Font = ThemeDB.fallback_font
	for marker: Dictionary in falling_markers():
		var at: Vector2 = marker["at"]
		var dir: Vector2 = marker["dir"]
		var color: Color = marker["color"]
		var side: Vector2 = dir.orthogonal()
		var c: Vector2 = at - dir * 6.0
		draw_colored_polygon(PackedVector2Array(
			[c + dir * 14.0, c + side * 11.0, c - dir * 14.0, c - side * 11.0]), Color(0.0, 0.0, 0.0, 0.85))
		draw_polyline(PackedVector2Array(
			[c + dir * 14.0, c + side * 11.0, c - dir * 14.0, c - side * 11.0, c + dir * 14.0]),
			color, 2.5, true)
		draw_string(font, c + Vector2(-12.0, 6.0), "%.1f" % float(marker["eta"]),
			HORIZONTAL_ALIGNMENT_CENTER, 24.0, 14, color)
