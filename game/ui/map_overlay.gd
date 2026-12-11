class_name MapOverlay
extends Control
## M4.1 Map view, drawn in screen space over the world so names and rings keep
## their pixel size at sector scale: each enemy planet (get_enemy_planets) as a
## disc in its palette colour sized from its radius, an HP ring (shield ring
## outside it), dimmed and crossed out once dead, its lane to the home planet, its
## name and its share of the light ("sun x0.85"); the home planet's own lanes (from
## the forecast) and the sun's bearing out to the screen edge. Fades in with
## BandController.map_weight. Game picks planets with planet_at(); the HUD shows
## the selected one's card. Without a sector it draws only home, lanes and sun.
## M4.5 gimmicks on the ring: a veiled planet not scouted for the next wave is
## drawn faint with a "?" and no favoured icons (its lane faint, no home lane
## from the forecast); a Forge shell is a steel plate ring while it is up; a
## regrowing Garden shows green ticks and "+N HP/s"; a Hive about to send more
## shows "swarms ×N".
## M4.6: a Comet's orbit is a dashed circle around home with a chevron for its
## heading and the next wave's turn drawn bright; a Bastion's moons are small
## discs with HP rings (crossed out once fallen); a Shipyard shows its countdown
## ("big launch in 2 waves") in orange.

const MIN_DISC_PX: float = 12.0
## Touch target: a tap this close to a planet's centre picks it, however small.
const PICK_PX: float = 36.0
const EDGE_INSET: float = 26.0
const SUN_INSET_TOP: float = 180.0
const SUN_INSET_BOTTOM: float = 140.0

var sim: Node
var camera: OrbitCamera
var bands: BandController
## Latest get_forecast (set by Game): lane bearings when there is no sector.
var forecast: Array[Dictionary] = []
var selected_index: int = -1
## M4.3: get_enemy_defs(), for the favoured-enemy icons under each planet.
var enemy_defs: Array[Dictionary] = []
## Favoured-enemy icons drawn in the last frame (for tests).
var favored_drawn: int = 0
## M4.5: planets drawn veiled (faint, "?") in the last frame (for tests).
var veiled_drawn: int = 0
## M4.6: orbits, standing moons and big-launch countdowns drawn in the last frame (for tests).
var orbits_drawn: int = 0
var moons_drawn: int = 0
var countdowns_drawn: int = 0
var planets: Array[Dictionary] = []


func _init() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)


func _process(_delta: float) -> void:
	refresh()
	queue_redraw()


func refresh() -> void:
	planets = fetch_planets(sim)


## get_enemy_planets() when the sim has it (M4.2 contract), else nothing.
static func fetch_planets(sim_node: Node) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	if sim_node != null and sim_node.has_method(&"get_enemy_planets"):
		var list: Array = sim_node.get_enemy_planets()
		for p: Dictionary in list:
			out.append(p)
	return out


static func planet_world(p: Dictionary) -> Vector2:
	return Vector2(float(p.get("x", 0.0)), float(p.get("y", 0.0)))


## "sun x0.85" while the planet dims the beam, "destroyed" once dead.
static func dim_text(p: Dictionary) -> String:
	if not bool(p.get("alive", true)):
		return "destroyed"
	return "sun ×%.2f" % float(p.get("dim", 1.0))


func world_to_screen(world: Vector2) -> Vector2:
	return (world - camera.global_position) * camera.get_zoom_value() + size * 0.5


func disc_px(p: Dictionary) -> float:
	return maxf(float(p.get("radius", 0.0)) * camera.get_zoom_value(), MIN_DISC_PX)


## Index of the enemy planet under a screen point, or -1.
func planet_at(screen: Vector2) -> int:
	refresh()
	var best: int = -1
	var best_d: float = INF
	for p: Dictionary in planets:
		var d: float = screen.distance_to(world_to_screen(planet_world(p)))
		if d <= maxf(disc_px(p) + 6.0, PICK_PX) and d < best_d:
			best = int(p.get("index", -1))
			best_d = d
	return best


