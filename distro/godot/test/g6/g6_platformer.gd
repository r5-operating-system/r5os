# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G6: watches "Platformer 3D", one of Godot's own demo games, exported
# on Linux, while the host plays it. run-g6.sh platformer adds this script as an
# autoload through an override.cfg next to the game's .pck (Godot reads
# that file for a --main-pack), so the game itself is not changed. Every
# step asks the host for keys and screendumps with a line
# "godot-g6: ask ..." (answered by scripts/godot-g2-drive.py --prefix
# godot-g6) and ends with "godot-g6: platformer <step> ok|FAIL <what it saw>".
# The last line is "godot-g6: platformer done ok" or "... done FAIL <n>".
extends Node

const SETTLE := 1.0

var _failures := 0


func _ready() -> void:
	_run.call_deferred()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _ask(line: String) -> void:
	print("godot-g6: ask %s" % line)


func _result(step: String, ok: bool, saw: String) -> void:
	if not ok:
		_failures += 1
	print("godot-g6: platformer %s %s %s" % [step, "ok" if ok else "FAIL", saw])


# Waits until the check is true or the time is up; true when it became true.
func _until(check: Callable, seconds: float = 10.0) -> bool:
	var left := seconds
	while left > 0:
		if check.call():
			return true
		await _wait(0.1)
		left -= 0.1
	return check.call()


# Reads the window back: the number of distinct colours over a coarse grid
# (one flat colour means nothing was drawn), and the colours in a small
# square around a point (a model drawn there is not one flat colour).
func _colours(image: Image, step: int) -> int:
	var seen := {}
	for y in range(0, image.get_height(), step):
		for x in range(0, image.get_width(), step):
			seen[image.get_pixel(x, y).to_html(false)] = true
	return seen.size()


func _patch_colours(image: Image, at: Vector2, radius: int) -> int:
	var seen := {}
	for y in range(int(at.y) - radius, int(at.y) + radius + 1, 2):
		for x in range(int(at.x) - radius, int(at.x) + radius + 1, 2):
			if x >= 0 and y >= 0 and x < image.get_width() and y < image.get_height():
				seen[image.get_pixel(x, y).to_html(false)] = true
	return seen.size()


func _frame() -> Image:
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


func _robot_drawn(game: Node, player: Node3D) -> void:
	var image: Image = await _frame()
	var colours := _colours(image, 8)
	var camera := game.get_viewport().get_camera_3d()
	var on_screen := camera != null and not camera.is_position_behind(player.global_position)
	var at := camera.unproject_position(player.global_position + Vector3(0, 0.6, 0)) if on_screen else Vector2(-1, -1)
	var inside := Rect2(Vector2.ZERO, Vector2(image.get_size())).has_point(at)
	var patch := _patch_colours(image, at, 12) if inside else 0
	_result("drawn", colours >= 16 and inside and patch >= 4,
			"%d colours, robot at %s on screen %s, %d colours around it" % [colours, at, inside, patch])


func _run() -> void:
	var tree := get_tree()
	var loaded := await _until(func(): return tree.current_scene != null and tree.current_scene.has_node("Player"), 60.0)
	var game := tree.current_scene
	print("godot-g6: platformer game %s renderer %s driver %s adapter %s window %s physics %s" % [
		ProjectSettings.get_setting("application/config/name"),
		RenderingServer.get_current_rendering_method(),
		RenderingServer.get_current_rendering_driver_name(),
		RenderingServer.get_video_adapter_name(),
		DisplayServer.window_get_size(),
		ProjectSettings.get_setting("physics/3d/physics_engine")])
	_result("loaded", loaded, str(game.name) if game else "no main scene")
	if not loaded:
		_finish()
		return

	var player: CharacterBody3D = game.get_node("Player")
	# The player falls onto the stage at the start (Jolt Physics).
	var landed := await _until(func(): return player.is_on_floor(), 30.0)
	_result("on floor", landed, "at %s" % player.global_position)
	await _wait(SETTLE * 2)
	print("godot-g6: platformer fps %.1f coins %d enemies %d" % [
		Engine.get_frames_per_second(), player.get("coins"),
		game.get_node("Enemies").get_child_count()])
	await _robot_drawn(game, player)
	_ask("shot g6-platformer-title")
	await _wait(SETTLE)

	# The up arrow is "move_forward": the robot walks away from the camera.
	var before := player.global_position
	_ask("hold up 1500")
	await _wait(3.0)
	var after := player.global_position
	var walked := Vector2(after.x - before.x, after.z - before.z).length()
	_result("move", walked > 0.5, "walked %.2f m from %s to %s" % [walked, before, after])
	_ask("shot g6-platformer-playing")
	await _wait(SETTLE)

	# Space is "jump"; held for a moment so the physics step sees it.
	await _until(func(): return player.is_on_floor(), 5.0)
	var floor_y := player.global_position.y
	var top := [floor_y]
	_ask("hold spc 400")
	var watch_jump := func():
		top[0] = maxf(top[0], player.global_position.y)
		return false
	await _until(watch_jump, 3.0)
	_result("jump", top[0] > floor_y + 0.5, "from y %.2f to %.2f" % [floor_y, top[0]])
	await _until(func(): return player.is_on_floor(), 5.0)
	await _robot_drawn(game, player)
	# QEMU has no game controller to send; the controller waits for hardware.
	print("godot-g6: platformer controller not tested (QEMU sends none) joypads %s" % [Input.get_connected_joypads()])

	print("godot-g6: platformer fps %.1f coins %d" % [Engine.get_frames_per_second(), player.get("coins")])
	_finish()


func _finish() -> void:
	print("godot-g6: platformer done %s" % ("ok" if _failures == 0 else "FAIL %d" % _failures))
	_ask("done")
	await _wait(0.5)
	get_tree().quit(0 if _failures == 0 else 1)
