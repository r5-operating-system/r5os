# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G4: a game controller on hardware, with a person pressing buttons.
# The window says what to do, in large text; every step has a time limit,
# so the test never waits forever. A step nobody does, or one the person
# skips (Space; Start in the stick, trigger and motion steps), is
# "skipped", not a failure. Three rounds: a controller over USB, one over
# Bluetooth (paired in Settings before the test), and an optional extra
# controller, for example a pad without sticks. A round with no
# controller is skipped (USB and extra after a minute, Bluetooth after
# three). Per round:
#   connect     the controller appears: its name, GUID, bus (the GUID's
#               first byte: 03 USB, 05 Bluetooth; the wrong bus for the
#               round fails), whether R5 maps it to the standard layout
#               ("known"), rumble, motion sensors
#   buttons     each button, in SDL order, must arrive as that button and
#               no other; the screen also names it on PlayStation and on
#               the 8BitDo M30
#   axes        after "does it have sticks?" and "does it have triggers?":
#               both sticks four ways and both triggers. The step ends on
#               the first axis that moves past 0.7 from where it rested;
#               the wrong axis or way fails
#   rumble      when the controller has it: the person answers whether it
#               rumbled
#   motion      when it has motion sensors: held flat, then tilted; sensors
#               that never send data fail
#   unplug      the controller disappears, and a new one comes when it is
#               plugged in (or turned on) again, then A is pressed once
# An unmapped controller gets one "any button" step instead of the SDL-order
# steps. A round with a controller but no button and no axis ok fails.
# A or Enter means yes, B or Escape no. Every result is a line
#   godot-g4: <usb|bluetooth|extra> <step> ok|FAIL|skipped <what it saw>
# then a summary (controllers, steps ok, steps failed), and the last line
# is "godot-g4: done ok" or "godot-g4: done FAIL <n>"; a run in which no
# controller came counts as one failure.
extends SceneTree

const CONNECT_SECONDS := {"usb": 60.0, "bluetooth": 180.0, "extra": 60.0}
const STEP_SECONDS := 15.0
const PAST := 0.7
# The axes of the standard layout: both sticks and both triggers.
const AXIS_COUNT := 6

# [button, SDL name, PlayStation, 8BitDo M30 ("" when it has none)]
const BUTTONS := [
	[JOY_BUTTON_A, "A, the bottom face button", "Cross", "A"],
	[JOY_BUTTON_B, "B, the right face button", "Circle", "B"],
	[JOY_BUTTON_X, "X, the left face button", "Square", "X"],
	[JOY_BUTTON_Y, "Y, the top face button", "Triangle", "Y"],
	[JOY_BUTTON_BACK, "Back (Select, View; on PlayStation Share or Create)", "Create", "Select"],
	[JOY_BUTTON_GUIDE, "Guide (the logo, Home)", "PS", "Home"],
	[JOY_BUTTON_START, "Start (Menu)", "Options", "Start"],
	[JOY_BUTTON_LEFT_STICK, "the left stick, pressed in", "L3", ""],
	[JOY_BUTTON_RIGHT_STICK, "the right stick, pressed in", "R3", ""],
	[JOY_BUTTON_LEFT_SHOULDER, "the left shoulder button (LB)", "L1", "Z"],
	[JOY_BUTTON_RIGHT_SHOULDER, "the right shoulder button (RB)", "R1", "C"],
	[JOY_BUTTON_DPAD_UP, "the D-pad up", "D-pad up", "D-pad up"],
	[JOY_BUTTON_DPAD_DOWN, "the D-pad down", "D-pad down", "D-pad down"],
	[JOY_BUTTON_DPAD_LEFT, "the D-pad left", "D-pad left", "D-pad left"],
	[JOY_BUTTON_DPAD_RIGHT, "the D-pad right", "D-pad right", "D-pad right"],
]

# [axis, sign, words, "sticks" or "triggers"]
const AXES := [
	[JOY_AXIS_LEFT_X, -1, "the left stick all the way left", "sticks"],
	[JOY_AXIS_LEFT_X, 1, "the left stick all the way right", "sticks"],
	[JOY_AXIS_LEFT_Y, -1, "the left stick all the way up", "sticks"],
	[JOY_AXIS_LEFT_Y, 1, "the left stick all the way down", "sticks"],
	[JOY_AXIS_RIGHT_X, -1, "the right stick all the way left", "sticks"],
	[JOY_AXIS_RIGHT_X, 1, "the right stick all the way right", "sticks"],
	[JOY_AXIS_RIGHT_Y, -1, "the right stick all the way up", "sticks"],
	[JOY_AXIS_RIGHT_Y, 1, "the right stick all the way down", "sticks"],
	[JOY_AXIS_TRIGGER_LEFT, 1, "the left trigger all the way (LT; PlayStation L2; M30 L)", "triggers"],
	[JOY_AXIS_TRIGGER_RIGHT, 1, "the right trigger all the way (RT; PlayStation R2; M30 R)", "triggers"],
]

