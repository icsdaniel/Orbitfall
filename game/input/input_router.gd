class_name InputRouter
extends Node
## M1.2 / M1.12: turns touches, mouse and keys into SimServer commands and UI
## intents (BRIEF §4.1, landscape, two thumbs).
##  - drag anywhere (not on HUD): grab the planet. The finger's angular speed around
##    the planet centre becomes rotate_input(v); released -> 0 and the spin coasts.
##  - tap (anywhere, no drag) -> `tapped`; long-press -> `long_pressed`
##  - double-tap -> `double_tapped` (view toggle)
##  - pinch -> `zoom_requested` live, then `pinch_ended`; wheel notch or trackpad
##    magnify -> `view_step_requested(+1 closer / -1 wider)`
##  - keys: A/Q and D/E rotate, Space start_wave, backtick -> `debug_toggled`,
##    C -> `codex_toggled`, Escape -> `codex_close_requested`,
##    W/Up -> `layer_step_requested(+1)`, S/Down -> `layer_step_requested(-1)` (M2.1),
##    V -> `view_cycle_requested`, M -> `map_toggle_requested` (M4.1)
##  - M5.2 slingshot pull: while `pull_enabled` says a pull-powered weapon is
##    armed (picked, wave running), a press that STARTS inside the core zone
##    (within `pull_core_frac` of the planet radius, at least `pull_core_min_px`)
##    and moves past the tap threshold is a pull, not a grab: its length sets
##    the power (full at `pull_full_px`), `pull_changed` follows it, and the
##    release fires sim.fire_weapon(0, power) (`pull_released`). A release
##    below `pull_min_power` cancels (`pull_cancelled`), so sliding back to the
##    core is "never mind". A press that starts outside the core zone spins the
##    planet as before; a press in the core that does not move is still a tap;
##    a second finger cancels the pull into a pinch.
## Commands go straight to the sim; everything else is a signal for Game.

signal tapped(screen_pos: Vector2)
signal long_pressed(screen_pos: Vector2)
signal double_tapped(screen_pos: Vector2)
signal zoom_requested(factor: float, screen_pos: Vector2)
signal pinch_ended
signal view_step_requested(direction: int)
signal debug_toggled
## M2.3: C toggles the codex, Escape closes it (keyboard path of the "?" button).
signal codex_toggled
signal codex_close_requested
## M2.1: keyboard path of "Build above": +1 from the selected ground building to
## the elevated slot above it, -1 from an elevated site back to its foundation.
signal layer_step_requested(direction: int)
## M4.1: keyboard paths of the view button (Build -> Watch -> Map) and of Map.
signal view_cycle_requested
signal map_toggle_requested
## M5.2: the slingshot pull (power in [0, 1], finger on screen).
signal pull_changed(power: float, screen_pos: Vector2)
signal pull_released(power: float)
signal pull_cancelled
## Touch pass: keyboard path of the pause button (P).
signal pause_requested
## Touch pass: a finger is down and still (may become a tap) at `screen_pos`;
## `down` false once it lifts, moves into a drag or a second finger lands.
signal press_changed(screen_pos: Vector2, down: bool)

const PHASE_INTERMISSION: int = 0

var sim: Node
## Returns true when a screen position is over interactive HUD (touch is ignored).
var ui_blocker: Callable = Callable()
## Used instead of the viewport size when set (tests).
var viewport_size_override: Vector2 = Vector2.ZERO

## Planet centre and radius on screen, kept up to date by Game every frame.
var planet_centre: Vector2 = Vector2(640.0, 360.0)
var planet_radius_px: float = 200.0
## Finger angular speed (deg/s) that maps to full rotate input, and the input gain.
var grab_full_speed_deg: float = 90.0
var grab_gain: float = 1.0
## Smoothing rate (1/s) of the finger angular speed estimate.
var grab_smoothing: float = 30.0
## Trackpad magnify: accumulated factor that counts as one view step.
var magnify_step: float = 1.15
var tap_max_px: float = 18.0
var double_tap_seconds: float = 0.3
var double_tap_px: float = 56.0
var long_press_seconds: float = 0.5
var wheel_step: float = 1.2

