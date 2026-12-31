# AstroSim

AstroSim is a flight simulator for the **Jetson ONE**, a single-seat electric aircraft with eight motors. The goal is a realistic training simulator: the aircraft should fly like the real thing and react to emergencies, such as a motor failing, the way the real one does. It is designed for virtual reality (VR) as well as ordinary screens.

## Project status

**Early development.** The physics engine and a first flight computer work. The flight computer flies a scripted test flight on its own, and a first, very simple display lets you watch it. Real pilot controls and a realistic display (cockpit, aircraft model, scenery) are still to be built, so you cannot fly the aircraft yourself yet.

| Part | What it does | Status |
|-|-|-|
| Physics engine | Works out where the aircraft goes, given how hard each motor is pushing | **Working** (with a placeholder aircraft model) |
| Flight computer | Turns the pilot's controls into motor commands, as the real aircraft's onboard computer does | **Working, temporary inputs**: runs the open-source PX4 autopilot behind a generic flight computer interface, with two flight modes (GPS hold and no-GPS hold, both steered by tilt angle). The pilot's controls are a script and the sensors are computed from the engine's true state; both are stopgaps |
| Startup dashboard | Starts and stops the simulation from a web page and shows whether each part is running | **Working** |
| Display | Shows the aircraft and the world, on a screen or in a VR headset | **In progress**: a first app for Windows and Linux shows a placeholder aircraft over flat ground, in a window. It is made to work with a VR headset, but that has not been tried yet |
| State API | Holds the simulation settings, such as the map and the weather, and passes changes on to the other parts. The display and, later, the trainer tools ask it for a change | **Working**: holds settings and passes changes on; nothing applies them yet |
| Aircraft model | The simulated Jetson ONE: size, weight, motor positions | Generated from an aircraft data file (best-guess values; to be replaced with manufacturer data) |

## How it fits together

```mermaid
flowchart LR
Pilot["Pilot controls"] --> FC["Flight computer"]
FC -- "power for each of the 8 motors" --> Physics["Physics engine"]
Physics -- "position, speed, orientation" --> Display
FC -- "flight data: mode, GPS, altitude, attitude" --> Display
Display -- "change requests" --> State["State API"]
Trainer["Trainer tools"] -- "change requests" --> State
State -- "changes" --> Orchestrator
State -. "changes (later)" .-> Physics
State -. "changes (later)" .-> FC
```

A small program called the orchestrator starts the physics engine, the flight computer and the state API, watches that they stay healthy, restarts them if they fail, and shows their status on a web page (the dashboard).

The state API is the one place where the simulator's settings, such as which map is loaded and how the wind blows, are kept. The display and, later, the trainer tools ask it to change a setting; it checks the request, remembers the new value and tells every other part. Today it only keeps and announces the settings: the physics engine and the flight computer do not yet act on them. How it works and how to add a new kind of setting: [shared/stateapi/STATE_API.md](shared/stateapi/STATE_API.md).

Each part is a separate program that talks to the others over a local network connection. This means:
- Any part can be replaced without touching the others. For example, PX4 can later be swapped for the real Jetson flight computer.
- The parts can run on different computers.

## Starting the simulator

You need Docker or Podman installed and running, and an internet connection the first time. Nothing else: the simulator downloads its own parts.

1. Download the archive for your computer from the [Releases page](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/releases) (`astrosim-<version>-windows-amd64.zip` for Windows, `astrosim-<version>-linux-amd64.tar.gz` for Linux) and unpack it. The `nightly` entry is the latest unfinished build; pick a numbered release unless you want that.
2. Run `astrosim` (on Windows, `astrosim.exe`). A page opens in your web browser. If it does not, open `http://127.0.0.1:8770`. The first time, the page says it is downloading the simulator (a large download, so it can take a few minutes); this happens once for each version. Press **Cancel download** to stop it; **Start** downloads again.
3. Press **Start**.
4. Watch the list of parts. Each shows a status:
   - **Starting**: the part is launching and not ready yet.
   - **Ready**: the part is working. When all of them are ready the page says the simulation is running.
   - **Recovering**: something stopped working and AstroSim is restarting it. This usually fixes itself within a few seconds.
   - **Failed**: AstroSim gave up. Open the details on the page to see what went wrong, then press **Start** to try again.
   - **Downloading**: the simulator parts are being downloaded, as above. If the download fails (for example there is no internet), the page says why and tries again by itself.
   - **Not installed yet**: an image is missing. A developer's own build shows the command to build it.
5. To quit, press `Ctrl+C` in the window that `astrosim` is running in, or close that window. This stops the simulation. Closing the browser tab does not.

More options and how it works: [orchestrator/README.md](orchestrator/README.md).

## Watching the flight with the display

The display is a separate program. Run it on the same computer as the simulator.