var _title: Label
var _text: Label
var _status: Label
var _clock: Label
var _failures := 0
var _passed := 0
var _controllers := 0
var _events: Array[String] = []


func _initialize() -> void:
	var panel := VBoxContainer.new()
	panel.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT, Control.PRESET_MODE_MINSIZE, 32)
	panel.add_theme_constant_override("separation", 20)
	root.add_child(panel)
	_title = _label(panel, 22)
	_text = _label(panel, 36)
	_text.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_status = _label(panel, 20)
	_clock = _label(panel, 20)
	Input.joy_connection_changed.connect(func(device: int, connected: bool):
		_events.append("%s %d" % ["connected" if connected else "disconnected", device]))
	_run.call_deferred()


func _label(parent: Control, size: int) -> Label:
	var label := Label.new()
	label.add_theme_font_size_override("font_size", size)
	label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	parent.add_child(label)
	return label


func _show(title: String, text: String) -> void:
	_title.text = title
	_text.text = text


func _result(kind: String, step: String, result: String, saw: String) -> void:
	if result == "FAIL":
		_failures += 1
	elif result == "ok":
		_passed += 1
	print("godot-g4: %s %s %s %s" % [kind, step, result, saw])
	# The last result stays in its own line; the countdown has the line below.
	_status.text = "Last: %s %s %s" % [kind, step, result]


# Waits until the check returns true or the time is up; the time left is
# shown. True when the check became true.
func _until(check: Callable, seconds: float) -> bool:
	var end := Time.get_ticks_msec() + int(seconds * 1000)
	while Time.get_ticks_msec() < end:
		if check.call():
			_clock.text = ""
			return true
		_clock.text = "%d s left" % ceili((end - Time.get_ticks_msec()) / 1000.0)
		await process_frame
	_clock.text = ""
	return check.call()


func _pause(seconds: float) -> void:
	await _until(func(): return false, seconds)


func _button(device: int, button: int) -> bool:
	return Input.is_joy_button_pressed(device, button as JoyButton)


func _axis(device: int, axis: int) -> float:
	return Input.get_joy_axis(device, axis as JoyAxis)


func _pressed_buttons(device: int) -> Array[int]:
	var pressed: Array[int] = []
	for button in range(JOY_BUTTON_SDL_MAX):
		if _button(device, button):
			pressed.append(button)
	return pressed


func _axes(device: int) -> Array[float]:
	var values: Array[float] = []
	for axis in range(AXIS_COUNT):
		values.append(_axis(device, axis))
	return values


# True when every axis is back near where it rested.
func _at_rest(device: int, rest: Array[float]) -> bool:
	for axis in range(AXIS_COUNT):
		if absf(_axis(device, axis) - rest[axis]) > 0.4:
			return false
	return true


func _released(device: int, rest: Array[float]) -> void:
	await _until(func(): return _pressed_buttons(device).is_empty() and _at_rest(device, rest), 5.0)


# A or Enter: yes; B or Escape: no; null when nobody answers.
func _answer(device: int, seconds: float, rest: Array[float]) -> Variant:
	var answer = [null]
	await _until(func():
		if (device >= 0 and _button(device, JOY_BUTTON_A)) or Input.is_key_pressed(KEY_ENTER):
			answer[0] = true
		elif (device >= 0 and _button(device, JOY_BUTTON_B)) or Input.is_key_pressed(KEY_ESCAPE):
			answer[0] = false
		return answer[0] != null, seconds)
	if device >= 0:
		await _released(device, rest)
	return answer[0]


func _bus(guid: String) -> String:
	if guid.length() < 2:
		return "unknown"
	match guid.substr(0, 2):
		"03":
			return "03 (USB)"
		"05":
			return "05 (Bluetooth)"
	return guid.substr(0, 2)


