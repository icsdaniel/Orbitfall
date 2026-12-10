extends GdUnitTestSuite
## M3.1: the in-engine stress scene. SimServer.start_stress runs a core_bench
## load (core/stress) instead of a game run, holds it between ticks, and a
## normal new_run ends it.


func test_start_stress_holds_the_load_and_new_run_ends_it() -> void:
	if not Game.real_sim_available():
		return
	var server: SimServer = auto_free(SimServer.new())
	add_child(server)
	assert_array(server.load_content("res://content")).is_empty()
	var names: PackedStringArray = server.get_stress_scenarios()
	assert_array(Array(names)).contains_exactly(["100k-enemies", "500k-projectiles", "mixed-late-game"])
	assert_bool(server.start_stress("100k-enemies", 3)).is_true()
	server.step_ticks(3)
	assert_int(server.get_enemy_count()).is_greater_equal(90000)
	assert_str(str(server.get_debug_stats().get("stress", ""))).is_equal("100k-enemies")
	assert_int(server.get_phase()).is_equal(1)  # always mid-wave, the planet never falls
	assert_array(server.drain_events()).is_empty()  # a stress run forwards no events
	server.new_run(3)
	assert_str(str(server.get_debug_stats().get("stress", ""))).is_equal("")
	assert_int(server.get_enemy_count()).is_equal(0)


func test_unknown_stress_scenario_is_refused() -> void:
	if not Game.real_sim_available():
		return
	var server: SimServer = auto_free(SimServer.new())
	add_child(server)
	assert_array(server.load_content("res://content")).is_empty()
	assert_bool(server.start_stress("a-million-ducks", 1)).is_false()
	assert_str(str(server.get_debug_stats().get("stress", ""))).is_equal("")