func selected_planet() -> Dictionary:
	for p: Dictionary in planets:
		if int(p.get("index", -1)) == selected_index:
			return p
	return {}


## M4.5: true while a veiled planet's lane is hidden for the next wave.
static func is_hidden(p: Dictionary) -> bool:
	return bool(p.get("hidden", false)) and bool(p.get("alive", true))


func _draw() -> void:
	favored_drawn = 0
	veiled_drawn = 0
	orbits_drawn = 0
	moons_drawn = 0
	countdowns_drawn = 0
	if sim == null or camera == null or bands == null or bands.map_weight <= 0.01:
		return
	var a: float = bands.map_weight
	var home: Vector2 = world_to_screen(Vector2.ZERO)
	var home_px: float = float(sim.get_planet_radius()) * camera.get_zoom_value()
	_draw_sun(home, home_px, a)
	_draw_orbits(home, a)
	_draw_lanes(home, home_px, a)
	var font: Font = ThemeDB.fallback_font
	draw_string(font, home + Vector2(-60.0, home_px + 22.0), "Home",
		HORIZONTAL_ALIGNMENT_CENTER, 120.0, 17, Color(Palette.TEXT, a))
	for p: Dictionary in planets:
		_draw_planet(p, a, font)


## The beam's bearing out to the screen edge with a sun glyph and the light left.
func _draw_sun(home: Vector2, home_px: float, a: float) -> void:
	if not sim.has_method(&"get_sun_bearing"):
		return
	var dir: Vector2 = Vector2.from_angle(float(sim.get_sun_bearing()))
	# The glyph stays in the part of the screen the HUD leaves free.
	var inner: Rect2 = Rect2(EDGE_INSET, SUN_INSET_TOP, size.x - 2.0 * EDGE_INSET,
		size.y - SUN_INSET_TOP - SUN_INSET_BOTTOM)
	var end: Vector2 = ray_to_rect(home, dir, inner)
	var strength: float = clampf(float(sim.get_beam_strength()), 0.0, 1.0)
	var warm: Color = Color(Palette.SUN_WARM, a * (0.25 + 0.5 * strength))
	draw_line(home + dir * home_px, end, warm, 3.0, true)
	draw_circle(end, 13.0, Color(Palette.SUN_WARM, a))
	for i: int in 8:
		var ray: Vector2 = Vector2.from_angle(TAU * i / 8.0)
		draw_line(end + ray * 16.0, end + ray * 22.0, Color(Palette.SUN_WARM, a), 2.0, true)
	var dimming: float = float(sim.get_beam_dimming()) if sim.has_method(&"get_beam_dimming") else 1.0
	var label: String = "Sun ×%.2f" % dimming if dimming < 0.995 else "Sun"
	# Beside the glyph, toward the screen's middle, kept on screen.
	var at: Vector2 = end + Vector2(-60.0, 46.0 if end.y < size.y * 0.5 else -32.0)
	at.x = clampf(at.x, 4.0, size.x - 124.0)
	draw_string(ThemeDB.fallback_font, at, label, HORIZONTAL_ALIGNMENT_CENTER, 120.0, 17,
		Color(Palette.SUN_WARM, a))


func _draw_lanes(home: Vector2, home_px: float, a: float) -> void:
	# The home planet's lanes (next wave's bearings), out to the always-shown radius.
	var reach: float = bands.map_min_radius * camera.get_zoom_value()
	var seen: Dictionary[int, bool] = {}
	if not forecast.is_empty():
		var entries: Array = forecast[0].get("entries", [])
		for entry: Dictionary in entries:
			if bool(entry.get("volley", false)) or bool(entry.get("hidden", false)):
				continue  # M4.5: a veiled lane is not drawn until scouted
			var bearing: float = Palette.angle_of(entry.get("lane_bearing", 0.0))
			var key: int = roundi(rad_to_deg(bearing))
			if seen.has(key):
				continue
			seen[key] = true
			var dir: Vector2 = Vector2.from_angle(bearing)
			draw_dashed_line(home + dir * home_px, home + dir * reach,
				Color(Palette.THREAT, 0.45 * a), 2.0, 10.0)
	# Each enemy planet's lane, in its colour.
	for p: Dictionary in planets:
		var at: Vector2 = world_to_screen(planet_world(p))
		var dir: Vector2 = (at - home).normalized()
		var alive: bool = bool(p.get("alive", true))
		var color: Color = Palette.named(str(p.get("color_key", "")))
		var lane_a: float = 0.55 if alive else 0.18
		if is_hidden(p):
			lane_a = 0.15  # M4.5 Veil: only a hint of where it lies
		draw_dashed_line(home + dir * home_px, at - dir * disc_px(p),
			Color(color, lane_a * a), 2.0, 12.0)


