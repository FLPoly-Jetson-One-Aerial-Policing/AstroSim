extends SceneTree
## Headless smoke test:
##   godot --headless --path display/godot-test --script res://tests/smoke.gd
## Exits 0 on success, 1 on the first failure.

# Each check returns as soon as it fails, so that the first failure is the one reported.
# gdlint: disable=max-returns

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


## Kill a process we started. A failed create_process returns -1, and kill(-1) would signal every process we own.
func _kill(pid: int) -> void:
	if pid > 0:
		OS.kill(pid)


func _wait_for(cond: Callable, timeout_ms: int) -> bool:
	var deadline := Time.get_ticks_msec() + timeout_ms
	while not cond.call() and Time.get_ticks_msec() < deadline:
		await process_frame
	return cond.call()


func _initialize() -> void:
	_run()


func _run() -> void:
	# 1. Classes registered.
	for c in [
		"AstroSimState",
		"AstroSimFcTelemetry",
		"AstroSimEngineLink",
		"AstroSimFcLink",
		"AstroSimAircraft",
		"AstroSimStateLink",
		"AstroSimSettings",
		"AstroSimMapSettings",
		"AstroSimWeather"
	]:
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

	# 4. State API: typed settings classes and requests.
	if not _check_state_classes():
		return
	if not await _check_state_version_problem():
		return
	if not await _check_state_live():
		return
	print("SMOKE OK")
	quit(0)


## Settings classes and local request validation. Needs no server.
func _check_state_classes() -> bool:
	var weather := AstroSimWeather.new()
	weather.wind_speed_mps = 7.5
	weather.wind_from_deg = 270.0
	if not _check(weather.wind_speed_mps == 7.5 and weather.wind_from_deg == 270.0, "weather round trip"):
		return false
	var hint := ""
	for p in ClassDB.class_get_property_list("AstroSimWeather", true):
		if p["name"] == "wind_speed_mps":
			hint = p["hint_string"]
	if not _check(hint == "0,60,0.01", "wind_speed_mps hint: '%s'" % hint):
		return false
	var settings := AstroSimSettings.new()
	if not _check(settings.map is AstroSimMapSettings and settings.weather is AstroSimWeather, "settings sections"):
		return false
	if not _check(settings.map.id == "default" and settings.weather.wind_speed_mps == 0.0, "settings defaults"):
		return false

	var link := AstroSimStateLink.new()
	link.autostart = false
	if not _check(link.host == "127.0.0.1" and link.port == 8767 and link.autostart == false, "state link defaults"):
		return false
	if not _check(link.get_revision() == 0 and not link.is_connected_to_state(), "state link initial state"):
		return false
	# Out-of-range, non-finite and null values are refused locally: -1, and the error names the field.
	var bad := AstroSimWeather.new()
	bad.wind_speed_mps = 61.0
	if not _check(link.request_weather_set(bad) == -1, "wind_speed_mps = 61 was accepted"):
		return false
	if not _check("windSpeedMps" in link.get_last_error(), "last_error for 61: '%s'" % link.get_last_error()):
		return false
	bad.wind_speed_mps = NAN
	if not _check(link.request_weather_set(bad) == -1, "wind_speed_mps = NAN was accepted"):
		return false
	if not _check("windSpeedMps" in link.get_last_error(), "last_error for NAN: '%s'" % link.get_last_error()):
		return false
	bad.wind_speed_mps = 1.0
	bad.gust_speed_mps = INF
	if not _check(link.request_weather_set(bad) == -1 and "gustSpeedMps" in link.get_last_error(), "INF accepted"):
		return false
	var bad_map := AstroSimMapSettings.new()
	bad_map.id = "Not Valid!"
	if not _check(link.request_map_set(bad_map) == -1 and "id" in link.get_last_error(), "bad map id accepted"):
		return false
	if not _check(link.request_map_set(null) == -1, "null map accepted"):
		return false
	# A valid request on a link that was never started is refused, too.
	var ok := AstroSimMapSettings.new()
	ok.id = "campus"
	if not _check(link.request_map_set(ok) == -1 and "start" in link.get_last_error(), "request before start"):
		return false
	link.free()
	return true


## Answer GET requests on `server` with the given JSON body. `peers` keeps the open connections between calls.
func _serve_json(server: TCPServer, peers: Array, body: String) -> void:
	while server.is_connection_available():
		peers.append(server.take_connection())
	for peer: StreamPeerTCP in peers.duplicate():
		peer.poll()
		if peer.get_status() != StreamPeerTCP.STATUS_CONNECTED:
			peers.erase(peer)
		elif peer.get_available_bytes() > 0:
			peer.get_data(peer.get_available_bytes())
			var payload := body.to_utf8_buffer()
			var head := (
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n"
				% payload.size()
			)
			peer.put_data(head.to_utf8_buffer() + payload)
			peer.disconnect_from_host()
			peers.erase(peer)


