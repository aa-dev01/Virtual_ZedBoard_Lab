# Virtual ZedBoard Lab — System Architecture & Implementation

`Virtual_ZedBoard_Lab` is a C++20 / C11 / SystemC / TLM-2.0 / Verilator / GHDL hardware emulation platform modeling the AMD/Xilinx Zynq-7000 (Digilent ZedBoard Rev D). This document is the concise architectural overview and subsystem map. For the chronological milestone changelog and session handoffs, see [`docs/PROGRESS.md`](docs/PROGRESS.md); for the full documentation directory, see [`docs/INDEX.md`](docs/INDEX.md).

---

## 1. System Status & Governance Anchors

- **Active Development Branch (`refactor/neon-overhaul`):** Architectural overhaul & hyper-compression (Waves 1–5 + Strikes HC-1/2/3) on top of `stable` (PR #58 Studio redesign, PR #57 Vivado `.xpr`/`.xpr.zip` import, PRs #52–#56 Showcase & core hardening, PRs #47–#50 UI Slices 1–4, PR #46 Phase 7.5 100+ MHz PL fast-path, and Phases 1A–7).
- **Binding Architectural Invariants:** [`docs/ARCHITECTURE_V2_1.md`](docs/ARCHITECTURE_V2_1.md) (single-thread SystemC ownership, cold-restart isolation with no `dlclose`, explicit four-state open-drain triples, strict C11 plugin ABI, bounded non-posted DMA, seqlock SHM leases, clean-room in-process decoders).
- **Architecture Decision Records:** [`docs/adr/0001-phase6-3d-zedboard-bench.md`](docs/adr/0001-phase6-3d-zedboard-bench.md) (3D ZedBoard PBR Workbench) and [`docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`](docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md) (User RTL/XDC, Firmware/Linux, Pmod SSD, Virtual VGA).
- **Immutable Roots & Provenance Seals:**
  - `main` frozen at `eaa59d1e`; immutable tag `phase-1a-baseline` at `9abeea37`.
  - Triple SHA-256 provenance gates in `docs/validation/{phase4,phase6,phase7}/` (**50** live-sealed Phase 4/5 files with zero drift; historical Phase 6 seal at `0d0ac3f6`; historical Phase 7 seal at `7a1ce32e`).
- **Contributor & Agent Conventions:** [`CONTRIBUTING.md`](CONTRIBUTING.md), [`AGENTS.md`](AGENTS.md), and [`docs/agents/`](docs/agents/domain.md).

---

## 2. Repository Architecture & Subsystem Map

### Core Emulation Engine (`src/`)

- **`src/sim/`:** SystemC top-level session runner (`session.{hpp,cpp}`), `ClockReset::park()` O(1) `sc_start` batched horizon advancement (`step_fast_batch`), four-state netlist (`net.{hpp,cpp}`), and 32-pin JA–JD Pmod routing matrix (`pmod_mux.hpp`).
- **`src/model/`:** Dynamic model loader (`loader.{hpp,cpp}`), shared DSO bridge (`dso_bridge.hpp`), consolidated user-RTL shim header (`user_rtl_shim_common.hpp`), and private ABI (`private_abi.h` with `vzlab_model_ext_entry_v1` and additive `vzlab_model_batch_entry_v1` / `vzlab_vga_bulk_state`).
- **`src/plugin/`:** Strict C11 plugin host & loader (`host.{hpp,cpp}`, `loader.{hpp,cpp}`) enforcing [`include/vzlab/plugin_v1.h`](include/vzlab/plugin_v1.h) transactional semantics.
- **`src/trace/`:** Cycle-accurate bounded trace buffer (`capture.{hpp,cpp}`, `bounded_log.hpp`), 64-net raw-event trigger engine (`analyzer.{hpp,cpp}`), and zero-allocation C++20 0/1/X/Z SPI/I2C/UART decoders (`decoder.{hpp,cpp}`).
- **`src/ipc/`:** Process-shared `SOCK_SEQPACKET` / `memfd` transport (`transport.{hpp,cpp}`), sealed IPC v11 protocol (`protocol.hpp`, 1 MiB lock-free seqlock `AnalyzerRegion`, 64-net trigger/fault masks), companion visual telemetry (`board_visual.hpp`, `kBoardVisualVersion = 13`: PWM LEDs, OLED/ACL/SSD card states, Ethernet PHY, `kOpSimPacingSet`), and companion VGA framebuffer SHM (`vga_visual.hpp`, `"VZLABVGA"`, RGB444).
- **`src/worker/`:** Process-isolated PL worker (`worker.{hpp,cpp}`, `worker_common.hpp`), `VZLAB_PL_PACING` governor (`MaxSpeed`/`RealTime1x`/`TargetHz`), `PmodVisualBridge` (`pmod_visual_bridge.hpp`), dynamic Pmod OLED/ACL/SSD card runtime (`pmod_card_runtime.{hpp,cpp}`), and 12-bit VGA raster/bulk capture (`vga_capture.{hpp,cpp}`).
- **`src/arm/`, `src/dma/`, `src/gem/`, `src/spi/`, `src/i2c/`:** AMD QEMU Remote-Port ARM Cortex-A9 (UP/SMP) platform & worker (`src/arm/`), bounded 128 MiB DDR scatter-gather DMA (`src/dma/`), dual Cadence GEM0/GEM1 TLM-2.0 controllers + Marvell 88E1512 PHY + `/dev/net/tun` TAP / `socketpair` bridge (`src/gem/`), and four-state SPI/I2C controllers (`src/spi/`, `src/i2c/`).
- **`src/control/`:** Interactive session supervisor (`supervisor.cpp`), QEMU pair manager (`arm_pair.{hpp,cpp}`), IPC client (`client.{hpp,cpp}`), and bounded host PTY UART endpoint (`uart_pty.hpp`).
- **`src/bench/` & `src/bench/3d/`:** Multi-resolution waveform pyramid (`waveform.hpp`), workspace JSON (`workspace.hpp`), Pmod widget models (`pmod_widgets.hpp`), and the consolidated 3D ZedBoard Rev D PBR engine — collapsed into **3 core TUs** (`bench3d_core.cpp`, `bench3d_geo.cpp`, `gl_renderer.cpp`) backed by lean SDL/SystemC-free headers (`math`, `theme`, `board_model`, `meshgen`, `silkscreen`, `scene`, `pmod_cards`, `workbench_layout`, `deck_layout`, `top_bar_plan`, `keymap`, `label_layout`, `highlight_bus`, `slow_motion`, `scope_markers`, `scope_truth`, `display_metrics`, `studio_settings`, `workspace3d`, `png_writer`, `vga_texture`, `vga_test_pattern`, `gl3_procs`).
- **`src/common/`:** Four-state logic primitives (`logic.{hpp,cpp}`) and relocatable portable-install path resolution (`installed_path.hpp`).

### Applications (`apps/`)

- **`apps/bench3d/` (`vzlab-bench-3d`):** Default native 3D Studio Hardware Workbench (`Bench | Scope | Video` workspaces, Hardware Deck, live 3D XDC AR pins, snap-on Pmod OLED/ACL/SSD cards, Virtual VGA Monitor, in-app Vivado/HDL project opener, `1× RT` / `Turbo` / Slow-Mo pacing). Consolidated into **5 core UI/session TUs** (`app_core.cpp`, `app_session.cpp`, `ui_canvas.cpp`, `ui_panels.cpp`, `ui_widgets.cpp`) plus `main.cpp`, `cli.{hpp,cpp}`, `artifacts.{hpp,cpp}`, `project_launcher.{hpp,cpp}`, and `rtl_bindings.{hpp,cpp}`.
- **`apps/bench/` (`vzlab-bench`):** Sealed Phase 4/5 2D SDL3 / Dear ImGui supervisor (`--legacy-2d`).
- **`apps/plsim/` (`vzlab-plsim`):** Fast headless PL simulation worker and CLI runner.
- **`apps/ctl/` (`vzlabctl`):** Session supervisor & CLI control utility (`analyzer`, `fault`, `workspace`, `--gem`, `--uart-pty`).

### Hardware RTL, Plugins, Tooling & Packaging

- **`designs/`:** Verilated SystemVerilog core (`semantic_top.sv`), GHDL VHDL fixtures (`designs/vhdl/`), and synthesizable peripheral wrappers (`arm/`, `dma/`, `spi/`, `i2c/`).
- **`plugins/`:** Strict C11 dynamic plugins (`open_drain`, `rom`, `spi` EEPROM, `i2c` register slave, `pmod_oled` SSD1306, `pmod_acl` ADXL345, `pmod_ssd` dual 7-segment with POV multiplexing) built with `-std=c11 -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden`.
- **`scripts/` & `tools/`:** Unified launcher (`scripts/lab.py`), pinned dependency bootstrappers (`scripts/bootstrap*.py`), Vivado `.xpr`/`.xpr.zip` importer (`tools/vivado_xpr.py`), 4-tier `user-rtl-v2` static analyzer & builder (`tools/user_rtl.py`), ZedBoard XDC parser (`tools/zedboard_xdc.py`), bare-metal/Linux user overlay builder (`tools/user_firmware.py`), shared Python modules (`tools/_provenance_common.py`, `_build_common.py`, `_gen_common.py`), and provenance verifiers (`tools/phase{4,6,7}_provenance.py`).
- **`cmake/`:** Shared macros (`Helpers.cmake`), parallel test throttling (`ParallelTestLimits.cmake`), and modular subsystem definitions (`Bench3d.cmake`, `UserRtl.cmake`, `UserFirmware.cmake`, `Phase7Ssd.cmake`, `Phase7Vga.cmake`, `Gem.cmake`, `Pmod.cmake`, `Phase{4,6,7}Provenance.cmake`, etc.).
- **`boards/`, `firmware/`, `guest/`, `packaging/`:** Zynq device trees (`boards/`), bare-metal ARM template (`firmware/template/`), Linux userspace/GEM harnesses (`guest/`), and portable tarball builder/smoke scripts (`packaging/{build,smoke}.sh`).

---

## 3. Key Runtime & Integration Contracts

- **PL Timing & Stepping:** PL snapshots count completed 100 MHz periods with integer division `time_ps / 10000`. `advance(1)` adds 10,000 ps at any phase; low-level `step` advances to the next clock edge. Each supervisor peer tracks its next worker event ordinal independently of its local IPC ring cursor.
- **Custom RTL & Pin Bindings:** `PinBinding.port_bit` is the packed model offset, while `bindings.tsv` carries the declared source index plus `# range`, `# unbound`, and `# deadclock` metadata comments for Studio labels. A single `.xdc` beside HDL is auto-discovered; without one, conventional ZedBoard port names and a single clock-like input apply. Verilator style/width warnings emit as notes on stderr while syntax/multi-driver errors fail. See [`docs/benchmarks/phase75-realtime-100mhz-pl.md`](docs/benchmarks/phase75-realtime-100mhz-pl.md) for the 4-tier batched PL fast path.
- **Studio Ergonomics & Persistence:** `display_metrics.hpp` scales UI by `kComfortScale` (1.25×) and user text zoom (`Ctrl +/-/0`, 75–200%). `studio_settings.hpp` stores zoom, theme, lighting, and recent projects under `$XDG_STATE_HOME/vzlab/`. `project_launcher.{hpp,cpp}` spawns `scripts/lab.py`, streams `VZLAB_PROGRESS`, and keeps the previous window alive until the replacement session connects. See [`docs/STUDIO_REDESIGN.md`](docs/STUDIO_REDESIGN.md).
- **ARM Startup Confirmation:** `ArmPair::resume()` accepts the QMP `RESUME` event as confirmation of `cont`, avoiding 500 ms startup timeouts when guest PL accesses stall `cont`'s return before the PL worker resumes.

---

## 4. 5-Line Quickstart

```bash
# 1. Bootstrap offline dependencies (SystemC, Verilator, GHDL) into .deps/
python3 scripts/bootstrap.py --jobs 4

# 2. Configure build profile with CMake Presets (or studio-release / full-release)
cmake --preset vhdl-release

# 3. Build project targets with bounded parallelism
cmake --build --preset vhdl-release -j4

# 4. Verify test suite
ctest --preset vhdl-release --output-on-failure

# 5. Launch 3D Studio workbench (default; add --xpr / --rtl / --xdc / --pacing / --gpu / --vga-monitor)
python3 scripts/lab.py --build build/studio-release --profile pl
```

For full setup, all 8 launch profiles, and display diagnostics, see [`docs/BUILD.md`](docs/BUILD.md) and [`docs/MANUAL_QUICKSTART.md`](docs/MANUAL_QUICKSTART.md).
