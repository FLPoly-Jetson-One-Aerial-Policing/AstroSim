# AstroSim State API Protocol v1

Normative specification of the state API: the one place where programs read the simulation settings (map, weather, ...) and ask for them to change. Reference implementation: `shared/stateapi/` (library) and `stateapi-container/` (server). The message catalogue is declared once, in [schema/kinds.toml](schema/kinds.toml); everything in this document that depends on it (section 7) is generated from it.

Key words MUST / SHOULD are used as in RFC 2119. The engine's UDP wire format is a separate protocol, see [PROTOCOL.md](../proto/PROTOCOL.md).

## 1. Transport

| Item | Value |
|-|-|
| Protocol | HTTP/1.1 |
| Default port | TCP 8767 (the state API listens; `ASTROSIM_STATEAPI_PORT` changes it) |
| Bodies | JSON, UTF-8, camelCase keys (`windSpeedMps`) |
| Event stream | server-sent events (SSE, `text/event-stream`) on `GET /v1/events` |
| Authentication | none, the same as the UDP ports. The orchestrator publishes the port on loopback by default |

The state API keeps the settings in memory only. A restart loses every change and starts a new epoch (section 5).

## 2. Routes

| Request | Result |
|-|-|
| `GET /v1/health` | `200 {"ok":true,"protocol":"1.0","schemaHash":"...","epoch":"...","revision":N}`. Liveness and version probe; changes nothing |
| `GET /v1/state` | `200` snapshot (below) |
| `POST /v1/changes` | Ask for one change (section 3) |
| `GET /v1/events` | `200` event stream (section 4); `503` when `max_streams` streams are already open |

Any other path answers `404 {"error":"not_found","detail":"no such route"}`; a wrong method on a known path answers `405 {"error":"bad_request","detail":"method not allowed"}`.

A snapshot is the whole state. `epoch` is a non-empty string, and a client or subscriber rejects a snapshot or reload whose epoch is empty:

```json
{
  "protocol": "1.0",
  "schemaHash": "<64 lowercase hex characters>",
  "epoch": "<16 lowercase hex characters>",
  "revision": 0,
  "settings": {
    "map": {"id": "default"},
    "weather": {"gustSpeedMps": 0.0, "windFromDeg": 0.0, "windSpeedMps": 0.0}
  }
}
```

`settings` has one object per section, keyed by the section name in camelCase. A client receiving a snapshot ignores unknown top-level keys, sections and fields, and takes the schema default for a missing section or field; the fields it knows are still type-checked and validated (see section 9 for why).

## 3. Changes

`POST /v1/changes` with `Content-Type: application/json` (parameters such as `; charset=utf-8` are allowed) and a body of at most 64 KiB:

```json
{"kind": "weather.set", "source": "trainer-tools", "baseRevision": 12,
 "payload": {"windSpeedMps": 7.5, "windFromDeg": 270.0, "gustSpeedMps": 12.0}}
```

| Key | Type | Meaning |
|-|-|-|
| `kind` | string, required | One of the kinds in section 7 |
| `source` | string, required | Who sent the change: 1 to 64 printable ASCII characters (0x20 to 0x7E). Shown to every subscriber and logged |
| `baseRevision` | unsigned integer, optional | The revision the sender last saw (section 5) |
| `payload` | object | The kind's fields. An absent `payload` counts as `{}`, which only `state.reload` accepts |

Any other top-level key is a `400 bad_request`. Success is `200 {"accepted":true,"revision":N}`, where `N` is the revision after the change. For `state.reload` it is the unchanged current revision.

Rules:

- A `*.set` kind replaces its whole section. Its payload MUST contain every field of the section, and no other key. A partial update is a `400 invalid_payload`.
- Every value is checked against the schema (type, `min`/`max`, `pattern`, `max_len`, enum `values`). Non-finite numbers cannot be sent in JSON; clients also reject them before sending.
- `string` fields: `max_len` counts UTF-8 bytes, and `pattern` is matched against the whole value. See [codegen/README.md](codegen/README.md) for the exact grammar.
- Checks run in this order and the first failure answers: body size (413), `Content-Type` (415), JSON envelope (400 `bad_request`), kind (400 `unknown_kind`), the payload (400 `invalid_payload`: an unknown, missing or mistyped field, then every constraint: range, pattern, length, enum value), and last `baseRevision` (409). The payload is decoded and validated before the store compares `baseRevision`, so a stale request with an out-of-range value gets the 400, not the 409. A rejected request never changes the state or the revision.
- The server decodes a request strictly, whatever its client's version: a request from an older client for a section that has since gained a field is rejected with `invalid_payload` naming the missing field.
- Changes are applied one at a time, and every subscriber receives the accepted changes in revision order.
- `state.reload` changes no setting and does not raise the revision. It makes the server send a `reload` event with the full snapshot to every subscriber.