## A server on another protocol major: the link reports connection_changed(false) even though it never connected,
## keeps the reason in last_error, and does not retry.
func _check_state_version_problem() -> bool:
	var server := TCPServer.new()
	if not _check(
		server.listen(0, "127.0.0.1") == OK and server.get_local_port() > 0, "cannot listen for the version check"
	):
		return false
	var peers: Array = []
	var link := AstroSimStateLink.new()
	link.host = "127.0.0.1"
	link.port = server.get_local_port()
	link.autostart = false
	var connected: Array = []
	link.connection_changed.connect(func(c): connected.append(c))
	root.add_child(link)
	link.start()
	var body := '{"ok":true,"protocol":"99.0","schemaHash":"x","epoch":"e","revision":0}'
	var ok := await _wait_for(
		func():
			_serve_json(server, peers, body)
			return not connected.is_empty(),
		5000
	)
	for i in 30:
		_serve_json(server, peers, body)
		await process_frame
	var error := link.get_last_error()
	var running := link.is_connected_to_state()
	link.queue_free()
	server.stop()
	return _check(
		ok and connected == [false] and not running and "99.0" in error,
		"version problem: connection_changed %s, error '%s'" % [connected, error]
	)


## Live checks against a running astrosim-stateapi, given as ASTROSIM_STATEAPI_SMOKE=host:port.
func _check_state_live() -> bool:
	var target := OS.get_environment("ASTROSIM_STATEAPI_SMOKE")
	if target.is_empty():
		print("SKIP state API live checks (set ASTROSIM_STATEAPI_SMOKE=host:port)")
		return true
	var parts := target.rsplit(":", true, 1)
	if not _check(parts.size() == 2 and parts[1].is_valid_int(), "ASTROSIM_STATEAPI_SMOKE must be host:port"):
		return false
	var link := AstroSimStateLink.new()
	link.host = parts[0]
	link.port = int(parts[1])
	link.autostart = false
	var connected: Array = []
	var finished: Array = []
	var map_changes: Array = []
	var reloads: Array = []
	link.connection_changed.connect(func(c): connected.append(c))
	link.request_finished.connect(func(id, accepted, error): finished.append([id, accepted, error]))
	link.map_changed.connect(func(m, revision, source): map_changes.append([m.id, revision, source]))
	link.state_reloaded.connect(func(s): reloads.append(s))
	root.add_child(link)
	link.start()
	if not _check(
		await _wait_for(func(): return connected == [true], 5000),
		"no connection_changed(true): %s, error: %s" % [connected, link.get_last_error()]
	):
		return false
	if not _check(link.is_connected_to_state() and link.get_settings() is AstroSimSettings, "state link connected"):
		return false
	if not _check(reloads.is_empty(), "the first snapshot must not emit state_reloaded"):
		return false
	var revision := link.get_revision()

	var map := AstroSimMapSettings.new()
	map.id = "smoke"
	var id := link.request_map_set(map)
	if not _check(id == 1, "first request id: %d" % id):
		return false
	if not _check(
		await _wait_for(func(): return not finished.is_empty() and not map_changes.is_empty(), 5000),
		"no request_finished/map_changed: %s %s" % [finished, map_changes]
	):
		return false
	if not _check(finished[0] == [1, true, ""], "request_finished: %s" % [finished[0]]):
		return false
	if not _check(map_changes[0][0] == "smoke" and map_changes[0][1] > revision, "map_changed: %s" % [map_changes[0]]):
		return false
	var source: String = map_changes[0][2]
	if not _check(source.begins_with("godot:") and source.to_utf8_buffer().size() <= 64, "source: '%s'" % source):
		return false
	if not _check(
		link.get_settings().map.id == "smoke" and link.get_revision() == map_changes[0][1],
		"cached settings after change"
	):
		return false
	var stats := link.get_stats()
	if not _check(
		stats["requests_sent"] == 1 and stats["requests_failed"] == 0 and stats["connected"], "stats: %s" % [stats]
	):
		return false

	# A very long node name must not push the source past 64 bytes.
	link.name = "L".repeat(100)
	map.id = "smoke-long"
	var long_id := link.request_map_set(map)
	if not _check(
		long_id == 2 and await _wait_for(func(): return map_changes.size() == 2, 5000), "second change did not arrive"
	):
		return false
	source = map_changes[1][2]
	if not _check(
		source.begins_with("godot:/root/LLL") and source.to_utf8_buffer().size() == 64, "long source: '%s'" % source
	):
		return false

	# A node name with non-ASCII characters must not produce a source the server would refuse: each such byte
	# becomes "_".
	link.name = "caf\u00e9\u2603"
	map.id = "smoke-unicode"
	if not _check(
		link.request_map_set(map) == 3 and await _wait_for(func(): return map_changes.size() == 3, 5000),
		"non-ASCII node name: %s" % [link.get_last_error()]
	):
		return false
	source = map_changes[2][2]
	if not _check(source == "godot:/root/caf_____", "non-ASCII source: '%s'" % source):
		return false
	link.name = "AstroSimStateLink"

	# state.reload rebroadcasts the full state to every subscriber.
	var reload_id := link.request_state_reload()
	if not _check(
		await _wait_for(func(): return reloads.size() == 1, 5000), "no state_reloaded after request_state_reload"
	):
		return false
	if not _check(reloads[0] is AstroSimSettings and reloads[0].map.id == "smoke-unicode", "reloaded settings"):
		return false
	if not _check(
		await _wait_for(func(): return finished.size() == 4, 5000) and finished[3] == [reload_id, true, ""],
		"reload request_finished: %s" % [finished]
	):
		return false

	# A reconnect to changed settings is a resync: state_reloaded. A reconnect to unchanged ones is silent.
	link.stop()
	var other := AstroSimStateLink.new()
	other.host = parts[0]
	other.port = int(parts[1])
	other.autostart = false
	var other_finished: Array = []
	other.request_finished.connect(func(id, accepted, error): other_finished.append(accepted))
	root.add_child(other)
	other.start()
	if not _check(await _wait_for(func(): return other.is_connected_to_state(), 5000), "second link did not connect"):
		return false
	var resynced := AstroSimMapSettings.new()
	resynced.id = "resynced"
	if not _check(
		other.request_map_set(resynced) == 1 and await _wait_for(func(): return other_finished == [true], 5000),
		"second link request failed"
	):
		return false
	other.queue_free()
	link.start()
	if not _check(
		await _wait_for(func(): return reloads.size() == 2, 5000),
		"no state_reloaded after reconnecting to changed settings"
	):
		return false
	if not _check(reloads[1].map.id == "resynced" and link.get_settings().map.id == "resynced", "resynced settings"):
		return false
	link.stop()
	link.start()
	if not _check(await _wait_for(func(): return link.is_connected_to_state(), 5000), "no reconnect"):
		return false
	for i in 30:
		await process_frame
	if not _check(reloads.size() == 2, "unchanged reconnect emitted state_reloaded"):
		return false

	link.queue_free()
	return await _check_state_restart(parts[0], int(parts[1]) + 1)


