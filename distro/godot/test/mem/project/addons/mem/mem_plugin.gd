# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Issue #5534 from inside the editor: at fixed moments print Godot's own
# memory counters and ask run-mem.sh (or run-mem-linux.sh) for the
# program's memory as the system sees it. The moments:
#   ready   5 s after the editor started
#   idle    30 s later, the editor left alone
#   redraw  after 30 s of drawing every frame ("Update Continuously")
#   scene   10 s after opening main.tscn in the 2D editor
# Then it quits the editor. "godot-mem: ask memory <moment> <pid>" lines
# are answered by the script; the plug-in waits a few seconds for that.
@tool
extends EditorPlugin

const SETTING := "interface/editor/update_continuously"


func _ready() -> void:
	_run()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds, true, false, true).timeout


func _mib(bytes: float) -> String:
	return "%.1f" % (bytes / 1048576.0)


func _sample(moment: String) -> void:
	var p := Performance
	print("godot-mem: godot %s static %s MiB (peak %s), objects %d, resources %d, nodes %d" % [
			moment,
			_mib(p.get_monitor(Performance.MEMORY_STATIC)),
			_mib(p.get_monitor(Performance.MEMORY_STATIC_MAX)),
			p.get_monitor(Performance.OBJECT_COUNT),
			p.get_monitor(Performance.OBJECT_RESOURCE_COUNT),
			p.get_monitor(Performance.OBJECT_NODE_COUNT)])
	print("godot-mem: godot %s video %s MiB, textures %s MiB, buffers %s MiB" % [
			moment,
			_mib(p.get_monitor(Performance.RENDER_VIDEO_MEM_USED)),
			_mib(p.get_monitor(Performance.RENDER_TEXTURE_MEM_USED)),
			_mib(p.get_monitor(Performance.RENDER_BUFFER_MEM_USED))])
	print("godot-mem: godot %s pipelines compiled: canvas %d, mesh %d, surface %d, draw %d, specialization %d" % [
			moment,
			p.get_monitor(Performance.PIPELINE_COMPILATIONS_CANVAS),
			p.get_monitor(Performance.PIPELINE_COMPILATIONS_MESH),
			p.get_monitor(Performance.PIPELINE_COMPILATIONS_SURFACE),
			p.get_monitor(Performance.PIPELINE_COMPILATIONS_DRAW),
			p.get_monitor(Performance.PIPELINE_COMPILATIONS_SPECIALIZATION)])
	print("godot-mem: godot %s driver %s, method %s, adapter %s" % [
			moment, RenderingServer.get_current_rendering_driver_name(),
			RenderingServer.get_current_rendering_method(),
			RenderingServer.get_video_adapter_name()])
	# With --extra-gpu-memory-tracking the Vulkan driver's own host memory
	# (Godot's allocation callbacks), by object type. On Lavapipe that is
	# where the "device" lives too.
	var rd := RenderingServer.get_rendering_device()
	if rd != null and OS.get_cmdline_args().has("--extra-gpu-memory-tracking"):
		for line in rd.get_driver_and_device_memory_report().split("\n"):
			if not line.is_empty():
				print("godot-mem: driver %s %s" % [moment, line])
	print("godot-mem: ask memory %s %d" % [moment, OS.get_process_id()])
	await _wait(4.0)


func _run() -> void:
	await _wait(5.0)
	await _sample("ready")
	await _wait(30.0)
	await _sample("idle")
	var settings := EditorInterface.get_editor_settings()
	var before = settings.get_setting(SETTING)
	settings.set_setting(SETTING, true)
	await _wait(30.0)
	settings.set_setting(SETTING, before)
	await _sample("redraw")
	EditorInterface.open_scene_from_path("res://main.tscn")
	EditorInterface.set_main_screen_editor("2D")
	await _wait(10.0)
	await _sample("scene")
	print("godot-mem: finished")
	await _wait(1.0)
	get_tree().quit()