func _draw_planet(p: Dictionary, a: float, font: Font) -> void:
	var c: Vector2 = world_to_screen(planet_world(p))
	var r: float = disc_px(p)
	var alive: bool = bool(p.get("alive", true))
	var color: Color = Palette.named(str(p.get("color_key", "")))
	if not alive:
		color = color.darkened(0.6)
	var hidden: bool = is_hidden(p)
	var body_a: float = a * (0.3 if hidden else 1.0)  # M4.5 Veil: faint until scouted
	draw_circle(c, r, Color(color, body_a))
	draw_arc(c, r, 0.0, TAU, 40, Color(color.lightened(0.3), body_a), 2.0, true)
	if hidden:
		veiled_drawn += 1
		draw_string(font, c + Vector2(-20.0, 11.0), "?", HORIZONTAL_ALIGNMENT_CENTER, 40.0, 32,
			Color(Palette.TEXT, a))
	# HP ring (green on dark), shield ring outside it (cyan).
	var hp_frac: float = float(p.get("hp", 0.0)) / maxf(float(p.get("hp_max", 1.0)), 0.001)
	draw_arc(c, r + 6.0, 0.0, TAU, 48, Color(0.0, 0.0, 0.0, 0.7 * body_a), 5.0, true)
	if hp_frac > 0.0:
		draw_arc(c, r + 6.0, -PI * 0.5, -PI * 0.5 + TAU * hp_frac, 48, Color(Palette.GOOD, body_a), 4.0, true)
	var shield_max: float = float(p.get("shield_max", 0.0))
	if shield_max > 0.0 and float(p.get("shield", 0.0)) > 0.0:
		var frac: float = float(p.get("shield", 0.0)) / shield_max
		draw_arc(c, r + 12.0, -PI * 0.5, -PI * 0.5 + TAU * frac, 48, Color(Palette.SHIELD, a), 3.0, true)
	_draw_moons(p, a)
	if alive:
		_draw_gimmicks(p, c, r, a, font)
	if not alive:
		var k: float = r * 0.8
		var x: Color = Color(Palette.THREAT, 0.9 * a)
		draw_line(c + Vector2(-k, -k), c + Vector2(k, k), x, 4.0, true)
		draw_line(c + Vector2(-k, k), c + Vector2(k, -k), x, 4.0, true)
	if int(p.get("index", -1)) == selected_index:
		draw_arc(c, r + 18.0, 0.0, TAU, 48, Color(Palette.TEXT, a), 2.5, true)
	var y: float = r + 36.0
	draw_string(font, c + Vector2(-110.0, y), str(p.get("name", "?")),
		HORIZONTAL_ALIGNMENT_CENTER, 220.0, 20, Color(Palette.TEXT if alive else Palette.TEXT_DIM, a))
	draw_string(font, c + Vector2(-110.0, y + 22.0), dim_text(p),
		HORIZONTAL_ALIGNMENT_CENTER, 220.0, 17, Color(Palette.SUN_WARM if alive else Palette.TEXT_DIM, a))
	if alive and not hidden:
		_draw_favored(p, c + Vector2(0.0, y + 44.0), a)
	elif alive:
		draw_string(font, c + Vector2(-110.0, y + 50.0), "veiled · scout to see",
			HORIZONTAL_ALIGNMENT_CENTER, 220.0, 15, Color(Palette.TEXT_DIM, a))


