# Display project and its CI pipeline

Issue: #103. Epic: #4. Unblocks: #14 (dashboard), #15 (interior model), #16 (head-tracked view).

## Context

The [end-of-year report](../../2026-eoy-report.md) lists the display project itself as a gap that no ticket covers. The
repository has the Godot add-on (#89) and a small project that demos and tests it. There is no project for the real
display, and CI produces nothing a person can run.

This adds a clean, VR-ready Godot project to build the display in, and CI that lints, tests, exports and publishes it.

## Decisions made in the conversation

- **A new project, `display/app`.** The existing project becomes `display/godot-test`, so that its purpose is obvious.
- **CI exports Windows and Linux apps** on every pull request that touches the display, and publishes them with the
  nightly and with tagged releases.
- **VR-ready with a desktop fallback.**
- **Godot 4.7.2 for the app.** The add-on is not upgraded: godot-cpp keeps its pin, and `godot-test` stays on Godot 4.5,
  the oldest version the add-on supports. Godot loads extensions built for an earlier 4.x version.

## Approaches considered

| Approach | Trade-off | Outcome |
|-|-|-|
| New `display/app` project | A broken display scene cannot fail the add-on's checks, and the add-on stays tested on its oldest Godot. The add-on must be installed into a second project | **Chosen** |
| Grow the existing project into the display | Nothing to install twice, but tests, demo and display share one project and one Godot version | Rejected |
| Publish apps in the nightly and releases | Anyone can try the current display; the display can now block a release | **Chosen** |
| Keep the apps as workflow artifacts, or only run checks | Less to maintain, but export problems show up late | Rejected |
| VR from the start | Settles the renderer and scene structure early; CI cannot test the headset path | **Chosen** |
| Desktop only until #16 | Simpler now, likely rework of the main scene later | Rejected |
| Upgrade the add-on to godot-cpp 10 for Godot 4.7 | One Godot version in the repository, but a major upgrade with no feature we need, and it drops Godot 4.5 and 4.6 | Rejected |

## Design

- **Renderer:** Mobile on Vulkan, which Godot's 4.7 documentation recommends for desktop VR.
- **View:** at startup the app uses the headset if OpenXR started, and otherwise a chase camera. No headset is a normal
  case: no pop-up and no error exit.
- **Add-on:** `cmake --install` puts it in both projects. In `display/app` it is not committed.
- **Tests:** GUT 9.7.1 (the release for Godot 4.7), committed in the project. One test feeds the main scene a real
  engine packet over loopback.
- **Strictness:** untyped GDScript declarations are errors in `display/app`, and `tools/lint.sh` runs gdformat and
  gdlint.
- **Self-check:** an exported app cannot run test scripts, so the app has a `--self-check` flag that CI runs on Linux
  and Windows.
- **Release gate:** nothing is promoted or published unless the display app passed.

## Not included

Cockpit and aircraft models, avionics, terrain, controller input, and starting the display from the orchestrator.

## Not verified by CI

The headset path. Someone has to try it with a headset.