1. Start the simulator as above and press **Start**.
2. From the same entry on the [Releases page](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/releases), download the display archive (`astrosim-display-<version>-windows-amd64.zip` or `astrosim-display-<version>-linux-amd64.tar.gz`) and unpack it.
3. Run `astrosim-display.exe` on Windows, or `./astrosim-display.x86_64` on Linux.

A window opens and says **Connected** once data arrives. The aircraft climbs to about 10 metres, holds, and lands. If it is already on the ground, or to watch again, press **Stop** and then **Start** on the simulator's page. More, including VR headsets and troubleshooting: [display/app/README.md](display/app/README.md).

## What you need

- **To run it:** [Docker](https://www.docker.com/products/docker-desktop/) or [Podman](https://podman.io/), running, on Windows or Linux, plus the `astrosim` program from the [Releases page](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/releases). The simulator images download themselves the first time you run it. Nothing else. To watch the aircraft, also get the display app from the same page. (Releases are published for Windows and Linux on 64-bit Intel/AMD processors. On other systems, a developer builds the program and the images; see the links below.)
- **To build it:** a Linux machine (or an automated build pipeline) with Docker. Developers, see the links below.

## Running the containers by hand (developers)

The orchestrator does this for you. The commands below start the parts yourself, which is useful when working on one of them. Stop the orchestrator first: it uses the same ports. After a crash of the orchestrator, `astrosim --cleanup` removes the containers it left running (`astrosim --prune` also removes its network); see [Shutting down](orchestrator/README.md#shutting-down).

The orchestrator also saves the output of every part in one log folder per run, zipped when it quits. `astrosim --print-log-dir` shows where (`cd "$(astrosim --print-log-dir)"`), `--verbose` mirrors it to the terminal, and the dashboard has a download button; see [Logs](orchestrator/README.md#logs).

### Trying the physics engine

Once a developer has built it, run this in a terminal:

```
docker run --rm --name astrosim -p 8765:8765/udp astrosim-engine
```

Leave it running. Then, in a second terminal, check that it works:

```
docker exec astrosim astrosim-probe --health
```

It should print `engine healthy`. To watch the simulated aircraft's position update live:

```
docker exec astrosim astrosim-probe --subscribe
```

Press `Ctrl+C` to stop either command.

### Trying the flight computer

You need both the engine and the flight computer images built. Run them side by side in a pod (a pod lets containers share one network connection; this uses Podman, and Docker users can use a shared network instead, see [fc-container/README.md](fc-container/README.md)):

```
podman pod create --name astrosim -p 8765:8765/udp -p 8766:8766/udp
podman run -d --pod astrosim --name engine astrosim-engine
podman run -d --pod astrosim --name fc astrosim-fc
```

Start them together: the flight computer follows a script timed from the engine's clock. Then watch the aircraft climb to about 10 metres, hold, and land:

```
docker exec engine astrosim-probe --subscribe
```

and the flight computer's own data (mode, armed, GPS, attitude, altitude):

```
docker exec fc astrosim-fc-probe --telemetry
```

(Use `podman exec` if you started the containers with Podman; the commands are otherwise the same.) The flight data is marked as using synthesized sensors and a spoofed pilot. Press `Ctrl+C` to stop the probes.

## Working on the display (developers)

The display app is the Godot project in `display/app`.

- **Open `display/app`** (import `display/app/project.godot`) with **Godot 4.7.2**. Install the AstroSim add-on first, or the main scene will not load.
- **Do not open the AstroSim root folder.** It is not a Godot project, and creating one there would make Godot import the whole repository.
- `display/godot-test` is a separate project, only for work on the add-on. Open it with **Godot 4.5**, because a newer editor may rewrite its project files.

Getting the add-on, running the tests and exporting: [display/app/README.md](display/app/README.md#for-developers).

## Documentation

| If you want to... | Read |
|-|-|
| Run, configure or build the startup dashboard (orchestrator) | [orchestrator/README.md](orchestrator/README.md) |
| Build, configure or run the engine | [gazebo-container/README.md](gazebo-container/README.md) |
| Run or work on the display app | [display/app/README.md](display/app/README.md) |
| Add the AstroSim bridge to a Godot display project | [display/README.md](display/README.md) |
| Write a flight computer or display that talks to the engine | [shared/proto/PROTOCOL.md](shared/proto/PROTOCOL.md) |
| Build, configure or run the flight computer | [fc-container/README.md](fc-container/README.md) |
| Plug in a different flight computer | [shared/fc/FC_INTERFACE.md](shared/fc/FC_INTERFACE.md) |
| Show flight computer data on a display | [shared/proto/FC_TELEMETRY.md](shared/proto/FC_TELEMETRY.md) |
| Understand the background research and design decisions | [docs/](docs/) |
| Cut a release, or understand versions, nightly builds and the CI pipeline | [docs/releasing.md](docs/releasing.md) |
| Edit the aircraft data file (schema, units, keys) | [shared/aircraft/AIRCRAFT.md](shared/aircraft/AIRCRAFT.md) |