## M4.5: the gimmick cues on the planet's ring: shell plates (Forge), regrow
## ticks (Garden), the coming swarm multiplier (Hive).
func _draw_gimmicks(p: Dictionary, c: Vector2, r: float, a: float, font: Font) -> void:
	if bool(p.get("shelled", false)):
		var steel: Color = Color(Palette.named("enemy.carrier").lightened(0.2), 0.9 * a)
		for i: int in 8:  # eight plates with gaps
			var a0: float = TAU * float(i) / 8.0 + 0.08
			draw_arc(c, r - 3.0, a0, a0 + TAU / 8.0 - 0.16, 8, steel, 5.0, true)
	if bool(p.get("regrowing", false)):
		var green: Color = Color(Palette.GOOD, a)
		for i: int in 12:
			var d: Vector2 = Vector2.from_angle(TAU * float(i) / 12.0)
			draw_line(c + d * (r + 9.0), c + d * (r + 15.0), green, 2.0, true)
		draw_string(font, c + Vector2(r + 18.0, -r * 0.5), "+%d HP/s" % roundi(float(p.get("regrow_per_sec", 0.0))),
			HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15, green)
	var big: String = big_launch_text(p)  # M4.6 Shipyard countdown
	if big != "":
		countdowns_drawn += 1
		draw_string(font, c + Vector2(r + 18.0, -r * 0.5), big, HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15,
			Color(Palette.named("big_launch"), a))
	var mult: float = float(p.get("spawn_mult", 1.0))
	if bool(p.get("spawn_curve", false)) and mult > 1.005:
		draw_string(font, c + Vector2(r + 18.0, r * 0.5), "swarms ×%.2f" % mult,
			HORIZONTAL_ALIGNMENT_LEFT, -1.0, 15, Color(Palette.THREAT, a))


## M4.6 Shipyard: "Big launch in N waves" / "next wave" / "now"; "" without one.
static func big_launch_text(p: Dictionary) -> String:
	if int(p.get("big_launch_every", 0)) <= 0 or not bool(p.get("alive", true)):
		return ""
	if bool(p.get("big_launch_now", false)):
		return "Big launch now"
	var n: int = int(p.get("big_launch_in", -1))
	if n < 0:
		return ""
	return "Big launch next wave" if n == 0 else "Big launch in %d waves" % (n + 1)


## M4.6 Bastion: "Moons first (2/3)" while a moon stands; "" without moons.
static func moons_text(p: Dictionary) -> String:
	var count: int = int(p.get("moon_count", 0))
	if count <= 0:
		return ""
	var standing: int = int(p.get("moons_alive", 0))
	return "Moons first (%d/%d)" % [standing, count] if standing > 0 else "Moons down: open to fire"


## M4.6 Comet: its orbit around home (dashed), a chevron for its heading and
## the turn the next wave's spawn window makes (from the forecast), bright.
func _draw_orbits(home: Vector2, a: float) -> void:
	var zoom: float = camera.get_zoom_value()
	for p: Dictionary in planets:
		var speed: float = float(p.get("orbit_speed", 0.0))
		if speed == 0.0 or not bool(p.get("alive", true)):
			continue
		var color: Color = Palette.named(str(p.get("color_key", "")))
		var r: float = float(p.get("orbit_distance", 0.0)) * zoom
		var pts: PackedVector2Array = PackedVector2Array()
		for i: int in 97:
			pts.append(home + Vector2.from_angle(TAU * float(i) / 96.0) * r)
		for i: int in range(0, 96, 2):  # dashed
			draw_line(pts[i], pts[i + 1], Color(color, 0.35 * a), 2.0, true)
		orbits_drawn += 1
		# The next wave's turn, from where its lane starts.
		var index: int = int(p.get("index", -1))
		for wave: Dictionary in forecast.slice(0, 1):
			for entry: Dictionary in wave.get("entries", []):
				if int(entry.get("source", -1)) != index or absf(float(entry.get("lane_sweep", 0.0))) < 0.001:
					continue
				var b0: float = Palette.angle_of(entry.get("lane_bearing", 0.0))
				var b1: float = b0 + float(entry.get("lane_sweep", 0.0))
				draw_arc(home, r, minf(b0, b1), maxf(b0, b1), 24, Color(color, 0.85 * a), 4.0, true)
				break
		# Heading chevron just ahead of the planet.
		var bearing: float = Vector2(float(p.get("x", 0.0)), float(p.get("y", 0.0))).angle()
		var ahead: float = bearing + signf(speed) * (disc_px(p) + 18.0) / maxf(r, 1.0)
		var tip: Vector2 = home + Vector2.from_angle(ahead) * r
		var t: Vector2 = Vector2.from_angle(ahead + signf(speed) * PI * 0.5)
		var n: Vector2 = t.orthogonal()
		draw_colored_polygon(PackedVector2Array([tip + t * 9.0, tip - t * 4.0 + n * 7.0, tip - t * 4.0 - n * 7.0]),
			Color(color, a))


