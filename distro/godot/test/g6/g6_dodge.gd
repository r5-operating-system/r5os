# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G6: watches "Dodge the Creeps", a game exported elsewhere, while the
# host plays it. run-g6.sh dodge adds this script as an autoload through an
# override.cfg next to the game's .pck (Godot reads that file for a
# --main-pack), so the game itself is not changed. Every step asks the host
# for keys and screendumps with a line "godot-g6: ask ..." (answered by
# scripts/godot-g2-drive.py --prefix godot-g6) and ends with
# "godot-g6: dodge <step> ok|FAIL <what it saw>". The last line is
# "godot-g6: dodge done ok" or "godot-g6: dodge done FAIL <n>".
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
	print("godot-g6: dodge %s %s %s" % [step, "ok" if ok else "FAIL", saw])


# Waits until the check is true or the time is up; true when it became true.
func _until(check: Callable, seconds: float = 10.0) -> bool:
	var left := seconds
	while left > 0:
		if check.call():
			return true
		await _wait(0.1)
		left -= 0.1
	return check.call()


func _mobs(main: Node) -> int:
	var count := 0
	for child in main.get_children():
		if child is RigidBody2D:
			count += 1
	return count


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


func _run() -> void:
	var tree := get_tree()
	var loaded := await _until(func(): return tree.current_scene != null and tree.current_scene.has_node("HUD"), 30.0)
	var main := tree.current_scene
	print("godot-g6: dodge game %s renderer %s driver %s adapter %s window %s" % [
		ProjectSettings.get_setting("application/config/name"),
		RenderingServer.get_current_rendering_method(),
		RenderingServer.get_current_rendering_driver_name(),
		RenderingServer.get_video_adapter_name(),
		DisplayServer.window_get_size()])
	_result("loaded", loaded, str(main.name) if main else "no main scene")
	if not loaded:
		_finish()
		return

	var hud := main.get_node("HUD")
	var player: Node2D = main.get_node("Player")
	await _wait(SETTLE * 2)
	_result("title", hud.get_node("StartButton").visible and not player.visible,
			"message '%s'" % str(hud.get_node("MessageLabel").text).c_escape())
	var image: Image = await _frame()
	var colours := _colours(image, 8)
	_result("drawn", colours >= 4, "%d colours on the title screen" % colours)
	_ask("shot g6-dodge-title")
	await _wait(SETTLE)

	# Enter is the game's start_game action, the Start button's shortcut.
	_ask("key ret")
	var started := await _until(func(): return player.visible and not hud.get_node("StartButton").visible, 10.0)
	_result("start", started, "player %s at %s" % [player.visible, player.position])

	# The StartTimer (2 s) starts the mobs and the score.
	var playing := await _until(func(): return _mobs(main) > 0 and main.get("score") != null and int(main.get("score")) >= 1, 15.0)
	_result("mobs and score", playing, "mobs %d score %s" % [_mobs(main), main.get("score")])
	var music: AudioStreamPlayer = main.get_node("Music")
	print("godot-g6: dodge music playing %s bus %s" % [music.playing, AudioServer.get_output_device()])

	# Right arrow for a second: the player moves right (or stops at the edge).
	var before := player.position
	_ask("hold right 1000")
	await _wait(2.0)
	var after := player.position
	var edge := player.get_viewport_rect().size.x
	_result("move", after.x > before.x + 50 or after.x >= edge - 1, "x %.0f -> %.0f" % [before.x, after.x])
	image = await _frame()
	var at := player.get_global_transform_with_canvas().origin
	var patch := _patch_colours(image, at, 10)
	_result("player drawn", patch >= 3, "%d colours around the player at %s" % [patch, at])
	_ask("shot g6-dodge-playing")
	await _wait(SETTLE)

	# Standing still, a mob hits the player sooner or later; not a failure
	# when it does not, because the mobs are random.
	var hit := await _until(func(): return not player.visible, 60.0)
	print("godot-g6: dodge game over %s score %s" % ["seen" if hit else "not within 60 s", main.get("score")])
	if hit:
		await _wait(SETTLE)
		_ask("shot g6-dodge-game-over")
		await _wait(SETTLE)
	_finish()


func _finish() -> void:
	print("godot-g6: dodge done %s" % ("ok" if _failures == 0 else "FAIL %d" % _failures))
	_ask("done")
	await _wait(0.5)
	get_tree().quit(0 if _failures == 0 else 1)
