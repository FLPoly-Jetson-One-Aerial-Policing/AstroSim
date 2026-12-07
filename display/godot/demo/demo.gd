extends Node3D
## Demo: shows the link status and the latest engine state, and keeps the camera on the aircraft.

@onready var link: AstroSimEngineLink = $AstroSimEngineLink
@onready var aircraft: AstroSimAircraft = $Aircraft
@onready var camera: Camera3D = $Camera3D
@onready var label: Label = $Label

var _offset := Vector3(0, 6, 14)

func _process(_delta: float) -> void:
	camera.global_position = aircraft.global_position + _offset
	camera.look_at(aircraft.global_position)
	var s := link.get_latest_state()
	var text := "AstroSim engine link: %s\n" % ("CONNECTED" if link.is_connected_to_engine() else "waiting for simulator...")
	if s != null:
		text += "sim_time: %.2f s  seq: %d\n" % [s.sim_time, s.seq]
		text += "position: %s\n" % s.position
		text += "engine_ok: %s  control_active: %s  deadman_tripped: %s" % [s.engine_ok, s.control_active, s.deadman_tripped]
	label.text = text
