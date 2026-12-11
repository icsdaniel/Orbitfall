class_name SiegeAssist
extends WeakPointAssist
## M4.4 aim assist for the Siege Cannon, in the M2.4 style: while a Siege Cannon
## stands and an enemy planet lives, an arc with an arrowhead from the cannon to
## the planet's bearing on the rim and "< 23°" / "23° >" (the rotate buttons);
## green "LOCKED" while the planet is inside the cannon's arc (it fires). Also
## draws the shells in flight (one canvas item for all of them, no node per shell):
## a bright dot with a short tracer.
## Reads SimServer.get_siege_hint() and get_siege_shells() only.

const SHELL: Color = Color(1.0, 0.62, 0.22)

## Latest shells: x, y, vx, vy per shell.
var shells: PackedFloat32Array = PackedFloat32Array()


func sync() -> void:
	if sim == null:
		return
	radius = float(sim.get_planet_radius())
	if sim.has_method(&"get_siege_hint"):
		hint = sim.get_siege_hint()
		shells = sim.get_siege_shells()
	else:
		hint = {"active": false}
		shells = PackedFloat32Array()


func is_lined_up() -> bool:
	return is_active() and bool(hint.get("locked", false))


func label_text() -> String:
	if not is_active():
		return ""
	if is_lined_up():
		return "LOCKED"
	var deg: int = turn_degrees()
	return "%d° >" % deg if deg > 0 else "< %d°" % -deg


func _draw() -> void:
	var px: float = 1.0 / maxf(view_zoom, 0.01)
	for i: int in range(0, shells.size() - 3, 4):
		var pos: Vector2 = Vector2(shells[i], shells[i + 1])
		var vel: Vector2 = Vector2(shells[i + 2], shells[i + 3])
		var tail: Vector2 = pos - vel.normalized() * maxf(60.0, 26.0 * px)
		draw_line(tail, pos, Color(SHELL, 0.45), 4.0 * px, true)
		draw_circle(pos, maxf(7.0, 5.0 * px), SHELL)
	super._draw()