## 4. Event stream

`GET /v1/events` answers `200 text/event-stream` and keeps the connection open. Each event has the form

```
event: change
id: 13
data: {"kind":"weather.set","payload":{...},"revision":13,"source":"trainer-tools"}

```

`data` is one line of JSON. The stream consists of:

| Event | When | `data` |
|-|-|-|
| `snapshot` | First, once, on connect | A snapshot. `id` is its revision |
| `change` | Every accepted change except `state.reload` | `{"kind","payload","revision","source"}`. `id` is the new revision |
| `reload` | Every accepted `state.reload` | A snapshot. `id` is the current revision |
| (comment) `: ping` | After 15 s without another event | None. Keeps the connection alive; an SSE reader ignores it |

- The snapshot and the subscription are atomic: a subscriber misses no change after its snapshot and sees none twice.
- There is no resume. A subscriber that reconnects gets a fresh `snapshot`, never a replay (`Last-Event-ID` is ignored).
- Per subscriber the server queues at most 256 events. A subscriber that falls further behind (a paused debugger, a dead peer) is closed; it never blocks the store or the other subscribers. It reconnects and gets a fresh snapshot.
- The server allows 16 open streams (`max_streams`); the 17th request gets `503 {"error":"unavailable","detail":"too many event streams"}`.
- A reader MUST accept LF, CRLF and CR line ends, comment lines (`:`), and chunks that split anywhere. It MUST give up on a line, or an event's data, larger than 1 MiB (`kMaxSseEventBytes`).
- A reader SHOULD treat 45 s without any data or ping as a dead connection and reconnect.

## 5. Revision, epoch and conflicts

- `revision` is an unsigned 64-bit integer, 0 at the start of an epoch, raised by one for every accepted change except `state.reload`.
- `epoch` is 16 random hex characters picked when the server starts. A client that sees a different epoch than the one it had knows the state API restarted, and that the settings may differ from anything it has seen: it MUST treat the new snapshot as a **reload**, not as an ordinary snapshot.
- `baseRevision` is optional optimistic concurrency. If given and not equal to the current revision, the change is refused with `409 {"error":"conflict","revision":N}`, where `N` is the current revision; the sender can re-read the state and try again. Without `baseRevision`, the last write wins.
- Two writers racing with the same `baseRevision`: exactly one is accepted, the other gets the 409.

## 6. Errors

Errors are JSON, `{"error": "<code>", "detail": "<text for humans>"}`, except the conflict, which carries the revision instead of a detail.

| HTTP | `error` | Cause |
|-|-|-|
| 400 | `bad_request` | The body is not JSON or not an object; unknown top-level key; `kind` missing or not a string; `source` missing, empty or over 64 bytes; `baseRevision` not an unsigned integer |
| 400 | `unknown_kind` | `kind` is not in section 7. `detail` is the kind |
| 400 | `invalid_payload` | The payload has an unknown, missing or mistyped field, or breaks a constraint. `detail` names every field |
| 404 | `not_found` | No such route |
| 405 | `bad_request` | Wrong method |
| 409 | `conflict` | `baseRevision` is not the current revision. The body has `revision`, the current one |
| 413 | `bad_request` | The body is over 64 KiB |
| 415 | `bad_request` | `Content-Type` is not `application/json` |
| 503 | `unavailable` | `GET /v1/events` with 16 streams open. The server is also shutting down |

In the C++ client library, the same codes are `ErrorCode::BadRequest`, `UnknownKind`, `InvalidPayload`, `Conflict` (with `Error::revision` set), `Unavailable` (also used when the server cannot be reached) and `Incompatible` (a different protocol major).

## 7. Message kinds

This section is generated from [schema/kinds.toml](schema/kinds.toml). Do not edit it by hand: CI regenerates it and fails on a difference.