func _run() -> void:
	print("godot-g4: start joypads %s" % [Input.get_connected_joypads()])
	for kind in ["usb", "bluetooth", "extra"]:
		await _round(kind)
	# A run in which no controller came tested nothing: that is not a pass.
	if _controllers == 0:
		_failures += 1
	_show("Done", "The controller test is over. Thank you!\n\n%s" % (
			"No controller came, so nothing was tested." if _controllers == 0 else
			"Everything that was tried passed." if _failures == 0 else
			"%d steps failed; the log has them." % _failures))
	print("godot-g4: summary controllers %d ok %d failed %d" % [_controllers, _passed, _failures])
	print("godot-g4: done %s" % ("ok" if _failures == 0 else "FAIL %d" % _failures))
	await _pause(3.0)
	quit(0 if _failures == 0 else 1)


func _round(kind: String) -> void:
	var how: String
	match kind:
		"usb":
			how = "Plug the controller into a USB port.\nPS5 controller: the USB cable first.\n\nBluetooth comes next: pair the controller in Settings (Bluetooth) before this test (PS5: hold Create and PS until the light blinks)."
		"bluetooth":
			how = "Unplug the USB cable, then turn on the controller you paired in Settings (Bluetooth).\nPS5 controller: press PS."
		_:
			how = "Another controller, for example a pad without sticks such as the 8BitDo M30? Connect it now, over USB or Bluetooth (paired in Settings first)."
	# A controller already there from the round before is not this round's.
	var before := Input.get_connected_joypads()
	_events.clear()
	_show("%s controller: connect" % kind.to_upper(), how + "\n\nNo controller? Wait, and this round is skipped.")
	var found := [-1]
	var came := await _until(func():
		for d in Input.get_connected_joypads():
			var fresh: bool = not before.has(d) or _events.has("connected %d" % d)
			# USB: a controller on the USB bus, also one plugged in before
			# the test started.
			if fresh or (kind == "usb" and Input.get_joy_guid(d).begins_with("03")):
				found[0] = d
				return true
		return false, CONNECT_SECONDS[kind])
	var device: int = found[0]
	if not came:
		_result(kind, "connect", "skipped", "no controller within %d s" % CONNECT_SECONDS[kind])
		return
	_controllers += 1
	var guid := Input.get_joy_guid(device)
	var known := Input.is_joy_known(device)
	var bus := _bus(guid)
	var connect_result := "ok"
	var note := ""
	if kind == "usb" and not guid.begins_with("03"):
		connect_result = "FAIL"
		note = " (not on the USB bus)"
	elif kind == "bluetooth" and guid.begins_with("03"):
		connect_result = "FAIL"
		note = " (came over USB, not Bluetooth)"
	_result(kind, "connect", connect_result, "device %d name '%s' guid %s bus %s%s known %s rumble %s motion %s info %s" % [
			device, Input.get_joy_name(device), guid, bus, note, known,
			Input.has_joy_vibration(device), Input.has_joy_motion_sensors(device), Input.get_joy_info(device)])
	var rest := _axes(device)
	await _released(device, rest)

	var arrived := 0
	if known:
		arrived += await _buttons(kind, device)
		arrived += await _sticks_and_triggers(kind, device)
	else:
		# No mapping: the numbers are the controller's own, so the SDL order
		# means nothing. One raw step shows that input arrives at all.
		print("godot-g4: %s unmapped: R5 has no standard layout for this controller; the SDL-order steps are skipped (unmapped)" % kind)
		_result(kind, "buttons", "skipped", "(unmapped)")
		_result(kind, "axes", "skipped", "(unmapped)")
		_show("%s controller: any button" % kind.to_upper(), "This controller has no standard layout. Press any button.")
		var seen := [[]]
		var pressed := await _until(func():
			seen[0] = _pressed_buttons(device)
			return not seen[0].is_empty(), STEP_SECONDS)
		_result(kind, "raw button", "ok" if pressed else "skipped", "got %s" % [seen[0]])
		if pressed:
			arrived += 1
		await _released(device, rest)
	if arrived == 0:
		_result(kind, "input", "FAIL", "controller connected but no button or axis arrived")

	await _rumble(kind, device)
	await _motion(kind, device)
	await _unplug(kind, device)


