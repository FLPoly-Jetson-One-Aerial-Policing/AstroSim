extends GutHookScript
## Fails the run when a test script does not compile. GUT only warns about such a script and leaves it out, so a
## typing mistake in a test would otherwise pass.

const TESTS_DIR := "res://tests"


func run() -> void:
	var scripts := _test_scripts(TESTS_DIR)
	if scripts.is_empty():
		printerr("No test scripts in ", TESTS_DIR)
		set_exit_code(1)
	for path in scripts:
		var script := load(path) as Script
		if script == null or not script.can_instantiate():
			printerr("Test script did not load: ", path)
			set_exit_code(1)


## Every test_*.gd under `dir`, including subdirectories.
func _test_scripts(dir: String) -> PackedStringArray:
	var found := PackedStringArray()
	for file in DirAccess.get_files_at(dir):
		if file.begins_with("test_") and file.ends_with(".gd"):
			found.append(dir.path_join(file))
	for subdir in DirAccess.get_directories_at(dir):
		found.append_array(_test_scripts(dir.path_join(subdir)))
	return found
