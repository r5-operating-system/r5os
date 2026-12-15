# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# The exported game: says where it runs from and which .pck it loaded,
# stays 5 seconds (so run-e3.sh can see it in roster), then quits. Started
# through the roster, as the Deskbar does, it has no Terminal: the line
# also goes to $TMPDIR/godot-e3-game.txt (or /tmp).
extends Node2D


func _ready() -> void:
	var exe := OS.get_executable_path()
	var pck := exe.get_basename() + ".pck"
	var line := "godot-e3-game: hello exe %s pck %s name %s version %s" % [
		exe,
		"beside" if FileAccess.file_exists(pck) else "embedded",
		ProjectSettings.get_setting("application/config/name"),
		ProjectSettings.get_setting("application/config/version")]
	print(line)
	var folder := OS.get_environment("TMPDIR")
	if folder.is_empty():
		folder = "/tmp"
	var f := FileAccess.open(folder.path_join("godot-e3-game.txt"), FileAccess.WRITE)
	if f:
		f.store_line(line)
		f.close()
	get_tree().create_timer(5.0).timeout.connect(get_tree().quit)
