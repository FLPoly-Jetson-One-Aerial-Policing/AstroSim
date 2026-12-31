# AstroSim Display

The display shows the simulated aircraft of [AstroSim](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim), a flight simulator for the Jetson ONE. It is an early version: a flat ground with a grid, and a placeholder aircraft made of boxes. You watch it; you cannot fly it yet.

It has two views:

- **In a window**, a camera follows the aircraft. This is what you get without a VR headset.
- **In a VR headset**, you are meant to see from the pilot's seat. **This has not been tried with a headset yet.**

## Running it

You need the simulator running on the **same computer**. The display cannot connect to a simulator on another computer yet.

1. Start the simulator and press **Start**. See [Starting the simulator](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim#starting-the-simulator).
2. Unpack the display archive (`astrosim-display-<version>-windows-amd64.zip` or `astrosim-display-<version>-linux-amd64.tar.gz`). Keep all the files together in one folder.
3. Run the app:
   - **Windows:** run `astrosim-display.exe`. The app is not code-signed, so Windows may warn you the first time. If it does, choose **More info**, then **Run anyway**. `astrosim-display.console.exe` is the same app with a second window that shows its log.
   - **Linux:** run `./astrosim-display.x86_64` in a terminal, from inside the folder.

### What you see

The top left of the window says **Waiting for simulator** until data arrives, then **Connected**.

The aircraft in the simulator flies a short script by itself: it climbs to about 10 metres, holds there, and lands. To watch it again, press **Stop** and then **Start** on the simulator's page. You can leave the display open while you do this.

### With a VR headset

The app uses OpenXR, a standard way for programs to talk to VR headsets. Install the software for your headset that provides it (an "OpenXR runtime", for example SteamVR, or Monado on Linux), make it the active one, and start it **before** you start the app. The **Waiting for simulator** and **Connected** words are made for the window; they are not shown in the headset.

Again, this has not been tried with a headset yet.

### Troubleshooting

- **It stays on "Waiting for simulator".** Check that the simulator is running on this computer and that its page shows every part as **Ready**. The display gets its data from the physics engine on UDP port 8765 at `127.0.0.1`.
- **The aircraft is on the ground and does not move.** The scripted flight is probably over. Press **Stop** and then **Start** on the simulator's page.
- **The log shows OpenXR errors when the app starts.** This is harmless on a computer with no OpenXR runtime. The app carries on in the window.
- **A headset is connected but you only get the window.** The app looks for the headset only when it starts. Start your OpenXR runtime first, then the app.
- **You have a headset but want the window.** Start the app with `--xr-mode off`, for example `./astrosim-display.x86_64 --xr-mode off`.

## For developers

### Which folder to open in the Godot editor

- **Open `display/app`** (import `display/app/project.godot`) with **Godot 4.7.2**. [Install the add-on](#getting-the-add-on) first, or the main scene will not load.
- **Do not open the AstroSim root folder.** It is not a Godot project, and creating one there would make Godot import the whole repository.
- `display/godot-test` is a separate project, only for work on the add-on. Open it with **Godot 4.5**, because a newer editor may rewrite its project files.

### Getting the add-on

The app talks to the simulator through the AstroSim add-on, which is not committed to this project. What the add-on does is described in [display/README.md](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/blob/main/display/README.md). Get it in one of two ways.

**Download it.** Take the `astrosim-godot-addon-<label>.zip` file from the `display-addon` artifact of a CI run, and unzip it into `display/app`. You then have `display/app/addons/astrosim/`. It holds both builds of the library (debug and release) for Linux and Windows.

**Or build it.** You need CMake 3.25 or newer, Python 3.11 or newer, an internet connection the first time, and a C++ compiler (with Ninja on Linux, or Visual Studio on Windows). The first build takes a while. On Linux, from the repository root:

```
cd display/gdextension
cmake --preset linux-debug
cmake --build --preset linux-debug
cmake --install build/linux-debug
```

The debug library is what the editor uses. To export the app, also run the same three commands with `linux-release`. On Windows the presets are `windows-debug` and `windows-release`, and the install command needs `--config Release` at the end.

On Fedora the build fails at the link step with `cannot find -lstdc++` unless the `libstdc++-static` package is installed. Without it, for local use only, configure with `cmake --preset linux-debug -DGODOTCPP_USE_STATIC_CPP=OFF` (and the same option for `linux-release`).

### Project layout

| Path | What is in it |
|-|-|
| `main/` | The main scene, which puts the parts together, and the self-check |
| `aircraft/` | The placeholder aircraft and the pilot's eye position |
| `world/` | The ground, light and sky |
| `view/` | The choice between the headset and the window, the headset view and the chase camera |
| `ui/` | The "Waiting for simulator" and "Connected" words |
| `tests/` | The tests |
| `addons/gut/` | GUT, the test framework (committed) |
| `addons/astrosim/` | The AstroSim add-on (not committed) |

GDScript here must declare its types: an untyped declaration is an error. `tools/lint.sh` checks formatting and style.

### Running the tests

**From the editor:** open the GUT panel. In its settings, add `res://tests` as a test directory, then run all tests. The editor's panel keeps its own settings and does not read `.gutconfig.json`, so the command line is the check that counts.

**From the command line,** from the repository root, where `godot` is Godot 4.7.2. Import first (and again after adding files), then run the tests:

```
godot --headless --path display/app --import
godot --headless --xr-mode off --path display/app -s res://addons/gut/gut_cmdln.gd
```

GUT only warns about a test script that does not compile, and leaves it out. `tests/post_run.gd` turns that into a failure.

### Exporting

You need the export templates for Godot 4.7.2 (in the editor: **Editor > Manage Export Templates**) and the release library of the add-on for each system you export to. The downloaded add-on has both. A local Linux build does not include the Windows library, so a Windows app exported from it would not work.

The two export presets are `Linux` and `Windows`. From the repository root (the output folders must exist and the paths must be absolute):

```
mkdir -p "$PWD/build/display-app/linux" "$PWD/build/display-app/windows"
godot --headless --path display/app --export-release Linux "$PWD/build/display-app/linux/astrosim-display.x86_64"
godot --headless --path display/app --export-release Windows "$PWD/build/display-app/windows/astrosim-display.exe"
```

An exported app has no tests in it. To check that it starts properly, run it with `--self-check`; it prints `SELF-CHECK OK` and quits:

```
./build/display-app/linux/astrosim-display.x86_64 --headless --xr-mode off -- --self-check
```

[`display/tools/package.sh`](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/blob/main/display/tools/package.sh) packs the two exports into the download archives. See [what a build produces](https://github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/blob/main/docs/releasing.md#what-a-build-produces).

### Trying VR

With an OpenXR runtime active, run the project from the editor or run the exported app. The view choice is in `view/view_mode.gd` and the headset view in `view/xr_rig.gd`. CI has no headset, so it does not test this path, and nobody has tried it with a headset yet. Expect to find problems.
