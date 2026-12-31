extends GutTest
## The choice between the headset and the desktop window, checked without a headset.


## Stands in for a headset that started.
class StartedInterface:
	extends XRInterfaceExtension

	func _is_initialized() -> bool:
		return true


func test_no_interface_chooses_desktop() -> void:
	assert_false(ViewMode.is_xr(null))


func test_uninitialised_interface_chooses_desktop() -> void:
	assert_false(ViewMode.is_xr(OpenXRInterface.new()))


func test_initialised_interface_chooses_xr() -> void:
	assert_true(ViewMode.is_xr(StartedInterface.new()))
