extends GutTest
## The whole main scene, first with a silent simulator and then with a fake engine on the loopback interface.

const MAIN: PackedScene = preload("res://main/main.tscn")
const SUBSCRIBE_HEADER: Array[int] = [0x7A, 0xA5, 0x01, 0x03]
const STATE_POSITION := Vector3(1234.5, 90.125, 678.25)

var _server: PacketPeerUDP
var _main: Node3D
var _client_ip := ""
var _client_port := 0


func before_each() -> void:
	# The scene is always pointed at a socket of the test's own, so that a real simulator cannot answer it.
	_server = PacketPeerUDP.new()
	assert_eq(_server.bind(0, "127.0.0.1"), OK)
	_client_port = 0
	_main = MAIN.instantiate() as Node3D
	var link := _main.get_node("AstroSimEngineLink") as AstroSimEngineLink
	link.port = _server.get_local_port()


func after_each() -> void:
	_server.close()


func _status_text() -> String:
	return (_main.get_node("LinkStatus/Label") as Label).text


func _received_subscribe() -> bool:
	while _server.get_available_packet_count() > 0:
		var packet := _server.get_packet()
		if packet.size() == 8 and Array(packet.slice(0, 4)) == Array(SUBSCRIBE_HEADER):
			_client_ip = _server.get_packet_ip()
			_client_port = _server.get_packet_port()
	return _client_port != 0


func test_without_a_simulator_the_desktop_view_waits() -> void:
	add_child_autofree(_main)
	await wait_process_frames(5)

	var chase := _main.get_node("ChaseCamera") as Camera3D
	assert_eq(get_viewport().get_camera_3d(), chase, "the chase camera is current")
	assert_false(_main.has_node("Aircraft/PilotEye/XrRig"), "the unused headset view is freed")
	assert_eq(_status_text(), "Waiting for simulator")


func test_follows_a_fake_engine() -> void:
	var aircraft := _main.get_node("Aircraft") as AstroSimAircraft
	# The test packet has a velocity; without extrapolation the position is exactly the one sent.
	aircraft.extrapolate = false
	add_child_autofree(_main)
	var subscribed: bool = await wait_until(_received_subscribe, 3.0)
	assert_true(subscribed, "the link subscribes")

	var path := ProjectSettings.globalize_path("res://") + "../../shared/proto/testdata/state.bin"
	var state := FileAccess.get_file_as_bytes(path)
	assert_gt(state.size(), 0, "state.bin is readable")
	_server.set_dest_address(_client_ip, _client_port)
	_server.put_packet(state)

	var arrived := func() -> bool: return aircraft.position.distance_to(STATE_POSITION) < 0.01
	var moved: bool = await wait_until(arrived, 3.0)
	assert_true(moved, "the aircraft moves, now at %s" % aircraft.position)
	assert_eq(_status_text(), "Connected")
