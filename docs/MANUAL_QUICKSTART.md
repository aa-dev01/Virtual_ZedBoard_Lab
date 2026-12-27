# Open and explore the lab

Run from your Linux or WSL2 checkout, using a build directory you chose explicitly:

```bash
python3 scripts/lab.py --build build/launch-release --profile pl
```

One command opens the native 3D Studio workbench (`vzlab-bench-3d` by default; pass `--legacy-2d` for the Phase 4/5 2D bench), starts its own supervisor/worker, and resumes that new session. It never attaches another running lab. Missing binaries, optional dependencies, or display access produce an explanation and retained report rather than silently opening nothing. Setup is explicit; the launcher does not build, download, install, or restart WSL. See [native Fedora setup](NATIVE_FEDORA.md) or [build and setup](BUILD.md) before a first build.

## Standalone 3D Studio Demo

Explore the procedural ZedBoard Rev D, workspaces, snap-on Pmod cards, and virtual VGA monitor without launching a simulation worker:

```bash
./build/launch-release/vzlab-bench-3d --demo --vga-monitor --pmod-oled JA --pmod-ssd JB
# Add --light for the light theme, or --pmod-acl JC --acl-tilt 15,-10
```

## Launch Profiles (`--profile <name>`)

| `--profile` | What to expect |
| :--- | :--- |
| `pl` | No QEMU. Switches/buttons drive the compiled PL counter/debounce fixture or your custom `--rtl` / `--xdc` design, PL LEDs, 3D Pmods, and VGA (`J10`). Supports Slow-Mo (`0.5 / 2 / 10 / 100 Hz`), `1× RT` (`100 MHz`), `Turbo`, and single-cycle stepping (`S`). |
| `bare` | One Cortex-A9 runs direct-entry firmware (default or `--firmware`), verifies real RTL registers/counter/IRQ, and prints a UART verdict. Firmware eventually waits; controls do not turn it into a Linux demo. |
| `linux` | One CPU boots minimal Linux/PID1; UIO checks registers/interrupts, then switch/button changes appear in GPIO LEDs. Supports `--linux-app` and custom `--rtl`. |
| `dma` | One Linux CPU verifies managed-DDR DMA jobs through compiled VHDL, guards/byte counts, and IRQs. DMA status/counters are shown. |
| `smp` | Two active Cortex-A9s run the qualified SMP handoff/MMIO/DMA/IRQ workload. Status identifies two configured CPUs. |
| `spi` | Linux verifies the project-defined external SPI EEPROM-style plugin through real mode-0 pin transfers. Status shows chip select/completed bytes. |
| `i2c` | Linux verifies the external register plugin through open-drain resolved SCL/SDA, ACK/NACK, and finite stretching. Status shows bus levels/completed bytes. |
| `gem` | Linux exercises dual Cadence GEM0/GEM1 Ethernet controllers (`eth0`/`eth1`) over the Marvell 88E1512 PHY and TAP/socketpair bridge. |

ARM-family and bus-peripheral profiles (`bare`, `linux`, `dma`, `smp`, `spi`, `i2c`, `gem`) require a full SoC build such as `build/full-release` (see [native Fedora setup](NATIVE_FEDORA.md) or [build and setup](BUILD.md)); a PL-only build (`build/launch-release`) supports `--profile pl` only. For example:

```bash
python3 scripts/lab.py --build build/full-release --profile i2c
```

SPI and I²C are separate finite demo profiles, not a general device graph editor. A first launch is paused until setup succeeds; then one initial resume is sent. Guest boot and qualification can take tens of seconds or longer with UBSan. `running` is not a claim that guest checks passed: watch the UART verdict and the separate diagnostic/status text.

## Custom RTL, XDC Constraints, Firmware & Pacing

### Open a Vivado project

```bash
python3 scripts/lab.py --build build/full-release --profile pl --xpr project.xpr
python3 scripts/lab.py --build build/full-release --profile pl --xpr project.xpr.zip --headless --duration 2
```

Choose either `--xpr` or `--rtl`. A Vivado Archive Project ZIP must contain exactly one `.xpr` and all referenced inputs within the archive. Extraction is limited to 4,096 entries and 256 MiB uncompressed. Only run projects you trust.

For pure VHDL, Verilog or SystemVerilog projects, the launcher selects the current synthesis run, skips disabled and simulation-only files, and combines active XDCs in project order. Use `--top` to replace the project top, `--xdc` to replace all project constraints, or `--vhdl-std 93` or `93c` to override the default `08`. Without constraints, conventional ZedBoard port names apply. The simulation clock stays at 100 MHz. Use `--rebuild` to bypass the cache.

