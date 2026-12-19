class_name OrbitView
extends Node2D
## M6.1 space layer: the orbit ring above the planet, its satellite slots and
## the satellites on them. Slots turn with the planet. Empty slots show as "+"
## markers in the Build view (tap one to build there, or drag a satellite tile
## onto it); a satellite in the sun beam glows, one in the dark is dimmed.
## Laser shots flash a line to their target, Slow Fields draw their reach. One
## canvas item draws the whole layer (a handful of slots). Picking (`slot_at`)
## is in screen pixels so markers stay thumb-sized at every zoom.

## A tap this close (screen px) to a slot's centre picks it.
const TAP_PX: float = 40.0
## Marker and satellite size on screen (px).
const MARKER_PX: float = 22.0

var sim: Node
var view_zoom: float = 1.0
## 1 in the Build view (markers and labels), 0 elsewhere.
var surface_weight: float = 1.0
var selected_slot: int = -1
## Satellite previewed on the selected (or dragged-over) slot, -1 = none.
var ghost_satellite: int = -1
var slot_count: int = 0
var orbit_radius: float = 0.0
var rotation_angle: float = 0.0
## Latest get_orbit_slots().
var slots: Array = []
var defs: Array = []


func sync() -> void:
	if sim == null or not sim.has_method(&"get_orbit_slots"):
		slots = []
		slot_count = 0
		return
	if defs.is_empty():
		defs = sim.get_satellite_defs()
	slot_count = int(sim.get_orbit_slot_count())
	orbit_radius = float(sim.get_orbit_radius())
	rotation_angle = float(sim.get_planet_rotation())
	slots = sim.get_orbit_slots()


## Clears cached defs (a new run may bring other content).
func reset() -> void:
	defs = []
	selected_slot = -1
	ghost_satellite = -1


func _process(_delta: float) -> void:
	sync()
	queue_redraw()


func slot_position(slot: int) -> Vector2:
	if slot < 0 or slot >= slots.size():
		return Vector2.ZERO
	return Vector2.from_angle(float(slots[slot]["local_angle"]) + rotation_angle) * orbit_radius


func slot_satellite(slot: int) -> int:
	return int(slots[slot]["satellite"]) if slot >= 0 and slot < slots.size() else -1


func slot_lit(slot: int) -> bool:
	return bool(slots[slot]["lit"]) if slot >= 0 and slot < slots.size() else false


func satellite_def(index: int) -> Dictionary:
	return defs[index] if index >= 0 and index < defs.size() else {}


## Orbit slot within TAP_PX of `world` (through `zoom`), or -1.
func slot_at(world: Vector2, zoom: float) -> int:
	var best: int = -1
	var best_d: float = TAP_PX / maxf(zoom, 0.0001)
	for k: int in slots.size():
		var d: float = world.distance_to(slot_position(k))
		if d <= best_d:
			best_d = d
			best = k
	return best


func _draw() -> void:
	if slot_count <= 0 or slots.is_empty():
		return
	var px: float = 1.0 / maxf(view_zoom, 0.0001)
	var build: float = clampf(surface_weight, 0.0, 1.0)
	var any_built: bool = false
	for k: int in slots.size():
		any_built = any_built or slot_satellite(k) >= 0
	# The ring: faint dashes, clearer while building.
	var ring_alpha: float = lerpf(0.10 if any_built else 0.0, 0.28, build)
	if ring_alpha > 0.01:
		var steps: int = 72
		for i: int in range(0, steps, 2):
			var a0: float = TAU * float(i) / float(steps) + rotation_angle
			var a1: float = TAU * float(i + 1) / float(steps) + rotation_angle
			draw_line(Vector2.from_angle(a0) * orbit_radius, Vector2.from_angle(a1) * orbit_radius,
				Color(Palette.TEXT_DIM, ring_alpha), maxf(1.5 * px, 0.4), true)
	var r: float = MARKER_PX * px
	for k: int in slots.size():
		var c: Vector2 = slot_position(k)
		var sat: int = slot_satellite(k)
		var lit: bool = slot_lit(k)
		var selected: bool = k == selected_slot
		if sat < 0:
			_draw_empty(k, c, r, px, build, selected)
		else:
			_draw_satellite(k, sat, c, r, px, lit, selected)
		if selected and build > 0.01:
			draw_arc(c, r * 1.7, 0.0, TAU, 32, Color(Palette.TEXT, 0.9 * build), maxf(2.5 * px, 0.6), true)


