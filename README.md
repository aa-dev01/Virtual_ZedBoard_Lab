<div align="center">

**English** | [Deutsch](README.de.md)

# Virtual ZedBoard Lab

**A full Zynq-7000 / Digilent ZedBoard Rev D virtual hardware workbench uniting SystemC + Verilator + GHDL RTL/VHDL simulation, Cortex-A9 SMP Linux, 100 MHz real-time PL execution, and a photoreal OpenGL 3.3 PBR 3D studio.**

![C++20 / C11](https://img.shields.io/badge/C%2B%2B20%20%2F%20C11-GCC%20%2F%20Clang-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![SystemC 3.0.2](https://img.shields.io/badge/SystemC-3.0.2-2E7D32?style=flat-square)
![Verilator 5.052 + GHDL 6.0.0](https://img.shields.io/badge/RTL-Verilator%205.052%20%2B%20GHDL%206.0.0-E65100?style=flat-square)
![SDL3 + OpenGL 3.3 PBR](https://img.shields.io/badge/Studio-SDL3%20%2B%20OpenGL%203.3%20PBR-5C6BC0?style=flat-square&logo=opengl&logoColor=white)
![Linux Native](https://img.shields.io/badge/Platform-Linux%20Native%20(Fedora%20%2F%20Ubuntu%20%2F%20WSL2)-37474F?style=flat-square&logo=linux&logoColor=white)

[Download](#download-linux) · [Student Guide](docs/STUDENT_GUIDE.md) · [Build from Source](#build-from-source) · [Studio Tour](#studio-tour) · [Architecture](#system-architecture) · [Benchmarks](#verified-performance-highlights) · [Docs](#documentation--repository-layout)

</div>

---

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/readme/hero-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/readme/hero-light.png">
    <img alt="The studio running a VHDL counter: the 3D ZedBoard with pin labels, and switches, buttons and Pmod ports below it" src="docs/assets/readme/hero-dark.png" width="100%">
  </picture>
</p>

<p align="center">
  <em>A VHDL counter running at 100 MHz. The labels on the board are the port names from the design.</em>
</p>

---

## Why Virtual ZedBoard Lab?

| Capability | What It Delivers |
| :--- | :--- |
| **Photoreal 3D ZedBoard Rev D Studio (`vzlab-bench-3d`)** | Procedural **67-part / 31,252-triangle** PBR ZedBoard Rev D with native HiDPI scaling, adjustable text size (`Ctrl` `+` / `-`), dark and light themes, and 3 workspaces (**Bench**, **Scope**, **Video**). |
| **Open a project from the app (`Ctrl+O`)** | Drop a Vivado `.xpr` / `.xpr.zip`, an HDL file or a folder on the window. The studio builds it, shows compiler errors in plain words with your own file names, and switches to the new board when it is ready. `F5` rebuilds. |
| **Turnkey RTL & Vivado `.xdc` Drop-In (`--rtl`, `--xdc`)** | Compile Verilog, SystemVerilog, or VHDL (`--vhdl-std 08\|93\|93c`) directly with **Verilator 5.052** & **GHDL 6.0.0** — automatically projecting your HDL/XDC signal names and collapsed bus brackets onto the 3D PCB. |
| **100 MHz Exact-Time PL Engine + Slow-Mo Debugger** | Lock to true **`1× RT`** (`99.99 MHz`), sprint at **`1,648.22 Mcyc/s`** (`16.48×` faster than physical silicon) in **Turbo** mode, or dial down to **`0.5 / 2 / 10 / 100 Hz` Slow-Motion** to watch fast counters step bit-by-bit on the 3D LEDs. |
| **Snap-On 3D Pmods & 12-Bit Virtual VGA** | Attach interactive 3D **Pmod OLED** (`128×32` SSD1306), draggable tilted **Pmod ACL** (ADXL345), glowing dual 7-segment **Pmod SSD** (`JA..JD` / `JA+JB` / `JC+JD`), and a docked 4:3 **VGA Monitor** on `J10`. |
| **Tri-Surface Debugger (`HighlightBus`) & Logic Analyzer** | Hover or click any 3D component, AR pin pill, Hardware Deck switch, or waveform lane to cross-highlight all three surfaces simultaneously; decode 4-state (`0/1/X/Z`) SPI/I²C/UART traffic, inject faults (`stuck_0/1`, `force_x`, `open_z`, `invert`), and inspect cause-and-effect scope markers. |
| **Full Zynq-7000 Cortex-A9 SoC & Linux (`--firmware`, `--linux-app`)** | Co-simulate single- or dual-core ARM QEMU Remote-Port SMP, scatter-gather DMA, host PTY UART, SPI, I²C, and dual Cadence GEM Ethernet controllers cleanly under **SystemC 3.0.2**. |

---

## Studio Tour

| | |
| :---: | :---: |
| ![The Open a project sheet](docs/assets/readme/gallery-open-project.png) | ![Docked VGA Monitor and Snap-On 3D Pmods](docs/assets/readme/gallery-vga-pmods.png) |
| **Open a project:** drop a Vivado project, an HDL file or a folder, or pick a recent one. | **Video:** a VGA design on the virtual monitor, with OLED and accelerometer Pmods attached to `JA` and `JB`. |
| ![Scope Workspace and Smart Analyzer Lanes](docs/assets/readme/gallery-scope-analyzer.png) | ![Top-Down PCB View with 3D XDC Labels](docs/assets/readme/gallery-top-view.png) |
| **Scope:** 64-net logic analyzer with triggers on edges, values and unknown levels. | **Top view:** the light theme with the design's ports labelled on the board. |

---

## Download (Linux)

For using the board with your own VHDL or Verilog designs. No Vivado, no building, about 15 MB.

1. Install the few system packages it needs. Ubuntu, Debian: `sudo apt install python3 g++ libfreetype6 libgl1`. Fedora: `sudo dnf install python3 gcc-c++ freetype libglvnd-glx`.
2. Download `virtual-zedboard-…-linux-x86_64.tar.xz` from the [releases page](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/releases) and unpack it.
3. Run `./virtual-zedboard` in the unpacked folder, or `./virtual-zedboard example` for a first design with switches and LEDs.

The [student guide](docs/STUDENT_GUIDE.md) ([Deutsch](docs/STUDENT_GUIDE.de.md)) explains the rest on one page. The download needs Ubuntu 24.04, Fedora 40, Debian 13 or newer on an Intel or AMD processor. It contains the FPGA side (`--profile pl`); the ARM and Linux profiles need a build from source.

---

## Build from Source

> **Prerequisites (Native x86-64 Linux — Fedora / Ubuntu / WSL2):** `x86-64` Linux host (required by the locked GHDL binary in `scripts/bootstrap.py`), `gcc`/`g++` (C++20/C11), `cmake` ≥ 3.28, `ninja-build`, `python3`, `autoconf`, `flex`, `bison`, `help2man`, `dtc`, `libubsan`, and X11/Wayland/Mesa OpenGL development headers. See [Native Fedora Setup](docs/NATIVE_FEDORA.md) or [Build & Setup Guide](docs/BUILD.md) for the exact package install list.
> Keep `PATH` free of `ccache` wrappers (`PATH=/usr/bin:/bin:/usr/local/bin`) for deterministic builds.

### 1. Clone & Bootstrap Pinned Dependencies

```bash
git clone https://github.com/aa-dev01/Virtual_ZedBoard_Lab.git
cd Virtual_ZedBoard_Lab

# Core RTL/SystemC toolchain: SystemC 3.0.2, Verilator 5.052, GHDL 6.0.0 -> .deps/
python3 scripts/bootstrap.py --jobs 4

# 3D Studio desktop dependencies: SDL3 3.2.28, ImGui 1.92.6 -> .deps/
python3 scripts/bootstrap_desktop.py --jobs 4
```

<details>
<summary>Optional: Bootstrap Full Zynq-7000 ARM / Linux / DMA / SMP / GEM Ethernet dependencies</summary>

> **ARM Cross-Compiler Prerequisite:** `scripts/bootstrap_arm.py` requires `arm-none-eabi-gcc` version `15.2.0` (plus `arm-none-eabi-as` / `arm-none-eabi-ld`) installed separately on `PATH` (for example, `sudo dnf install arm-none-eabi-gcc-cs arm-none-eabi-binutils-cs` on Fedora 44; the base Fedora package list in `NATIVE_FEDORA.md` and the bootstrap script do not install it automatically).

```bash
python3 scripts/bootstrap_arm.py --jobs 4
python3 scripts/bootstrap_linux.py --jobs 4
python3 scripts/bootstrap_dma.py --jobs 4
python3 scripts/bootstrap_smp.py --jobs 4
python3 scripts/bootstrap_gem.py --jobs 4
```

</details>

### 2. Configure, Build & Verify

**3D Studio Preset (`studio-release`, no manual `-D` flags):**

```bash
cmake --preset studio-release            # VHDL + native 3D Studio (VZLAB_VHDL=ON, VZLAB_BENCH=ON)
cmake --build --preset studio-release    # -> build/studio-release/vzlab-bench-3d
python3 scripts/lab.py --build build/studio-release --profile pl
```

> The launch examples below use `build/launch-release`; substitute `build/studio-release` if you built with the preset.

**3D Studio + VHDL / Verilog PL Build (manual equivalent, `build/launch-release`):**

```bash
cmake -S . -B build/launch-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON
cmake --build build/launch-release -j6
```

**Headless / VHDL CMake Preset (`vhdl-release`):**

```bash
cmake --preset vhdl-release
cmake --build --preset vhdl-release -j6
ctest --preset vhdl-release --output-on-failure -j4
```

<details>
<summary>Full Zynq-7000 SoC Build (<code>build/full-release</code> — ARM, Linux, DMA, SMP, UART, SPI, I2C, GEM, Pmod &amp; 3D Studio)</summary>

> Note: `build/full-release` is an explicit out-of-source build directory (not a preset name in [`CMakePresets.json`](CMakePresets.json)).

```bash
cmake -S . -B build/full-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON \
  -DVZLAB_ARM=ON -DVZLAB_LINUX=ON -DVZLAB_DMA=ON -DVZLAB_SMP=ON \
  -DVZLAB_UART=ON -DVZLAB_SPI=ON -DVZLAB_I2C=ON \
  -DVZLAB_GEM=ON -DVZLAB_GEM_LINUX=ON -DVZLAB_PMOD=ON
cmake --build build/full-release -j6
```

</details>

### 3. Launch Instantly

**Standalone 3D Studio Demo (no worker session needed):**

```bash
./build/launch-release/vzlab-bench-3d --demo --vga-monitor --pmod-oled JA --pmod-ssd JB
# Add --light for the light theme, --text-size 130 for larger text
```

**Live PL Simulation:**

```bash
python3 scripts/lab.py --build build/launch-release --profile pl
```

Then press `Ctrl+O`, or drop a project onto the window, to open your own design. The command line does the same:

**Drop In Your Own Verilog / SystemVerilog / VHDL + `.xdc` Constraints:**

> **Trusted RTL only.** Custom VHDL/Verilog/SystemVerilog and `.xdc` input is compiled by GHDL/Verilator into a native shared library that is loaded **into the worker process** and runs with your user's privileges. Only build and run RTL projects you trust.
>
> **Pins.** A single `.xdc` next to your HDL is found automatically. Without one, ports are matched by name (`clk`, `clk_100`, `sw`, `led`, `btn_c`, `ja`, `vga_r`, ...); inputs without a pin are listed in the Inspector.

```bash
python3 scripts/lab.py --build build/launch-release --profile pl \
  --rtl path/to/rtl --top my_top --xdc board.xdc --vhdl-std 08
```

**Verified repository example (VHDL-08 VGA color bars):**

```bash
python3 scripts/lab.py --build build/launch-release --profile pl \
  --rtl tests/vga/fixtures/vga_bars.vhd --xdc tests/vga/fixtures/zedboard_vga.xdc
```

Switch to the **Video** workspace (`Ctrl+3`) to see the design's `320×240` color bars on the virtual VGA monitor (`J10`). This is the same fixture pair exercised by `tests/vga/test_vga_e2e.py`. For a minimal switch-to-LED design, write a small top with `sw` inputs and `led` outputs plus a matching `.xdc`; the repository does not ship a dedicated switch-to-LED fixture under `tests/`.

**Vivado project (`.xpr` or an archived `.xpr.zip`):**

```bash
python3 scripts/lab.py --build build/launch-release --profile pl --xpr project.xpr.zip
```

The launcher reads the active synthesis sources, top and XDC files directly, so pure VHDL, Verilog and SystemVerilog designs run without Vivado. GHDL and Verilator cannot compile proprietary Xilinx/AMD IP or Block Designs, so the importer names and rejects active `.xci`, `.xcix` and `.bd` files. See the [manual quickstart](docs/MANUAL_QUICKSTART.md) for overrides.

- Run bare-metal ARM ELF/C firmware (`--profile bare --firmware my.elf`) or Linux user-space apps (`--profile linux --linux-app app.c`) on top of custom PL RTL (`--rtl`).
- Run `python3 scripts/lab.py doctor --build build/launch-release --probe` to diagnose display backends (`--backend x11|wayland`), GPU offload (`--gpu auto|nvidia|amd`), or software rendering (`--software`).

### All 8 Launch Profiles (`scripts/lab.py --profile <name>`)

| Profile | Target Workload |
| :--- | :--- |
| `pl` | Standalone Programmable Logic (default). Switches, D-pad, Pmods, VGA, and custom `--rtl` / `--xdc` designs with Slow-Mo / `1× RT` / Turbo pacing. |
| `bare` | Single-core Cortex-A9 running direct-entry bare-metal firmware (`--firmware` supported) against AXI-Lite PL registers and IRQs. |
| `linux` | Single-core Cortex-A9 booting minimal Linux/PID1 with UIO register/IRQ verification (`--linux-app` and custom `--rtl` supported). |
| `dma` | Linux guest verifying coherent scatter-gather DDR DMA transfers through compiled VHDL with byte counts and IRQs. |
| `smp` | Dual-core Cortex-A9 SMP guest verifying PSCI secondary boot, concurrent MMIO, DMA, and IRQs across both CPUs. |
| `spi` | Linux guest driving a synthesizable Mode-0 SPI master connected to the C11 EEPROM peripheral plugin. |
| `i2c` | Linux guest driving a synthesizable I²C master with open-drain `0/1/X/Z` SCL/SDA resolution, ACK/NACK, and clock stretching. |
| `gem` | Linux guest exercising dual Cadence GEM0/GEM1 Ethernet controllers (`eth0`/`eth1`) via Marvell 88E1512 PHY and TAP/socketpair bridge. |

---

## Verified Performance Highlights

Measured end-to-end across live IPC (`build/full-release` + `vzlabctl` + `vzlab-plsim`) on **AMD Ryzen AI 7 350** + **NVIDIA GeForce RTX 5070 Laptop GPU** (see [`docs/benchmarks/phase75-realtime-100mhz-pl.md`](docs/benchmarks/phase75-realtime-100mhz-pl.md)):

| Workload | Legacy `stable` (`7a1ce32e`) | Phase 7.5 Turbo (`MaxSpeed`) | Speedup vs. Legacy | Speedup vs. 100 MHz Silicon | Phase 7.5 `1× RT` |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Unmodified Vivado VHDL Lab** (`teiler_zaehler_top`, 100 MHz) | `0.906 Mcyc/s` | **`1,648.22 Mcyc/s`** | **`1,819×`** | **`16.48×`** | **`99.99 MHz`** |
| **SV 64-State Counter** (`teiler_zaehler_sim`) | — | **`2,467.18 Mcyc/s`** | — | **`24.67×`** | **`99.87 MHz`** |
| **Live 640×480 VGA** (`vga640_div4` + full `VgaCapture`) | — | **`232.62 Mcyc/s`** | — | **`2.33×`** | **`99.99 MHz`** |
| **Live 160×120 VGA** (`vga160_div1` + full `VgaCapture`) | — | **`188.55 Mcyc/s`** | — | **`1.89×`** | **`99.90 MHz`** |
| **VHDL-08 320×240 VGA** (`vga_bars.vhd` + XDC + `VgaCapture`) | — | **`163.71 Mcyc/s`** | — | **`1.64×`** | **`100.00 MHz`** |

---

## System Architecture

```mermaid
flowchart LR
    User["User Design (--rtl, .xdc, --firmware, --linux-app)"] --> Builders["tools/user_rtl.py + scripts/lab.py"]
    Builders --> Supervisor["vzlabctl Supervisor"]
    Supervisor --> Worker["Isolated Worker: SystemC 3.0.2 + Verilator/GHDL + QEMU RP"]
    Worker <-->|"SOCK_SEQPACKET + SHM IPC + memfd VGA"| Studio["vzlab-bench-3d Studio (SDL3 HiDPI + OpenGL 3.3 PBR + ImGui)"]
```

- **Strict Process Isolation:** `scripts/lab.py` owns child process groups via Linux `pidfd`; `vzlabctl` supervises simulation workers while `vzlab-bench-3d` communicates strictly over trusted Unix sockets (`SO_PEERCRED`) and companion `memfd` shared memory (`BoardVisualRegion` + `VZLABVGA` framebuffer).
- **4-State & Batched Simulation:** `ClockReset::park()` advances SystemC time in O(1) across millions of batched RTL cycles (`vzlab_model_batch_entry_v1`), while full 4-state (`0/1/X/Z`) pin resolution, fault injection, and C11 Pmod/SPI/I²C plugins run deterministically inside the worker.

---

## Finding Your Way Around the Studio

| Area | What it is for |
| :--- | :--- |
| **Bench** (`Ctrl+1`) | The 3D board with a control deck below it: LEDs, switches and D-pad with their bus values, and one bay per Pmod port. |
| **Scope** (`Ctrl+2`) | The logic analyzer. Press **Capture** and choose the signal and edge to trigger on. The waveform can take up to 60 % of the window height. |
| **Video** (`Ctrl+3`) | The VGA monitor. **Fit** fills the panel; **Exact** keeps whole-number pixel scaling. |
| **Inspector** (`I`) | **Board** (pins, probes, inputs without a pin), **Pmod** (snap-on cards), **Protocols** (decoded SPI / I²C / UART) and **Faults** (break a signal on purpose, then repair it). |
| **Project button** (`Ctrl+O`) | Open or rebuild a design. The current board keeps running until the new one is ready. |

---

## 3D Studio Controls & Shortcuts (Keymap v2)

Canonical shortcuts defined in [`src/bench/3d/keymap.hpp`](src/bench/3d/keymap.hpp):

| Category | Shortcut | Action |
| :--- | :--- | :--- |
| **Workspaces** | `Ctrl+1` / `Ctrl+2` / `Ctrl+3` | Switch **Bench** · **Scope** · **Video** workspace |
| **Simulation** | `Space` · `S` · `Ctrl+R` · `F9` | **Run/Pause** · **Step 1 full 100 MHz clock cycle (10 ns)** · **Reset** · **Restart session** |
| **Board I/O** | `1`–`8` · `↑ ← Enter → ↓` · `Shift+Click` | Toggle **SW7..SW0** · Hold **D-pad (U/L/C/R/D)** · **Latch button** |
| **Project** | `Ctrl+O` · `F5` | **Open a project** · **Rebuild it after editing** |
| **Text size** | `Ctrl +` / `Ctrl -` / `Ctrl 0` | **Larger** · **Smaller** · **Default** (75 to 200 %, remembered) |
| **AR & Panels** | `P` · `I` · `Ctrl+K` · `F1` / `?` · `F3` | Cycle **AR Pin Labels (`Off·Bound·All`)** · **Inspector** · **Command Palette** · **Help** · **Telemetry HUD** |
| **Camera** | `Home` · `Alt+1`–`5` · `O` · `=` / `-` · Scroll | **Fit board** · **Camera presets** · **Orthographic toggle** · **Zoom in / out** · **Cursor-anchored scroll zoom** |
| **Analyzer & Gate** | `Shift+Space` · `A` · `F` · `F2` | **Freeze/Resume capture** · **Arm trigger** · **Fit waveform** · **Confirm window visibility** |

Additional Studio behaviors:

- **`PWR_SW` (`SW8`):** the board's virtual power rail slide switch. Powering it off pauses the worker and darkens the board (LEDs, OLED, VGA "No signal"); powering it on performs a cold-boot reset. `SW0..SW7` stay movable while off, like the real board.
- **Shortcut X-Ray:** hold `Alt` for 400 ms to overlay every available shortcut on the UI.
- **Orientation Puck:** the live `56×56` corner puck (top-right of the board view) tracks the camera; click toggles **Top / Angle**, drag orbits.
- **Stepping:** one `S` press advances exactly one full 100 MHz clock cycle (10 ns), not a single clock edge.

---

## Documentation & Repository Layout

- **User & Setup Guides:**
  - [`docs/STUDENT_GUIDE.md`](docs/STUDENT_GUIDE.md) ([Deutsch](docs/STUDENT_GUIDE.de.md)) — One page from download to your first design.
  - [`docs/MANUAL_QUICKSTART.md`](docs/MANUAL_QUICKSTART.md) — Profiles, Keymap v2 controls, custom `--rtl` / `--xdc` / `--firmware` / `--linux-app` launches, pacing, and UART/GDB attachment.
  - [`docs/BUILD.md`](docs/BUILD.md) — Dependency bootstrap scripts, CMake presets, UBSan builds, and throughput benchmarking.
  - [`docs/NATIVE_FEDORA.md`](docs/NATIVE_FEDORA.md) — Native Fedora 44 package list and bare-metal setup.
  - [`docs/DESKTOP_DIAGNOSTICS.md`](docs/DESKTOP_DIAGNOSTICS.md) — Display backend checks, GPU offload, and visibility diagnostics.
- **Architecture, Benchmarks & History:**
  - [`docs/INDEX.md`](docs/INDEX.md) — Complete documentation index across all phases and the studio redesign.
  - [`docs/STUDIO_REDESIGN.md`](docs/STUDIO_REDESIGN.md) — What the studio redesign changed and why.
  - [`docs/benchmarks/phase75-realtime-100mhz-pl.md`](docs/benchmarks/phase75-realtime-100mhz-pl.md) — Phase 7.5 100+ MHz batched PL engine dossier.
  - [`IMPLEMENTATION.md`](IMPLEMENTATION.md) & [`docs/PROGRESS.md`](docs/PROGRESS.md) — Full module map, milestone ledger, and handoff history.
  - [`docs/adr/0001-phase6-3d-zedboard-bench.md`](docs/adr/0001-phase6-3d-zedboard-bench.md) & [`docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`](docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md) — Architecture Decision Records.
  - [`CONTRIBUTING.md`](CONTRIBUTING.md) — Branching workflow, validation integrity, and PR checklist.

> **Branch Model Note:** **`stable`** is the active, reviewed default integration branch where all features, benchmarks, and releases land. **`main`** remains permanently frozen at `eaa59d1` (historical 3-commit VHDL baseline) alongside immutable tag `phase-1a-baseline` (`9abeea3`).

---

## License

[MIT](LICENSE). Fonts, bundled tools and names of other owners are listed in [THIRD_PARTY.md](THIRD_PARTY.md). This is an independent student project, not made or endorsed by Digilent, Avnet or AMD.