# The buttons in SDL order; returns how many arrived right.
func _buttons(kind: String, device: int) -> int:
	var buttons_ok := 0
	for entry in BUTTONS:
		var want: int = entry[0]
		var names := "Press %s.\nPlayStation: %s" % [entry[1], entry[2]]
		if entry[3] != "":
			names += "    8BitDo M30: %s" % entry[3]
		_show("%s controller: buttons" % kind.to_upper(), names + "\n\n(Not on this controller? Press Space, or wait, and it is skipped.)")
		var rest := _axes(device)
		var seen := [[]]
		var skip := [false]
		var pressed := await _until(func():
			seen[0] = _pressed_buttons(device)
			skip[0] = Input.is_key_pressed(KEY_SPACE)
			return not seen[0].is_empty() or skip[0], STEP_SECONDS)
		var got: Array = seen[0]
		if got.is_empty():
			_result(kind, "button %d" % want, "skipped", "skipped by the person" if skip[0] else "nothing pressed")
		elif got.size() == 1 and got[0] == want:
			_result(kind, "button %d" % want, "ok", entry[1])
			buttons_ok += 1
		else:
			_result(kind, "button %d" % want, "FAIL", "got %s for %s" % [got, entry[1]])
		await _released(device, rest)
		await _until(func(): return not Input.is_key_pressed(KEY_SPACE), 5.0)
	print("godot-g4: %s buttons %d of %d" % [kind, buttons_ok, BUTTONS.size()])
	return buttons_ok


# Both sticks four ways and both triggers, after asking whether the
# controller has them; returns how many arrived right.
func _sticks_and_triggers(kind: String, device: int) -> int:
	var axes_ok := 0
	var have := {}
	for group in ["sticks", "triggers"]:
		var words := "analog sticks" if group == "sticks" else "triggers (LT and RT; PlayStation L2 and R2; on the M30 the L and R on top)"
		_show("%s controller: %s" % [kind.to_upper(), group], "Does this controller have %s?\n\nA or Enter: yes. B or Escape: no." % words)
		var answer = await _answer(device, STEP_SECONDS, _axes(device))
		have[group] = answer == true
		if answer != true:
			print("godot-g4: %s %s skipped the controller has none (the person said %s)" % [kind, group, "no" if answer == false else "nothing"])
		await _until(func(): return not Input.is_key_pressed(KEY_ENTER) and not Input.is_key_pressed(KEY_ESCAPE), 5.0)

	for entry in AXES:
		var axis: int = entry[0]
		var way: int = entry[1]
		var step := "axis %d %s" % [axis, "+" if way > 0 else "-"]
		if not have[entry[3]]:
			_result(kind, step, "skipped", "no %s" % entry[3])
			continue
		_show("%s controller: %s" % [kind.to_upper(), entry[3]], "Push %s, then let go.\n\n(Not on this controller? Press Start or Space to skip.)" % entry[2])
		# Where each axis rests now: a trigger may rest at -1 or 0.
		var rest := _axes(device)
		var moved := [-1]
		var skip := [false]
		await _until(func():
			skip[0] = _button(device, JOY_BUTTON_START) or Input.is_key_pressed(KEY_SPACE)
			if skip[0]:
				return true
			var best := -1
			var far := 0.0
			for a in range(AXIS_COUNT):
				var off := absf(_axis(device, a) - rest[a])
				if off > PAST and off > far:
					best = a
					far = off
			# The wanted axis wins when several cross in the same frame.
			if best >= 0 and absf(_axis(device, axis) - rest[axis]) > PAST:
				best = axis
			moved[0] = best
			return best >= 0, STEP_SECONDS)
		var others := ""
		for a in range(AXIS_COUNT):
			if a != moved[0] and absf(_axis(device, a) - rest[a]) > PAST:
				others += " axis %d %.2f" % [a, _axis(device, a)]
		var saw := "rest %s now %s others%s" % [_fmt(rest), _fmt(_axes(device)), others if others else " none"]
		if moved[0] < 0:
			_result(kind, step, "skipped", ("skipped by the person; " if skip[0] else "nothing moved; ") + saw)
		elif moved[0] == axis and (_axis(device, axis) - rest[axis]) * way > 0:
			_result(kind, step, "ok", saw)
			axes_ok += 1
		else:
			_result(kind, step, "FAIL", "got axis %d %+.2f; %s" % [moved[0], _axis(device, moved[0]) - rest[moved[0]], saw])
		await _released(device, rest)
		await _until(func(): return not Input.is_key_pressed(KEY_SPACE), 5.0)
	return axes_ok


func _fmt(values: Array[float]) -> String:
	var parts: PackedStringArray = []
	for v in values:
		parts.append("%.2f" % v)
	return "[%s]" % ", ".join(parts)


