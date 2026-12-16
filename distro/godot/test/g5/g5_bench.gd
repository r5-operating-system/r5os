# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G5: frame times of one 3D scene, for the renderer and driver given on
# the command line (--rendering-method, --rendering-driver, --resolution,
# --disable-vsync). The scene is G1's (a lit sphere and a box with a shadow
# from a directional light) with 64 turning lit cubes added, so each frame
# has some work. After the warm-up (the shaders are compiled then) it
# measures until it has the frames or the time is up, and prints one line:
#   godot-g5: bench <method> <driver> <w>x<h> vsync <on|off> refresh <hz>
#     frames <n> median <ms> p95 <ms> fps <n>
#     present <mode> adapter <name>
# and (#5548) two lines with the whole distribution of the frame times, so
# a median between two groups of frames shows as such:
#   godot-g5: frames <method> <driver> <w>x<h> vsync <on|off> min <ms>
#     p5 <ms> p25 <ms> p50 <ms> p75 <ms> p99 <ms> max <ms>
#     hist <=2:<n> <=4:<n> ... >50:<n>
#   godot-g5: frame-times <method> <driver> <w>x<h> ms <t1>,<t2>,...
#     (the first 120 measured frames, in order)
# User arguments: -- [--frames N] [--warmup N] [--seconds S]
#   [--vsync-mode fifo|mailbox|off]   (step G7: the present mode; "present"
#   prints the mode Godot got, which falls back to fifo when the driver
#   does not offer the one asked for)
extends SceneTree

var _frames := 300
var _warmup := 60
var _seconds := 30.0
var _cubes: Array[MeshInstance3D] = []
var _count := 0
var _last := 0
var _start := 0
var _times: Array[float] = []


func _mesh(mesh: Mesh, colour: Color, unshaded: bool, at: Vector3) -> MeshInstance3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = colour
	if unshaded:
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.material_override = material
	instance.position = at
	return instance


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	for i in range(args.size() - 1):
		match args[i]:
			"--frames":
				_frames = int(args[i + 1])
			"--warmup":
				_warmup = int(args[i + 1])
			"--seconds":
				_seconds = float(args[i + 1])
			"--vsync-mode":
				var modes := {
					"fifo": DisplayServer.VSYNC_ENABLED,
					"mailbox": DisplayServer.VSYNC_MAILBOX,
					"off": DisplayServer.VSYNC_DISABLED,
				}
				if modes.has(args[i + 1]):
					DisplayServer.window_set_vsync_mode(modes[args[i + 1]])

	var world := Node3D.new()
	root.add_child(world)

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color8(30, 30, 60)
	environment.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.2, 0.2, 0.2)
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	world.add_child(world_environment)

	var camera := Camera3D.new()
	world.add_child(camera)
	camera.look_at_from_position(Vector3(0, 4, 8), Vector3(0, 0.5, 0))
	camera.make_current()

	var light := DirectionalLight3D.new()
	light.shadow_enabled = true
	world.add_child(light)
	light.look_at_from_position(Vector3.ZERO, Vector3(-0.3, -1.0, -0.4))

	var ground := PlaneMesh.new()
	ground.size = Vector2(16, 16)
	world.add_child(_mesh(ground, Color8(180, 180, 180), false, Vector3.ZERO))
	world.add_child(_mesh(BoxMesh.new(), Color8(200, 60, 40), true, Vector3(-1.6, 0.5, 0)))
	world.add_child(_mesh(SphereMesh.new(), Color8(230, 230, 230), false, Vector3(1.2, 1.2, 0)))

	var cube := BoxMesh.new()
	cube.size = Vector3(0.4, 0.4, 0.4)
	for x in range(8):
		for z in range(8):
			var colour := Color.from_hsv((x * 8 + z) / 64.0, 0.6, 0.9)
			var instance := _mesh(cube, colour, false, Vector3(x - 3.5, 2.5, z - 5.5))
			world.add_child(instance)
			_cubes.append(instance)


