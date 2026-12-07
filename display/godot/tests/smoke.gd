extends SceneTree
## Headless smoke test:
##   godot --headless --path display/godot --script res://tests/smoke.gd
## Exits 0 on success, 1 on the first failure.

var _failed := false

func _fail(msg: String) -> void:
	printerr("SMOKE FAIL: ", msg)
	_failed = true
	quit(1)

func _check(cond: bool, msg: String) -> bool:
	if not cond:
		_fail(msg)
	return cond

func _read(name: String) -> PackedByteArray:
	var dir := ProjectSettings.globalize_path("res://") + "../../shared/proto/testdata/"
	return FileAccess.get_file_as_bytes(dir + name)

func _initialize() -> void:
	_run()

func _run() -> void:
	# 1. Classes registered.
	for c in ["AstroSimState", "AstroSimFcTelemetry", "AstroSimEngineLink", "AstroSimFcLink", "AstroSimAircraft"]:
		if not _check(ClassDB.class_exists(c), "class missing: " + c):
			return

	# 2. Decode golden vectors.
	var state_bytes := _read("state.bin")
	if not _check(state_bytes.size() > 0, "cannot read state.bin"):
		return
	var st := AstroSimState.decode(state_bytes)
	if not _check(st != null, "state.bin did not decode"):
		return
	if not _check(st.position.is_equal_approx(Vector3(1234.5, 90.125, 678.25)), "state position: %s" % st.position):
		return
	if not _check(st.engine_ok and st.control_active and not st.deadman_tripped, "state flags"):
		return
	if not _check(st.seq == 0xFFFFFFFE, "state seq: %d" % st.seq):
		return
	if not _check(st.echo_seq == 4242, "state echo_seq: %d" % st.echo_seq):
		return
	if not _check(st.motor_speeds.size() == 8, "motor_speeds size"):
		return
	if not _check(st.transform.origin.is_equal_approx(st.position), "transform origin"):
		return

	var fc := AstroSimFcTelemetry.decode(_read("fc_telemetry.bin"))
	if not _check(fc != null, "fc_telemetry.bin did not decode"):
		return
	if not _check(fc.seq == 9 and absf(fc.time_s - 123.456) < 1e-9, "fc seq/time"):
		return
	if not _check(fc.connected and fc.armed and not fc.mode_refused, "fc status"):
		return
	if not _check(fc.mode == AstroSimFcTelemetry.MODE_NO_GPS_HOLD and fc.mode_name == "no_gps_hold", "fc mode"):
		return
	if not _check(fc.gps_fix == AstroSimFcTelemetry.GPS_3D_FIX and fc.gps_sats == 12, "fc gps"):
		return
	if not _check(fc.sensors_synthesized and fc.pilot_spoofed, "fc provenance"):
		return
	if not _check(fc.warn_ekf_unhealthy and fc.warn_low_battery and not fc.warn_gps_lost, "fc warnings"):
		return
	if not _check(absf(fc.alt_msl_m - 160.5) < 1e-3 and absf(fc.battery_v - 48.25) < 1e-3, "fc values"):
		return
	if not _check(absf(fc.roll_deg - rad_to_deg(0.05)) < 1e-3, "fc roll_deg: %f" % fc.roll_deg):
		return
	if not _check(fc.motors.size() == 8 and absf(fc.motors[7] - 0.8) < 1e-5, "fc motors"):
		return

	# Garbage and wrong-stream datagrams decode to null (each logs a warning).
	if not _check(AstroSimState.decode(PackedByteArray([1, 2, 3])) == null, "garbage state not null"):
		return
	if not _check(AstroSimFcTelemetry.decode(PackedByteArray()) == null, "empty fc not null"):
		return
	if not _check(AstroSimState.decode(_read("subscribe.bin")) == null, "Subscribe decoded as State"):
		return
	if not _check(AstroSimState.decode(_read("fc_telemetry.bin")) == null, "FC telemetry decoded as State"):
		return

	# 3. Loopback fake engine.
	var server := PacketPeerUDP.new()
	if not _check(server.bind(0, "127.0.0.1") == OK, "cannot bind loopback socket"):
		return
	var port := server.get_local_port()
	var link := AstroSimEngineLink.new()
	link.port = port
	link.stale_timeout = 0.3
	var got_states: Array = []
	var conn_events: Array = []
	link.state_received.connect(func(s): got_states.append(s))
	link.connection_changed.connect(func(c): conn_events.append(c))
	root.add_child(link)

	var client_ip := ""
	var client_port := 0
	var deadline := Time.get_ticks_msec() + 3000
	while client_port == 0 and Time.get_ticks_msec() < deadline:
		await process_frame
		if server.get_available_packet_count() > 0:
			var pkt := server.get_packet()
			if pkt.size() == 8 and pkt[0] == 0x7A and pkt[1] == 0xA5 and pkt[2] == 0x01 and pkt[3] == 0x03:
				client_ip = server.get_packet_ip()
				client_port = server.get_packet_port()
	if not _check(client_port != 0, "no Subscribe received"):
		return

	server.set_dest_address(client_ip, client_port)
	server.put_packet(state_bytes)
	deadline = Time.get_ticks_msec() + 3000
	while got_states.is_empty() and Time.get_ticks_msec() < deadline:
		await process_frame
	if not _check(not got_states.is_empty(), "state_received did not fire"):
		return
	if not _check(got_states[0].position.is_equal_approx(Vector3(1234.5, 90.125, 678.25)), "link state position"):
		return
	if not _check(conn_events == [true], "expected connection_changed(true), got %s" % [conn_events]):
		return
	if not _check(link.is_connected_to_engine() and link.get_latest_state() != null, "link connected state"):
		return
	if not _check(link.get_stats()["accepted"] == 1, "stats accepted: %s" % [link.get_stats()]):
		return

	# Stop replying: the link must go stale.
	deadline = Time.get_ticks_msec() + 2000
	while conn_events.size() < 2 and Time.get_ticks_msec() < deadline:
		await process_frame
	if not _check(conn_events == [true, false], "expected connection_changed(false), got %s" % [conn_events]):
		return
	if not _check(not link.is_connected_to_engine(), "link still connected"):
		return

	link.queue_free()
	server.close()
	print("SMOKE OK")
	quit(0)
