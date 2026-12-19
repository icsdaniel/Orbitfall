class_name BandController
extends Node
## M1.10: Surface and Orbit zoom bands on the continuous OrbitCamera zoom, the
## cross-fade weight for surface-only detail, the double-tap toggle, and slow time:
## while a wave runs and the view is in the Surface band the sim is asked (as a
## command) for the planet's `surfaceTimeScale`, eased over the rules'
## `surfaceTimeEaseSeconds` (both read from the sim's content); otherwise normal speed.
## M1.12 (feel gate): the zoom is two views, not a free range. Surface is shown to
## the player as the Build view, Orbit as the Watch view (wide enough to see enemies
## from their spawn ring). The camera glides between them in `transitionSeconds`;
## a pinch follows the fingers and then settles on one of the two.
## M4.1: PLAN's System and Sector bands are one third snap view, Map, beyond Watch
## (DECISIONS §3): it frames the home planet, its lanes and every enemy planet
## inside the HUD-free part of the screen, the camera centre moving with the zoom.

signal band_changed(band: int)

enum Band { SURFACE, ORBIT, MAP }
const PHASE_WAVE: int = 1
const BAND_NAMES: PackedStringArray = ["Surface", "Orbit", "Map"]
## What the player sees on the toggle button and in the hint.
const VIEW_NAMES: PackedStringArray = ["Build", "Watch", "Map"]

var sim: Node
var camera: OrbitCamera
## Used instead of the viewport size when set (tests).
var viewport_size_override: Vector2 = Vector2.ZERO

var surface_planet_frac: float = 0.36
## M2.8: the Build view fits the slot rings (ground and M2.1 elevated), which
## reach this many world units past the surface, so every planet size shows its
## whole periphery.
## surfacePlanetFrac is the planet's share of the screen height for a planet of
## surfaceRefRadius; other sizes keep the ring at the same share of the screen.
var surface_ring_margin: float = 30.0
var surface_ref_radius: float = 100.0
var orbit_view_radius: float = 400.0
## The planet sits this many pixels below the screen centre in Surface (HUD room).
var surface_offset_px: float = 22.0
var fade_width: float = 0.35
var surface_time_scale: float = 0.75
var normal_time_scale: float = 1.0
## Touch pass: pause state (see paused()); time scale 0 while either is set.
var user_paused: bool = false
var auto_paused: bool = false
var ease_seconds: float = 0.3
var transition_seconds: float = 0.45
## A pinch must change the zoom by this factor to settle on the other view.
var pinch_switch_factor: float = 1.15
## Go to Watch when a wave starts and back to Build when it is cleared.
var auto_switch: bool = true
## M4.1 Map framing: screen pixels kept clear of the HUD on each side, world units
## of room around every planet (labels), the radius around home always shown, and
## the glide time to and from Map.
var map_inset_top_px: float = 175.0
var map_inset_bottom_px: float = 200.0
var map_inset_side_px: float = 40.0
var map_padding: float = 220.0
var map_min_radius: float = 900.0
var map_transition_seconds: float = 0.6
## 0 outside Map, 1 in it, smooth over the Watch-Map glide.
var map_weight: float = 0.0
var _map_zoom: float = 0.1
var _map_centre: Vector2 = Vector2.ZERO
var _last_step: int = 0

var band: int = Band.SURFACE
## 1 in Surface, 0 in Orbit, smooth across the threshold.
var surface_weight: float = 1.0
var _sent_scale: float = -1.0
var _pinch_from: int = -1


func configure(config: ClientConfig) -> void:
	surface_planet_frac = config.num("bands", "surfacePlanetFrac", surface_planet_frac)
	surface_ring_margin = config.num("bands", "surfaceRingMargin", surface_ring_margin)
	surface_ref_radius = config.num("bands", "surfaceRefRadius", surface_ref_radius)
	orbit_view_radius = config.num("bands", "orbitViewRadius", orbit_view_radius)
	fade_width = config.num("bands", "fadeWidth", fade_width)
	surface_offset_px = config.num("bands", "surfaceOffsetPx", surface_offset_px)
	transition_seconds = config.num("bands", "transitionSeconds", transition_seconds)
	pinch_switch_factor = config.num("bands", "pinchSwitchFactor", pinch_switch_factor)
	auto_switch = config.num("bands", "autoSwitch", 1.0) > 0.5
	map_inset_top_px = config.num("bands", "mapInsetTopPx", map_inset_top_px)
	map_inset_bottom_px = config.num("bands", "mapInsetBottomPx", map_inset_bottom_px)
	map_inset_side_px = config.num("bands", "mapInsetSidePx", map_inset_side_px)
	map_padding = config.num("bands", "mapPadding", map_padding)
	map_min_radius = config.num("bands", "mapMinRadius", map_min_radius)
	map_transition_seconds = config.num("bands", "mapTransitionSeconds", map_transition_seconds)
	normal_time_scale = config.num("time", "normalTimeScale", normal_time_scale)
	refresh_time_settings()