func _process(delta: float) -> bool:
	for instance in _cubes:
		instance.rotate_y(delta)
	var now := Time.get_ticks_usec()
	_count += 1
	if _count == _warmup:
		_start = now
	elif _count > _warmup:
		_times.append((now - _last) / 1000.0)
	_last = now
	var timed_out := _count > _warmup and (now - _start) / 1000000.0 >= _seconds
	if _times.size() < _frames and not timed_out:
		return false
	_report()
	return true


func _report() -> void:
	var sorted := _times.duplicate()
	sorted.sort()
	var median := 0.0
	var p95 := 0.0
	var total := 0.0
	if not sorted.is_empty():
		median = sorted[sorted.size() / 2]
		p95 = sorted[min(sorted.size() - 1, int(sorted.size() * 0.95))]
		for t in sorted:
			total += t
	var size := root.get_visible_rect().size
	var vsync := DisplayServer.window_get_vsync_mode() != DisplayServer.VSYNC_DISABLED
	var present := {
		DisplayServer.VSYNC_ENABLED: "fifo",
		DisplayServer.VSYNC_MAILBOX: "mailbox",
		DisplayServer.VSYNC_ADAPTIVE: "fifo-relaxed",
		DisplayServer.VSYNC_DISABLED: "immediate",
	}
	print("godot-g5: bench %s %s %dx%d vsync %s refresh %.1f frames %d median %.2f p95 %.2f fps %.1f present %s adapter %s" % [
		RenderingServer.get_current_rendering_method(),
		RenderingServer.get_current_rendering_driver_name(),
		size.x, size.y, "on" if vsync else "off",
		DisplayServer.screen_get_refresh_rate(),
		sorted.size(), median, p95,
		sorted.size() * 1000.0 / total if total > 0 else 0.0,
		present.get(DisplayServer.window_get_vsync_mode(), "unknown"),
		RenderingServer.get_video_adapter_name()])
	_report_distribution(sorted, size, vsync)


# #5548: one value of the sorted frame times at fraction q.
func _at(sorted: Array, q: float) -> float:
	return sorted[min(sorted.size() - 1, int(sorted.size() * q))]


func _report_distribution(sorted: Array, size: Vector2, vsync: bool) -> void:
	if sorted.is_empty():
		return
	var label := "%s %s %dx%d" % [
		RenderingServer.get_current_rendering_method(),
		RenderingServer.get_current_rendering_driver_name(), size.x, size.y]
	var edges := [2.0, 4.0, 6.0, 8.0, 10.0, 12.0, 14.0, 16.0, 17.0, 18.0,
		20.0, 25.0, 33.0, 50.0]
	var counts := []
	counts.resize(edges.size() + 1)
	counts.fill(0)
	for t in sorted:
		var bin := edges.size()
		for i in range(edges.size()):
			if t <= edges[i]:
				bin = i
				break
		counts[bin] += 1
	var hist := PackedStringArray()
	for i in range(edges.size()):
		hist.append("<=%d:%d" % [int(edges[i]), counts[i]])
	hist.append(">%d:%d" % [int(edges[edges.size() - 1]), counts[edges.size()]])
	print("godot-g5: frames %s vsync %s min %.2f p5 %.2f p25 %.2f p50 %.2f p75 %.2f p99 %.2f max %.2f hist %s" % [
		label, "on" if vsync else "off", sorted[0], _at(sorted, 0.05),
		_at(sorted, 0.25), _at(sorted, 0.5), _at(sorted, 0.75),
		_at(sorted, 0.99), sorted[sorted.size() - 1], " ".join(hist)])
	var first := PackedStringArray()
	for i in range(min(120, _times.size())):
		first.append("%.2f" % _times[i])
	print("godot-g5: frame-times %s ms %s" % [label, ",".join(first)])
