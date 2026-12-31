extends Node
## `-- --self-check` starts the app, checks that it came up, and exits 0 or 1. An exported app cannot run the tests,
## so this is what shows that an export works.
##
## It is a node of its own in the main scene and names no other script, so that it still runs, and reports the
## failure, when another script does not compile or the add-on is missing.

const FLAG := "--self-check"
const FRAMES := 10
const CLASSES: Array[String] = ["AstroSimEngineLink", "AstroSimAircraft", "AstroSimFcLink", "AstroSimStateLink"]
const NODES: Array[String] = ["AstroSimEngineLink", "World", "Aircraft/PilotEye", "LinkStatus/Label"]


func _ready() -> void:
	if FLAG in OS.get_cmdline_user_args():
		_run()


func _run() -> void:
	for frame in FRAMES:
		await get_tree().process_frame
	var reason := _failure()
	if reason.is_empty():
		print("SELF-CHECK OK")
		get_tree().quit(0)
	else:
		printerr("SELF-CHECK FAIL: ", reason)
		get_tree().quit(1)


## The first thing that is wrong, or an empty string.
func _failure() -> String:
	for name_of_class in CLASSES:
		if not ClassDB.class_exists(name_of_class):
			return "add-on class missing: " + name_of_class
	var main := get_parent()
	for path in NODES:
		if not main.has_node(path):
			return "node missing: " + path
	# main.gd frees one of the two views. Both still being there means that it did not run.
	if main.has_node("ChaseCamera") == main.has_node("Aircraft/PilotEye/XrRig"):
		return "no view was chosen"
	if get_viewport().get_camera_3d() == null:
		return "no camera is current"
	return ""
