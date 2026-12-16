# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G2, input. Each step asks for something from outside with a line
# "godot-g2: ask <verb> <arguments>" and waits up to STEP_TIMEOUT seconds for
# what Godot must see; then "godot-g2: <step> ok|FAIL <what it saw>".
# scripts/godot-g2-drive.py on the host does the keys, the mouse and the
# screendumps through QEMU's QMP; run-g2.sh in the guest does the clipboard
# (the clipboard tool) and the input method (hey). The last line is
# "godot-g2: done ok|FAIL", then "godot-g2: ask done" and exit 0.
extends SceneTree

const STEP_TIMEOUT := 10.0
const SETTLE := 0.6
const PLACE := Vector2i(100, 100)
const CLIP_OUT := "R5 Godot G2 clipboard out ✓"
const CLIP_IN := "R5 clipboard in ünïcödé"
const IME_TEXT := "かな"

var _failures := 0
var _events: Array[InputEvent] = []
var _notes: Array[String] = []
var _field: LineEdit
var _window_origin := Vector2i.ZERO


class Watcher:
	extends Node

	var test

	func _input(event: InputEvent) -> void:
		test._events.append(event.duplicate())

	func _notification(what: int) -> void:
		match what:
			NOTIFICATION_WM_CLOSE_REQUEST:
				test._notes.append("close-request")
			NOTIFICATION_WM_MOUSE_ENTER:
				test._notes.append("mouse-enter")
			NOTIFICATION_WM_MOUSE_EXIT:
				test._notes.append("mouse-exit")


func _initialize() -> void:
	set_auto_accept_quit(false)
	var watcher := Watcher.new()
	watcher.test = self
	root.add_child(watcher)
	var back := ColorRect.new()
	back.color = Color8(26, 51, 77)
	back.size = Vector2(640, 360)
	back.mouse_filter = Control.MOUSE_FILTER_IGNORE
	root.add_child(back)
	_field = LineEdit.new()
	_field.position = Vector2(20, 300)
	_field.size = Vector2(300, 32)
	_field.focus_mode = Control.FOCUS_NONE
	root.add_child(_field)
	_run()


func _wait(seconds: float) -> void:
	await create_timer(seconds).timeout


func _ask(line: String) -> void:
	print("godot-g2: ask %s" % line)


# Waits until check() is true or the time is up. True when it held.
func _until(check: Callable, timeout := STEP_TIMEOUT) -> bool:
	var end := Time.get_ticks_msec() + int(timeout * 1000)
	while Time.get_ticks_msec() < end:
		if check.call():
			return true
		await process_frame
	return check.call()


func _result(step: String, ok: bool, saw := "") -> void:
	if not ok:
		_failures += 1
	print("godot-g2: %s %s %s" % [step, "ok" if ok else "FAIL", saw])


func _keys_seen() -> String:
	var parts: Array[String] = []
	for event in _events:
		var key := event as InputEventKey
		if key:
			parts.append("%s%s phys=%s key=%s label=%s u=%d loc=%d mods=%s%s%s%s%s" % [
				"down" if key.pressed else "up", " echo" if key.echo else "",
				OS.get_keycode_string(key.physical_keycode), OS.get_keycode_string(key.keycode),
				OS.get_keycode_string(key.key_label), key.unicode, key.location,
				"S" if key.shift_pressed else "", "C" if key.ctrl_pressed else "",
				"A" if key.alt_pressed else "", "M" if key.meta_pressed else "", ""])
	return "; ".join(parts)


func _find_key(physical: Key, pressed: bool) -> InputEventKey:
	for event in _events:
		var key := event as InputEventKey
		if key and key.physical_keycode == physical and key.pressed == pressed:
			return key
	return null


# A key from QEMU: it must come down and up with the physical key, keycode,
# character (-1: any) and modifiers given.
func _key_step(step: String, combo: String, physical: Key, keycode: Key, unicode: int, mods: String, location := KEY_LOCATION_UNSPECIFIED) -> void:
	_events.clear()
	_ask("key %s" % combo)
	var ok := await _until(func(): return _find_key(physical, false) != null)
	var down := _find_key(physical, true)
	if ok and down:
		ok = down.keycode == keycode and (unicode < 0 or down.unicode == unicode) and down.location == location
		ok = ok and down.shift_pressed == ("S" in mods) and down.ctrl_pressed == ("C" in mods)
		ok = ok and down.alt_pressed == ("A" in mods) and down.meta_pressed == ("M" in mods)
	else:
		ok = false
	_result(step, ok, _keys_seen())


