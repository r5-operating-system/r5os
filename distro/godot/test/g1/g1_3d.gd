# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G1, 3D: the Forward+ test scene. A background colour, an unshaded
# box (its colour must come out as given), a lit sphere and its shadow on
# the ground from a directional light. Run with --write-movie and
# "-- --points <file>": the screen places of the parts to check go to that
# file as JSON, for g1_check.gd.
extends SceneTree

const BACKGROUND := Color8(30, 30, 60)
const BOX := Color8(200, 60, 40)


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

	# The shadow of the sphere's centre on the ground, along the light.
	var towards := -light.global_transform.basis.z
	var shadow_at := sphere_at - towards * (sphere_at.y / towards.y)
	# A lit place on the ground, as far from the camera as the shadow, clear
	# of both shadows and not hidden behind the sphere.
	var lit_at := shadow_at + Vector3(2.0, 0, 0)

	var points := {
		"background": [8, 8],
		"box": _screen(camera, Vector3(-1.6, 0.5, 0)),
		"sphere": _screen(camera, sphere_at + Vector3(0, 0.3, 0.3)),
		"shadow": _screen(camera, shadow_at),
		"lit": _screen(camera, lit_at),
	}
	var args := OS.get_cmdline_user_args()
	var index := args.find("--points")
	if index >= 0 and index + 1 < args.size():
		var file := FileAccess.open(args[index + 1], FileAccess.WRITE)
		file.store_string(JSON.stringify(points))
		file.close()
	print("godot-g1: 3d method %s driver %s adapter %s points %s" % [
		RenderingServer.get_current_rendering_method(),
		RenderingServer.get_current_rendering_driver_name(),
		RenderingServer.get_video_adapter_name(),
		JSON.stringify(points)])


func _screen(camera: Camera3D, at: Vector3) -> Array:
	var point := camera.unproject_position(at)
	return [int(round(point.x)), int(round(point.y))]
