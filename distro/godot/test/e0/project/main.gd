# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E0 (docs/design/GODOT-EDITOR.md). The main scene of the test project.
# User arguments (after --):
#   (none)          load the four imported files and check them
#   --e0-threads    start a Godot Thread and keep it alive for 8 s, so
#                   run-e0.sh can read its stack area with listarea
#   --e0-focus      in a window: print NOTIFICATION_APPLICATION_FOCUS_IN
#                   and _OUT for 30 s (run-e0.sh moves the focus with hey)
extends Node

var _thread: Thread


func say(text: String) -> void:
	print("godot-e0: " + text)


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if args.has("--e0-threads"):
		_threads()
	elif args.has("--e0-focus"):
		say("focus ready pid %d" % OS.get_process_id())
		get_tree().create_timer(30.0).timeout.connect(func(): get_tree().quit(0))
	else:
		_run()


func _run() -> void:
	var ok := true

	var png := load("res://texture.png") as Texture2D
	if png == null or png.get_width() != 16 or png.get_height() != 8:
		ok = false
		say("png failed %s" % [png])
	else:
		# Left half red, right half blue.
		var image := png.get_image()
		var left := image.get_pixel(2, 4)
		var right := image.get_pixel(13, 4)
		say("png 16x8 left %s right %s" % [left, right])
		if left.r < 0.9 or left.b > 0.1 or right.b < 0.9 or right.r > 0.1:
			ok = false

	var svg := load("res://icon.svg") as Texture2D
	if svg == null or svg.get_width() != 32 or svg.get_height() != 32:
		ok = false
		say("svg failed %s" % [svg])
	else:
		var corner := svg.get_image().get_pixel(1, 1)
		say("svg 32x32 corner %s" % [corner])
		if corner.g < 0.9 or corner.r > 0.1:
			ok = false

	var gltf := load("res://model.gltf") as PackedScene
	if gltf == null:
		ok = false
		say("gltf failed")
	else:
		var scene := gltf.instantiate()
		var mesh := scene.find_child("Triangle", true, false) as MeshInstance3D
		if mesh == null or mesh.mesh == null:
			ok = false
			say("gltf no Triangle mesh")
		else:
			var vertices: int = mesh.mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX].size()
			say("gltf Triangle vertices %d" % vertices)
			if vertices != 3:
				ok = false
		scene.free()

	var wav := load("res://beep.wav") as AudioStreamWAV
	if wav == null:
		ok = false
		say("wav failed")
	else:
		say("wav rate %d length %.2f" % [wav.mix_rate, wav.get_length()])
		if absf(wav.get_length() - 0.25) > 0.01:
			ok = false

	say("run done %s" % ("ok" if ok else "failed"))
	get_tree().quit(0 if ok else 1)


func _threads() -> void:
	_thread = Thread.new()
	_thread.start(func(): OS.delay_msec(8000))
	say("threads started pid %d" % OS.get_process_id())
	_thread.wait_to_finish()
	say("threads done")
	get_tree().quit(0)


func _notification(what: int) -> void:
	if what == NOTIFICATION_APPLICATION_FOCUS_IN:
		say("focus in")
	elif what == NOTIFICATION_APPLICATION_FOCUS_OUT:
		say("focus out")
