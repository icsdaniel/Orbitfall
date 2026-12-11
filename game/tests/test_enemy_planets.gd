extends ClientTestBase
## M4.2: enemy planets through the real SimServer binding: the getters of the
## Map view contract (get_enemy_planets, get_sector_radius, get_beam_dimming),
## debug damage (shield first, then HP), the EnemyPlanetDestroyed event and the
## beam coming back, and runs without a sector.

const PLANET_KEYS: Array[String] = [
	"index", "id", "name", "x", "y", "radius", "hp", "hp_max", "shield", "shield_max", "alive",
	"lane", "dim", "color_key", "favored",
]


func _wave_set(server: SimServer, id: String) -> int:
	return Array(server.get_wave_sets()).find(id)


func _server(wave_set_id: String) -> SimServer:
	var server: SimServer = auto_free(SimServer.new())
	assert_array(server.load_content("res://content")).is_empty()
	var index: int = _wave_set(server, wave_set_id)
	assert_int(index).is_greater_equal(0)
	server.new_run(5, index)
	server.step_ticks(1)
	return server


func test_no_sector_in_the_m1_run() -> void:
	var server: SimServer = _server("m1")
	assert_int(server.get_enemy_planets().size()).is_equal(0)
	assert_float(server.get_sector_radius()).is_equal(0.0)
	assert_float(server.get_beam_dimming()).is_equal(1.0)


func test_m4_sector_lists_two_planets_on_the_lanes() -> void:
	var server: SimServer = _server("m4_sector")
	var planets: Array[Dictionary] = server.get_enemy_planets()
	assert_int(planets.size()).is_equal(2)
	var far: float = 0.0
	for i: int in planets.size():
		var p: Dictionary = planets[i]
		for key: String in PLANET_KEYS:
			assert_bool(p.has(key)).override_failure_message("missing " + key).is_true()
		assert_int(int(p["index"])).is_equal(i)
		assert_int(int(p["lane"])).is_equal(i)
		assert_bool(bool(p["alive"])).is_true()
		assert_float(float(p["hp"])).is_equal(float(p["hp_max"]))
		assert_float(float(p["shield"])).is_equal(float(p["shield_max"]))
		assert_bool(p["favored"] is PackedStringArray).is_true()
		assert_str(str(p["color_key"])).starts_with("enemy_planet.")
		var dist: float = Vector2(float(p["x"]), float(p["y"])).length()
		assert_float(dist).is_greater(600.0)
		far = maxf(far, dist + float(p["radius"]))
	assert_str(str(planets[0]["id"])).is_equal("forge")
	assert_str(str(planets[1]["id"])).is_equal("hive")
	assert_float(server.get_sector_radius()).is_equal_approx(far, 0.01)
	assert_float(server.get_beam_dimming()).is_equal_approx(0.7225, 0.0001)


func test_debug_damage_kills_a_planet_and_restores_its_light() -> void:
	var server: SimServer = _server("m4_sector")
	var strength_before: float = server.get_beam_strength()
	var forge: Dictionary = server.get_enemy_planets()[0]
	var shield: float = float(forge["shield_max"])
	# M4.5: the Forge's shell scales every hit while it is up (x0.5 above half HP).
	var shell: float = float(forge.get("shell_mult", 1.0))
	server.debug_damage_enemy_planet(0, (shield + 10.0) / shell)
	server.step_ticks(1)
	forge = server.get_enemy_planets()[0]
	assert_float(float(forge["shield"])).is_equal(0.0)
	assert_float(float(forge["hp"])).is_equal_approx(float(forge["hp_max"]) - 10.0, 0.001)
	assert_bool(bool(forge["alive"])).is_true()
	server.drain_events()
	server.debug_damage_enemy_planet(0, 100000.0)
	server.step_ticks(2)
	var destroyed: int = 0
	for e: Dictionary in server.drain_events():
		if str(e["type"]) == "EnemyPlanetDestroyed":
			destroyed += 1
			assert_int(int(e["a"])).is_equal(0)
	assert_int(destroyed).is_equal(1)
	forge = server.get_enemy_planets()[0]
	assert_bool(bool(forge["alive"])).is_false()
	assert_float(server.get_beam_dimming()).is_equal_approx(0.85, 0.0001)
	assert_float(server.get_beam_strength()).is_equal_approx(strength_before / 0.85, 0.0001)
	assert_int(server.get_phase()).is_equal(0)  # no win yet (M4.4)