GHDL and Verilator cannot compile proprietary Xilinx/AMD IP or Block Designs. The importer identifies active `.xci`, `.xcix` and `.bd` files so you can replace them with open RTL. For ARM co-simulation use `bare` (alias `arm`) or `linux` with the existing AXI-Lite port interface. These profiles ignore project constraints and reject explicit `--xdc`.

### Loose RTL and firmware

Drop in your own Verilog, SystemVerilog, or VHDL design (`--vhdl-std 08|93|93c`), bare-metal ARM firmware, or Linux application without editing repo files:

```bash
# Custom VHDL/Verilog + Digilent ZedBoard Rev D.2 .xdc constraints (with deterministic zero-init)
python3 scripts/lab.py --build build/launch-release --profile pl \
  --rtl path/to/rtl --top my_top --xdc path/to/board.xdc --vhdl-std 08 --init-zero

# Pacing override (auto = realtime in interactive PL GUI, max otherwise)
python3 scripts/lab.py --build build/launch-release --profile pl --pacing max

# Custom bare-metal ARM firmware + custom PL RTL
python3 scripts/lab.py --build build/full-release --profile bare \
  --firmware firmware/template/example_blink.c --rtl path/to/rtl --top my_axil_top

# Custom Linux user-space application + custom PL RTL
python3 scripts/lab.py --build build/full-release --profile linux \
  --linux-app path/to/app.c --rtl path/to/rtl --top my_axil_top
```

Use `--rebuild` to bypass user RTL/firmware/Linux overlay caches and recompile.

## Window Visibility Verification (`F2`)

If you can actually see the window and its controls, press **F2** (3D Studio: the **Verify window visibility: F2** chip at the top-left of the board view; legacy 2D bench: **Window visible / F2**). This records your explicit acknowledgement. Rendering, window flags, or a process in the taskbar are not visibility proof. If the window is invisible, keep this state unconfirmed and follow [desktop diagnostics](DESKTOP_DIAGNOSTICS.md).

## Studio Controls & Shortcuts (Keymap v2)

Canonical shortcuts for the default 3D Studio bench (`vzlab-bench-3d`, from [`src/bench/3d/keymap.hpp`](../src/bench/3d/keymap.hpp)):

- **Project:** `Ctrl+O` (or dropping a Vivado `.xpr` / `.xpr.zip`, an HDL file or a folder on the window) builds and opens your own design. The current board keeps running until the new one is ready, then its window takes over. If the build fails, the studio shows the reason and the compiler's message with your file names. `F5` rebuilds the open project after you edit it.
- **Text size:** `Ctrl` `+`, `Ctrl` `-` and `Ctrl` `0`, from 75 to 200 %. The size, theme, lighting and recent projects are remembered in `$XDG_STATE_HOME/vzlab/studio.state` (`~/.local/state` by default).
- **Simulation:** `Space` runs/pauses; `S` steps exactly one full 100 MHz clock cycle (10 ns, both edges; `--profile pl`); `Ctrl+R` resets the board; `F9` cold-restarts the owned platform with a fresh session generation and paused state (firmware, RAM, and device state are lost; press `Space` to resume; pending actions are not replayed).
- **Board I/O:** Click 3D switches/buttons or use the bottom **Hardware Deck**. Keys `1`–`8` toggle `SW7`–`SW0` left-to-right; arrow keys / `Enter` (`↑` `←` `Enter` `→` `↓`) hold `BTNU` / `BTNL` / `BTNC` / `BTNR` / `BTND`. `Shift+Click` on a D-pad button latches it (plain click unlatches). Confirmed input/indicator state comes from settled worker snapshots.
- **Workspaces & AR Pins:** `Ctrl+1` (**Bench**), `Ctrl+2` (**Scope**), `Ctrl+3` (**Video**). Press `P` to cycle 3D XDC AR pin labels (`Off · Bound · All`).
- **Camera & Panels:** `Home` fits the board; `Alt+1`–`5` jump to Angle / Top / I/O / Pmod / Ports presets; `O` toggles orthographic projection; `I` toggles the right **Inspector**; `Ctrl+K` opens the **Command Palette**; `F1` or `?` opens the Help overlay; `F3` toggles the **Telemetry HUD**.
- **Inspector tabs:** **Board** shows pins, probes and inputs that have no pin; **Pmod** attaches cards; **Protocols** lists decoded SPI, I²C and UART traffic; **Faults** breaks a signal on purpose (**Break it**) and undoes it (**Repair all**).
- **Video:** **Fit** (default) fills the panel. **Exact** uses whole-number scaling, so every VGA pixel has the same size.
- **Clock and pins without an `.xdc`:** a single `.xdc` next to the HDL is used automatically. Otherwise ports are matched by name, and one clock-like input (`clk_100`, `sysclk`, ...) is taken as the clock. If no clock is connected, the studio shows a warning.
- **Logic Analyzer:** `Shift+Space` toggles **Hold view**, which freezes the *displayed* waveform history only; it does not pause the simulation or stop worker acquisition (use `Space` to pause the run, and `A` to disarm the trigger). It also resumes the live view; `A` arms/disarms the trigger; `F` fits the waveform view.
- **Legacy 2D Bench (`--legacy-2d`):** Uses `F5` (resume), `F8` (pause), `F7` (step one edge), `F6` (advance six cycles in PL-only), `F9` (cold restart), `F10` (shut down platform), `1`–`8` (switches), and `Q`/`W`/`E`/`R`/`T` (hold the five PL buttons).
- Closing the bench or pressing `Ctrl+C` in its launcher terminal cleans up that launch's owned supervisor/peers and GUI. Other lab/agent processes are not terminated.

