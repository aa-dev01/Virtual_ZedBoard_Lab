# Studio redesign (PR #58)

The 3D ZedBoard model stayed. Everything around it was redesigned.

## What was wrong before (measured on a 2560x1600, 165 Hz, 1.33x laptop panel)

| Problem | Evidence |
|---|---|
| Text needs a magnifier | Labels were 11-13 pt, about 2 mm tall on this panel. `user_zoom` existed in `display_metrics.hpp` but was hard-coded to `1.0f` |
| Tiny controls in empty space | 14x28 pt switches and 10 pt lamps in a 1440 pt wide deck; readouts detached from what they describe |
| The Scope hides the waveform | Drawer capped at 42 %, lanes 28 pt, most of the window shows the board |
| Black board on black desk | Backdrop, shadow and chrome are all within a few percent of black, so the PCB edge disappears |
| No way to open a design | The app only showed what `lab.py` was started with. A build error was only visible in a terminal |
| Capped near 60 fps | The loop slept to 16 ms on top of vsync, whatever the panel's refresh rate |

## Direction

The app is a bench: a ZedBoard on a slate-blue ESD mat under a lamp. Panels take their tone from the
mat, the primary accent is the gold of the board's own pads, and colour otherwise only carries
signal meaning (green = driven high / running, cyan = net or probe, orange = warning, red = fault).

## What changed

1. **Text and settings:** 13 pt floor and 15 pt body, drawn 25 % larger than before. `Ctrl +/-/0` scales text from 75 to 200 %. Size, theme, lighting and recent projects are saved.
2. **Look:** slate and gold themes in dark and light, an ESD mat under the board, and frame pacing that follows the display's refresh rate.
3. **Hardware deck:** bus values as row headers, large lamps, switches, D-pad and Pmod bays.
4. **Top bar and camera strip:** a project button, larger run controls and a clearer clock.
5. **Scope:** the waveform may use 60 % of the height, and lanes fill the space they get.
6. **Inspector, Video, palette and help:** rebuilt at the new scale with plain wording. Video starts in **Fit**. Inputs without a pin are listed.
7. **Open a project from the app:** drop, dialog, recents, build progress and readable build errors.

Fixed on the way:

- Starting an ARM session could end it after 500 ms on a busy machine (`src/control/arm_pair.cpp`).
- The narrowest deck layouts were invalid because the large D-pad did not fit.
- A design whose clock port was named like `clk_100` stood still without an explanation.
- The Protocols tab decoded the whole capture on every frame.

## Known gaps

- Verilator's notes about a design that still builds appear only in the terminal.
- Some Inspector status texts are still technical.
- Pin label leader lines can cross the board.

## Rules that applied

- Tests that pinned old geometry were updated to the new geometry, never deleted to get a pass.
- Sealed evidence under `docs/validation/**` and the IPC protocol were not touched.