## M5.2: returns true while a drag from the core should pull the weapon.
var pull_enabled: Callable = Callable()
var pull_core_frac: float = 0.5
var pull_core_min_px: float = 44.0
## Pull length (px) for full power: max of this and the planet radius.
var pull_full_px: float = 160.0
var pull_min_power: float = 0.1
## True while a pull is in progress; its power and the finger position.
var pulling: bool = false
var pull_power: float = 0.0
var pull_point: Vector2 = Vector2.ZERO

## Taps since the run started (debug overlay: taps/min).
var tap_count: int = 0

var _time: float = 0.0
var _touches: Dictionary[int, Vector2] = {}
var _primary: int = -1
var _start: Vector2 = Vector2.ZERO
var _start_time: float = 0.0
var _moved: bool = false
var _grabbing: bool = false
var _grab_last: Vector2 = Vector2.ZERO
var _grab_accum: float = 0.0
var _grab_rate: float = 0.0
var _magnify_accum: float = 1.0
var _long_fired: bool = false
var _pinch_distance: float = 0.0
var _last_tap_time: float = -100.0
var _last_tap_pos: Vector2 = Vector2.ZERO
var _drag_value: float = 0.0
var _button_value: float = 0.0
var _keys: Dictionary[int, bool] = {}
var _sent_rotate: float = 0.0
var _pull_candidate: bool = false


func configure(config: ClientConfig) -> void:
	grab_full_speed_deg = config.num("input", "grabFullSpeedDegPerSec", grab_full_speed_deg)
	grab_gain = config.num("input", "grabGain", grab_gain)
	grab_smoothing = config.num("input", "grabSmoothing", grab_smoothing)
	magnify_step = config.num("input", "magnifyStep", magnify_step)
	tap_max_px = config.num("input", "tapMaxPx", tap_max_px)
	double_tap_seconds = config.num("input", "doubleTapSeconds", double_tap_seconds)
	double_tap_px = config.num("input", "doubleTapPx", double_tap_px)
	long_press_seconds = config.num("input", "longPressSeconds", long_press_seconds)
	pull_core_frac = config.num("input", "pullCoreFrac", pull_core_frac)
	pull_full_px = config.num("input", "pullFullPx", pull_full_px)
	wheel_step = config.num("input", "wheelStep", wheel_step)


func _process(delta: float) -> void:
	advance(delta)


func _unhandled_input(event: InputEvent) -> void:
	handle_event(event)


## Advances the gesture clock (long-press detection). Public so tests can step it.
func advance(delta: float) -> void:
	_time += delta
	if (_primary >= 0 and not _moved and not _long_fired and _touches.size() == 1
			and _time - _start_time >= long_press_seconds):
		_long_fired = true
		long_pressed.emit(_start)
	if _grabbing and delta > 0.0:
		var raw: float = _grab_accum / delta
		_grab_accum = 0.0
		_grab_rate = lerpf(_grab_rate, raw, 1.0 - exp(-grab_smoothing * delta))
		var full: float = deg_to_rad(maxf(grab_full_speed_deg, 1.0))
		_set_drag(snappedf(clampf(_grab_rate * grab_gain / full, -1.0, 1.0), 0.02))