## A restarted state API has a new epoch; the link must report it as state_reloaded. Needs the server binary in
## ASTROSIM_STATEAPI_SMOKE_BIN; the test starts and kills its own server on `port`.
func _check_state_restart(host: String, port: int) -> bool:
	var binary := OS.get_environment("ASTROSIM_STATEAPI_SMOKE_BIN")
	if binary.is_empty():
		print("SKIP state API restart check (set ASTROSIM_STATEAPI_SMOKE_BIN=path/to/astrosim-stateapi)")
		return true
	OS.set_environment("ASTROSIM_STATEAPI_PORT", str(port))
	var pid := OS.create_process(binary, [])
	if not _check(pid > 0, "cannot start %s" % binary):
		return false
	var link := AstroSimStateLink.new()
	link.host = host
	link.port = port
	link.autostart = false
	var connected: Array = []
	var reloads: Array = []
	link.connection_changed.connect(func(c): connected.append(c))
	link.state_reloaded.connect(func(s): reloads.append(s))
	root.add_child(link)
	link.start()
	var ok := await _wait_for(func(): return connected == [true], 10000)
	if ok:
		_kill(pid)
		pid = -1
		ok = await _wait_for(func(): return connected == [true, false], 10000)
	if ok:
		pid = OS.create_process(binary, [])
		ok = pid > 0 and await _wait_for(func(): return reloads.size() == 1 and connected == [true, false, true], 15000)
	_kill(pid)
	link.queue_free()
	return _check(
		ok, "restart: connected %s, reloads %d, error: %s" % [connected, reloads.size(), link.get_last_error()]
	)
