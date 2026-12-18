class_name Autoplay
extends RefCounted
## Playtest bot for screenshots and smoke tests (`--play=sensible|towers|lens|focus|none`;
## M2.6 `lens` = sensible with the Sun Lens as its second tower; M2.11 `focus` =
## towers on bent mounts that cross over each lane, Sun Lenses on the second lane;
## M4.4 `siege` = sensible that saves for a Siege Cannon beside lane A and, during
## waves, turns the planet to keep it on the nearest enemy planet).
## It plays through the SimServer contract only, like a player: builds in the
## intermissions, then starts the wave. A GDScript cousin of the "sensible" bot in
## core/tests/balance_bots.h (without its small turns for light); the balance
## numbers are judged by the core bots, not by this one.

const PHASE_INTERMISSION: int = 0
const LANE_SPREAD: Array[int] = [0, 1, -1, 2, -2, 3]
const WANT_A: Array[int] = [1, 1, 1, 1, 2, 2, 3, 3]
const WANT_B: Array[int] = [0, 1, 1, 1, 1, 2, 2, 3]
const WANT_PANELS: Array[int] = [1, 2, 4, 5, 5, 6, 6, 4]
## M2.11 focus formation per lane: slot offset from the lane's slot and mount
## (deg) toward the lane; crossings at about 250-290 from the centre merge.
const FOCUS_SLOTS: Array[int] = [0, 2, -2, 4, -4]
const FOCUS_AIMS: Array[float] = [0.0, -30.0, 30.0, -60.0, 60.0]

var sim: Node
var mode: String = "sensible"
var _gatling: Dictionary = {}
var _cannon: Dictionary = {}
var _lens: Dictionary = {}
var _panel: Dictionary = {}
var _lance: Dictionary = {}  # M2.4: first precision tower, for weak-point waves
var _siege: Dictionary = {}  # M4.4: the first siege tower (fires only at enemy planets)
var _weak_enemies: Dictionary[int, bool] = {}
var _lanes: Array[Array] = []
var _reserved: Dictionary[int, bool] = {}
var _budget: float = 0.0
var _taken: Dictionary[int, bool] = {}
var _towers_bought: int = 0
var _planned_wave: int = -1


func setup(sim_node: Node, play_mode: String) -> void:
	sim = sim_node
	mode = play_mode
	var towers: Array[Dictionary] = []
	for def: Dictionary in sim.get_building_defs():
		if str(def.get("kind", "")) == "panel":
			_panel = def
		elif bool(def.get("siege", false)):  # M4.4: never a lane tower
			if _siege.is_empty():
				_siege = def
		elif bool(def.get("precision", false)):  # M2.4: the Lance is not a lane tower
			if _lance.is_empty():
				_lance = def
		elif str(def.get("kind", "tower")) == "tower":  # M2.10: not shields or supports
			# M2.6: the plain shooters (no beam, slow or pierce); the specialists
			# of batch 1 are left to the player (and --play=lens adds the Sun Lens).
			if int(def.get("projectile_kind", 0)) == 2 and _lens.is_empty():
				_lens = def
			if int(def.get("projectile_kind", 0)) <= 1 and float(def.get("slow", 0.0)) == 0.0 \
					and int(def.get("pierce", 0)) == 0:
				towers.append(def)
	for def: Dictionary in sim.get_enemy_defs():
		if not (def.get("weak_point", {}) as Dictionary).is_empty():
			_weak_enemies[int(def["index"])] = true
	towers.sort_custom(func(x: Dictionary, y: Dictionary) -> bool:
		return float(x.get("cost", 0.0)) < float(y.get("cost", 0.0)))
	# The cheap tower is the bread and butter; the dearer one alternates with it.
	if not towers.is_empty():
		_gatling = towers[0]
	if towers.size() > 1:
		_cannon = towers[1]
	if mode == "lens" and not _lens.is_empty():  # M2.6 screenshots: the dear tower is the Sun Lens
		_cannon = _lens
	# Tower slots under each lane, from the forecast's lane bearings (rotation 0).
	var n: int = sim.get_slot_count()
	var bearings: Array[float] = []
	for wave: Dictionary in sim.get_forecast(64):
		var entries: Array = wave.get("entries", [])
		for entry: Dictionary in entries:
			var bearing: float = float(entry.get("lane_bearing", 0.0))
			if not bearings.has(bearing):
				bearings.append(bearing)
	bearings.sort()
	for bearing: float in bearings:
		var centre: int = roundi(bearing / TAU * float(n))
		var slots: Array[int] = []
		for offset: int in LANE_SPREAD:
			var slot: int = posmod(centre + offset, n)
			slots.append(slot)
			_reserved[slot] = true
		_lanes.append(slots)