## Entry point for every input event. Public so tests can feed events directly.
func handle_event(event: InputEvent) -> void:
	if event is InputEventScreenTouch:
		var touch: InputEventScreenTouch = event
		if touch.pressed:
			_touch_down(touch.index, touch.position)
		else:
			_touch_up(touch.index, touch.position)
	elif event is InputEventScreenDrag:
		var drag: InputEventScreenDrag = event
		_touch_move(drag.index, drag.position)
	elif event is InputEventMouseButton:
		var button: InputEventMouseButton = event
		if button.pressed and button.button_index == MOUSE_BUTTON_WHEEL_UP:
			view_step_requested.emit(1)
		elif button.pressed and button.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			view_step_requested.emit(-1)
	elif event is InputEventMagnifyGesture:
		var magnify: InputEventMagnifyGesture = event
		_magnify_accum *= magnify.factor
		if _magnify_accum >= magnify_step:
			_magnify_accum = 1.0
			view_step_requested.emit(1)
		elif _magnify_accum <= 1.0 / magnify_step:
			_magnify_accum = 1.0
			view_step_requested.emit(-1)
	elif event is InputEventKey:
		_key(event as InputEventKey)


## Held rotate buttons (HUD) feed the same rotate_input command. v in [-1, 1].
func set_button_rotation(v: float) -> void:
	_button_value = clampf(v, -1.0, 1.0)
	_send_rotate()


func taps_per_minute() -> float:
	return float(tap_count) * 60.0 / maxf(_time, 1.0)


func reset_stats() -> void:
	tap_count = 0
	_time = 0.0
	_start_time = 0.0
	_last_tap_time = -100.0


func _touch_down(index: int, pos: Vector2) -> void:
	if ui_blocker.is_valid() and bool(ui_blocker.call(pos)):
		return
	_touches[index] = pos
	if _touches.size() == 1:
		_primary = index
		_start = pos
		_start_time = _time
		_moved = false
		_long_fired = false
		_end_grab()
		_pull_candidate = in_pull_zone(pos) and pull_enabled.is_valid() and bool(pull_enabled.call())
		press_changed.emit(pos, true)
	else:
		press_changed.emit(pos, false)
		# A second finger turns the gesture into a pinch.
		_primary = -1
		_end_grab()
		_cancel_pull()
		_pinch_distance = _pinch_span()


func _touch_move(index: int, pos: Vector2) -> void:
	if not _touches.has(index):
		return
	_touches[index] = pos
	if _touches.size() >= 2:
		var span: float = _pinch_span()
		if _pinch_distance > 1.0 and span > 1.0:
			zoom_requested.emit(span / _pinch_distance, _pinch_centre())
		_pinch_distance = span
		return
	if index != _primary:
		return
	var offset: Vector2 = pos - _start
	if offset.length() > tap_max_px:
		if not _moved:
			press_changed.emit(pos, false)
		_moved = true
	if _moved and _pull_candidate:  # M5.2: a drag from the core pulls, never spins
		pulling = true
		pull_point = pos
		pull_power = pull_power_for(pos)
		pull_changed.emit(pull_power, pos)
		return
	if _moved:
		if not _grabbing:
			# The movement before the drag threshold counts too.
			_grabbing = true
			_grab_last = _start
			_grab_rate = 0.0
		_grab_accum += _angle_step(_grab_last, pos)
		_grab_last = pos


func _touch_up(index: int, pos: Vector2) -> void:
	if not _touches.has(index):
		return
	_touches.erase(index)
	if index != _primary:
		if _touches.size() < 2:
			if _pinch_distance > 0.0:
				pinch_ended.emit()
			_pinch_distance = 0.0
		return
	_primary = -1
	_end_grab()
	press_changed.emit(pos, false)
	if pulling:
		_release_pull(pos)
		return
	_pull_candidate = false
	if not _moved and not _long_fired:
		_tap(pos)


func _tap(pos: Vector2) -> void:
	tap_count += 1
	if (_time - _last_tap_time <= double_tap_seconds
			and pos.distance_to(_last_tap_pos) <= double_tap_px):
		_last_tap_time = -100.0
		double_tapped.emit(pos)
		return
	_last_tap_time = _time
	_last_tap_pos = pos
	tapped.emit(pos)


