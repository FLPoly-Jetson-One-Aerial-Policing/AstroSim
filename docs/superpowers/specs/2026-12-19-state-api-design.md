# State API: one place to request simulation changes

Issue: #91. Follow-ups: #92 (engine/FC subscribe), #93 (`state.reset`), #94 (trainer tools set map/weather), #95
(authorisation), #96 (settings changes in the flight log), #97 (persist settings).

## Context

The Godot display bridge (#89) is read-only: it listens to the engine and the flight computer over UDP and never sends
anything. The display, and later the trainer tools (#87), need to request changes to the running simulation: change
the map, reload all state, change the weather, and more kinds over time. Today nothing in the stack can receive such a
request (the engine only knows Control and Subscribe, and its world is fixed to `worlds/default.sdf`).

Every request should go through one place, but that place must **not** be the orchestrator, whose job (start,
supervise, stop containers; human dashboard) should stay narrow. So: a new **state API** component, a peer of the
orchestrator designed for code rather than people. It owns the current simulation settings, decides whether a request
is accepted, and pushes every accepted change to whoever subscribes.

Decisions made in the conversation:

- **Its own ticket**, not part of #89. #89 is finished as a read-only bridge and merged separately.
- **Stateful**: the state API holds the current settings (map, weather, ...). Late joiners read them; "reload" sends
  them all again; it is the single arbiter of conflicting requests.
- **Hub only in this ticket**: map and weather messages are stored and broadcast, but nothing applies them yet. The
  documentation on adding a message *and its effect* must be complete. Real effects are follow-ups (map switching
  #52, wind #32).
- **Containerized**, run by the orchestrator like the engine and the flight computer.
- **C++**, so the message list and client are one shared library used by the server, the Godot bridge and later the
  engine; HTTP + server-sent events, JSON.
- **Typed everywhere, generated from one schema**: robustness is preferred over build time. Every message kind is
  declared once in a TOML schema; a Python generator emits typed C++, typed Godot classes/methods/signals, Go structs,
  the docs table and golden test files, all tied to the protocol version. No `Dictionary` payloads in the Godot API.
- **Aggressive Python gates in CI** for the generator: Black, plus strict linting, strict typing and tests (see CI).

## Approaches considered

| Approach | Trade-off | Outcome |
|-|-|-|
| C++ container, HTTP + SSE, shared `shared/stateapi` library | One definition of every message kind compiled into server and clients; adds cpp-httplib + nlohmann/json (header-only) | **Chosen** |
| Go container, HTTP + SSE | Stdlib HTTP, but the message kinds are written twice (Go server, C++ clients) and can drift | Rejected: the clients are all C++ |
| Same, over WebSocket | One socket for both directions; extra WS libraries in C++ and Go, harder to `curl` | Rejected |
| Native host program next to `astrosim` | No new image, but the orchestrator would need a second supervision path, plus a Windows build | Rejected: user wants it containerized |
| Stateless pass-through relay | Simpler, but late joiners don't know the current map/weather | Rejected by user |
| Generic `Dictionary` payloads in Godot | No codegen, but a typo or wrong type only fails at run time | Rejected: robustness over build time |
| TOML schema + stdlib Python generator | One source for C++, Godot, Go, docs and golden tests; a generator to maintain | **Chosen** |
| C++ X-macros as the source | No new tooling; unreadable, no Go or docs output, fragile Godot registration | Rejected |
| Protobuf | Ready-made C++/Go generators; breaks the orchestrator's stdlib-only rule, heavy on the Windows Godot build, still needs a Godot plugin | Rejected |

## Goals, non-goals, anti-goals

- **Goals:** a running `state` component with a versioned, documented protocol; one schema from which every typed
  binding is generated; a shared C++ library and client; a typed Godot node to send requests and receive changes; the
  orchestrator runs it, health-checks it and subscribes to its events through a typed dispatch seam; a complete
  "adding a message kind and its effect" guide.
- **Non-goals (this ticket):** the engine or FC applying anything; switching worlds; weather physics; persisting
  settings across a state API restart; authentication; scenario files.
- **Anti-goals:** the orchestrator growing a "change request" API of its own; a message kind written by hand in more
  than one place (only the schema is hand-written); untyped payloads (`Dictionary`, raw JSON) in any client API;
  generated code that can silently go stale.

## Design

### Component and lifecycle

- New `stateapi-container/` (CMake project + `Dockerfile`, built from the repo root like `fc-container`), image
  `astrosim-state`, binary `astrosim-stateapi`. TCP port **8767**, listening on `0.0.0.0` in the container.
- Orchestrator definition `orchestrator/internal/components/stateapi/` (ID `state`, display name "State API"),
  registered in `components/registry.go`. No `RestartGroup` (restarts alone, not with engine+fc); no dependencies;
  engine/fc do not depend on it yet. Published on `--publish-addr` like the UDP ports.
- Readiness/liveness: new `health.HTTPGet` probe (`orchestrator/internal/health/`) calling `GET /v1/health`; facts
  shown on the dashboard: revision, map. Follows the `health.Probe` interface used by `health.UDPSubscribe`.
- Settings live in memory. Each process start gets a random **epoch** id; a client that sees the epoch change treats
  it as a reload. Persistence is a follow-up.

### Protocol v1 (normative spec: `shared/stateapi/STATE_API.md`, styled like `shared/proto/PROTOCOL.md`)

| Request | Result |
|-|-|
| `GET /v1/health` | `{"ok":true,"protocol":"1.0","schemaHash":"…","epoch":"…","revision":N}` |
| `GET /v1/state` | Snapshot `{"protocol","schemaHash","epoch","revision","settings":{"map":{…},"weather":{…}}}` |
| `POST /v1/changes` | Body `{"kind","source","baseRevision"?,"payload"}`. `200 {"accepted":true,"revision"}`, `400 {"error":"unknown_kind"\|"invalid_payload"\|"bad_request","detail"}`, `409 {"error":"conflict","revision"}` |
| `GET /v1/events` | SSE. On connect: `snapshot`. Then `change` `{revision,kind,source,payload}` per accepted change, `reload` `{snapshot}`, and a ping comment every 15 s. `id:` is the revision |

- Changes are applied one at a time under a lock; `revision` (u64) goes up by one per accepted change.
- `baseRevision` is optional optimistic concurrency: if given and not the current revision → 409. Without it, last
  write wins.
- Payloads are strict: unknown fields are rejected (matches the orchestrator's config rule). Body limit 64 KiB.
- A `*.set` kind replaces its whole section.
- No resume on reconnect: a reconnecting subscriber gets a fresh `snapshot`.
- No authentication, same as the UDP ports; published on loopback by default.
- **Version check:** `protocol` is `MAJOR.MINOR` from the schema. A client whose major differs refuses to connect
  and reports why (Godot: `connection_changed(false)` plus `get_last_error()`; orchestrator: a warning and a
  dashboard fact). Same major, different `schemaHash`: allowed (adding a kind bumps the minor; old clients ignore
  unknown kinds), and logged once.

### Initial message kinds (placeholders; fields finalised by their follow-up tickets)

| Kind | Payload | Effect in this ticket |
|-|-|-|
| `map.set` | `{"id": "<[a-z0-9_-]+>"}`, default `"default"` | Stored and broadcast only |
| `weather.set` | `{"windSpeedMps", "windFromDeg", "gustSpeedMps"}`, default all 0 | Stored and broadcast only |
| `state.reload` | `{}` | No setting changes, no revision bump; broadcasts a `reload` event with the full snapshot |

### Schema and generator (`shared/stateapi/schema/`, `shared/stateapi/codegen/`)

- `schema/kinds.toml` is the only hand-written definition of the catalogue: `protocol = "1.0"`; settings sections
  (`map`, `weather`) with typed fields; kinds (`map.set`, `weather.set`, `state.reload`) naming the section they
  replace; per field: type (`bool`, `int`, `float`, `string`, `enum`), unit, default, `min`/`max`, `pattern`,
  `max_len`, description, and an `example` used for golden tests. Unknown schema keys are a generator error.
- `codegen/generate.py` (package `astrosim_stateapi_codegen`, Python ≥ 3.11, **standard library only** at run time,
  using `tomllib`) validates the schema and emits, deterministically (sorted, stable output, no timestamps):
  - **C++** (`stateapi/generated/*.hpp/.cpp`): section structs, `Settings`, per-kind payload structs with `kName`,
    `validate()` from the schema constraints, JSON encode/decode (strict: unknown fields rejected), `apply()`, the
    kind registry, `kProtocol` and `kSchemaHash` (SHA-256 of the canonicalised schema).
  - **Godot** (`display/gdextension` build dir): one `Resource` class per section (`AstroSimMapSettings`,
    `AstroSimWeather`) with typed, range-hinted properties; an `AstroSimSettings` holding them; typed request methods
    and signals mixed into `AstroSimStateLink` (below); `register_types` entries.
  - **Go** (`orchestrator/internal/stateapi/kinds_gen.go`): section and payload structs with `encoding/json` tags,
    `Validate()`, a `Decode(kind, raw)` that returns a typed value, `Protocol` and `SchemaHash`.
  - **Docs**: the kinds and fields tables in `STATE_API.md`, between `<!-- generated -->` markers.
  - **Golden tests**: `testdata/*.json` from each field's `example`, read by the C++, Go and Godot smoke tests.
- When it runs:
  - C++ and Godot: CMake `add_custom_command` at build time, depending on the schema and the generator sources, so the
    output can never be stale. `find_package(Python3 3.11)`; godot-cpp's build already needs Python. The
    `stateapi-container` and any engine/FC image that links the library install `python3` in their build stage only.
  - Go: checked in (`//go:generate`), because `go build` cannot run a generator and the orchestrator must keep building
    with plain Go. The docs block and golden files are also checked in. CI regenerates all three and fails on any diff.

### Shared library `shared/stateapi/` (C++20, same layout as `shared/proto`)

- Links the generated code; adds the hand-written parts: the `Store` (current settings, revision, epoch, apply under a
  lock), the HTTP/SSE wire helpers, and the `Client`: `get_state()`, typed `post<Kind>(payload)`, and a subscriber
  that runs the SSE stream on a background thread with reconnect/backoff, checks `protocol`/`schemaHash`, and delivers
  typed events into a thread-safe queue that the owner drains (the same poll model as
  `display/gdextension/src/bindings/link_core.hpp`).
- Dependencies: cpp-httplib and nlohmann/json, `find_package` with a pinned `FetchContent` fallback (the pattern the
  display CMake already uses for GoogleTest). Links `ws2_32` on Windows.

### Godot: `AstroSimStateLink` node (in `display/gdextension/src/bindings/`)

- Properties `host`, `port` (8767), `autostart`, `poll_mode`, as on the existing links.
- Hand-written: the link mechanics (start/stop/poll, worker thread for requests so a frame never blocks, connection
  and version check), `get_settings() -> AstroSimSettings`, `get_revision()`, `is_connected_to_state()`,
  `get_last_error()`, `get_stats()`; signals `request_finished(id: int, accepted: bool, error: String)`,
  `state_reloaded(settings: AstroSimSettings)`, `connection_changed(connected: bool)`.
- Generated per kind: `request_map_set(map: AstroSimMapSettings) -> int`,
  `request_weather_set(weather: AstroSimWeather) -> int`, `request_state_reload() -> int`; signals
  `map_changed(map: AstroSimMapSettings, revision: int, source: String)`, `weather_changed(...)`. Values are validated
  against the schema before sending, so an out-of-range field fails at the call with a clear error.
- The display README stops calling the addon read-only and documents the new node and classes (the per-kind part
  generated from the schema). The smoke test covers it against a real `astrosim-stateapi` process.

### Orchestrator seam

- `orchestrator/internal/stateapi/`: an SSE subscriber started when the `state` component is ready (reconnects with
  backoff) and a dispatch table of typed handlers (`OnMapSet(MapSet)`, ...) over the generated Go types. In this
  ticket no handler acts; every change is logged at debug.
  This is where lifecycle effects such as a map switch (#52) will be added. Stays standard-library only.

### Documentation

- `stateapi-container/README.md`: what it is, running it by hand, `curl` examples, config.
- `shared/stateapi/STATE_API.md`: the normative protocol, kinds table, versioning rules.
- **"Adding a message kind and its effect"** guide (in `STATE_API.md`), a complete checklist:
  1. Declare the section/kind in `schema/kinds.toml`, with constraints and an `example` per field.
  2. Bump `protocol`: minor for a new kind or field with a default, major for a removed/renamed field or changed
     meaning.
  3. Regenerate the checked-in outputs (`go generate ./...` in `orchestrator/`, plus the generator's docs/testdata
     target) and commit them; CI rejects a stale tree.
  4. Add any hand-written tests the kind needs beyond the generated golden ones.
  5. Implement the effect where it belongs: a C++ component links `shared/stateapi`, subscribes and handles the typed
     event; a lifecycle effect (restart, world switch) is a typed handler in the orchestrator's dispatch table; Godot
     gets its typed method and signal from the generator, and the display decides what to do on the signal.
  6. Worked example: the guide walks through adding a hypothetical `time_of_day.set` end to end.
- `shared/stateapi/codegen/README.md`: how the generator is laid out, its schema grammar, and how to run the Python
  checks locally.
- Updates: top-level README parts table and diagram, `orchestrator/README.md` (third component, port 8767),
  `display/README.md`.

### CI and release

- Build and test `shared/stateapi` and `stateapi-container`; build the `astrosim-state` image and publish it with the
  other images so release builds download it (`orchestrator/internal/components/images.go`).
- **Python gate** (new `stateapi-codegen` job, required in `.github/rulesets/main-ci-green.json`), with tool versions
  pinned in `shared/stateapi/codegen/pyproject.toml` (dev tools are CI/dev only; the generator itself stays stdlib
  only):
  - `black --check` (format).
  - `ruff check` with a broad rule set: pycodestyle, pyflakes, isort, bugbear, pyupgrade, simplify, pathlib,
    comprehensions, return/raise rules, docstrings, `S` (bandit security rules), no `print`, no bare `except`.
  - `mypy --strict` (no `Any` leaks, no untyped defs).
  - `pytest` with branch coverage ≥ 95 %, run under `python -X dev -W error` so every warning fails. Includes
    schema-rejection tests (bad types, unknown keys, bad ranges) and a determinism test (generate twice, identical
    bytes).
  - Drift check: regenerate the Go file, the docs block and the golden JSON, then `git diff --exit-code`.

### Left to the builder

Internal threading of the server (thread pool, per-connection SSE broadcast), container base image (match
`fc-container`), exact cpp-httplib/nlohmann pins, dashboard fact formatting.

## Tickets

| Issue | Title | Epic |
|-|-|-|
| #91 | State API hub (this design) | #8 |
| #92 | Engine and flight computer subscribe to the state API | #8 |
| #93 | Reset the running simulation (`state.reset`) | #87 |
| #94 | Trainer tools set map and weather | #87 |
| #95 | Only authorised tools change the simulation | #8 |
| #96 | Settings changes recorded in the flight log | #11 |
| #97 | Keep settings across a state API restart | #8 |

Existing issues that carry the effects: #52 (`map.set`: orchestrator handler and engine world switch), #32
(`weather.set` in the engine), #63 (scenario files load through the state API).

## Verification

- Generator: `black --check`, `ruff check`, `mypy --strict`, `pytest` (coverage ≥ 95 %, `-X dev -W error`), and the
  drift check, all clean locally and in CI.
- `ctest` for `shared/stateapi` (codec, validation, apply, golden JSON, client against an in-process server) and the
  server (accept/409/400, snapshot on connect, change and reload events, ping).
- `go test ./...` in `orchestrator/` (HTTP probe, component definition, SSE subscriber decoding the golden JSON).
- Display core tests plus the headless Godot smoke test with `AstroSimStateLink` against the server.
- End to end: `podman build -t astrosim-state -f stateapi-container/Dockerfile .`, run `./astrosim --autostart`, see
  three components Ready on the dashboard; `curl -N 127.0.0.1:8767/v1/events` in one terminal, then
  `curl -X POST 127.0.0.1:8767/v1/changes -d '{"kind":"map.set","source":"curl","payload":{"id":"campus"}}'` and see
  the `change` event; run the Godot demo, call `request_weather_set(w)` with a typed `AstroSimWeather`, see the `curl`
  stream and the orchestrator debug log receive it; set an out-of-range field and see the call fail before sending;
  kill the state container and see it restart alone with a new epoch; point a client built with a different protocol
  major at it and see it refuse with a clear error.
