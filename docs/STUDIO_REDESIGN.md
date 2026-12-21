# Studio redesign plan (`feat/studio-redesign`)

The 3D ZedBoard stays. Everything around it is up for redesign.

## What is wrong today (measured on a 2560x1600, 165 Hz, 1.33x laptop panel)

| Problem | Evidence |
|---|---|
| Text needs a magnifier | Labels are 11-13 pt, about 2 mm tall on this panel. `user_zoom` exists in `display_metrics.hpp` but is hard-coded to `1.0f` |
| Tiny controls in empty space | 14x28 pt switches and 10 pt lamps in a 1440 pt wide deck; readouts detached from what they describe |
| The Scope hides the waveform | Drawer capped at 42 %, lanes 28 pt, most of the window shows the board |
| Black board on black desk | Backdrop, shadow and chrome are all within a few percent of black, so the PCB edge disappears |
| No way to open a design | The app only shows what `lab.py` was started with. A build error is only visible in a terminal |
| Capped near 60 fps | The loop sleeps to 16 ms on top of vsync, whatever the panel's refresh rate |

## Direction

The app is a bench: a ZedBoard on a slate-blue ESD mat under a lamp. Panels take their tone from the
mat, the primary accent is the gold of the board's own pads, and colour otherwise only carries
signal meaning (green = driven high / running, cyan = net or probe, orange = warning, red = fault).

## Slices

- [x] 1. Foundation: type ramp (13 pt floor, 15 pt body), text size control (Ctrl +/-/0), saved settings, slate/gold themes, ESD-mat floor, refresh-rate pacing
- [x] 2. Hardware deck: readouts as row headers, large lamps, switches, D-pad and Pmod bays
- [x] 3. Top bar and camera strip: project menu, larger transport, two-line clock
- [x] 4. Scope: waveform-first split, lanes that fill the space
- [x] 5. Inspector, Video, palette and help at the new scale
- [x] 6. Open a project from the app: drop, dialog, recents, build progress and readable build errors
- [x] 7. Bug and performance pass
- [x] 8. Tests, docs, screenshots, CodeRabbit, pull request

## Rules

- Tests that pin old geometry are updated to the new geometry, never deleted to get a pass.
- Sealed evidence under `docs/validation/**` and the IPC protocol are not touched.