## M5.6: take level-up cards (off for the card-panel screenshot).
var pick_cards: bool = true


## Call every step: plans once per intermission and starts the wave.
func act() -> void:
	if mode == "siege":
		_steer_siege()
	if int(sim.get_phase()) != PHASE_INTERMISSION:
		return
	if pick_cards and sim.has_method(&"get_level_state"):  # M5.6: take the first card on offer
		var state: Dictionary = sim.get_level_state()
		var offer: Array = state.get("offer", [])
		if not offer.is_empty():
			sim.pick_card(0)
			return
		if int(state.get("pending", 0)) > 0:
			return  # the offer opens on the next tick
	var wave: int = sim.get_wave_index()
	if wave == _planned_wave:
		return
	_planned_wave = wave
	_budget = sim.get_stardust()
	_taken.clear()
	var buildings: PackedInt32Array = sim.get_slot_buildings()
	for slot: int in buildings.size():
		if buildings[slot] >= 0:
			_taken[slot] = true
	if mode == "sensible" or mode == "lens" or mode == "siege":
		_plan_sensible(wave, buildings)
	elif mode == "towers":
		_plan_towers()
	elif mode == "focus":
		_plan_focus()
	sim.start_wave()


func _plan_towers() -> void:
	if _lanes.size() < 2:
		return
	for i: int in 16:
		var a: bool = _towers_on(_lanes[0]) <= _towers_on(_lanes[1])
		if not _buy_tower(_lanes[0] if a else _lanes[1]):
			break


func _plan_sensible(wave: int, buildings: PackedInt32Array) -> void:
	if _lanes.size() < 2 or _panel.is_empty():
		return
	var n: int = buildings.size()
	var k: int = mini(wave, WANT_A.size() - 1)
	var sun: float = sim.get_sun_bearing()
	var radius: float = maxf(sim.get_planet_radius(), 1.0)
	var half: float = asin(clampf(float(sim.get_beam_width()) / (2.0 * radius), 0.0, 1.0))
	var panel_index: int = int(_panel["index"])
	var gatling_index: int = int(_gatling["index"])
	# Panels and sky guns the sun has left behind are sold.
	for slot: int in n:
		var behind: float = angle_difference(TAU * float(slot) / float(n), sun)
		var stale_panel: bool = buildings[slot] == panel_index and behind > half + deg_to_rad(20.0)
		var stale_gun: bool = (buildings[slot] == gatling_index and not _reserved.has(slot)
			and behind > half)
		if stale_panel or stale_gun:
			sim.sell_building(slot)
			_taken.erase(slot)
	_buy_lance_if_needed(n)
	while _towers_on(_lanes[0]) < WANT_A[k] and _buy_tower(_lanes[0]):
		pass
	while _towers_on(_lanes[1]) < WANT_B[k] and _buy_tower(_lanes[1]):
		pass
	# A shadow caster is forecast: a Gatling under the sun shoots it down.
	var forecast: Array[Dictionary] = sim.get_forecast(1)
	var caster: bool = false
	if not forecast.is_empty():
		var entries: Array = forecast[0].get("entries", [])
		for entry: Dictionary in entries:
			caster = caster or bool(entry.get("shadow_caster", false))
	if caster:
		var gun_slot: int = _nearest_free(sun + deg_to_rad(20.0), deg_to_rad(25.0), n)
		if gun_slot >= 0:
			_buy(gun_slot, _gatling)
	# Light: new panels toward the leading edge of the lit arc.
	var lit: int = 0
	for slot: int in n:
		if buildings[slot] == panel_index and _taken.has(slot):
			if angle_difference(sun, TAU * float(slot) / float(n)) > -half + deg_to_rad(30.0):
				lit += 1
	while lit < WANT_PANELS[k]:
		var slot: int = _nearest_free(sun + half - deg_to_rad(8.0), half, n)
		if slot < 0 or not _buy(slot, _panel):
			break
		lit += 1
	if mode == "siege" and not _buy_siege(n):
		return  # M4.4: bank for the Siege Cannon
	for i: int in 8:
		var a: bool = _towers_on(_lanes[0]) <= _towers_on(_lanes[1])
		if not _buy_tower(_lanes[0] if a else _lanes[1]) and not _buy_tower(_lanes[1] if a else _lanes[0]):
			break