<!-- BEGIN GENERATED: kinds -->
<!-- Generated from schema/kinds.toml by codegen/generate.py. Do not edit by hand. -->

Protocol `1.0`, schema hash `f9a9931a0fb0446be3ede947b8ec0fa0ddcef3a07315cccfebb7588c8c8789ae`.

### Kinds

| Kind | Replaces or action | Godot method | Godot signal | Description |
|-|-|-|-|-|
| `map.set` | replaces `map` | `request_map_set(map)` | `map_changed(map, revision, source)` | Replace the map settings. |
| `state.reload` | action `reload` | `request_state_reload()` | `state_reloaded(settings)` | Rebroadcast the full state to every subscriber without changing any setting. |
| `weather.set` | replaces `weather` | `request_weather_set(weather)` | `weather_changed(weather, revision, source)` | Replace the weather settings. |

### Settings sections

#### Section `map`

Which map the simulation loads. Key `map` in `settings`; Godot class `AstroSimMapSettings`.

| JSON name | Type | Unit | Default | Range or pattern | Description |
|-|-|-|-|-|-|
| `id` | string | | `"default"` | pattern `^[a-z0-9_-]+$`, at most 64 bytes | Identifier of the map to load. |

#### Section `weather`

Wind conditions applied to the simulated world. Key `weather` in `settings`; Godot class `AstroSimWeather`.

| JSON name | Type | Unit | Default | Range or pattern | Description |
|-|-|-|-|-|-|
| `windSpeedMps` | float | m/s | `0.0` | 0.0 to 60.0 | Mean wind speed. |
| `windFromDeg` | float | deg | `0.0` | 0.0 to 360.0 | Direction the wind blows from, clockwise from north. |
| `gustSpeedMps` | float | m/s | `0.0` | 0.0 to 60.0 | Peak gust speed. |

<!-- END GENERATED: kinds -->

## 8. Limits

| Limit | Value | Where |
|-|-|-|
| Request body | 64 KiB (65536 bytes) | server: 413 |
| `source` | 1 to 64 printable ASCII characters (0x20 to 0x7E) | server: 400 |
| String field length | `max_len` UTF-8 bytes, per field | section 7 |
| Open event streams | 16 (`max_streams`) | server: 503 |
| Events queued per subscriber (server side) | 256, then the stream is closed | server |
| Ping interval | 15 s | server |
| One SSE line or one event's data | 1 MiB (`kMaxSseEventBytes`) | readers: reconnect |
| Silence before a reader reconnects | 45 s (`stale_timeout`) | C++ and Go clients |
| Events queued per subscriber (client side) | 1024 (`max_queued_events`) | C++ `Subscriber`, then it reconnects |
| Connect timeout | 500 ms (`connect_timeout`) | C++ `Subscriber` |
| Reconnect backoff | 250 ms doubling to 5 s | C++ and Go clients |

The server's limits are `ServerOptions` in `include/astrosim/stateapi/server.hpp`; the C++ client's are `SubscriberOptions` in `client.hpp`.

## 9. Versioning

`protocol` is `MAJOR.MINOR`, declared at the top of the schema. The server reports it, and `schemaHash` (the lowercase hex SHA-256 of the canonical JSON of the parsed schema), in `/v1/health` and in every snapshot.

| Change to the schema | Bump |
|-|-|
| A new kind, or a new field with a default | minor |
| A removed, renamed or retyped field, or a change of meaning | major |

Rules for a client:

- A different **major**, or a `protocol` that is not `MAJOR.MINOR` (digits only): the client MUST NOT talk to the server. It refuses to connect and reports why: the C++ `Subscriber` pushes a `VersionProblem`, stops retrying and sets `last_error()`; `AstroSimStateLink` always emits `connection_changed(false)` (also when it never connected) and puts the reason in `get_last_error()`; the orchestrator logs a warning and shows the protocol on the dashboard, where the state API does not count as healthy.
- The same major with a different minor or schema hash: the client continues and reports the difference once (a warning).
- A client receiving from a server ignores what it does not know and defaults what it lacks. This is what makes a minor bump safe, because a minor bump only adds kinds, and fields that have defaults:
  - An unknown `kind` in a `change` event is skipped with one warning per kind. The C++ `Subscriber` hands each warning to `SubscriberOptions::on_warning`, which runs on the subscriber thread; the library itself logs nothing, so it does not depend on `shared/log`. `AstroSimStateLink` shows them with `push_warning`. The stream stays up; there is no reconnect and no error. An unknown SSE event name is skipped too.
  - In a `snapshot`, a `reload` and a `change` payload, unknown top-level keys, sections and fields are ignored, and a missing section or field takes its schema default. Known fields are still type-checked and validated, so a wrong type or an out-of-range value is an error.
