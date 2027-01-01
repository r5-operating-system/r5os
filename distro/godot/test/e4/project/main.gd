# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# The exported game: says whether it is a debug or a release build (which
# of the two packaged templates it came from), then quits. With the user
# argument --wait it stays 8 s first, so run-e4.sh can read its window's
# title.
extends Node2D


func _ready() -> void:
	print("godot-e4-game: hello debug %s" % OS.is_debug_build())
	if OS.get_cmdline_user_args().has("--wait"):
		await get_tree().create_timer(8.0).timeout
	get_tree().quit.call_deferred()
