# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G1, 3D: the Forward+ test scene. A background colour, an unshaded
# box (its colour must come out as given), a lit sphere and its shadow on
# the ground from a directional light. Run with --write-movie and
# "-- --points <file>": on the first frame, the screen places of the parts
# to check go to that file as JSON, for g1_check.gd.
extends SceneTree

const BACKGROUND := Color8(30, 30, 60)
const BOX := Color8(200, 60, 40)

var _camera: Camera3D
var _light: DirectionalLight3D
var _sphere_at: Vector3
var _points_done := false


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
	var world := Node3D.new()
	root.add_child(world)

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = BACKGROUND
	environment.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.2, 0.2, 0.2)
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	world.add_child(world_environment)

	var camera := Camera3D.new()
	world.add_child(camera)
	camera.look_at_from_position(Vector3(0, 3, 6), Vector3(0, 0.5, 0))
	camera.make_current()

	var light := DirectionalLight3D.new()
	light.shadow_enabled = true
	world.add_child(light)
	light.look_at_from_position(Vector3.ZERO, Vector3(-0.3, -1.0, -0.4))

	var ground := PlaneMesh.new()
	ground.size = Vector2(12, 12)
	world.add_child(_mesh(ground, Color8(180, 180, 180), false, Vector3.ZERO))
	var box := BoxMesh.new()
	world.add_child(_mesh(box, BOX, true, Vector3(-1.6, 0.5, 0)))
	var sphere := SphereMesh.new()
	var sphere_at := Vector3(1.2, 1.2, 0)
	world.add_child(_mesh(sphere, Color8(230, 230, 230), false, sphere_at))

	_camera = camera
	_light = light
	_sphere_at = sphere_at
	print("godot-g1: 3d method %s driver %s adapter %s" % [
		RenderingServer.get_current_rendering_method(),
		RenderingServer.get_current_rendering_driver_name(),
		RenderingServer.get_video_adapter_name()])


# _initialize() runs before the root enters the tree (SceneTree::initialize()),
# where Camera3D.unproject_position() only gives (0, 0). The places are taken
# on the first frame instead, with the camera and the viewport as that frame
# draws them; the scene does not move, so every written frame has them.
func _process(_delta: float) -> bool:
	if _points_done:
		return false
	_points_done = true

	# The shadow of the sphere's centre on the ground, along the light.
	var towards := -_light.global_transform.basis.z
	var shadow_at := _sphere_at - towards * (_sphere_at.y / towards.y)
	# A lit place on the ground, as far from the camera as the shadow, clear
	# of both shadows and not hidden behind the sphere.
	var lit_at := shadow_at + Vector3(2.0, 0, 0)

	var points := {
		"background": [8, 8],
		"box": _screen(Vector3(-1.6, 0.5, 0)),
		"sphere": _screen(_sphere_at + Vector3(0, 0.3, 0.3)),
		"shadow": _screen(shadow_at),
		"lit": _screen(lit_at),
	}
	var size := root.get_visible_rect().size
	var ok := _camera.is_current()
	var seen := {}
	for part: String in points:
		var point: Array = points[part]
		if point[0] < 0 or point[1] < 0 or point[0] >= size.x or point[1] >= size.y or seen.has(str(point)):
			ok = false
		seen[str(point)] = true
	print("godot-g1: 3d points %s viewport %dx%d camera current %s %s" % [
		"ok" if ok else "FAIL", size.x, size.y, _camera.is_current(), JSON.stringify(points)])

	var args := OS.get_cmdline_user_args()
	var index := args.find("--points")
	if index >= 0 and index + 1 < args.size():
		var file := FileAccess.open(args[index + 1], FileAccess.WRITE)
		file.store_string(JSON.stringify(points))
		file.close()
	return false


func _screen(at: Vector3) -> Array:
	var point := _camera.unproject_position(at)
	return [int(round(point.x)), int(round(point.y))]
