extends GutTest
## The desktop camera stays at its offset from whatever it follows.


func test_keeps_offset_from_moving_target() -> void:
	var target := Node3D.new()
	var camera := ChaseCamera.new()
	camera.target = target
	camera.offset = Vector3(1, 2, 3)
	add_child_autofree(target)
	add_child_autofree(camera)

	for position: Vector3 in [Vector3(10, 0, 0), Vector3(-5, 40, 250)]:
		target.position = position
		await wait_process_frames(2)
		assert_almost_eq(camera.global_position, position + Vector3(1, 2, 3), Vector3.ONE * 0.001)