func _rumble(kind: String, device: int) -> void:
	if not Input.has_joy_vibration(device):
		_result(kind, "rumble", "skipped", "the controller reports no rumble")
		return
	var rest := _axes(device)
	_show("%s controller: rumble" % kind.to_upper(), "The controller rumbles for a second now.\n\nDid you feel it? A or Enter: yes. B or Escape: no.")
	await _pause(1.0)
	Input.start_joy_vibration(device, 0.6, 1.0, 1.0)
	var felt = await _answer(device, STEP_SECONDS, rest)
	Input.stop_joy_vibration(device)
	_result(kind, "rumble", "skipped" if felt == null else ("ok" if felt else "FAIL"), "felt %s" % felt)


func _motion(kind: String, device: int) -> void:
	if not Input.has_joy_motion_sensors(device):
		_result(kind, "motion", "skipped", "the controller reports no motion sensors")
		return
	Input.set_joy_motion_sensors_enabled(device, true)
	_show("%s controller: motion" % kind.to_upper(), "Hold the controller flat and still.")
	await _pause(1.5)
	var start := Input.get_joy_gravity(device)
	var most := [start.length()]
	_show("%s controller: motion" % kind.to_upper(), "Now tilt it on its side.\n\n(Press Start or Space to skip.)")
	var skip := [false]
	var tilted := await _until(func():
		var now := Input.get_joy_gravity(device)
		most[0] = maxf(most[0], now.length())
		skip[0] = _button(device, JOY_BUTTON_START) or Input.is_key_pressed(KEY_SPACE)
		if skip[0]:
			return true
		return start.length() > 0.1 and now.length() > 0.1 and rad_to_deg(start.angle_to(now)) > 45, STEP_SECONDS)
	var saw := "gravity %s -> %s gyro %s rate %.0f Hz" % [start, Input.get_joy_gravity(device),
			Input.get_joy_gyroscope(device), Input.get_joy_motion_sensors_rate(device)]
	if most[0] < 0.1:
		_result(kind, "motion", "FAIL", "no motion data; " + saw)
	elif skip[0]:
		_result(kind, "motion", "skipped", "skipped by the person; " + saw)
	else:
		_result(kind, "motion", "ok" if tilted else "skipped", saw)
	Input.set_joy_motion_sensors_enabled(device, false)
	await _until(func(): return not _button(device, JOY_BUTTON_START) and not Input.is_key_pressed(KEY_SPACE), 5.0)


func _unplug(kind: String, device: int) -> void:
	var wired := Input.get_joy_guid(device).begins_with("03")
	var off := "Unplug the controller." if wired else "Turn the controller off (hold the Guide or PS button about 10 seconds), or move it out of range."
	var on := "Plug it in again." if wired else "Turn it on again."
	_show("%s controller: unplug" % kind.to_upper(), off)
	var gone := await _until(func(): return not Input.get_connected_joypads().has(device), STEP_SECONDS * 2)
	if not gone:
		_result(kind, "unplug", "skipped", "still connected")
		return
	_result(kind, "unplug", "ok", "device %d gone" % device)
	# Only a controller that comes after this point counts, not another one
	# that is still connected.
	var after := Input.get_connected_joypads()
	_events.clear()
	_show("%s controller: plug in again" % kind.to_upper(), on)
	var found := [-1]
	var back := await _until(func():
		for d in Input.get_connected_joypads():
			if not after.has(d) or _events.has("connected %d" % d):
				found[0] = d
				return true
		return false, STEP_SECONDS * 2)
	if not back:
		_result(kind, "replug", "skipped", "no controller came back; joypads %s" % [Input.get_connected_joypads()])
		return
	var again: int = found[0]
	_result(kind, "replug", "ok", "device %d name '%s' guid %s bus %s" % [
			again, Input.get_joy_name(again), Input.get_joy_guid(again), _bus(Input.get_joy_guid(again))])
	var rest := _axes(again)
	_show("%s controller: back" % kind.to_upper(), "Press A once (PlayStation Cross).")
	var pressed := await _until(func(): return _button(again, JOY_BUTTON_A), STEP_SECONDS)
	_result(kind, "replug button", "ok" if pressed else "skipped", "A %s" % ("arrived" if pressed else "not pressed"))
	await _released(again, rest)
	if wired:
		_show("%s controller: done" % kind.to_upper(), "Unplug the USB cable again for the next round.")
		await _until(func(): return not Input.get_connected_joypads().has(again), STEP_SECONDS * 2)
