class_name ActivesController
extends RefCounted
## M5.3 tower actives on the client: feeds the HUD quick-bar and the planet's
## cooldown rings from the snapshot (get_site_actives + site flags), and sends
## ActivateBuilding for a quick-bar entry, a number key or a tap on the tower
## (Watch view). Never simulates: the sim owns cooldowns and refuses early taps.

var sim: Node
var planet_view: PlanetView
var bar: QuickBar
## Site -> the cooldown it started from (BuildingActivated's value, else the
## largest value seen), so the rings fill whatever upgrades did to it.
var _full: Dictionary[int, float] = {}


func _init(sim_node: Node, view: PlanetView, quick_bar: QuickBar) -> void:
	sim = sim_node
	planet_view = view
	bar = quick_bar
	bar.activate_requested.connect(activate)


## True when the building anchored on `site` has an active.
func has_active(site: int) -> bool:
	if site < 0:
		return false
	return bool(planet_view.building_def(planet_view.site_building(site)).get("has_active", false))


## Fires the active of the building covering `site` (any slot of its footprint).
func activate(site: int) -> void:
	if site >= 0 and sim.has_method(&"activate_building"):
		sim.activate_building(site)


## BuildingActivated (from Game's event pump): the exact cooldown it started.
func on_activated(event: Dictionary) -> void:
	var value: float = float(event.get("value", 0.0))
	if value > 0.0:
		_full[int(event.get("a", -1))] = value


## Watch view tap: fires the active of the tower under the tap. Returns true
## when the tap hit such a tower (the caller then does nothing else).
func tap_site(site: int) -> bool:
	var owner: int = planet_view.site_owner(site)
	if not has_active(owner):
		return false
	activate(owner)
	return true


## One state per built tower with an active, in ring order (ground slots,
## then elevated), as QuickBar.show_states takes them.
func states() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	if not sim.has_method(&"get_site_actives"):
		return out
	var actives: PackedFloat32Array = sim.get_site_actives()
	var mult: float = float(sim.get_light_charge_mult()) if sim.has_method(&"get_light_charge_mult") else 2.0
	var progress: Dictionary[int, float] = {}
	for site: int in planet_view.site_buildings.size():
		if planet_view.site_owner(site) != site or not has_active(site) or 2 * site + 1 >= actives.size():
			continue
		var def: Dictionary = planet_view.building_def(planet_view.site_building(site))
		var cooldown: float = actives[2 * site]
		var full: float = maxf(_full.get(site, 0.0), cooldown)
		if full <= 0.0:
			full = float((def.get("active", {}) as Dictionary).get("cooldown", 1.0))
		_full[site] = full
		var flags: int = planet_view.site_flags[site] if site < planet_view.site_flags.size() else 0
		var state: Dictionary = {
			"site": site, "name": str((def.get("active", {}) as Dictionary).get("name", "")),
			"shape": Palette.shape_of(def.get("shape", 0)),
			"color": Palette.color_of(def.get("color", Color.WHITE)),
			"cooldown": cooldown, "full": full, "running": actives[2 * site + 1],
			"lit": (flags & PlanetView.FLAG_LIT) != 0, "shaded": (flags & PlanetView.FLAG_SHADED) != 0,
			"light_mult": mult,
		}
		progress[site] = 1.0 - clampf(cooldown / maxf(full, 0.001), 0.0, 1.0)
		out.append(state)
	planet_view.active_charge = progress
	return out


## Pushes the current states into the bar; `keys` enables its number keys.
func refresh(keys: bool) -> void:
	bar.keys_enabled = keys
	bar.show_states(states())
