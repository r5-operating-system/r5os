# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G4: a game controller on hardware, with a person pressing buttons.
# The window says what to do, in large text; every step has a time limit,
# so the test never waits forever, and a step nobody does is "skipped",
# not a failure. Two rounds: a controller over USB, then one over
# Bluetooth; each round is skipped when no controller comes within a
# minute. Per round:
#   connect     the controller appears (joy_connection_changed): its name,
#               GUID, whether Godot knows its mapping, rumble, motion sensors
#   buttons     each button, in SDL order (A B X Y, Back, Guide, Start,
#               the stick presses, the shoulders, the D-pad), must arrive as
#               that button and no other
#   axes        both sticks four ways and both triggers, past 0.7
#   rumble      when the controller has it: a second of rumble, and the
#               person answers A (felt it) or B (did not)
#   motion      when it has motion sensors: tilting changes gravity
#   unplug      the controller disappears, and comes back when plugged in
# A or Enter means yes, B or Escape no. Every result is a line
#   godot-g4: <usb|bluetooth> <step> ok|FAIL|skipped <what it saw>
# then a summary (controllers, steps ok, steps failed), and the last line
# is "godot-g4: done ok" or "godot-g4: done FAIL <n>"; a run in which no
# controller came counts as one failure.
extends SceneTree

const CONNECT_SECONDS := 60.0
const STEP_SECONDS := 15.0
const PAST := 0.7

const BUTTONS := [
	[JOY_BUTTON_A, "A, the bottom face button"],
	[JOY_BUTTON_B, "B, the right face button"],
	[JOY_BUTTON_X, "X, the left face button"],
	[JOY_BUTTON_Y, "Y, the top face button"],
	[JOY_BUTTON_BACK, "Back (Select, View, Share)"],
	[JOY_BUTTON_GUIDE, "the Guide button (the logo, Home, PS)"],
	[JOY_BUTTON_START, "Start (Menu, Options)"],
	[JOY_BUTTON_LEFT_STICK, "the left stick, pressed in"],
	[JOY_BUTTON_RIGHT_STICK, "the right stick, pressed in"],
	[JOY_BUTTON_LEFT_SHOULDER, "the left shoulder button (LB, L1)"],
	[JOY_BUTTON_RIGHT_SHOULDER, "the right shoulder button (RB, R1)"],
	[JOY_BUTTON_DPAD_UP, "the D-pad up"],
	[JOY_BUTTON_DPAD_DOWN, "the D-pad down"],
	[JOY_BUTTON_DPAD_LEFT, "the D-pad left"],
	[JOY_BUTTON_DPAD_RIGHT, "the D-pad right"],
]

# [axis, sign, words]
const AXES := [
	[JOY_AXIS_LEFT_X, -1, "the left stick all the way left"],
	[JOY_AXIS_LEFT_X, 1, "the left stick all the way right"],
	[JOY_AXIS_LEFT_Y, -1, "the left stick all the way up"],
	[JOY_AXIS_LEFT_Y, 1, "the left stick all the way down"],
	[JOY_AXIS_RIGHT_X, -1, "the right stick all the way left"],
	[JOY_AXIS_RIGHT_X, 1, "the right stick all the way right"],
	[JOY_AXIS_RIGHT_Y, -1, "the right stick all the way up"],
	[JOY_AXIS_RIGHT_Y, 1, "the right stick all the way down"],
	[JOY_AXIS_TRIGGER_LEFT, 1, "the left trigger (LT, L2) all the way"],
	[JOY_AXIS_TRIGGER_RIGHT, 1, "the right trigger (RT, R2) all the way"],
]

var _title: Label
var _text: Label
var _status: Label
var _failures := 0
var _passed := 0
var _controllers := 0
var _events: Array[String] = []


func _initialize() -> void:
	var panel := VBoxContainer.new()
	panel.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT, Control.PRESET_MODE_MINSIZE, 32)
	panel.add_theme_constant_override("separation", 24)
	root.add_child(panel)
	_title = _label(panel, 22)
	_text = _label(panel, 40)
	_text.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_status = _label(panel, 20)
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
	_status.text = "%s %s: %s %s" % [kind, step, result, saw]