## Slow-time numbers live in content/ and come through the sim (after new_run).
func refresh_time_settings() -> void:
	if sim != null and sim.has_method(&"get_surface_time_scale"):
		surface_time_scale = float(sim.get_surface_time_scale())
		ease_seconds = float(sim.get_surface_time_ease_seconds())


func _ready() -> void:
	if is_inside_tree():
		get_viewport().size_changed.connect(_on_viewport_resized)


func _process(_delta: float) -> void:
	update()


## Zoom of the Build view: the slot ring (planet radius + surfaceRingMargin) takes
## the same share of the screen height on every planet; on the reference planet the
## radius takes `surfacePlanetFrac` of it (M1.13 framing, M2.8 fit).
func surface_zoom() -> float:
	var r: float = float(sim.get_planet_radius()) if sim != null else surface_ref_radius
	var ring_frac: float = surface_planet_frac * (surface_ref_radius + surface_ring_margin) / maxf(surface_ref_radius, 1.0)
	return _viewport_size().y * ring_frac / maxf(r + surface_ring_margin, 1.0)


## Zoom at which `orbitViewRadius` world units fit in half the screen height.
func orbit_zoom() -> float:
	return _viewport_size().y * 0.5 / maxf(orbit_view_radius, 1.0)


func threshold_zoom() -> float:
	return sqrt(surface_zoom() * orbit_zoom())


## M4.1: zoom that fits the sector (home, its lanes, every enemy planet plus
## `map_padding`, at least `map_min_radius` around home) inside the screen minus
## the HUD insets; always at least 1.5x wider than Watch.
func map_zoom() -> float:
	_frame_map()
	return _map_zoom


## World point at the screen centre in Map (the frame sits in the inset area).
func map_centre() -> Vector2:
	_frame_map()
	return _map_centre


## Watch-Map boundary.
func map_threshold_zoom() -> float:
	return sqrt(orbit_zoom() * map_zoom())


## World-space rectangle Map shows (before fitting to the screen).
func map_bounds() -> Rect2:
	var box: Rect2 = Rect2(-Vector2.ONE * map_min_radius, Vector2.ONE * map_min_radius * 2.0)
	if sim != null and sim.has_method(&"get_enemy_planets"):
		var planets: Array = sim.get_enemy_planets()
		for p: Dictionary in planets:
			var at: Vector2 = Vector2(float(p.get("x", 0.0)), float(p.get("y", 0.0)))
			var r: float = float(p.get("radius", 0.0)) + map_padding
			box = box.merge(Rect2(at - Vector2.ONE * r, Vector2.ONE * r * 2.0))
	return box


func zoom_for(target: int) -> float:
	match target:
		Band.SURFACE:
			return surface_zoom()
		Band.MAP:
			return map_zoom()
	return orbit_zoom()


func _frame_map() -> void:
	var view: Vector2 = _viewport_size()
	var avail: Rect2 = Rect2(map_inset_side_px, map_inset_top_px,
		view.x - 2.0 * map_inset_side_px, view.y - map_inset_top_px - map_inset_bottom_px)
	avail.size = avail.size.max(view * 0.25)
	var box: Rect2 = map_bounds()
	_map_zoom = minf(avail.size.x / box.size.x, avail.size.y / box.size.y)
	_map_zoom = minf(_map_zoom, orbit_zoom() / 1.5)
	# The box centre lands on the centre of the inset area, not of the screen.
	_map_centre = box.get_center() - (avail.get_center() - view * 0.5) / _map_zoom


func band_name() -> String:
	return BAND_NAMES[band]


func view_name(target: int = -1) -> String:
	return VIEW_NAMES[band if target < 0 else target]


## Jumps (no easing) to a band's default zoom.
func snap_to(target: int) -> void:
	_apply_limits()
	camera.snap_zoom(zoom_for(target))
	update()


