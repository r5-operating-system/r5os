# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G1, 2D: flat colours at known places on a known background, drawn
# by the Forward+ renderer. Run with --write-movie; g1_check.gd reads the
# frames. The places and colours are in g1_check.gd too.
extends SceneTree


class Shapes:
	extends Node2D

	func _draw() -> void:
		draw_rect(Rect2(40, 40, 120, 120), Color8(220, 40, 40))
		draw_rect(Rect2(200, 40, 120, 120), Color8(40, 200, 60))
		draw_rect(Rect2(360, 40, 120, 120), Color8(50, 80, 230))
		draw_circle(Vector2(560, 100), 60, Color8(250, 250, 250))
		draw_line(Vector2(40, 260), Vector2(600, 300), Color8(250, 200, 0), 8)


func _initialize() -> void:
	RenderingServer.set_default_clear_color(Color8(26, 51, 77))
	root.add_child(Shapes.new())
	print("godot-g1: 2d method %s driver %s adapter %s" % [
		RenderingServer.get_current_rendering_method(),
		RenderingServer.get_current_rendering_driver_name(),
		RenderingServer.get_video_adapter_name()])