func _key(key: InputEventKey) -> void:
	if key.echo:
		return
	var code: int = key.physical_keycode if key.physical_keycode != KEY_NONE else key.keycode
	match code:
		KEY_A, KEY_Q, KEY_D, KEY_E:
			_keys[code] = key.pressed
			_send_rotate()
		KEY_SPACE:
			if key.pressed and sim != null and int(sim.get_phase()) == PHASE_INTERMISSION:
				sim.start_wave()
		KEY_QUOTELEFT:
			if key.pressed:
				debug_toggled.emit()
		KEY_C:
			if key.pressed:
				codex_toggled.emit()
		KEY_ESCAPE:
			if key.pressed:
				codex_close_requested.emit()
		KEY_W, KEY_UP:
			if key.pressed:
				layer_step_requested.emit(1)
		KEY_S, KEY_DOWN:
			if key.pressed:
				layer_step_requested.emit(-1)
		KEY_V:
			if key.pressed:
				view_cycle_requested.emit()
		KEY_M:
			if key.pressed:
				map_toggle_requested.emit()
		KEY_P:
			if key.pressed:
				pause_requested.emit()


## M5.2: inside the core zone a press may start a slingshot pull.
func in_pull_zone(pos: Vector2) -> bool:
	return pos.distance_to(planet_centre) <= maxf(planet_radius_px * pull_core_frac, pull_core_min_px)


## M5.2: pull power for the finger at `pos`: its distance from where the
## press started, over the full-pull length.
func pull_power_for(pos: Vector2) -> float:
	var full: float = maxf(pull_full_px, planet_radius_px)
	return clampf(pos.distance_to(_start) / full, 0.0, 1.0)


func _release_pull(pos: Vector2) -> void:
	var power: float = pull_power_for(pos)
	pulling = false
	_pull_candidate = false
	pull_power = 0.0
	if power < pull_min_power:
		pull_cancelled.emit()
		return
	if sim != null:
		sim.fire_weapon(0.0, power)
	pull_released.emit(power)


func _cancel_pull() -> void:
	_pull_candidate = false
	if pulling:
		pulling = false
		pull_power = 0.0
		pull_cancelled.emit()


## Planet rotation (rad) that moving a finger from `a` to `b` asks for: the change
## of its angle around the planet centre. Close to the centre the angle is
## unstable, so there a horizontal drag counts as dragging the planet's top edge.
func _angle_step(a: Vector2, b: Vector2) -> float:
	var ra: Vector2 = a - planet_centre
	var rb: Vector2 = b - planet_centre
	var min_r: float = maxf(planet_radius_px * 0.35, 40.0)
	if ra.length() < min_r or rb.length() < min_r:
		return (b.x - a.x) / maxf(planet_radius_px, 1.0)
	return wrapf(rb.angle() - ra.angle(), -PI, PI)


func _end_grab() -> void:
	_grabbing = false
	_grab_accum = 0.0
	_grab_rate = 0.0
	_set_drag(0.0)


func _set_drag(v: float) -> void:
	_drag_value = v
	_send_rotate()


func _send_rotate() -> void:
	var keys: float = 0.0
	if _keys.get(KEY_D, false) or _keys.get(KEY_E, false):
		keys += 1.0
	if _keys.get(KEY_A, false) or _keys.get(KEY_Q, false):
		keys -= 1.0
	var v: float = clampf(_drag_value + _button_value + keys, -1.0, 1.0)
	if is_equal_approx(v, _sent_rotate):
		return
	_sent_rotate = v
	if sim != null:
		sim.rotate_input(v)


func _pinch_span() -> float:
	var points: Array[Vector2] = _touches.values()
	return points[0].distance_to(points[1]) if points.size() >= 2 else 0.0


func _pinch_centre() -> Vector2:
	var points: Array[Vector2] = _touches.values()
	return (points[0] + points[1]) * 0.5 if points.size() >= 2 else Vector2.ZERO


func _viewport_size() -> Vector2:
	if viewport_size_override != Vector2.ZERO:
		return viewport_size_override
	if is_inside_tree():
		return get_viewport().get_visible_rect().size
	return Vector2(1280.0, 720.0)