# Waits until the check returns true or the time is up; the time left is
# shown. True when the check became true.
func _until(check: Callable, seconds: float) -> bool:
	var end := Time.get_ticks_msec() + int(seconds * 1000)
	while Time.get_ticks_msec() < end:
		if check.call():
			return true
		_status.text = "%d s left" % ceili((end - Time.get_ticks_msec()) / 1000.0)
		await process_frame
	return check.call()


func _pressed_buttons(device: int) -> Array[int]:
	var pressed: Array[int] = []
	for button in range(JOY_BUTTON_SDL_MAX):
		if Input.is_joy_button_pressed(device, button):
			pressed.append(button)
	return pressed


func _released(device: int) -> void:
	await _until(func(): return _pressed_buttons(device).is_empty() and _centred(device), 5.0)


func _centred(device: int) -> bool:
	for axis in range(JOY_AXIS_SDL_MAX):
		if absf(Input.get_joy_axis(device, axis)) > 0.4:
			return false
	return true


# A or Enter: yes; B or Escape: no; null when nobody answers.
func _answer(device: int, seconds: float) -> Variant:
	var answer = [null]
	await _until(func():
		if (device >= 0 and Input.is_joy_button_pressed(device, JOY_BUTTON_A)) or Input.is_key_pressed(KEY_ENTER):
			answer[0] = true
		elif (device >= 0 and Input.is_joy_button_pressed(device, JOY_BUTTON_B)) or Input.is_key_pressed(KEY_ESCAPE):
			answer[0] = false
		return answer[0] != null, seconds)
	if device >= 0:
		await _released(device)
	return answer[0]


func _run() -> void:
	print("godot-g4: start joypads %s" % [Input.get_connected_joypads()])
	for kind in ["usb", "bluetooth"]:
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
	await _until(func(): return false, 3.0)
	quit(0 if _failures == 0 else 1)


