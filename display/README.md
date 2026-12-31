# AstroSim Godot display bridge

An addon that connects a Godot 4.5 project to the AstroSim simulator. It gives your project the aircraft's position, orientation, velocities and motor speeds (from the physics engine) and the flight computer's avionics: attitude, altitude, speeds, flight mode, GPS, battery and warnings. You add a node, and the aircraft moves. You do not need to know how the simulator works inside.

The addon also reads and changes the simulator's settings, such as the map and the weather, through the state API (the `AstroSimStateLink` node). It never controls the aircraft itself.

To run or work on AstroSim's own display app, which uses this addon, see [app/README.md](app/README.md).

## Install

1. Download the `astrosim-godot-addon` zip. For now it is an artifact of the `display-package` job in the CI pipeline; releases will carry it later. (The display app's archives already include the library they need.)
2. Unzip it into your Godot project, so that you have `res://addons/astrosim/astrosim.gdextension` and a `bin/` folder next to it.
3. Restart the Godot editor.

Supported: Linux x86_64, Windows x86_64, Godot 4.5 or newer.

## Quick start A: one node, no code

1. Start the simulator (see [Starting the simulator](../README.md#starting-the-simulator)).
2. Add an `AstroSimEngineLink` node to your scene.
3. Add an `AstroSimAircraft` node and set its `link` property to the `AstroSimEngineLink`.
4. Make your aircraft model a child of `AstroSimAircraft`. The model's nose must face -Z, which is Godot's forward direction.

Run the game. The model now moves and turns with the simulated aircraft.

## Quick start B: use the signals

```gdscript
extends Node3D

@onready var engine: AstroSimEngineLink = $AstroSimEngineLink
@onready var fc: AstroSimFcLink = $AstroSimFcLink

func _ready() -> void:
    engine.state_received.connect(_on_state)
    engine.connection_changed.connect(_on_engine_connection)
    fc.telemetry_received.connect(_on_telemetry)

func _on_state(state: AstroSimState) -> void:
    $Aircraft.transform = state.transform
    print("speed: ", state.linear_velocity.length(), " m/s")

func _on_engine_connection(connected: bool) -> void:
    print("engine connected: ", connected)

func _on_telemetry(t: AstroSimFcTelemetry) -> void:
    print("altitude: ", t.alt_agl_m, " m, mode: ", t.mode_name)
    if t.sensors_synthesized or t.pilot_spoofed:
        $TestDataLabel.show()
```

## Quick start C: read and change the settings

Add an `AstroSimStateLink` node. It connects to the state API (TCP port 8767 on `127.0.0.1` by default), keeps the current settings and tells you when they change.

```gdscript
extends Node

@onready var state: AstroSimStateLink = $AstroSimStateLink

func _ready() -> void:
    state.connection_changed.connect(func(connected): print("state API connected: ", connected))
    state.map_changed.connect(_on_map_changed)
    state.weather_changed.connect(func(weather, revision, source): print("wind: ", weather.wind_speed_mps, " m/s"))
    state.state_reloaded.connect(func(settings): print("everything was reloaded, map: ", settings.map.id))
    state.request_finished.connect(_on_request_finished)

func _on_map_changed(map: AstroSimMapSettings, revision: int, source: String) -> void:
    print("map is now ", map.id, " (revision ", revision, ", changed by ", source, ")")

func make_it_windy() -> void:
    var weather := AstroSimWeather.new()
    weather.wind_speed_mps = 12.0
    weather.wind_from_deg = 270.0
    var id := state.request_weather_set(weather)
    if id == -1:
        push_error(state.get_last_error())  # refused before sending, for example a wind speed above 60

func _on_request_finished(id: int, accepted: bool, error: String) -> void:
    print("request ", id, " accepted: ", accepted, " ", error)
```

Requests return at once with a request id, or -1 if the values were refused before sending (the reason is in `get_last_error()`). The result arrives later as `request_finished`, and an accepted change then arrives as the matching `<section>_changed` signal, also for changes made by other programs.

## Units and axes

- Distances are metres, times are seconds, angles are radians. The exceptions are the flight computer's angles (`roll_deg`, `pitch_deg`, `heading_deg`, `course_deg`), which are in degrees.
- World axes are Godot's: +X is East, +Y is Up and -Z is North.
- The aircraft's nose is its node's -Z axis.

## Reference

### AstroSimEngineLink (Node)

Receives the aircraft's physical state from the physics engine.

| Property | Default | Meaning |
|-|-|-|
| `host` | `"127.0.0.1"` | Address of the simulator |
| `port` | `8765` | Port of the physics engine |
| `autostart` | `true` | Connect when the node enters the scene |
| `poll_mode` | `PROCESS` | When incoming data is handled: `PROCESS` (every frame), `PHYSICS` (every physics tick) or `MANUAL` (only when you call `poll()`) |
| `stale_timeout` | `1.0` | Seconds without data before the link counts as disconnected |

| Signal | Meaning |
|-|-|
| `state_received(state: AstroSimState)` | New data arrived. Emitted at most once per frame, with the latest state only |
| `connection_changed(connected: bool)` | The link to the engine came up or went down |

| Method | Meaning |
|-|-|
| `start()` / `stop()` | Start or stop connecting |
| `poll()` | Handle incoming data now (for `MANUAL` mode) |
| `is_running()` | True after `start()` and before `stop()` |
| `is_connected_to_engine()` | True while data is arriving |
| `get_latest_state()` | The most recent `AstroSimState` |
| `get_latest_state_age()` | Seconds since the latest state arrived |
| `get_stats() -> Dictionary` | Counters for troubleshooting, see Troubleshooting below |

### AstroSimState

One snapshot of the aircraft.

| Property | Meaning |
|-|-|
| `transform` | Position and orientation as a `Transform3D` |
| `position` | Position in metres |
| `basis` | Orientation as a `Basis` |
| `quaternion` | Orientation as a `Quaternion` |
| `linear_velocity` | Velocity in m/s, in world axes |
| `angular_velocity` | Turn rate in rad/s, in world axes |
| `angular_velocity_local` | Turn rate in rad/s, in the aircraft's own axes |
| `motor_speeds` | `PackedFloat32Array` of 8 motor speeds in rad/s |
| `sim_time` | Simulation time in seconds |
| `seq` | Counter that goes up with each update |
| `echo_seq` | Counter of the last flight computer command the engine applied |
| `engine_ok` | The physics data is fresh |
| `control_active` | A flight computer is flying the aircraft |
| `deadman_tripped` | The motors were cut because the flight computer stopped sending commands |

`AstroSimState.decode(bytes)` is a static function that builds a state from a raw packet. It is for advanced or offline use; normally you receive states from the link.

### AstroSimAircraft (Node3D)

Moves itself, and so its child nodes, to the aircraft's position and orientation.

| Property | Default | Meaning |
|-|-|-|
| `link` | none | The `AstroSimEngineLink` to follow |
| `extrapolate` | `true` | Predict the position between updates from the velocity, so motion looks smooth instead of stepping at the network update rate |
| `max_extrapolation` | `0.05` | Longest time in seconds to predict ahead |
| `apply_rotation` | `true` | Also turn the node; turn off to move it only |

### AstroSimFcLink (Node)

Receives the flight computer's avionics. It works like `AstroSimEngineLink`.

| Property | Default | Meaning |
|-|-|-|
| `host` | `"127.0.0.1"` | Address of the simulator |
| `port` | `8766` | Port of the flight computer |
| `autostart` | `true` | Connect when the node enters the scene |
| `poll_mode` | `PROCESS` | Same options as `AstroSimEngineLink` |
| `stale_timeout` | `1.0` | Seconds without data before the link counts as disconnected |

| Signal | Meaning |
|-|-|
| `telemetry_received(telemetry: AstroSimFcTelemetry)` | New avionics data arrived |
| `connection_changed(connected: bool)` | The link to the flight computer came up or went down |

Methods: `start()`, `stop()`, `poll()`, `is_running()`, `is_connected_to_fc()`, `get_latest_telemetry()` and `get_stats()`, which work as on `AstroSimEngineLink`.

### AstroSimFcTelemetry

The flight computer's own view of the aircraft: its estimates and state, not the physics engine's truth.

| Property | Meaning |
|-|-|
| `connected` | The flight computer is alive and talking |
| `armed` | The motors are armed |
| `mode_refused` | The requested flight mode was not entered (for example GPS hold without a fix); `mode` shows the mode actually active |
| `mode` | Active flight mode: `MODE_GPS_HOLD` or `MODE_NO_GPS_HOLD` |
| `mode_name` | The mode as text |
| `gps_fix` | `GPS_NO_FIX`, `GPS_2D_FIX` or `GPS_3D_FIX` |
| `gps_sats` | Satellites used |
| `roll_deg` | Roll in degrees, right wing down is positive |
| `pitch_deg` | Pitch in degrees, nose up is positive |
| `heading_deg` | Direction the nose points, degrees clockwise from true north, 0 to 360 |
| `course_deg` | Direction of travel over the ground, degrees clockwise from true north, 0 to 360 |
| `alt_msl_m` | Altitude above mean sea level, metres |
| `alt_agl_m` | Altitude above ground, metres |
| `vspeed_mps` | Vertical speed in m/s, up is positive |
| `ground_speed_mps` | Ground speed in m/s |
| `battery_pct` | Battery remaining in percent (placeholder until there is a battery model) |
| `battery_v` | Battery voltage (placeholder until there is a battery model) |
| `motors` | Commanded motor outputs, 8 values from 0 to 1 |
| `time_s` | Simulation time in seconds |
| `seq` | Counter that goes up with each update |
| `sensors_synthesized` | TEMPORARY: the sensor data is computed from the engine's true state, not from a sensor model |
| `pilot_spoofed` | TEMPORARY: the pilot's controls are a script, not a real pilot |
| `warn_gps_lost` | Warning: GPS lost or unusable |
| `warn_ekf_unhealthy` | Warning: the state estimator is not healthy |
| `warn_pilot_lost` | Warning: pilot input lost |
| `warn_low_battery` | Warning: battery low |
| `warn_motor_failure` | Warning: a motor failure was detected |

While `sensors_synthesized` or `pilot_spoofed` is set, the display should show an on-screen indicator that the data is not real. The rule is in [FC_TELEMETRY.md](../shared/proto/FC_TELEMETRY.md).

### AstroSimStateLink (Node)

Follows the simulator's settings through the state API and sends changes to it.

| Property | Default | Meaning |
|-|-|-|
| `host` | `"127.0.0.1"` | Address of the state API |
| `port` | `8767` | TCP port of the state API |
| `autostart` | `true` | Connect when the node enters the scene |
| `poll_mode` | `PROCESS` | When events are handled: `PROCESS`, `PHYSICS` or `MANUAL` (only when you call `poll()`) |

| Signal | Meaning |
|-|-|
| `connection_changed(connected: bool)` | The link to the state API came up (the current settings are already available) or went down |
| `state_reloaded(settings: AstroSimSettings)` | Re-read everything. Emitted after a reload event, after the state API restarted (new epoch), and when the link reconnects and finds changed settings (changes made while it was disconnected). Not emitted for the first snapshot or when nothing changed |
| `request_finished(id: int, accepted: bool, error: String)` | A request was answered. `error` is empty when accepted |
| `<section>_changed(<section>, revision: int, source: String)` | One section was replaced, by you or by another program. Generated, see below |

| Method | Meaning |
|-|-|
| `start()` / `stop()` | Start or stop connecting |
| `poll()` | Handle events now (for `MANUAL` mode) |
| `is_running()` | True after `start()` and before `stop()` |
| `is_connected_to_state()` | True while connected |
| `get_settings() -> AstroSimSettings` | The current settings (defaults before the first connection) |
| `get_revision() -> int` | The revision of the current settings |
| `get_last_error() -> String` | The most recent problem, for example why a request was refused |
| `get_stats() -> Dictionary` | Counters for troubleshooting: `received`, `requests_sent`, `requests_failed`, `reconnects`, `connected` |
| `request_<kind>(...)` | One typed method per kind of change. Generated, see below |

Signals are emitted from `poll()`, on the main thread. If the link cannot connect it keeps retrying. If the state API speaks an incompatible protocol version, the link stops retrying, always reports `connection_changed(false)` (even if it never connected) and puts the reason in `get_last_error()`. A server on a newer minor version works: the link ignores kinds, sections and fields it does not know.

Every request is sent with the source `godot:` followed by the node's path, with each byte that is not printable ASCII replaced by `_`, cut to at most 64 bytes. The state API shows it to every subscriber and logs it.

#### The settings classes are generated

The settings classes, the `request_<kind>` methods and the `<section>_changed` signals are generated from one schema file, `shared/stateapi/schema/kinds.toml`, so they always match what the simulator accepts. Their names, properties, units, limits and defaults are listed in [STATE_API.md](../shared/stateapi/STATE_API.md#7-message-kinds), which is generated from the same schema. `request_state_reload()` asks the state API to send `state_reloaded(settings)` to every subscriber.

## Several displays

The aircraft links only listen, so you can run several displays at once, up to the engine's subscriber limit (`max_subscribers` in [gateway.toml](../gazebo-container/config/gateway.toml), 8 by default). Each `AstroSimStateLink` also holds one event stream open, and the state API allows 16 at a time. `AstroSimStateLink` reports a newer server (an unknown change kind or a different minor version) once with `push_warning`, in the editor's Output panel or the console. Several displays can change the settings; the last accepted change wins.

## Troubleshooting

Nothing happens in the editor, by design: the links only run while the game runs.

If the game runs but the aircraft does not move:

- The simulator must be running and show **Ready** on the dashboard. See [Starting the simulator](../README.md#starting-the-simulator).
- UDP ports 8765 (physics engine) and 8766 (flight computer) must be reachable. The orchestrator publishes them on `127.0.0.1` by default, so a display on the same computer works as is. For a display on another machine, start the orchestrator with `--publish-addr` set to an address that machine can reach, then set `host` on the links; see [orchestrator/README.md](../orchestrator/README.md).
- Check your firewall allows UDP on those ports.
- For `AstroSimStateLink`: the state API listens on TCP port 8767. If `is_connected_to_state()` stays false, read `get_last_error()`.
- Call `get_stats()` on a link and look at the values:

| Key | Meaning and what to look for |
|-|-|
| `received` | Packets that arrived. Stays at 0: nothing reaches you, so check the points above |
| `accepted` | Packets used. Should rise steadily |
| `dropped_duplicate` | Packets seen twice. A few are harmless |
| `dropped_stale` | Packets that arrived out of order and were ignored. A few are harmless |
| `wrong_type` | Readable packets that are not meant for a display. Should stay at 0 |
| `resyncs` | Times the stream restarted, for example after a simulator restart |
| `subscribes_sent` | Registration requests sent to the simulator. Rises while no data comes back |
| `decode_errors` | Packets that could not be read, by reason. `bad_magic` usually means the `port` is wrong (for example the engine port on the flight computer link); `bad_version` means the addon and simulator versions differ |
| `dropped_non_finite` | Packets with invalid numbers (NaN or infinity) that were not passed on. Should stay at 0 |
| `last_rx_s` | Seconds since the last packet was used, -1 if none yet |
| `connected` | Whether the link currently counts as connected |

## For maintainers

- `gdextension/src/core` holds the Godot-free logic and its GoogleTest tests.
- `gdextension/src/bindings` holds the godot-cpp wrappers that expose it to Godot.
- There are two Godot projects. `godot-test/` is for the addon itself: it holds the addon files, a demo and a headless smoke test, and stays on Godot 4.5, the oldest version the addon supports. `app/` is the display, on Godot 4.7.2 ([app/README.md](app/README.md)). Open one of these folders in the editor, never the repository root.
- `cmake --install` fills `addons/astrosim/` in both projects: it puts the extension library in their `bin/` folders, and copies the `.gdextension` files from `godot-test/` into `app/`, where the whole addon folder is git-ignored.
- The settings classes and typed requests of `AstroSimStateLink` are generated at build time into the CMake build directory (`godot_gen`) by `shared/stateapi/codegen/generate.py`, so building the extension needs Python 3.11 or newer. Nothing generated is committed.
- The smoke test has live checks that need a running `astrosim-stateapi` (build `stateapi-container`). Start it, then set `ASTROSIM_STATEAPI_SMOKE=127.0.0.1:8767`, and optionally `ASTROSIM_STATEAPI_SMOKE_BIN=<path to astrosim-stateapi>` to also check that a restarted state API is reported as `state_reloaded`. Without the variables the live checks print `SKIP`. In CI the live checks run in the `display-live` job (ubuntu-24.04), against the debug extension that `display-build` built on ubuntu-22.04; `display-build` skips them, because the server needs C++20 `<format>`.
- CI also builds the app with the addon: `display-app` runs its tests, exports it and runs the exported Linux app's self-check, which loads the Linux release library. `display-app-windows` does the same self-check on Windows, which loads the Windows release library. Nothing in CI loads the Windows debug library. See [releasing.md](../docs/releasing.md#what-a-pull-request-runs).

Build with the CMake presets, from `display/gdextension`: for example `cmake --preset linux-debug`, then `cmake --build --preset linux-debug`, then `cmake --install build/linux-debug`. The core tests have their own preset (`linux-test`). Preset names may change; run `cmake --list-presets` there for the current ones.

On Fedora the build fails at the link step with `cannot find -lstdc++` unless the `libstdc++-static` package is installed. Without it, for local use only, configure with `cmake --preset linux-debug -DGODOTCPP_USE_STATIC_CPP=OFF`.

The conversion from the simulator's coordinates to Godot's is specified in [PROTOCOL.md](../shared/proto/PROTOCOL.md) section 5.2.
