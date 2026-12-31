extends Node3D
## The display: connects the simulator link to the parts of the scene and picks the view.

@onready var _link: AstroSimEngineLink = $AstroSimEngineLink
@onready var _xr_rig: XrRig = $Aircraft/PilotEye/XrRig
@onready var _chase_camera: ChaseCamera = $ChaseCamera
@onready var _link_status: LinkStatus = $LinkStatus


func _ready() -> void:
	_link.connection_changed.connect(_link_status.show_connected)
	ViewMode.apply(_xr_rig, _chase_camera)