## M4.6 Bastion: each moon a small disc with its HP ring; fallen ones crossed out.
func _draw_moons(p: Dictionary, a: float) -> void:
	var moons: Array = p.get("moons", [])
	if moons.is_empty():
		return
	var color: Color = Palette.named(str(p.get("color_key", ""))).lightened(0.25)
	var zoom: float = camera.get_zoom_value()
	for m: Dictionary in moons:
		var at: Vector2 = world_to_screen(m.get("pos", Vector2.ZERO))
		var r: float = maxf(float(m.get("radius", 0.0)) * zoom, 7.0)
		var alive: bool = bool(m.get("alive", false))
		draw_circle(at, r, Color(color if alive else color.darkened(0.6), a))
		var frac: float = float(m.get("hp", 0.0)) / maxf(float(m.get("hp_max", 1.0)), 0.001)
		draw_arc(at, r + 4.0, 0.0, TAU, 24, Color(0.0, 0.0, 0.0, 0.7 * a), 3.5, true)
		if alive:
			moons_drawn += 1
			draw_arc(at, r + 4.0, -PI * 0.5, -PI * 0.5 + TAU * frac, 24, Color(Palette.GOOD, a), 3.0, true)
		else:
			var k: float = r * 0.75
			draw_line(at + Vector2(-k, -k), at + Vector2(k, k), Color(Palette.THREAT, 0.8 * a), 2.5, true)
			draw_line(at + Vector2(-k, k), at + Vector2(k, -k), Color(Palette.THREAT, 0.8 * a), 2.5, true)


## M4.3: the planet's favoured enemies (from its spawn table) as forecast icons.
func _draw_favored(p: Dictionary, centre: Vector2, a: float) -> void:
	var favored: PackedStringArray = PackedStringArray(p.get("favored", PackedStringArray()))
	var step: float = 30.0
	var x0: float = centre.x - step * 0.5 * float(favored.size() - 1)
	for i: int in favored.size():
		var at: Vector2 = Vector2(x0 + step * i, centre.y)
		draw_circle(at, 14.0, Color(0.06, 0.07, 0.12, 0.85 * a))
		PlanetTimeline.draw_enemy(self, PlanetTimeline.find_def(enemy_defs, favored[i]), at, 10.0)
		favored_drawn += 1


## Where a ray from `from` (inside `rect`) leaves it.
static func ray_to_rect(from: Vector2, dir: Vector2, rect: Rect2) -> Vector2:
	var t: float = INF
	if dir.x > 0.0001:
		t = minf(t, (rect.end.x - from.x) / dir.x)
	elif dir.x < -0.0001:
		t = minf(t, (rect.position.x - from.x) / dir.x)
	if dir.y > 0.0001:
		t = minf(t, (rect.end.y - from.y) / dir.y)
	elif dir.y < -0.0001:
		t = minf(t, (rect.position.y - from.y) / dir.y)
	return from + dir * maxf(t, 0.0)