- The server stays strict: it decodes every request with no unknown and no missing field (section 3). A request from an older client for a section that gained a field is rejected with `invalid_payload` naming the missing field. Upgrade the clients that send requests along with the server.

## 10. Client behaviour

### C++ `Subscriber` (`shared/stateapi`)

`Subscriber` follows `/v1/events` on a background thread and delivers typed events into a queue that its owner empties with `drain()` (the same poll model as the Godot links). It first calls `GET /v1/health` and checks the version, then reads the stream. Events, in arrival order: `Connected{true|false}`, `SnapshotEvent`, `ChangeEvent`, `ReloadEvent`, `EpochChanged` and `VersionProblem`.

- `EpochChanged` replaces `SnapshotEvent` when the first snapshot after a reconnect has a different epoch than the previous one, so a restart of the state API cannot be mistaken for a plain reconnect. A subscriber that has seen no snapshot yet reports a plain `SnapshotEvent`.
- If the owner stops draining, the queue is capped at `max_queued_events` (1024). On overflow the backlog is dropped and the stream is closed; the reconnect delivers a fresh snapshot of the full state. A dropped reload is remembered, so that snapshot is reported as `EpochChanged`.
- It reconnects with exponential backoff (`backoff_min` 250 ms to `backoff_max` 5 s) and stops only on `VersionProblem` (restart it with `start()`) or `stop()`.

`Client` makes the one-shot calls: `get_state()` and `post(request)`. `post` validates the request first and returns `InvalidPayload` without sending when it is invalid.

### Go subscriber (orchestrator)

`orchestrator/internal/stateapi.Subscriber` runs for the life of the orchestrator and reconnects with backoff while the stack is stopped. It decodes every `change` into a typed value and calls `Handlers.Dispatch`, which calls the handler for that kind (`OnMapSet`, ...); a nil handler ignores its kind. A `reload` event, and a `snapshot` whose epoch differs from the previous one (the state API restarted), call `OnStateReload`: **a new epoch counts as a reload**. In this version no handler acts, and every change is logged at debug.

`Subscriber.OnSettings func(Settings, Meta)` receives the full current settings whenever the subscriber may have missed changes: on the first snapshot of the process, on every `reload`, on a new epoch (after `OnStateReload`), and on a snapshot of the same epoch whose revision differs from the last one seen (from a snapshot or a change). An unchanged same-epoch reconnect does not call it. Handlers and `OnSettings` run on the stream goroutine, one at a time, and MUST NOT block: a slow one stalls the stream.

### Godot `AstroSimStateLink` (`display/`)