func _round(kind: String) -> void:
	var how := "Plug a controller into a USB port." if kind == "usb" else \
			"Pair a Bluetooth controller in Settings (Bluetooth) if it is not paired yet, then turn it on.\nUnplug the USB cable first."
	# A controller already there from the round before is not this round's.
	var before := Input.get_connected_joypads()
	_events.clear()
	_show("%s controller: connect" % kind.to_upper(), how + "\n\nNo controller? Wait a minute and this round is skipped.")
	var found := [-1]
	var came := await _until(func():
		for d in Input.get_connected_joypads():
			if kind == "usb" or not before.has(d) or _events.has("connected %d" % d):
				found[0] = d
				return true
		return false, CONNECT_SECONDS)
	var device: int = found[0]
	if not came:
		_result(kind, "connect", "skipped", "no controller within %d s" % CONNECT_SECONDS)
		return
	_controllers += 1
	var info := Input.get_joy_info(device)
	_result(kind, "connect", "ok", "device %d name '%s' guid %s known %s rumble %s motion %s info %s" % [
			device, Input.get_joy_name(device), Input.get_joy_guid(device), Input.is_joy_known(device),
			Input.has_joy_vibration(device), Input.has_joy_motion_sensors(device), info])
	await _released(device)

	# Buttons, in SDL order.
	var buttons_ok := 0
	for entry in BUTTONS:
		var want: int = entry[0]
		_show("%s controller: buttons" % kind.to_upper(), "Press %s.\n\n(Nothing happens on that button? Wait, and it is skipped.)" % entry[1])
		var seen := [[]]
		var pressed := await _until(func():
			seen[0] = _pressed_buttons(device)
			return not seen[0].is_empty(), STEP_SECONDS)
		var got: Array = seen[0]
		if not pressed:
			_result(kind, "button %d" % want, "skipped", "nothing pressed")
		elif got.size() == 1 and got[0] == want:
			_result(kind, "button %d" % want, "ok", entry[1])
			buttons_ok += 1
		else:
			_result(kind, "button %d" % want, "FAIL", "got %s for %s" % [got, entry[1]])
		await _released(device)
	print("godot-g4: %s buttons %d of %d" % [kind, buttons_ok, BUTTONS.size()])

	# Axes.
	for entry in AXES:
		var axis: int = entry[0]
		var way: int = entry[1]
		_show("%s controller: sticks and triggers" % kind.to_upper(), "Push %s, then let go." % entry[2])
		var others := ""
		var moved := await _until(func():
			return Input.get_joy_axis(device, axis) * way > PAST, STEP_SECONDS)
		for a in range(JOY_AXIS_SDL_MAX):
			if a != axis and absf(Input.get_joy_axis(device, a)) > PAST:
				others += " axis %d %.2f" % [a, Input.get_joy_axis(device, a)]
		var value := Input.get_joy_axis(device, axis)
		if not moved:
			_result(kind, "axis %d %s" % [axis, "+" if way > 0 else "-"], "skipped", "value %.2f" % value)
		else:
			_result(kind, "axis %d %s" % [axis, "+" if way > 0 else "-"], "ok" if others.is_empty() else "FAIL",
					"value %.2f%s" % [value, (" also" + others) if others else ""])
		await _released(device)

	# Rumble.
	if Input.has_joy_vibration(device):
		_show("%s controller: rumble" % kind.to_upper(), "The controller rumbles for a second now.\n\nDid you feel it? A or Enter: yes. B or Escape: no.")
		await _until(func(): return false, 1.0)
		Input.start_joy_vibration(device, 0.6, 1.0, 1.0)
		var felt = await _answer(device, STEP_SECONDS)
		Input.stop_joy_vibration(device)
		_result(kind, "rumble", "skipped" if felt == null else ("ok" if felt else "FAIL"),
				"felt %s" % felt)
	else:
		_result(kind, "rumble", "skipped", "the controller reports no rumble")

	# Motion sensors.
	if Input.has_joy_motion_sensors(device):
		Input.set_joy_motion_sensors_enabled(device, true)
		await _until(func(): return false, 0.5)
		var start := Input.get_joy_gravity(device)
		_show("%s controller: motion" % kind.to_upper(), "Hold the controller flat, then tilt it on its side.")
		var tilted := await _until(func():
			var now := Input.get_joy_gravity(device)
			return start.length() > 0.1 and now.length() > 0.1 and rad_to_deg(start.angle_to(now)) > 45, STEP_SECONDS)
		_result(kind, "motion", "ok" if tilted else "skipped",
				"gravity %s -> %s gyro %s rate %.0f Hz" % [start, Input.get_joy_gravity(device),
				Input.get_joy_gyroscope(device), Input.get_joy_motion_sensors_rate(device)])
		Input.set_joy_motion_sensors_enabled(device, false)
	else:
		_result(kind, "motion", "skipped", "the controller reports no motion sensors")

	# Unplug and back.
	var off := "Unplug the controller." if kind == "usb" else "Turn the controller off (hold the Guide button), or move it out of range."
	var on := "Plug it in again." if kind == "usb" else "Turn it on again."
	_show("%s controller: unplug" % kind.to_upper(), off)
	var gone := await _until(func(): return not Input.get_connected_joypads().has(device), STEP_SECONDS * 2)
	if not gone:
		_result(kind, "unplug", "skipped", "still connected")
		return
	_result(kind, "unplug", "ok", "device %d gone" % device)
	_show("%s controller: plug in again" % kind.to_upper(), on)
	var back := await _until(func(): return not Input.get_connected_joypads().is_empty(), STEP_SECONDS * 2)
	_result(kind, "replug", "ok" if back else "skipped", "joypads %s" % [Input.get_connected_joypads()])
	if kind == "usb" and back:
		_show("USB controller: done", "Unplug the USB controller again for the Bluetooth round.")
		await _until(func(): return Input.get_connected_joypads().is_empty(), STEP_SECONDS * 2)