`--paused` leaves the initial session paused. `--headless` omits the bench and requires no desktop target. `--duration 5` deliberately stops after five seconds of active launch monitoring; it is useful for a bounded smoke run, not a guest PASS or desktop visibility gate.

## GPU Offload & Display Selection

On dual-GPU Linux laptops (e.g., integrated AMD/Intel GPU + discrete NVIDIA RTX GPU), `scripts/lab.py` defaults to `--gpu auto`, which enables GLX PRIME offload (`__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia`) when `/dev/nvidia0` is present. Pass `--gpu nvidia` to force PRIME offload when `/dev/nvidia0` is detected or configured, `--gpu amd` to suppress automatic NVIDIA PRIME offload (leaving your system's default OpenGL/GLX vendor active; it does not force an AMD device if NVIDIA is already the system default), `--backend x11|wayland` to select the display backend, or `--software` for Mesa `llvmpipe` software rendering. Because `scripts/lab.py` preserves pre-existing offload variables (such as an inherited `__GLX_VENDOR_LIBRARY_NAME=mesa`), run `unset __NV_PRIME_RENDER_OFFLOAD __GLX_VENDOR_LIBRARY_NAME` first before using `--gpu nvidia` or `--gpu amd`.

On dual-GPU systems under WSL2/WSL3 Mesa D3D12, you can select the discrete NVIDIA adapter with:

```bash
export MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA
python3 scripts/lab.py --build build/launch-release --profile pl
```

## Session Reports, UART & GDB

Every launch prints a private run report path and exact status/control commands:

```bash
# Inspect a saved report offline
python3 scripts/lab.py status /absolute/path/to/session.json
# Query a running session using your own trusted build
python3 scripts/lab.py status /absolute/path/to/session.json --build build/launch-release
# Or the printed private socket, while this run is alive:
build/launch-release/vzlabctl --socket /tmp/vzlab-launch-XXXXXX/control status
```

The report contains profile/build, GUI rendering vs. visibility, current generation, CPU/peer identities, current UART endpoint, diagnostics, and cleanup result. Logs are bounded and retain recent tails even after truncation. Reports remain under `<build>/lab-sessions/<run>/` unless a fresh `--output DIRECTORY` is supplied. Never reuse an old endpoint after cold restart. Never stop processes by name. A killed launcher can leave its report stale. Live `status --build` checks launcher identity and socket ownership before querying the session. `SIGKILL` cannot run filesystem cleanup; its empty private runtime may remain, although parent-death handling stops its supervisor/GUI.

ARM-family launch profiles enable the existing local PTY. Copy the current `endpoint=` from status, then attach **one** raw terminal reader:

```bash
picocom --flow n --baud 115200 /tmp/vzarm-XXXXXX/uart
```

Picocom is optional (`sudo dnf install picocom` if desired). Linux demo guests primarily print results; these are not shells and do not necessarily echo input. The standalone UART PTY helper lives in [`tools/uart_client.py`](../tools/uart_client.py). The PTY mirror may drop output under pressure, with counters; supervisor verdict parsing remains independent. Paused/debugger-stopped input follows the existing queued-input policy and is discarded on cold restart.

Capture stays off by default. `--capture` opts into the existing ARM bus/UART capture files and their declared quotas. Direct QEMU GDB remains available at the session-owned socket printed in `supervisor.log`. See the profile contracts before halting; a GUI that renders while GDB is stopped does not itself prove platform pause.