## M4.4: true once a Siege Cannon stands (or none exists to buy); otherwise buys
## it on the free slot pair nearest lane A outside the lane slots, when affordable.
func _buy_siege(n: int) -> bool:
	if _siege.is_empty() or sim.get_slot_buildings().has(int(_siege["index"])):
		return true
	if float(_siege.get("cost", 0.0)) > _budget or _lanes.is_empty():
		return false
	var lane: float = TAU * float(_lanes[0][0]) / float(n)
	var best: int = -1
	var best_off: float = INF
	for slot: int in n:
		var next: int = posmod(slot + 1, n)
		if _taken.has(slot) or _reserved.has(slot) or _taken.has(next) or _reserved.has(next):
			continue
		var off: float = absf(angle_difference(lane, TAU * (float(slot) + 0.5) / float(n)))
		if off < best_off:
			best_off = off
			best = slot
	if best < 0 or not _buy(best, _siege):
		return false
	_taken[posmod(best + 1, n)] = true
	return true


## M4.4: during a wave, while no enemy is near the planet, turn so the Siege
## Cannon points at the nearest enemy planet; otherwise back to rotation 0, where
## the lane towers face their lanes.
func _steer_siege() -> void:
	if int(sim.get_phase()) != 1 or not sim.has_method(&"get_siege_hint"):
		return
	var hint: Dictionary = sim.get_siege_hint()
	var turn: float = angle_difference(float(sim.get_planet_rotation()), 0.0)
	if bool(hint.get("active", false)) and _calm():
		turn = float(hint.get("turn", 0.0))
	var input: float = clampf(turn / deg_to_rad(25.0), -1.0, 1.0)
	if absf(turn) < deg_to_rad(1.0):
		input = 0.0
	sim.rotate_input(input)


## M2.4: one Lance beside the lane of the first weak-point enemy forecast for
## the coming wave (the bot never turns, so it relies on the spread).
func _buy_lance_if_needed(n: int) -> void:
	if _lance.is_empty():
		return
	var buildings: PackedInt32Array = sim.get_slot_buildings()
	if buildings.has(int(_lance["index"])):
		return
	var forecast: Array[Dictionary] = sim.get_forecast(1)
	if forecast.is_empty():
		return
	var entries: Array = forecast[0].get("entries", [])
	for entry: Dictionary in entries:
		if _weak_enemies.has(int(entry.get("enemy", -1))):
			var bearing: float = float(entry.get("lane_bearing", 0.0))
			var slot: int = _nearest_free(bearing - TAU / float(n), deg_to_rad(25.0), n)
			if slot >= 0:
				_buy(slot, _lance)
			return


## M2.11: the focus formation on every lane, lane by lane; on the second lane
## the two first leaning towers are Sun Lenses (their beams merge).
func _plan_focus() -> void:
	var n: int = sim.get_slot_count()
	for k: int in FOCUS_SLOTS.size():
		for lane: int in _lanes.size():
			var centre: int = _lanes[lane][0]
			var slot: int = posmod(centre + FOCUS_SLOTS[k], n)
			var lens: bool = lane == 1 and (k == 1 or k == 2) and not _lens.is_empty()
			var def: Dictionary = _lens if lens else _gatling
			if _taken.has(slot) or def.is_empty() or float(def.get("cost", 0.0)) > _budget:
				continue
			_budget -= float(def.get("cost", 0.0))
			_taken[slot] = true
			sim.place_building(slot, int(def["index"]), deg_to_rad(FOCUS_AIMS[k]))


## No enemy within 330 of the surface (the core bots' rule, bots.cpp siegeRotation).
func _calm() -> bool:
	var reach: float = float(sim.get_planet_radius()) + 330.0
	var buffer: PackedFloat32Array = sim.get_enemy_buffer()
	for i: int in range(0, buffer.size() - 15, 16):
		if Vector2(buffer[i + 3], buffer[i + 7]).length() < reach:
			return false
	return true


func _towers_on(slots: Array) -> int:
	var count: int = 0
	for slot: int in slots:
		if _taken.has(slot):
			count += 1
	return count


func _buy(slot: int, def: Dictionary) -> bool:
	var cost: float = float(def.get("cost", 0.0))
	if def.is_empty() or _taken.has(slot) or cost > _budget:
		return false
	_budget -= cost
	_taken[slot] = true
	sim.place_building(slot, int(def["index"]), 0.0)
	return true


func _buy_tower(slots: Array) -> bool:
	for slot: int in slots:
		if _taken.has(slot):
			continue
		var want: Dictionary = _cannon if (_towers_bought % 2 == 1 and not _cannon.is_empty()) else _gatling
		if _buy(slot, want) or _buy(slot, _gatling):
			_towers_bought += 1
			return true
		return false
	return false


func _nearest_free(local: float, max_off: float, n: int) -> int:
	var best: int = -1
	var best_off: float = max_off
	for slot: int in n:
		if _taken.has(slot) or _reserved.has(slot):
			continue
		var off: float = absf(angle_difference(local, TAU * float(slot) / float(n)))
		if off < best_off:
			best_off = off
			best = slot
	return best
