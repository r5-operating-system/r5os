# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G1, the window. First the game's own calls (size, position,
# maximised, full screen, minimised), each checked a second later:
# "godot-g1: window api <step> ok|FAIL ...", then "godot-g1: window api done
# ok|FAIL". Then it keeps drawing while run-g1.sh moves the window from
# outside with hey; every change prints "godot-g1: window state ...". The
# close request (hey quit, or the close button) ends it with exit 0.
extends SceneTree

const STEP_SECONDS := 1.0
const TIMEOUT_SECONDS := 180.0
const SIZE := Vector2i(800, 450)

var _failures := 0
var _step := -1
var _wait := 0.0
var _time := 0.0
var _last_state := ""
var _screen_origin := Vector2i.ZERO
var _screen_size := Vector2i.ZERO


class Watcher:
	extends Node

	func _notification(what: int) -> void:
		match what:
			NOTIFICATION_WM_CLOSE_REQUEST:
				print("godot-g1: window close-request")
			NOTIFICATION_WM_WINDOW_FOCUS_IN:
				print("godot-g1: window focus-in")
			NOTIFICATION_WM_WINDOW_FOCUS_OUT:
				print("godot-g1: window focus-out")


class Spinner:
	extends Node2D

	var turn := 0.0

	func _process(delta: float) -> void:
		turn += delta
		queue_redraw()

	func _draw() -> void:
		var middle := get_viewport_rect().size / 2
		draw_rect(Rect2(Vector2.ZERO, get_viewport_rect().size), Color8(26, 51, 77))
		draw_line(middle, middle + Vector2(cos(turn), sin(turn)) * 100, Color8(250, 200, 0), 8)


# Each step: what to do, then what must hold a second later.
func _steps() -> Array:
	return [
		["size", func(): root.size = SIZE,
				func(): return DisplayServer.window_get_size() == SIZE],
		["position", func(): root.position = _screen_origin + Vector2i(40, 60),
				func(): return DisplayServer.window_get_position() == _screen_origin + Vector2i(40, 60)],
		["maximized", func(): root.mode = Window.MODE_MAXIMIZED,
				func(): return DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_MAXIMIZED and DisplayServer.window_get_size().x > SIZE.x],
		["windowed", func(): root.mode = Window.MODE_WINDOWED,
				func(): return DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_WINDOWED and DisplayServer.window_get_size() == SIZE],
		["fullscreen", func(): root.mode = Window.MODE_FULLSCREEN,
				func(): return DisplayServer.window_get_size() == _screen_size and DisplayServer.window_get_position() == _screen_origin],
		["fullscreen-back", func(): root.mode = Window.MODE_WINDOWED,
				func(): return DisplayServer.window_get_size() == SIZE and DisplayServer.window_get_position() == _screen_origin + Vector2i(40, 60)],
		["minimized", func(): root.mode = Window.MODE_MINIMIZED,
				func(): return DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_MINIMIZED and not DisplayServer.window_can_draw()],
		["restored", func(): root.mode = Window.MODE_WINDOWED,
				func(): return DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_WINDOWED and DisplayServer.window_can_draw()],
	]


func _initialize() -> void:
	root.add_child(Watcher.new())
	root.add_child(Spinner.new())
	_screen_origin = DisplayServer.screen_get_position()
	_screen_size = DisplayServer.screen_get_size()
	print("godot-g1: window start screens %d screen %s at %s dpi %d refresh %.1f title %s driver %s" % [
		DisplayServer.get_screen_count(), _screen_size, _screen_origin,
		DisplayServer.screen_get_dpi(), DisplayServer.screen_get_refresh_rate(), root.title,
		RenderingServer.get_current_rendering_driver_name()])


func _state() -> String:
	return "mode %d size %dx%d at %d,%d can_draw %s focused %s" % [
		DisplayServer.window_get_mode(),
		DisplayServer.window_get_size().x, DisplayServer.window_get_size().y,
		DisplayServer.window_get_position().x, DisplayServer.window_get_position().y,
		DisplayServer.window_can_draw(), DisplayServer.window_is_focused()]


func _process(delta: float) -> bool:
	_time += delta
	var state := _state()
	if state != _last_state:
		_last_state = state
		print("godot-g1: window state %s" % state)
	if _time > TIMEOUT_SECONDS:
		print("godot-g1: window timeout")
		quit(3)
		return false

	var steps := _steps()
	if _step >= steps.size():
		return false
	_wait -= delta
	if _wait > 0:
		return false
	if _step >= 0:
		var ok: bool = steps[_step][2].call()
		if not ok:
			_failures += 1
		print("godot-g1: window api %s %s %s" % [steps[_step][0], "ok" if ok else "FAIL", state])
	_step += 1
	if _step < steps.size():
		steps[_step][1].call()
		_wait = STEP_SECONDS
	else:
		print("godot-g1: window api done %s" % ("ok" if _failures == 0 else "FAIL"))
	return false
