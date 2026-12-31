class_name LinkStatus
extends CanvasLayer
## Says whether the simulator is sending data. It is 2D, so it is for the desktop window, not the headset.

@onready var _label: Label = $Label


func _ready() -> void:
	show_connected(false)


static func text_for(connected: bool) -> String:
	return "Connected" if connected else "Waiting for simulator"


func show_connected(connected: bool) -> void:
	_label.text = text_for(connected)
