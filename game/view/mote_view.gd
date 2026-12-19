class_name MoteView
extends Node2D
## Light motes on screen: each living mote is a soft golden spark that pulses
## and fades over its last second; a collected one leaves a short "+3" pop.
## One canvas item draws them all (a handful at most). Reads get_motes() only;
## tap picking (`mote_at`) is in screen pixels so it stays thumb-sized at
## every zoom.

## A tap this close (screen px) to a mote's centre collects it.
const TAP_PX: float = 52.0
const POP_SECONDS: float = 0.9

var sim: Node
## Camera zoom (screen px per world unit), for constant-pixel-size sparks.
var view_zoom: float = 1.0
## Latest get_motes(): [{id, x, y, ttl, life, value}].
var motes: Array = []
var _time: float = 0.0
## Collect pops: [{pos, value, age}].
var _pops: Array[Dictionary] = []


func sync() -> void:
	motes = sim.get_motes() if sim != null and sim.has_method(&"get_motes") else []


func _process(delta: float) -> void:
	_time += delta
	sync()
	for pop: Dictionary in _pops:
		pop["age"] = float(pop["age"]) + delta
	_pops = _pops.filter(func(p: Dictionary) -> bool: return float(p["age"]) < POP_SECONDS)
	queue_redraw()


## Id of the mote within TAP_PX of `world` (screen px through `zoom`), or -1.
func mote_at(world: Vector2, zoom: float) -> int:
	var best: int = -1
	var best_d: float = TAP_PX / maxf(zoom, 0.0001)
	for m: Dictionary in motes:
		var d: float = world.distance_to(Vector2(float(m["x"]), float(m["y"])))
		if d <= best_d:
			best_d = d
			best = int(m["id"])
	return best


## MoteCollected: a "+N" pop where it was.
func on_collected(event: Dictionary) -> void:
	_pops.append({"pos": Vector2(float(event.get("x", 0.0)), float(event.get("y", 0.0))),
		"value": float(event.get("value", 0.0)), "age": 0.0})


func _draw() -> void:
	var px: float = 1.0 / maxf(view_zoom, 0.0001)
	for m: Dictionary in motes:
		var c: Vector2 = Vector2(float(m["x"]), float(m["y"]))
		var fade: float = clampf(float(m["ttl"]), 0.0, 1.0)
		var pulse: float = 0.85 + 0.15 * sin(_time * 6.0 + float(m["id"]))
		var r: float = 13.0 * px * pulse
		draw_circle(c, r * 2.6, Color(Palette.LIT, 0.12 * fade))
		draw_circle(c, r * 1.6, Color(Palette.LIT, 0.25 * fade))
		draw_circle(c, r, Color(Palette.SUN_WARM, 0.95 * fade))
		# A four-point twinkle, so it reads as light, not as an enemy disc.
		for k: int in 2:
			var dir: Vector2 = Vector2.from_angle(_time * 1.5 + k * PI * 0.5) * r * 2.4
			draw_line(c - dir, c + dir, Color(Palette.SUN_WARM, 0.7 * fade), maxf(1.5 * px, 0.5), true)
	var font: Font = ThemeDB.fallback_font
	for pop: Dictionary in _pops:
		var t: float = float(pop["age"]) / POP_SECONDS
		var at: Vector2 = (pop["pos"] as Vector2) + Vector2(0.0, -40.0 * px * t)
		draw_set_transform(at, 0.0, Vector2(px, px))
		draw_string(font, Vector2(-20.0, 0.0), "+%d" % roundi(float(pop["value"])), HORIZONTAL_ALIGNMENT_CENTER,
			40.0, 30, Color(Palette.SUN_WARM, 1.0 - t))
		draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE)
