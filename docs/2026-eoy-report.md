# AstroSim end-of-year report: 2026

Covers all work up to 31 December 2026, from the repository and the project's GitHub issues and board.

## 1. Overview

**Where it stands:** the core of the simulator works from start to finish. It starts from a web page, and a simulated aircraft takes off, hovers and lands by script. It does not yet have a display or pilot controls, and nearly all of its aircraft data is estimated.

**Progress towards the MVP:** of 30 tickets, 13 are finished or retired and 17 remain, plus pilot controls, whose ticket is still to be confirmed. The MVP milestone was due on 31 December and has no new date yet.

*Ticket counts treat all completed work as MVP work, including tickets that were never added to the GitHub milestone. [#58] counts as retired because the board marks it OBE (overtaken by events), although it is still open on GitHub. The milestone page therefore shows different numbers.*

## 2. Work completed in 2026

### Research and prototypes ([#1])

- **Technology choice.** The team compared Gazebo and Unity, along with the physics engines behind them, and chose Gazebo for the physics. In testing, it kept up with real time and repeated the same flight to within 4 mm.
- **Gazebo prototype.** A throwaway version with keyboard and gamepad input, a Jetson ONE model, a cockpit view with an avionics screen, a rough model of the Florida Poly campus, and a VR viewer with head tracking.
- **Unity prototype.** A concept scene with a helicopter controller.
- **Data request.** A prioritised list of the information needed from Jetson, in [jetson-data-requirements.ai.md](jetson-data-requirements.ai.md).

The prototypes answered design questions and are not part of the current simulator. They remain on their own branches: [Gazebo][gz], [Unity][unity].

### Physics engine ([#36], [#37])

- Gazebo runs in a container, so it works the same on any computer with Docker or Podman.
- Each of the eight motors is controlled separately, which later allows training for a motor failure.
- If the flight computer stops sending commands, the motors cut out after half a second.
- Other programs connect through one documented network protocol.

### Flight computer ([#45])

- The open-source PX4 autopilot flies the aircraft through a generic interface, so the real Jetson flight computer can replace it later.
- It has two flight modes, with and without GPS hold. In the scripted flight it climbs to about 10 m and holds height to within about 3 cm.
- It publishes flight data for a cockpit display: mode, GPS, attitude, altitude and warnings.

### Aircraft data ([#59])

- One file sets the aircraft's mass, motors, shape and drag. The physics engine and flight computer both read it, so new Jetson data needs no code change.
- Every value is marked as either a guess or a sourced figure.

### Startup, monitoring and settings ([#47], [#48], [#55], [#91])

- **Startup page.** One program, the orchestrator, starts and stops everything from a web page and shows each part's status. It restarts parts that fail. In testing, the simulator started in about 7 seconds and recovered from a crash in about 6.
- **Clean shutdown.** Quitting normally leaves nothing running, and leftovers from a crash are cleared at the next start.
- **Logs.** Output from every part is saved together for each session and can be downloaded from the startup page.
- **State API.** One service holds the simulation settings, currently the map and weather. It checks each requested change and announces accepted ones to connected programs. The physics engine and flight computer do not act on them yet ([#92]).

### Display connection ([#89])

- An add-on for the Godot game engine, on Windows and Linux, gives a display project the aircraft's position, motion and flight data. Display developers do not need to learn the network protocols.
- Its automated tests use a stand-in for the physics engine. A run against the real one was still listed as unverified when the add-on was merged.

### Builds and releases ([#49], [#99])

- Every change is built and tested automatically, including full start, crash and shutdown tests of the simulator.
- Windows and Linux downloads are published after every update, and the program fetches the simulator parts it needs. Numbered releases will start with the MVP.
- Checking a proposed change now takes about 6 minutes instead of 20, or about 12 when nothing is cached.

## 3. Work remaining for the MVP

Estimates are from the project board and total 61. Status describes what is on `main`. "Prototype only" means it exists on a prototype branch but not in the current simulator.

| Ticket | Est. | Owner | Status |
|-|-|-|-|
| **Pilot controls** | | | |
| Ticket to be confirmed | – | None | Prototype only. A script flies the aircraft today, and there is no way yet to send stick inputs to the flight computer |
| **Cockpit and VR** | **16** | | |
| [#14] Cockpit dashboard | 4 | None | Prototype only. The Godot add-on provides the flight data |
| [#15] Cockpit interior model | 5 | None | Basic shapes in the prototype only |
| [#16] Head-tracked view | 5 | None | Prototype only |
| [#19] Constant refresh rate | 2 | Elijah | Not started |
| **Aircraft model** | **4** | | |
| [#57] Faithful Jetson ONE model | 4 | None | Basic shapes in the prototype only |
| **Environment** | **4** | | |
| [#26] Collision shapes match the visuals | 1 | None | Not started. There are no visual models to match yet |
| [#28] Accurate collision shapes | 3 | None | Partial. The aircraft is a set of boxes with guessed sizes, and the world is flat, empty ground |
| **Physics** | **21** | | |
| [#30] Ground effect | 4 | Elijah | Not started |
| [#31] Drag and momentum | 3 | Elijah | Partial. Drag is simulated, with guessed values |
| [#33] Dirty air | 6 | Elijah | Not started |
| [#34] Real mass and rotor layout | 4 | Elijah | Partial. All eight rotors are simulated, but only the empty weight is a published figure |
| [#38] Sensor and GPS simulation | 4 | Elijah | Stopgap. Sensor readings are calculated from the simulator's exact state, so they have no realistic errors and cannot fail |
| **Flight computer** | **13** | | |
| [#41] Auto-land | 2 | Elijah | Not started. The scripted flight lands by lowering the throttle |
| [#42] GPS and non-GPS flight modes | 5 | Elijah | Partial. Both modes fly, but the non-GPS mode is a guess until Jetson describes the real one |
| [#43] Accurate GPS hold | 4 | Elijah | Partial. Position hold works, but only with perfect sensors, so it depends on [#38] |
| [#44] Speed governor | 2 | Elijah | Not started |
| **Orchestrator** | **3** | | |
| [#53] Simple status dashboard | 3 | Elijah | Mostly done. The startup page already shows each part's status in plain language |

**Not covered by any ticket**

- **The display project itself.** The repository has the Godot add-on and a small demo, but no project for the real display.
- **A place to fly.** No MVP ticket builds terrain or buildings. A rough campus model exists in the prototype, and importing map data ([#27]) is in the backlog.

**Waiting on Jetson.** Final values for [#28], [#31], [#34], [#42] and [#57] depend on data from the manufacturer.

**Outside the MVP.** Training scenarios ([#10]), scoring and session recording ([#11]), trainer tools ([#87]) and wider controller support ([#13]) are in the backlog.

## 4. Updated architecture

Solid blue parts are built, dashed grey parts are planned, and amber parts are temporary stand-ins.

![AstroSim architecture: the orchestrator runs on the host and starts three containers (state API, flight computer, physics engine), which feed the Godot add-on. The display, pilot controls and trainer tools are planned.](AstroSim-architecture-2026-eoy.svg)

**How it fits together**

- Each part is a separate program that talks to the others over the network, so any one can be replaced without changing the rest.
- The physics engine and flight computer restart as a pair, because PX4 cannot continue when the engine's clock resets. The state API restarts on its own.
- Settings changes go through the state API, so the display and the trainer tools do not need their own links to each part.
- The Godot add-on is the connection point for the display. The display itself is still to be built.

[gz]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/tree/poc/gzsim/with-juice/vr--DO-NOT-MERGE
[unity]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/tree/Poc/Unity-Only
[#1]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/1
[#10]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/10
[#11]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/11
[#13]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/13
[#14]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/14
[#15]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/15
[#16]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/16
[#19]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/19
[#26]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/26
[#27]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/27
[#28]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/28
[#30]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/30
[#31]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/31
[#33]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/33
[#34]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/34
[#36]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/36
[#37]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/37
[#38]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/38
[#41]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/41
[#42]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/42
[#43]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/43
[#44]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/44
[#45]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/45
[#47]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/47
[#48]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/48
[#49]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/49
[#53]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/53
[#55]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/55
[#57]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/57
[#58]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/58
[#59]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/59
[#87]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/87
[#89]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/89
[#91]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/91
[#92]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/92
[#99]: https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/issues/99
