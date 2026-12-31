class_name ChaseCamera
extends Camera3D
## The desktop view: follows a target from a fixed offset in world axes, so that its turns and tilts stay visible.

@export var target: Node3D
@export var offset := Vector3(0, 6, 14)


func _process(_delta: float) -> void:
	if target == null:
		return
	global_position = target.global_position + offset
	look_at(target.global_position)
