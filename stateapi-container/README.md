# AstroSim state API container

`astrosim-stateapi` is the **state API** server: the one authoritative copy of the simulation settings (map, weather).
Clients read the current state, post changes and follow a stream of accepted changes over HTTP and server-sent events
(SSE) on TCP port 8767. The library is in [../shared/stateapi](../shared/stateapi); this directory packages it as a
program and the `astrosim-state` image. The protocol is described in
[../shared/stateapi/STATE_API.md](../shared/stateapi/STATE_API.md), which also explains how to add a message kind.

State is kept in memory only. Every start picks a new random **epoch**, so a client that sees the epoch change knows the
server restarted and must reload.

## Build

From the repository root (the build context must contain `shared/` and `stateapi-container/`):

```sh
podman build -t astrosim-state -f stateapi-container/Dockerfile .
```

`docker build` works the same. The tests of `shared/stateapi` and of this program run inside the build under
ASan/UBSan, and a failing test fails the build. The build downloads nlohmann/json and cpp-httplib (by URL and hash).

To build on the host instead (Python 3.11+, CMake, a C++20 compiler; GoogleTest is fetched if it is not installed):

```sh
cmake -S stateapi-container -B build -G Ninja -DASTROSIM_SANITIZE=ON   # sanitizers are optional
cmake --build build && ctest --test-dir build --output-on-failure
```

## Run

```sh
podman run --rm -d --name astrosim-state-check -p 127.0.0.1:8767:8767 astrosim-state
podman stop astrosim-state-check            # SIGTERM: stops within a fraction of a second, exit status 0
```

The container runs as a non-root user and has no health check; whoever starts it probes `/v1/health`. The program logs
one line at startup with its version, port, epoch, protocol and schema hash.

| Variable | Default | Meaning |
|-|-|-|
| `ASTROSIM_STATEAPI_BIND` | `0.0.0.0` | Address to listen on. In host network mode the orchestrator sets it to `127.0.0.1`: the state API is then loopback only. For a display on another machine use bridge mode with `--publish-addr` |
| `ASTROSIM_STATEAPI_PORT` | `8767` | TCP port, 1 to 65535 |
| `ASTROSIM_LOG_LEVEL` | `info` | `trace`, `debug`, `info`, `warn` or `error` |

An empty variable counts as unset.

| Exit status | Meaning |
|-|-|
| 0 | Stopped cleanly by SIGTERM or SIGINT |
| 1 | The address could not be bound |
| 2 | Invalid configuration |

## Try it

```sh
curl -s 127.0.0.1:8767/v1/health          # liveness, protocol and epoch
curl -s 127.0.0.1:8767/v1/state           # the full state with its revision

curl -s -X POST -H 'Content-Type: application/json' \
  -d '{"kind":"map.set","source":"curl","payload":{"id":"default"}}' \
  127.0.0.1:8767/v1/changes               # {"accepted":true,"revision":1}

curl -N 127.0.0.1:8767/v1/events          # a snapshot, then one event per accepted change; Ctrl-C to stop
```
