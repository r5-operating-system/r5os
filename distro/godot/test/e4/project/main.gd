# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# The exported game: says whether it is a debug or a release build (which
# of the two packaged templates it came from), then quits.
extends Node2D


func _ready() -> void:
	print("godot-e4-game: hello debug %s" % OS.is_debug_build())
	get_tree().quit.call_deferred()
