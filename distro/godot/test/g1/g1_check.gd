# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G1: checks the pixels of a frame that --write-movie wrote.
#   godot --headless --path . --script res://g1_check.gd -- 2d <frame.png>
#   godot --headless --path . --script res://g1_check.gd -- 3d <frame.png> <points.json>
# One line "godot-g1: check <kind> <part> ok|FAIL <found> <wanted>" per part,
# then "godot-g1: check <kind> done ok" (exit 0) or "... done FAIL" (exit 1).
extends SceneTree

const WIDTH := 640
const HEIGHT := 360
# The same places and colours as g1_2d.gd.
const FLAT_2D := {
	"background": [Vector2i(8, 8), Color8(26, 51, 77)],
	"red": [Vector2i(100, 100), Color8(220, 40, 40)],
	"green": [Vector2i(260, 100), Color8(40, 200, 60)],
	"blue": [Vector2i(420, 100), Color8(50, 80, 230)],
	"circle": [Vector2i(560, 100), Color8(250, 250, 250)],
	"line": [Vector2i(320, 280), Color8(250, 200, 0)],
}
# 8-bit steps a flat colour may differ by (sRGB rounding).
const TOLERANCE_2D := 3
const TOLERANCE_3D := 6
const BACKGROUND_3D := Color8(30, 30, 60)
const BOX_3D := Color8(200, 60, 40)

var _failures := 0


func _rgb(c: Color) -> String:
	return "%d,%d,%d" % [c.r8, c.g8, c.b8]


func _near(a: Color, b: Color, steps: int) -> bool:
	return abs(a.r8 - b.r8) <= steps and abs(a.g8 - b.g8) <= steps and abs(a.b8 - b.b8) <= steps


func _report(kind: String, part: String, ok: bool, found: String, wanted: String) -> void:
	if not ok:
		_failures += 1
	print("godot-g1: check %s %s %s %s %s" % [kind, part, "ok" if ok else "FAIL", found, wanted])


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() < 2:
		print("godot-g1: check usage: 2d <frame.png> | 3d <frame.png> <points.json>")
		quit(2)
		return
	var kind: String = args[0]
	var image := Image.load_from_file(args[1])
	if image == null or image.is_empty():
		_report(kind, "frame", false, args[1], "a PNG")
	else:
		image.convert(Image.FORMAT_RGB8)
		# One pixel from the middle, so a blank frame shows at once.
		var middle := _pixel(image, Vector2i(image.get_width() / 2, image.get_height() / 2))
		print("godot-g1: check %s centre %s" % [kind, _rgb(middle)])
		_report(kind, "size", image.get_width() == WIDTH and image.get_height() == HEIGHT,
				"%dx%d" % [image.get_width(), image.get_height()], "%dx%d" % [WIDTH, HEIGHT])
		if kind == "2d":
			_check_2d(image)
		elif kind == "3d" and args.size() >= 3:
			_check_3d(image, args[2])
		else:
			_report(kind, "arguments", false, " ".join(args), "2d or 3d")
	print("godot-g1: check %s done %s" % [kind, "ok" if _failures == 0 else "FAIL"])
	quit(0 if _failures == 0 else 1)


func _pixel(image: Image, at: Vector2i) -> Color:
	at = at.clamp(Vector2i.ZERO, Vector2i(image.get_width() - 1, image.get_height() - 1))
	return image.get_pixelv(at)


func _check_2d(image: Image) -> void:
	for part: String in FLAT_2D:
		var at: Vector2i = FLAT_2D[part][0]
		var wanted: Color = FLAT_2D[part][1]
		var found := _pixel(image, at)
		_report("2d", part, _near(found, wanted, TOLERANCE_2D), _rgb(found), _rgb(wanted))


func _check_3d(image: Image, points_path: String) -> void:
	var points = JSON.parse_string(FileAccess.get_file_as_string(points_path))
	if typeof(points) != TYPE_DICTIONARY:
		_report("3d", "points", false, points_path, "JSON from g1_3d.gd")
		return
	var at := func(part: String) -> Vector2i:
		return Vector2i(int(points[part][0]), int(points[part][1]))

	# Every place inside the frame and no two the same: (0, 0) everywhere
	# means g1_3d.gd took them before the camera was in the scene.
	var seen := {}
	var places_ok := true
	for part in ["background", "box", "sphere", "shadow", "lit"]:
		if not points.has(part):
			places_ok = false
			continue
		var point: Vector2i = at.call(part)
		if point.x < 0 or point.y < 0 or point.x >= image.get_width() or point.y >= image.get_height() or seen.has(point):
			places_ok = false
		seen[point] = true
	_report("3d", "points", places_ok, JSON.stringify(points), "5 different places inside the frame")
	if not places_ok:
		return

	var background := _pixel(image, at.call("background"))
	_report("3d", "background", _near(background, BACKGROUND_3D, TOLERANCE_3D), _rgb(background), _rgb(BACKGROUND_3D))

	var box := _pixel(image, at.call("box"))
	_report("3d", "box", _near(box, BOX_3D, TOLERANCE_3D), _rgb(box), _rgb(BOX_3D))

	# The lit sphere: bright, and not the background.
	var sphere := _pixel(image, at.call("sphere"))
	_report("3d", "sphere", sphere.get_luminance() > 0.4 and not _near(sphere, BACKGROUND_3D, 40),
			_rgb(sphere), "lit, not the background")

	# Its shadow on the ground: clearly darker than lit ground at the same
	# distance.
	var shadow := _pixel(image, at.call("shadow"))
	var lit := _pixel(image, at.call("lit"))
	_report("3d", "shadow", lit.get_luminance() - shadow.get_luminance() > 0.12 and not _near(lit, BACKGROUND_3D, 40),
			"%s against %s" % [_rgb(shadow), _rgb(lit)], "darker than lit ground")
