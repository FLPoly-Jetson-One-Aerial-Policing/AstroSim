class_name XrRig
extends XROrigin3D
## The pilot's view through a headset. Its origin is where the pilot's eyes are when the session starts.

var _interface: OpenXRInterface

@onready var _camera: XRCamera3D = $XRCamera3D


## Draw the scene to the headset behind `interface`, which must already be initialised.
func activate(interface: OpenXRInterface) -> void:
	_interface = interface
	_camera.make_current()
	var viewport := get_viewport()
	viewport.use_xr = true
	# The headset paces the frames. Window v-sync would hold them to the monitor's rate.
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	# Variable rate shading needs a RenderingDevice, which the compatibility renderer does not have.
	if RenderingServer.get_rendering_device() != null:
		viewport.vrs_mode = Viewport.VRS_XR
	_interface.session_begun.connect(_on_session_begun)


func _on_session_begun() -> void:
	# One physics tick per headset frame avoids judder. Not every runtime reports its rate.
	var rate := _interface.display_refresh_rate
	if rate > 0.0:
		Engine.physics_ticks_per_second = roundi(rate)