func go_to(target: int) -> void:
	_apply_limits()
	_pinch_from = -1
	var z: float = zoom_for(target)
	if not is_equal_approx(camera.get_zoom_target(), z):
		var map_glide: bool = target == Band.MAP or band == Band.MAP
		camera.glide_to(z, map_transition_seconds if map_glide else transition_seconds)
	update()


## Wheel notch / trackpad magnify: +1 one view closer, -1 one view wider. Further
## notches the same way while the glide runs are one flick and are ignored.
func step(direction: int) -> void:
	if direction == _last_step and camera.is_gliding():
		return
	_last_step = direction
	go_to(clampi(band - signi(direction), Band.SURFACE, Band.MAP))


## Double-tap: Build <-> Watch; from Map back to Watch.
func toggle() -> void:
	go_to(Band.ORBIT if band != Band.ORBIT else Band.SURFACE)


## The view button (and V): Build -> Watch -> Map -> Build.
func cycle() -> void:
	go_to(next_view())


func next_view() -> int:
	return (band + 1) % VIEW_NAMES.size()


## M: in and out of Map (out to Watch).
func toggle_map() -> void:
	go_to(Band.ORBIT if band == Band.MAP else Band.MAP)


## Live pinch around the planet (the camera stays centred on it); settle() ends it.
func zoom_by(factor: float) -> void:
	_apply_limits()
	if _pinch_from < 0:
		_pinch_from = band
	camera.set_zoom_now(camera.get_zoom_value() * factor)
	update()


## Pinch released: go to the other view if the pinch moved far enough toward it,
## otherwise glide back.
func settle() -> void:
	if _pinch_from < 0:
		return
	var z: float = camera.get_zoom_value()
	var target: int = _pinch_from
	if _pinch_from == Band.SURFACE and z < surface_zoom() / pinch_switch_factor:
		target = Band.ORBIT
	elif _pinch_from == Band.ORBIT and z > orbit_zoom() * pinch_switch_factor:
		target = Band.SURFACE
	elif _pinch_from == Band.ORBIT and z < orbit_zoom() / pinch_switch_factor:
		target = Band.MAP
	elif _pinch_from == Band.MAP and z > map_zoom() * pinch_switch_factor:
		target = Band.ORBIT
	go_to(target)


## Recomputes the band and fade and sends set_time_scale when the wanted scale
## changes. Called every frame; public so tests can drive it.
func update() -> void:
	if camera == null:
		return
	var threshold: float = threshold_zoom()
	_frame_map()
	var orbit: float = orbit_zoom()
	var target_zoom: float = camera.get_zoom_target()
	var new_band: int = Band.SURFACE if target_zoom >= threshold else Band.ORBIT
	if target_zoom < sqrt(orbit * _map_zoom):
		new_band = Band.MAP
	var z: float = maxf(camera.get_zoom_value(), 0.0001)
	var t: float = log(z / threshold) / maxf(fade_width, 0.01)
	surface_weight = smoothstep(-1.0, 1.0, t)
	map_weight = smoothstep(0.0, 1.0, clampf(log(orbit / z) / log(orbit / _map_zoom), 0.0, 1.0))
	var centre: Vector2 = Vector2(0.0, -surface_offset_px * surface_weight / z)
	camera.global_position = centre.lerp(_map_centre, map_weight)
	if new_band != band:
		band = new_band
		band_changed.emit(band)
	if sim == null:
		return
	var wanted: float = normal_time_scale
	if int(sim.get_phase()) == PHASE_WAVE and band == Band.SURFACE:
		wanted = surface_time_scale
	if paused():
		wanted = 0.0  # touch pass: frozen at once, no ease
	if not is_equal_approx(wanted, _sent_scale):
		_sent_scale = wanted
		sim.set_time_scale(wanted, 0.0 if paused() else ease_seconds)


## Touch pass: the player's pause button, or a panel that pauses while open
## (codex, skill tree), or the app in the background.
func paused() -> bool:
	return user_paused or auto_paused


## Forget what was sent (after new_run the sim is back at scale 1).
func reset_time_scale() -> void:
	_sent_scale = -1.0
	refresh_time_settings()


func _apply_limits() -> void:
	camera.min_zoom = map_zoom() * 0.8
	camera.max_zoom = surface_zoom() * 1.25


func _on_viewport_resized() -> void:
	if camera != null and sim != null:
		snap_to(band)


func _viewport_size() -> Vector2:
	if viewport_size_override != Vector2.ZERO:
		return viewport_size_override
	if is_inside_tree():
		return get_viewport().get_visible_rect().size
	return Vector2(1280.0, 720.0)
