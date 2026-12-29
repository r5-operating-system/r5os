# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E2 (docs/design/GODOT-EDITOR.md): the game the editor runs with Play.
# It says hello to the editor's debugger, draws a moving square and calls
# tick() every frame; the plug-in (addons/e2) puts a breakpoint on the line
# marked below.
extends Node2D

var ticks := 0


func _ready() -> void:
	var embedded := Engine.is_embedded_in_editor()
	var line := "godot-e2-game: hello pid %d embedded %s display %s windows %d" % [
			OS.get_process_id(), embedded, DisplayServer.get_name(),
			DisplayServer.get_window_list().size()]
	print(line)
	if EngineDebugger.is_active():
		EngineDebugger.send_message("e2:hello", [OS.get_process_id(), embedded,
				DisplayServer.get_name()])
	# What the game has in device memory once it draws (step E2, round 2:
	# where the game's 450 MiB heap goes).
	await get_tree().create_timer(2.0).timeout
	var mib := 1024.0 * 1024.0
	print("godot-e2-game: memory video %s, textures %.0f MiB, buffers %.0f MiB, all %.0f MiB" % [
			RenderingServer.get_video_adapter_name(),
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) / mib,
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) / mib,
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / mib])


func _process(_delta: float) -> void:
	tick()
	queue_redraw()


func tick() -> void:
	ticks += 1 # E2 BREAK HERE


func _draw() -> void:
	var x := float(ticks % 540)
	draw_rect(Rect2(50.0 + x, 130.0, 100.0, 100.0), Color(0.2, 0.6, 1.0))