func _mouse_buttons(index: MouseButton, pressed: bool) -> Array[InputEventMouseButton]:
	var found: Array[InputEventMouseButton] = []
	for event in _events:
		var button := event as InputEventMouseButton
		if button and button.button_index == index and button.pressed == pressed:
			found.append(button)
	return found


func _last_motion() -> InputEventMouseMotion:
	for i in range(_events.size() - 1, -1, -1):
		var motion := _events[i] as InputEventMouseMotion
		if motion:
			return motion
	return null


func _move(point: Vector2i) -> void:
	var screen := DisplayServer.screen_get_size()
	var at := _window_origin + point
	_ask("move %d %d %d %d" % [at.x, at.y, screen.x, screen.y])


func _run() -> void:
	await _wait(1.0)
	root.position = DisplayServer.screen_get_position() + PLACE
	await _wait(1.0)
	_window_origin = DisplayServer.window_get_position()
	print("godot-g2: renderer %s driver %s" % [
		RenderingServer.get_current_rendering_method(), RenderingServer.get_current_rendering_driver_name()])
	print("godot-g2: start window %s size %s screen %s focused %s features mouse %s warp %s clipboard %s cursor %s custom %s ime %s" % [
		_window_origin, DisplayServer.window_get_size(), DisplayServer.screen_get_size(),
		DisplayServer.window_is_focused(),
		DisplayServer.has_feature(DisplayServer.FEATURE_MOUSE),
		DisplayServer.has_feature(DisplayServer.FEATURE_MOUSE_WARP),
		DisplayServer.has_feature(DisplayServer.FEATURE_CLIPBOARD),
		DisplayServer.has_feature(DisplayServer.FEATURE_CURSOR_SHAPE),
		DisplayServer.has_feature(DisplayServer.FEATURE_CUSTOM_CURSOR_SHAPE),
		DisplayServer.has_feature(DisplayServer.FEATURE_IME)])
	# Clicking into the window makes sure it has the keyboard.
	_move(Vector2i(200, 150))
	await _wait(SETTLE)
	_ask("button left")
	await _wait(SETTLE)

	# Keys (QEMU's US keyboard, Haiku's default US keymap).
	await _key_step("key a", "a", KEY_A, KEY_A, 97, "")
	await _key_step("key shift+a", "shift+a", KEY_A, KEY_A, 65, "S")
	await _key_step("key ctrl", "ctrl", KEY_CTRL, KEY_CTRL, 0, "C", KEY_LOCATION_LEFT)
	await _key_step("key alt", "alt", KEY_ALT, KEY_ALT, 0, "A", KEY_LOCATION_LEFT)
	await _key_step("key alt_r", "alt_r", KEY_ALT, KEY_ALT, 0, "A", KEY_LOCATION_RIGHT)
	await _key_step("key meta", "meta_l", KEY_META, KEY_META, 0, "M", KEY_LOCATION_LEFT)
	await _key_step("key ctrl+s", "ctrl+s", KEY_S, KEY_S, 0, "C")
	# BWindow eats every key pressed with Command (Alt); the Godot window
	# takes them first.
	await _key_step("key alt+c", "alt+c", KEY_C, KEY_C, 99, "A")
	await _key_step("key left", "left", KEY_LEFT, KEY_LEFT, 0, "")
	await _key_step("key f5", "f5", KEY_F5, KEY_F5, 0, "")
	await _key_step("key esc", "esc", KEY_ESCAPE, KEY_ESCAPE, 0, "")
	await _key_step("key enter", "ret", KEY_ENTER, KEY_ENTER, 0, "")
	await _key_step("key tab", "tab", KEY_TAB, KEY_TAB, 0, "")
	await _key_step("key backspace", "backspace", KEY_BACKSPACE, KEY_BACKSPACE, 0, "")
	await _key_step("key kp_1", "kp_1", KEY_KP_1, KEY_KP_1, -1, "")
	await _key_step("key 1", "1", KEY_1, KEY_1, 49, "")
	await _key_step("key semicolon", "semicolon", KEY_SEMICOLON, KEY_SEMICOLON, 59, "")

	# A held key repeats: the repeats are echoes.
	_events.clear()
	_ask("hold a 1500")
	var held := await _until(func(): return _find_key(KEY_A, false) != null)
	var echoes := 0
	for event in _events:
		var key := event as InputEventKey
		if key and key.physical_keycode == KEY_A and key.pressed and key.echo:
			echoes += 1
	if held and echoes == 0:
		# A PS/2 keyboard repeats by itself (typematic) and input_server
		# counts the repeats; QEMU's PS/2 keyboard does not repeat a key
		# held through QMP. Haiku's USB keyboard driver repeats in software
		# (hid_shared, KeyboardProtocolHandler), so QEMU's usb-kbd can.
		print("godot-g2: key repeat skip echoes 0: not testable with QEMU's PS/2 keyboard (use -device usb-kbd)")
	else:
		_result("key repeat", held and echoes > 0, "echoes %d" % echoes)

	# The mouse. The pointer is still where the first click was, and a move
	# to the same place is no move: go somewhere else.
	_events.clear()
	_move(Vector2i(260, 190))
	var moved := await _until(func():
		var m := _last_motion()
		return m != null and m.position.distance_to(Vector2(260, 190)) <= 1.5)
	var motion := _last_motion()
	_result("mouse move", moved, str(motion.position) if motion else "no motion")

	_notes.clear()
	_move(Vector2i(-40, 150))
	var exited := await _until(func(): return "mouse-exit" in _notes)
	_move(Vector2i(200, 150))
	var entered := await _until(func(): return "mouse-enter" in _notes)
	_result("mouse exit and enter", exited and entered, str(_notes))

	for pair in [["left", MOUSE_BUTTON_LEFT, MOUSE_BUTTON_MASK_LEFT],
			["right", MOUSE_BUTTON_RIGHT, MOUSE_BUTTON_MASK_RIGHT],
			["middle", MOUSE_BUTTON_MIDDLE, MOUSE_BUTTON_MASK_MIDDLE]]:
		_events.clear()
		_ask("button %s" % pair[0])
		var clicked := await _until(func(): return _mouse_buttons(pair[1], false).size() > 0)
		var downs := _mouse_buttons(pair[1], true)
		var ok: bool = clicked and downs.size() == 1 and downs[0].position.distance_to(Vector2(200, 150)) <= 1.5 \
				and (downs[0].button_mask & pair[2]) != 0
		_result("mouse button %s" % pair[0], ok, "%s" % [downs[0].position if downs.size() > 0 else "none"])

	_events.clear()
	_ask("dblclick left")
	var doubled := await _until(func():
		for b in _mouse_buttons(MOUSE_BUTTON_LEFT, true):
			if b.double_click:
				return true
		return false)
	_result("mouse double click", doubled, "presses %d" % _mouse_buttons(MOUSE_BUTTON_LEFT, true).size())

	for pair in [["down", MOUSE_BUTTON_WHEEL_DOWN], ["up", MOUSE_BUTTON_WHEEL_UP]]:
		_events.clear()
		_ask("wheel %s" % pair[0])
		var wheeled := await _until(func(): return _mouse_buttons(pair[1], true).size() > 0)
		var wheel := _mouse_buttons(pair[1], true)
		_result("mouse wheel %s" % pair[0], wheeled and wheel[0].factor > 0, "factor %s" % [wheel[0].factor if wheel.size() > 0 else "none"])

	# Godot moves the pointer.
	Input.warp_mouse(Vector2(320, 180))
	await _wait(SETTLE)
	var at := DisplayServer.mouse_get_position() - _window_origin
	_result("mouse warp", Vector2(at).distance_to(Vector2(320, 180)) <= 1.5, str(at))

	# Captured: hidden, kept at the centre, motion carries the move.
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
	await _wait(SETTLE)
	var size := DisplayServer.window_get_size()
	var centre := Vector2i((size.x - 1) / 2, (size.y - 1) / 2)
	_events.clear()
	_move(centre + Vector2i(40, 25))
	var captured := await _until(func():
		var m := _last_motion()
		return m != null and m.relative.distance_to(Vector2(40, 25)) <= 2.0)
	await _wait(SETTLE)
	var back := DisplayServer.mouse_get_position() - _window_origin
	motion = _last_motion()
	_result("mouse captured", captured and Vector2(back).distance_to(Vector2(centre)) <= 1.5,
			"relative %s pointer %s centre %s" % [motion.relative if motion else "none", back, centre])
	_ask("shot g2-captured")
	await _wait(SETTLE)

	# Confined: the pointer stays inside.
	Input.mouse_mode = Input.MOUSE_MODE_CONFINED
	await _wait(SETTLE)
	_move(Vector2i(size.x + 60, 150))
	await _wait(1.0)
	var kept := DisplayServer.mouse_get_position() - _window_origin
	_result("mouse confined", kept.x >= 0 and kept.x < size.x and kept.y >= 0 and kept.y < size.y, str(kept))
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	await _wait(SETTLE)

	# Cursors: the screendumps are for a look by eye.
	_move(Vector2i(200, 150))
	await _wait(SETTLE)
	DisplayServer.cursor_set_shape(DisplayServer.CURSOR_IBEAM)
	await _wait(SETTLE)
	_ask("shot g2-cursor-ibeam")
	await _wait(SETTLE)
	var image := Image.create(32, 32, false, Image.FORMAT_RGBA8)
	image.fill(Color(0.9, 0.2, 0.1, 1.0))
	image.fill_rect(Rect2i(8, 8, 16, 16), Color(0, 0, 0, 0))
	Input.set_custom_mouse_cursor(image, Input.CURSOR_ARROW, Vector2(16, 16))
	DisplayServer.cursor_set_shape(DisplayServer.CURSOR_ARROW)
	await _wait(SETTLE)
	_ask("shot g2-cursor-custom")
	await _wait(SETTLE)
	Input.set_custom_mouse_cursor(null)
	Input.mouse_mode = Input.MOUSE_MODE_HIDDEN
	await _wait(SETTLE)
	_ask("shot g2-cursor-hidden")
	await _wait(SETTLE)
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	_result("cursor shapes", DisplayServer.cursor_get_shape() == DisplayServer.CURSOR_ARROW, "shots g2-cursor-*.png")

	# The clipboard both ways; run-g2.sh reads and writes it with the
	# clipboard tool and prints "godot-g2: clipboard out ok|FAIL".
	DisplayServer.clipboard_set(CLIP_OUT)
	_ask("clip-read %s" % CLIP_OUT)
	await _wait(2.0)
	_ask("clip-write %s" % CLIP_IN)
	var pasted := await _until(func(): return DisplayServer.clipboard_get() == CLIP_IN)
	_result("clipboard in", pasted and DisplayServer.clipboard_has(), DisplayServer.clipboard_get())

	# An input method, sent with hey the way one sends it (the image has
	# no input method add-on).
	_field.focus_mode = Control.FOCUS_ALL
	_field.grab_focus()
	# Editing turns the input method on (LineEdit::_update_ime_window_position()).
	_field.edit()
	await _wait(SETTLE)
	_ask("ime-preedit %s" % IME_TEXT)
	var preedit := await _until(func(): return DisplayServer.ime_get_text() == IME_TEXT)
	_result("ime preedit", preedit, "'%s' selection %s" % [DisplayServer.ime_get_text(), DisplayServer.ime_get_selection()])
	_ask("ime-commit %s" % IME_TEXT)
	var committed := await _until(func(): return _field.text == IME_TEXT and DisplayServer.ime_get_text() == "")
	_result("ime commit", committed, "field '%s'" % _field.text)
	_field.release_focus()
	_field.focus_mode = Control.FOCUS_NONE
	await _wait(SETTLE)

	# Game controllers: QEMU has none; opening the Game Kit must not fail.
	print("godot-g2: joypads %d %s" % [Input.get_connected_joypads().size(), Input.get_connected_joypads()])

	# Alt+Q asks the game to close, as in every Haiku program; the Q does not
	# reach the game.
	_events.clear()
	_notes.clear()
	_ask("key alt+q")
	var asked := await _until(func(): return "close-request" in _notes)
	_result("alt+q close request", asked and _find_key(KEY_Q, true) == null, str(_notes))

	print("godot-g2: done %s" % ("ok" if _failures == 0 else "FAIL %d" % _failures))
	_ask("done")
	await _wait(0.5)
	quit(0)
