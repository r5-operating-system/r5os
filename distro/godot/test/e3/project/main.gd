# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# The exported game: says where it runs from and which .pck it loaded,
# stays 5 seconds (so run-e3.sh can see it in roster), then quits. Started
# through the roster, as the Deskbar does, it has no Terminal and not the
# environment of the script that opened it: the line also goes to
# user://godot-e3-game.txt (the game's own folder in the account's data
# folder, godot/app_userdata/E3 Game), which run-e3.sh reads.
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
	var f := FileAccess.open("user://godot-e3-game.txt", FileAccess.WRITE)
	if f:
		f.store_line(line)
		f.close()
	get_tree().create_timer(5.0).timeout.connect(get_tree().quit)
