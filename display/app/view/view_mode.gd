class_name ViewMode
extends RefCounted
## Chooses between the headset and the desktop window, and frees the view that is not used.


## True when there is a headset to draw to. A missing headset is normal and selects the desktop view.
static func is_xr(interface: XRInterface) -> bool:
	# Godot starts OpenXR before the project loads, so an interface that is not initialised now never will be.
	return interface != null and interface.is_initialized()


## Uses the rig if a headset started and the chase camera otherwise, and frees the other one.
static func apply(rig: XrRig, chase: ChaseCamera) -> void:
	var interface := XRServer.find_interface("OpenXR") as OpenXRInterface
	if is_xr(interface):
		rig.activate(interface)
		chase.queue_free()
	else:
		chase.make_current()
		rig.queue_free()