func _draw_empty(k: int, c: Vector2, r: float, px: float, build: float, selected: bool) -> void:
	if build <= 0.01:
		return
	if selected and ghost_satellite >= 0:
		_draw_reach(ghost_satellite, c, slot_lit(k), 0.6)
		var gdef: Dictionary = satellite_def(ghost_satellite)
		ShapeDraw.draw(self, Palette.shape_of(gdef.get("shape", 0)), c, r,
			c.angle() + PI * 0.5, Color(Palette.color_of(gdef.get("color", Color.WHITE)), 0.55), 1.5 * px)
		return
	var col: Color = Palette.LIT if slot_lit(k) else Palette.TEXT_DIM
	draw_circle(c, r, Color(Palette.PANEL_BG, 0.75 * build))
	draw_arc(c, r, 0.0, TAU, 28, Color(col, 0.85 * build), maxf(2.0 * px, 0.5), true)
	var arm: float = r * 0.5
	draw_line(c - Vector2(arm, 0.0), c + Vector2(arm, 0.0), Color(col, 0.9 * build), maxf(2.0 * px, 0.5), true)
	draw_line(c - Vector2(0.0, arm), c + Vector2(0.0, arm), Color(col, 0.9 * build), maxf(2.0 * px, 0.5), true)


func _draw_satellite(k: int, sat: int, c: Vector2, r: float, px: float, lit: bool, selected: bool) -> void:
	var def: Dictionary = satellite_def(sat)
	var col: Color = Palette.color_of(def.get("color", Color.WHITE))
	var kind: String = str(def.get("kind", ""))
	if kind == "field" or selected:
		_draw_reach(sat, c, lit, 1.0 if selected else 0.6)
	var flash: float = float(slots[k].get("flash", 0.0))
	if flash > 0.0:
		var hit: Vector2 = Vector2(float(slots[k]["shot_x"]), float(slots[k]["shot_y"]))
		draw_line(c, hit, Color(col.lightened(0.3), clampf(flash / 0.12, 0.0, 1.0)), maxf(3.0 * px, 0.8), true)
	if lit:  # in the beam: a warm halo, the cue that it runs at full strength
		draw_circle(c, r * 1.55, Color(Palette.LIT, 0.22))
	var body: Color = col if lit else col.darkened(0.45)
	ShapeDraw.draw(self, Palette.shape_of(def.get("shape", 0)), c, r, c.angle() + PI * 0.5, body, 1.5 * px)
	if not lit:  # a small moon glyph: running at its dark strength
		draw_arc(c + Vector2(r, -r) * 0.9, r * 0.35, 0.0, TAU, 12, Color(Palette.UNLIT, 0.9), maxf(1.5 * px, 0.4), true)


## Laser reach or field radius around `c`.
func _draw_reach(sat: int, c: Vector2, lit: bool, strength: float) -> void:
	var def: Dictionary = satellite_def(sat)
	var reach: float = float(def.get("range", 0.0))
	if reach <= 0.0:
		return
	var col: Color = Palette.color_of(def.get("color", Color.WHITE))
	var a: float = (0.10 if lit else 0.05) * strength
	if str(def.get("kind", "")) == "field":
		draw_circle(c, reach, Color(col, a))
	draw_arc(c, reach, 0.0, TAU, 64, Color(col, 0.45 * strength), maxf(1.5 / maxf(view_zoom, 0.0001), 0.4), true)
