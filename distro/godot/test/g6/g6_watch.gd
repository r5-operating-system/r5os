# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G6: watches "Platformer 3D", one of Godot's own demo games, exported
# on Linux, while the host plays it. run-g6.sh adds this script as an
# autoload through an override.cfg next to the game's .pck (Godot reads
# that file for a --main-pack), so the game itself is not changed. Every
# step asks the host for keys and screendumps with a line
# "godot-g6: ask ..." (answered by scripts/godot-g2-drive.py --prefix
# godot-g6) and ends with "godot-g6: <step> ok|FAIL <what it saw>". The
# last line is "godot-g6: done ok" or "godot-g6: done FAIL <n>".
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
	print("godot-g6: %s %s %s" % [step, "ok" if ok else "FAIL", saw])


# Waits until the check is true or the time is up; true when it became true.
func _until(check: Callable, seconds: float = 10.0) -> bool:
	var left := seconds
	while left > 0:
		if check.call():
			return true
		await _wait(0.1)
		left -= 0.1
	return check.call()


func _run() -> void:
	var tree := get_tree()
	var loaded := await _until(func(): return tree.current_scene != null and tree.current_scene.has_node("Player"), 60.0)
	var game := tree.current_scene
	print("godot-g6: game %s renderer %s driver %s adapter %s window %s physics %s" % [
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
	print("godot-g6: fps %.1f coins %d enemies %d" % [
		Engine.get_frames_per_second(), player.get("coins"),
		game.get_node("Enemies").get_child_count()])
	_ask("shot g6-start")
	await _wait(SETTLE)

	# The up arrow is "move_forward": the robot walks away from the camera.
	var before := player.global_position
	_ask("hold up 1500")
	await _wait(3.0)
	var after := player.global_position
	var walked := Vector2(after.x - before.x, after.z - before.z).length()
	_result("move", walked > 0.5, "walked %.2f m from %s to %s" % [walked, before, after])
	_ask("shot g6-moved")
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

	print("godot-g6: fps %.1f coins %d" % [Engine.get_frames_per_second(), player.get("coins")])
	_finish()


func _finish() -> void:
	print("godot-g6: done %s" % ("ok" if _failures == 0 else "FAIL %d" % _failures))
	_ask("done")
	await _wait(0.5)
	get_tree().quit(0 if _failures == 0 else 1)
