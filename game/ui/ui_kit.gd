class_name UiKit
extends RefCounted
## Small factory helpers so the HUD is built in code with consistent, thumb-sized
## placeholder widgets (touch targets >= 48 px).

const MIN_TOUCH: float = 56.0
## Touch pass: smallest font sizes for gameplay text on a phone (about 2 mm
## and 2.3 mm tall at 720 px = 68 mm). Debug panels are exempt.
const FONT_SECONDARY: int = 20
const FONT_PRIMARY: int = 24

## Touch pass: set by `--touch` (screenshots, tests) to force the phone look.
static var force_touch: bool = false


## True on a phone or tablet (native or a mobile browser): the HUD then drops
## keyboard hints ("[1]", "X", "R") that mean nothing without a keyboard.
static func touch_device() -> bool:
	return force_touch or OS.has_feature("mobile") or OS.has_feature("web_android") \
		or OS.has_feature("web_ios")


## `hint` with a keyboard, "" on a touch device.
static func key_hint(hint: String) -> String:
	return "" if touch_device() else hint


static func panel_style(bg: Color = Palette.PANEL_BG) -> StyleBoxFlat:
	var style: StyleBoxFlat = StyleBoxFlat.new()
	style.bg_color = bg
	style.set_corner_radius_all(8)
	style.set_content_margin_all(10.0)
	style.border_color = Color(1.0, 1.0, 1.0, 0.12)
	style.set_border_width_all(1)
	return style


static func panel() -> PanelContainer:
	var p: PanelContainer = PanelContainer.new()
	p.add_theme_stylebox_override(&"panel", panel_style())
	return p


static func label(text: String, size: int = 22, color: Color = Palette.TEXT) -> Label:
	var l: Label = Label.new()
	l.text = text
	l.add_theme_font_size_override(&"font_size", size)
	l.add_theme_color_override(&"font_color", color)
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return l


static func button(text: String, min_size: Vector2, bg: Color = Color(0.20, 0.26, 0.40)) -> Button:
	var b: Button = Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(maxf(min_size.x, MIN_TOUCH), maxf(min_size.y, MIN_TOUCH))
	b.focus_mode = Control.FOCUS_NONE
	b.add_theme_font_size_override(&"font_size", 24)
	for state: StringName in [&"normal", &"hover", &"pressed", &"disabled"]:
		var style: StyleBoxFlat = panel_style(bg)
		if state == &"hover":
			style.bg_color = bg.lightened(0.12)
		elif state == &"pressed":
			style.bg_color = bg.lightened(0.3)
		elif state == &"disabled":
			style.bg_color = Color(bg.darkened(0.5), 0.7)
		b.add_theme_stylebox_override(state, style)
	return b


## True while any node of the "modal" group (card offer, skill tree, loadout)
## is visible: they own the number keys then.
static func modal_open(tree: SceneTree) -> bool:
	if tree == null:
		return false
	for node: Node in tree.get_nodes_in_group(&"modal"):
		if node is CanvasItem and (node as CanvasItem).is_visible_in_tree():
			return true
	return false