The node wraps the C++ `Subscriber`. See [display/README.md](../../display/README.md#astrosimstatelink-node) for its properties, methods and signals. Its `state_reloaded(settings)` signal fires in three cases, and not for the first snapshot:

1. a `reload` event (someone sent `state.reload`);
2. a new epoch (the state API restarted);
3. the link reconnected to the same run and the snapshot differs from what it knew (changes were made, or events were dropped, while it was disconnected).

## 11. Adding a message kind and its effect

A kind is declared once, in the schema. The generator then produces its typed C++, Go and Godot code, its documentation and its golden test files, so adding one never means writing wire code by hand. Giving the kind an effect is separate work, done where the effect belongs. The checklist, then a worked example.

1. **Declare** the section (if the kind needs new settings) and the kind in `shared/stateapi/schema/kinds.toml`. Every field needs a `type`, a `description`, a `default` and an `example`, plus the constraints it needs. The grammar is in [codegen/README.md](codegen/README.md).
2. **Bump `protocol`** at the top of the schema: minor for a new kind or a new field with a default, major for a removed, renamed or retyped field or a change of meaning (section 9).
3. **Regenerate the committed outputs** and commit them with the schema (commands below). C++ and Godot code are generated at build time and are never committed. CI regenerates the committed outputs and fails on any difference.
4. **Add tests** the kind needs beyond the generated golden files, and update the Python tests that pin the real schema.
5. **Implement the effect** where it belongs:
   - A C++ component (the engine, the flight computer) links `astrosim::stateapi`, runs a `Subscriber` and handles the typed change in its loop. The generated C++ is produced at build time, so that component's image build stage needs `python3` 3.11 or newer for the generator.
   - A lifecycle effect (restarting a container, switching the world) is a typed handler in the orchestrator, `Handlers.On<Kind>`.
   - The Godot display gets a typed `request_<kind>` method and a `<section>_changed` signal from the generator; it decides what to do on the signal.
6. **Document** the effect where its component is documented. Do not hand-edit per-kind tables: the generated block of this document (section 7) names the Godot members, and `display/README.md` links to it.

Until step 5 is done a kind is only stored and broadcast: the state API accepts it, every subscriber hears it, nothing acts on it. That is how `map.set` and `weather.set` are today (the effects are issues #52 and #32; the engine and flight computer subscribing is #92).

### Regenerate commands

From the repository root. This writes every committed output at once: the Go types, the golden JSON files and the generated block of this document.

```sh
python3 -I shared/stateapi/codegen/generate.py \
  --schema shared/stateapi/schema/kinds.toml \
  --docs shared/stateapi/STATE_API.md \
  --testdata-out shared/stateapi/testdata \
  --go-out orchestrator/internal/stateapi/kinds_gen.go
```

The Go file can also be regenerated on its own, the Go way, which needs `python3` 3.11 or newer on the path:

```sh
cd orchestrator && go generate ./internal/stateapi/
```

To see what CI will check, add `--check` to the first command: it writes nothing, lists every output that is out of date and exits 1 if there is one. C++ and Godot need no command: building `shared/stateapi`, `stateapi-container` or `display/gdextension` regenerates them into the build directory whenever the schema or the generator changes.

### Worked example: `time_of_day.set`

Suppose the trainer tools need to set the hour of the day. We add a section `time_of_day` with one field and a kind `time_of_day.set` that replaces it.

**1. Declare it.** In `shared/stateapi/schema/kinds.toml`, add the section next to the other sections (their order in the file does not matter) and the kind in the `[[kinds]]` list:

```toml
[sections.time_of_day]
description = "Time of day in the simulated world."
godot_class = "AstroSimTimeOfDay"

[[sections.time_of_day.fields]]
name = "hour"
type = "float"
description = "Local solar time."
unit = "h"
min = 0
max = 24
default = 12.0
example = 6.5

[[kinds]]
name = "time_of_day.set"
description = "Replace the time-of-day settings."
replaces = "time_of_day"
```

`godot_class` is required on a section: it names the Godot `Resource` class and must be `AstroSim` followed by a capital letter, unused by another section and by the classes the extension already has.

**2. Bump the protocol.** A new kind is a minor change: change the first line to `protocol = "1.1"`.

**3. Regenerate and commit.** Run the regenerate command above. `kinds_gen.go`, the golden files (`request.time_of_day.set.json`, `event.change.time_of_day.set.json`, and a new `snapshot.json` with the new section and the new `schemaHash`) and the generated block of this document change. Commit them together with the schema.

**4. What appears.** Generated, with no hand-written code:

| Where | Names |
|-|-|
| Wire | kind `"time_of_day.set"`, payload `{"hour": 6.5}`; in snapshots, `settings.timeOfDay` |
| C++ (`astrosim/stateapi/generated/kinds.hpp`) | `struct TimeOfDaySettings { double hour = 12.0; }`, `struct TimeOfDaySet` with `kName = "time_of_day.set"` and a member `value`, a new alternative in `Change`, and `Settings::time_of_day`; `validate(const TimeOfDaySettings&)` rejects an hour outside 0 to 24 |
| Go (`kinds_gen.go`) | `TimeOfDaySettings{Hour float64}`, `TimeOfDaySet{Value TimeOfDaySettings}`, `Settings.TimeOfDay`, and `Handlers.OnTimeOfDaySet func(TimeOfDaySet, Meta)` |
| Godot | class `AstroSimTimeOfDay` with property `hour`; `AstroSimSettings.time_of_day`; the method `request_time_of_day_set(time_of_day: AstroSimTimeOfDay) -> int` (returns -1 and sets `get_last_error()` when a field is out of range, without sending); the signal `time_of_day_changed(time_of_day: AstroSimTimeOfDay, revision: int, source: String)` |

**5. Where the effect goes.** Nothing acts yet, so each consumer adds its part:

- **The engine** (issue #92): the engine process links `astrosim::stateapi`, starts a `Subscriber`, and each frame handles what `drain()` returns. `SnapshotEvent`, `EpochChanged` and `ReloadEvent` carry the whole state: apply `snapshot.settings.time_of_day.hour`. A `ChangeEvent` carries `std::get_if<TimeOfDaySet>(&event.change)`; apply `->value.hour`.
- **The orchestrator**, for a lifecycle effect (the way issue #52's map switch will restart the engine): in `orchestrator/cmd/astrosim/main.go`, give the `stateapi.Subscriber` a handler (it runs on the stream goroutine and must not block; use `OnSettings` to learn the full current settings at startup and after a missed change), `Handlers: stateapi.Handlers{OnTimeOfDaySet: func(c stateapi.TimeOfDaySet, m stateapi.Meta) { ... }}`. A change of the hour needs no restart, so the orchestrator would leave `OnTimeOfDaySet` nil.
- **The Godot display**: connect to `time_of_day_changed` on the `AstroSimStateLink` node and move the sun; also read `get_settings().time_of_day.hour` after `connection_changed(true)` and on `state_reloaded`, which is when the whole state is new.

**6. Tests to add.** Tests that must be edited, and tests that should be extended.

Must be edited: only the Python tests that pin the real `kinds.toml` on purpose. With the example added, exactly these five fail until their expected values are updated: `test_schema.py::test_loads_real_schema`, `test_emit_cpp.py::test_header_declares_the_real_schema`, `test_emit_go.py::test_declares_the_real_schema`, `test_emit_testdata.py::test_file_set` and `test_emit_testdata.py::test_event_and_reload_and_snapshot`. Run the suite (see [codegen/README.md](codegen/README.md#checks)). The C++, Go and Godot tests need no edit: they take the protocol version from the generated constants, and read the golden files, so they pass unchanged after the bump to 1.1 (this was checked with exactly this example).

Should be extended, so the new kind is covered by name:

- `shared/stateapi/tests/test_generated.cpp`: add `request.time_of_day.set.json` to the list in `EveryGoldenRequestDecodesAndReencodes`, and a test that the defaults validate and that an hour of 24.5 and NaN are rejected (compare `ValidateRejectsOutOfRangeWind`).
- `orchestrator/internal/stateapi/kinds_test.go`: the golden requests are picked up by a glob; add `OnTimeOfDaySet` to `TestDispatch`, and an out-of-range case to the error tests.
- `display/godot-test/tests/smoke.gd`: a round-trip of `AstroSimTimeOfDay.hour`, and that `request_time_of_day_set` of an hour of 25 returns -1.
- A test for the effect itself, where the effect is implemented (an engine test that a `TimeOfDaySet` changes the sun; an orchestrator test with a fake handler).

When writing a test that needs a protocol version, take it from the generated `kProtocol`, `kProtocolMajor` and `kProtocolMinor` (C++) or `Protocol`, `ProtocolMajor` and `ProtocolMinor` (Go), and build a "different major" as the major plus one, so that a bump never breaks it.

**7. Verify.** Everything committed is current when this exits 0 (the regenerate command with `--check`, which includes `--docs`):

```sh
python3 -I shared/stateapi/codegen/generate.py \
  --schema shared/stateapi/schema/kinds.toml \
  --docs shared/stateapi/STATE_API.md \
  --testdata-out shared/stateapi/testdata \
  --go-out orchestrator/internal/stateapi/kinds_gen.go --check
```

Then run the Python gate, `ctest` for `shared/stateapi`, and `go test ./...` in `orchestrator/`.

## 12. Conformance vectors

`shared/stateapi/testdata/` holds one golden JSON file per kind and one snapshot, generated from each field's `example` (and `default` for the snapshot). They are committed. The C++ tests, the Go tests and the Godot smoke test read them, so every implementation is held to the same bytes.

| File | Content |
|-|-|
| `snapshot.json` | A snapshot of revision 0 with every default and the epoch `golden-epoch` |
| `request.<kind>.json` | A `POST /v1/changes` body, with `source` `golden` and `baseRevision` 7 |
| `event.change.<kind>.json` | The `data` of the matching `change` event, at revision 8 |
