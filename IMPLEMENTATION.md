# Virtual ZedBoard Lab — System Architecture & Implementation

Welcome to `Virtual_ZedBoard_Lab`. This document serves as the primary technical entry point for developers and system architects.

---

## PR 3a integration notes

PL snapshots count completed 100 MHz periods with integer division `time_ps / 10000`. The control operation `advance(1)` adds 10,000 ps at any phase. Low-level `step` advances to the next edge. Each supervisor peer tracks its next worker event ordinal independently of its local IPC v12 ring cursor.

For custom RTL, `PinBinding.port_bit` remains the packed model offset. The v1 TSV `port_bit` column carries the declared source index. Optional tab-separated `# range` comments supply the port name and `to` or `downto` for Studio labels.

## 1. System Status & Verification Baseline

- **Latest on `stable`:** the studio redesign (PR #58), native Vivado project import (PR #57) and the showcase series (PRs #52–#56), all described in section 10. Full suites at the redesign: **438** `full-release` / **273** `vhdl-ubsan`.
- **Phase 7.5 Baseline:** `stable` branch at commit `190265cc` (PRs #46–#50 merging Phase 7.5 `perf/phase75-realtime-100mhz-pl` and Studio UI Slices 1–4 on top of Phase 7 M4c `7a1ce32e` / PR #45, Phase 6 M4 `0d0ac3f6` / PR #30, and Phase 1A–5C `adb773ad` / PR #21).
- **Milestones up to `190265cc`:**
  - **Phase 7.5 (PR #46 `ac9b1f39`):** 100+ MHz Real-Time PL Fast-Path Engine (`vzlab_model_batch_entry_v1`, 4-tier `user-rtl-v2`, `ClockReset::park()`, bulk `VgaCapture`, `kOpSimPacingSet`, RTX 5070 GLX PRIME offload `--gpu`, `--init-zero`, `--pacing`, Vivado `library tzlib;` sanitization, historical Phase 7 provenance pin `7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a`). See [`docs/benchmarks/phase75-realtime-100mhz-pl.md`](docs/benchmarks/phase75-realtime-100mhz-pl.md).
  - **Studio UI Slices 1–4 (PRs #47–#50 `f66bfc54`..`190265cc`):** Native HiDPI & WCAG 1.4.11 contrast (`PR #47`), board-first `Bench | Scope | Video` workspaces & Keymap v2 (`PR #48`), tactile Hardware Deck, onboarding & smart analyzer lanes (`PR #49`), and live 3D XDC AR pin labels & bus brackets, client-side slow-motion clock (`0.5/2/10/100 Hz`), tri-surface `HighlightBus`, and cause-and-effect scope markers (`PR #50`).
- **Test Coverage:**
  - **Qualified `stable` Baseline (Phase 6 M4, PR #30 `0d0ac3f6` → Phase 7 M4c, PR #45 `7a1ce32e`):** Phase 6 sealed at `0d0ac3f6` (**360** `full-release` / **202** `vhdl-ubsan`, verified via `git cat-file blob`), followed by Phase 7 M0a–M4c merges (PRs #37–#45, **407** `full-release` / **243** `vhdl-ubsan`).
  - **Phase 7.5 Verification (`perf/phase75-realtime-100mhz-pl`, clean `PATH=/usr/bin:/bin:/usr/local/bin` without `ccache`, C++20/C11 `-Wall -Wextra -Wpedantic -Werror`, 0 warnings):** **`build/full-release`** **113 / 113** passing, **`build/vhdl-ubsan`** **107 / 107** passing (0 UBSan runtime errors, plus user-RTL `.so` under `-fsanitize=undefined` 0 errors), post-doc `ctest -R '^phase(4|6|7)\.'` **6 / 6** passing on both profiles, **0** CodeRabbit findings across all 26 implementation files, and **`1,648.22 Mcyc/s`** (`1,819×` vs. `0.906 Mcyc/s` legacy `7a1ce32e`) / **`99.99 MHz`** `1× RT` live IPC throughput on `teiler_zaehler_top`.
  - **Phase 7 Milestone M4c (`feat/phase7-m4c-provenance-seal`, clean `PATH=/usr/bin:/bin:/usr/local/bin` without `ccache`, C++20/C11 `-Wall -Wextra -Wpedantic -Werror`, 0 warnings):**
    - **Pre-Seal Verbatim `-j4` CTest (`-E '^phase7\.retained-evidence$'`):** **406 / 406** passing in `build/full-release` (`256.89 s`, including **23** `bench3d.*`, **23** `vga.*`, **4** `pmod_ssd.*`, **7** `user_rtl.*`, **5** `user_fw.*`, plus `phase7.source-integrity`) and **242 / 242** passing in `build/vhdl-ubsan` (`126.11 s`, 0 UBSan runtime errors).
    - **Post-Seal Verification (`seal-retained`, registered totals **407** `full-release` / **243** `vhdl-ubsan`):** `ctest -R '^phase(4|6|7)\.'` **6 / 6** passing in both `build/full-release` (`0.26 s`) and `build/vhdl-ubsan` (`0.25 s`, 0 UBSan errors); `phase4.source-integrity` (**50** files, **0** overlap) + `phase4.retained-evidence` (**6** artifacts), `phase6.source-integrity` (**26** files verified at `0d0ac3f61568`) + `phase6.retained-evidence` (**5** artifacts), and `phase7.source-integrity` (**96** Phase 7 M0a–M4c files, **0** Phase 4 overlap) + `phase7.retained-evidence` (**5** retained artifacts in [`docs/validation/phase7/`](docs/validation/phase7/qualification-summary.md)) all PASS.
    - **Live GPU Native `--screenshot` Probe:** Four `1440×900` RGBA8 PNG captures (`phase7_seal_demo_dark.png`, `phase7_seal_demo_light.png`, `phase7_seal_live_vga160.png` with measured active VGA bounding box `480×360` at `3.00×` integer scale, `phase7_seal_live_novga_light.png`; `AMD Radeon 860M Graphics`, 4× MSAA, FreeType-light, `0600` mode, clean `pgrep -a vzlab`) verified in [`docs/validation/phase7/logs/gpu-screenshot-probe.log`](docs/validation/phase7/logs/gpu-screenshot-probe.log).
- **Documentation Hub:** Consult [`docs/INDEX.md`](docs/INDEX.md) for complete documentation indexing, [`docs/PROGRESS.md`](docs/PROGRESS.md) for the milestone progress ledger, [`docs/benchmarks/phase75-realtime-100mhz-pl.md`](docs/benchmarks/phase75-realtime-100mhz-pl.md) for the Phase 7.5 100+ MHz PL Engine benchmark showcase, [`docs/PHASE4C.md`](docs/PHASE4C.md) for the Phase 4C specification, [`docs/PHASE5.md`](docs/PHASE5.md) for the Phase 5 specification, [`docs/adr/0001-phase6-3d-zedboard-bench.md`](docs/adr/0001-phase6-3d-zedboard-bench.md) for the Phase 6 3D Workbench ADR, [`docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`](docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md) for the Phase 7–8 ADR, and [`docs/agents/`](docs/agents/domain.md) for issue tracker, triage label, and domain-doc conventions.
- **Architectural Rules:** The authoritative Master Architecture v2.1 invariants and memory map are defined in [`docs/ARCHITECTURE_V2_1.md`](docs/ARCHITECTURE_V2_1.md).
- **Contributing & Hygiene:** Contributor policies, git hygiene, and review procedures are maintained in [`CONTRIBUTING.md`](CONTRIBUTING.md).

---

## 2. Repository Architecture & Module Map

The codebase is organized into modular layers connecting the software Processing System (PS) to the hardware Programmable Logic (PL):

- **`src/` (Core Emulation Engine):**
  - `sim/`: SystemC top-level session runner, `ClockReset::park()` O(1) `sc_start` batch horizon advancement (`step_fast_batch`), netlist graph, simulation loop, and 32-pin four-state JA–JD Pmod routing matrix (`pmod_mux.hpp`).
  - `model/`: Dynamic C++ model loader, private ABI bridges (`private_abi.h` with `vzlab_model_ext_entry_v1` and additive `vzlab_model_batch_entry_v1` / `vzlab_vga_bulk_state`), and symbol lookup.
  - `trace/`: Cycle-accurate, bounded circular trace buffer, canonical CSV event logger, 64-net raw-event trigger engine (`analyzer.hpp`, `analyzer.cpp`), and clean-room C++20 0/1/X/Z protocol decoders (`decoder.hpp`, `decoder.cpp`).
  - `bench/`: Multi-resolution waveform pyramid engine (`waveform.hpp`), composable workspace manifest serializer/parser (`workspace.hpp`), SystemC-free OLED/ACL desktop widget models (`pmod_widgets.hpp`), and the procedural 3D ZedBoard subsystem under `src/bench/3d/` (`math.hpp`, `theme.hpp`, `board_model.hpp`, `meshgen.hpp`, `silkscreen.hpp`, `workbench_layout.hpp`, `scene.hpp`, `probe_mask_sync.hpp`, `pmod_cards.hpp`, `workspace3d.hpp`, `png_writer.hpp`, `control_client.hpp`, `vga_test_pattern.hpp`, `vga_texture.{hpp,cpp}`, `gl3_procs.hpp`, `gl_renderer.{hpp,cpp}`).
  - `ipc/`: Process-shared transport (`transport.hpp`, `transport.cpp`), layout v11 protocol (`protocol.hpp`) with 1 MiB lock-free seqlock `AnalyzerRegion`, 64-net trigger/fault masks, and pin/protocol fault injection; additive companion IPC visual telemetry (`board_visual.hpp`, `kBoardVisualVersion = 13`: `BoardVisualState` with `PmodAclVisualState`, `PmodSsdVisualState`, `kOpPmodAclSet`, `kOpPmodSsdSet`, and `kOpSimPacingSet` / `SimPacingCommand`); plus additive VGA framebuffer companion SHM (`vga_visual.hpp`: `kVgaVisualMagic` `"VZLABVGA"`, `VgaFrameInfo` 88 B, RGB444 packed pixel slots).
  - `arm/`: AMD QEMU Remote-Port TLM initiator socket, AXI-Lite translation transactor, and optional `model_abi.h` `vzlab_arm_ext_api` (`read_vga`) for ARM+PL custom RTL VGA co-simulation.
  - `dma/`: Coherent scatter-gather DMA engine bounded to DDR aperture.
  - `gem/`: Cadence GEM0/GEM1 SystemC TLM-2.0 controllers (`cadence_gem.*`, `gem_regs.hpp`), scatter-gather BD ring DMA (`gem_dma.hpp`), Marvell 88E1512 MDIO PHY (`phy_88e1512.hpp`), TLM interconnect/echo (`gem_bus.hpp`), and `/dev/net/tun` TAP / `socketpair` bridge (`tap_bridge.*`).
  - `spi/` & `i2c/`: High-level controller engines with four-state pin resolution and `capture_id_` binding.
  - `control/`: Interactive session supervisor, IPC client/server, and host PTY UART bridge.
  - `worker/`: Process-isolated simulation worker managing child execution, cold restarts, `pause_on_trigger`, `VZLAB_PL_PACING` governor (`MaxSpeed`/`RealTime1x`/`TargetHz`), shared live `PmodMux` visual telemetry bridge (`pmod_visual_bridge.hpp`), dynamic Pmod OLED/ACL/SSD plugin card runtime (`pmod_card_runtime.hpp`), and 12-bit VGA signal capture including `vzlab_vga_bulk_state` (`vga_capture.hpp`).
- **`apps/` (User Applications):**
  - `plsim`: Fast headless CLI simulation runner.
  - `bench`: Sealed Phase 4/5 interactive SDL3 / Dear ImGui graphical engineering supervisor (`vzlab-bench`) with real-time **Logic Analyzer** panel, multi-channel `ImDrawList` waveforms, protocol packet inspector table, **Pin / Protocol Fault Injection** controls, **Workspace Presets** management, and **Pmod Peripherals (OLED & ACL)** collapsible panel.
  - `bench3d`: Modularized native 3-zone Studio Hardware Workbench executable (`vzlab-bench-3d`, `apps/bench3d/{main.cpp,app.hpp,app_core.cpp,app_demo.cpp,app_session.cpp,artifacts.*,cli.*,fonts.*,net_meta.*,ui_analyzer.cpp,ui_inspector.cpp,ui_vga.cpp,ui_viewport.cpp,ui_widgets.hpp}`) driven by `src/bench/3d/`, companion IPC visual telemetry, and companion VGA SHM (`--demo`, `--software`, `--size`, `--preset`, `--probe-net`, `--pmod-oled`, `--pmod-acl`, `--pmod-ssd`, `--acl-tilt`, `--vga-monitor`, `--pacing realtime|max`, `--screenshot`, `--builtin-font`, `--smoke-out`, `--window-out`, `--theme`, `--rig`, `--hover-part`, `--deterministic`) plus top-bar `1× RT` / `Turbo` toggle.
  - `ctl`: Command-line session control utility with `--gem` / `--gem-mode` / `--gem-echo` launch options, `analyzer status|arm|freerun|disarm|clear|dump|decode`, `fault status|inject|clear`, and `workspace save|load` commands.
- **`designs/` (Synthesizable & Behavioral Hardware RTL):**
  - `semantic_top.sv`: Verilated SystemVerilog digital core logic.
  - `vhdl/`: GHDL-synthesized cores, counter debounce modules, and explicit initialization testbenches.
  - `arm/`, `dma/`, `spi/`, `i2c/`: Synthesizable VHDL peripheral wrappers (`lab_axil`, `lab_dma`, `lab_spi`, `lab_i2c`).
- **`plugins/` (Peripheral Device Models):** Strict C11 dynamic plugins conforming to [`include/vzlab/plugin_v1.h`](include/vzlab/plugin_v1.h) (`open_drain`, `rom`, `spi` EEPROM, `i2c` register slave, `pmod_oled` SSD1306 128×32 SPI display, `pmod_acl` ADXL345 dual SPI/I2C accelerometer, `pmod_ssd` dual 7-segment display with POV multiplexing).
- **`scripts/` & `tools/` (Automation, Builders & Provenance):** `lab.py` (unified lab launch CLI defaulting to `vzlab-bench-3d`, with `--legacy-2d`, `--init-zero`, `--pacing`, `--gpu`, `--rtl`, `--xpr`, `--top`, `--xdc`, `--vhdl-std`, `--firmware`, `--linux-app`, `--rebuild`, and `gem`), `bootstrap*.py` (including `bootstrap_gem.py`), `gem_image.py`, `gem_provenance.py`, `vivado_xpr.py` (bounded archive extraction and active synthesis file selection), `user_rtl.py` (ordered project sources, GHDL libraries and merged XDC content in the cache key, `user-rtl-v2` 4-tier analyzer (the generated part of a shim is one `struct Design`; the rest is ordinary C++ in `src/model/user_shim_{common,pl,arm}.hpp`) & Vivado `library tzlib;` snapshot sanitizer), `zedboard_xdc.py`, `user_firmware.py`, `phase_provenance.py` (one tool for the phase 4, 6 and 7 seals), and `validate*.py`.
- **`cmake/` & `docs/validation/` (Modular Build Rules & Sealed Qualification Evidence):** `cmake/Gem.cmake`, `cmake/Pmod.cmake`, `cmake/Phase7Ssd.cmake`, `cmake/Phase7Vga.cmake`, `cmake/UserRtl.cmake`, `cmake/UserFirmware.cmake`, `cmake/ParallelTestLimits.cmake`, `cmake/Bench3d.cmake` (`vzlab_bench_3d_gl`, `vzlab-bench-3d`, `vzlab-bench3d-tests`, **23** `bench3d.*` CTests in `full-release`), `cmake/PhaseProvenance.cmake` (`phase7.source-integrity`, `phase7.retained-evidence`, `test_phase7_provenance`), and retained SHA-256 manifests, verbatim CTest logs, and GPU/display diagnostics in `docs/validation/phase4/`, `docs/validation/phase6/`, and `docs/validation/phase7/`.
- **`docs/adr/` & `docs/agents/` (Architecture Decisions & Agent Conventions):** [`docs/adr/0001-phase6-3d-zedboard-bench.md`](docs/adr/0001-phase6-3d-zedboard-bench.md), [`docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`](docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md), and [`docs/agents/`](docs/agents/issue-tracker.md) (`issue-tracker.md`, `triage-labels.md`, `domain.md`).
- **`boards/`, `firmware/`, & `guest/` (Hardware Descriptions, Firmware & Guest Harnesses):** ZedBoard device tree sources (`hardware.dts`, `guest.dts`, `phase5a/{hardware,guest}.dts`), bare-metal ARM template (`firmware/template/{example_blink.c,link.ld,start.S,vzlab_bare.h}`), and Linux userspace/kernel harnesses (`guest/gem/{kernel.config,init.c}`, `guest/linux/{user_boot.c,user_init.c}`).

---

## 3. Completed Milestone Ledger (Phases 1A – 7.5)

| Phase | Description & Architectural Scope | Merged PR / Commit | Full Test Suite |
| :--- | :--- | :--- | :--- |
| **1A** | Headless C++20 / SystemC Top with Verilator Fast Path | PR #1 (`7629b167`) | 48 / 48 |
| **1B** | GHDL VHDL Ingestion & C11 Public Device Plugins | PR #2 (`4c6b7b01`), PR #3 (`954f0a06`) | 89 / 89 |
| **1C** | Native Desktop Engineering Bench & Supervisor | Baseline Integration | 108 / 108 |
| **2A** | ARM Cortex-A9 Direct Boot & Remote-Port Fabric | PR #4 (`75b48b81`) | 130 / 130 |
| **2B** | Linux UIO Guest Bringup & Remote-Port Interrupts | PR #5 (`3b2b8d38`) | 144 / 144 |
| **2C** | Coherent Scatter-Gather DMA Controller | PR #7 (`1d8cd735`) | 180 / 180 |
| **2D** | Dual-Core ARM Cortex-A9 SMP Emulation | PR #8 (`7e128332`) | 191 / 191 |
| **3A** | Host PTY Linux UART Endpoint | PR #9 (`2e961a81`) | 209 / 209 |
| **3B** | SPI Master Controller & External EEPROM Plugin | PR #10 (`fca5cef9`) | 233 / 233 |
| **3C** | I2C Controller & Register Device Plugin | PR #11 (`588f1994`) | 236 / 236 |
| **3D** | Unified Lab Launch CLI (`lab.py`) & Profile Hardening | PR #12 (`89da9205`) | 283 / 283 |
| **4A** | Bounded SHM Raw-Event Capture Ring & Trigger Engine | PR #14 (`4b2c41c9`) | 290 / 290 |
| **4B** | Clean-Room C++20 Protocol Decoders & Multi-Resolution Waveforms | PR #15 (`e5d193eb`) | 295 / 295 |
| **4C** | Composable Workspaces, Manifests & Fault Injection | PR #16 (`19f4c63ee7f59ad7201b15b927d753444d698af4`) | **300 / 300** |
| **5A** | Zynq GEM0/GEM1 TLM-2.0 Controllers & Host TAP/Socketpair Bridge | PR #19 (`20c6d4db`) | **322 / 322** (`full-release`); **167 / 167** (`vhdl-ubsan`) |
| **5B** | Pmod Multiplexer (JA–JD), OLED & ACL C11 Plugins & Bench Widgets | PR #20 (`33105740`, head `fbe57fb1`) | **337 / 337** (`full-release`); **182 / 182** (`vhdl-ubsan`) |
| **5C** | Phase 4 & Phase 5 Retained Qualification Artifacts & Provenance Sealing | PR #21 (`adb773ad`, head `1f87e266`) | **339 / 339** (`full-release`); **184 / 184** (`vhdl-release`, `vhdl-ubsan`) |
| **6 M1 + Studio / Wave 5** | Skills & `ADR-0001`, Studio Hardware Workbench, KeyShot-Grade GL 3.3 PBR Pipeline, Authentic Rev D 3D Board & Wave 5 UI Readability/Ergonomics Overhaul + Wave 5B Hardening (`vzlab-bench-3d`) | PR #27 (`956625a6`) | **347 / 347** (`full-release`); **190 / 190** (`vhdl-ubsan`) |
| **6 M2** | Additive Companion IPC v12 `BoardVisualState` Live Visual Telemetry (PL PWM/OLED + ARM `88E1512`/`GEM0` PHY), `vzlab-bench-3d` Live Streaming & 5 Studio UI Polish Refinements (Issue `#24`) | PR #28 (`b7c3b082`) | **349 / 349** (`full-release`); **192 / 192** (`vhdl-ubsan`) |
| **6 M3** | Live `PmodMux` & IPC v12 `pmod_pins[32]`, 3D Per-Pin Logic Overlays, Interactive Pin Probing, Fault Context Menu & Bidirectional Cross-Highlighting (Issue `#25`) | PR #29 (`070aafdc`) | **353 / 353** (`full-release`); **195 / 195** (`vhdl-ubsan`) |
| **6 M4** | 3D Snap-On Pmod OLED & Draggable Tilted Pmod ACL Cards, `PmodCardRuntime`, Backward-Compatible Workspace3D JSON, Native RGBA8 PNG Export, CodeRabbit Rounds 1–4 Hardening & Phase 6 Provenance Sealing (Issue `#26`) | PR #30 (`0d0ac3f6`) | **359 / 359** pre-seal (`360` reg., `full-release`); **201 / 201** pre-seal (`202` reg., `vhdl-ubsan`) |
| **7 M0a** | `AGENTS.md` routing, `ADR-0002`, historical Phase 6 provenance (`0d0ac3f6`), parallel-safe `ctest -j4` temp dirs & `PROCESSORS 2` throttling (`cmake/ParallelTestLimits.cmake`) | PR #37 (`daccb042`) | Parallel-safe `-j4` |
| **7 M0b** | Modularized `apps/bench3d/` (`app_*`, `ui_*`, `cli`, `fonts`, `artifacts`, `net_meta`) + `scripts/lab.py` 3D default (`--legacy-2d` retained, Issue `#32`) | PR #38 (`3f5ce72e`) | `bench3d.cli` + full regression |
| **7 M1** | Custom User Verilog/SV/VHDL RTL + ZedBoard `.xdc` Drop-In (`tools/user_rtl.py`, `tools/zedboard_xdc.py`, optional `vzlab_model_ext_entry_v1`, Issue `#33`) | PR #39 (`f3601c6c`) | **6** `user_rtl.*` CTests + full regression |
| **7 M2** | Bare-Metal `--firmware`, `--linux-app` Overlay & Custom AXI4-Lite PL Co-Sim (`tools/user_firmware.py`, `firmware/template/`, `guest/linux/`, Issue `#34`) | PR #40 (`b9737c02`) | **5** `user_fw.*` (`full-release`); **1** (`vhdl-ubsan`) |
| **7 M3** | C11 `vzlab_pmod_ssd.so` Dual 7-Segment Display Plugin, POV Mux Runtime & Glowing 3D Card (`--pmod-ssd`, Issue `#35`) | PR #41 (`ebd54fdc`) | **4** `pmod_ssd.*` + `user_rtl.pmod-ssd-e2e` |
| **7 M4a** | Additive 12-bit VGA Capture Backend (`src/worker/vga_capture.hpp`), Companion SHM (`src/ipc/vga_visual.hpp`), PL & ARM VGA ABI (`vzlab_arm_ext_api`) | PR #42 (`da49e21b`) | **23** `vga.*` (`full-release`); **22** (`vhdl-ubsan`) |
| **CodeRabbit** | Validated `.coderabbit.yaml` configuration | PR #43 (`1d51a967`) | Config validation |
| **7 M4b** | Collapsible Virtual VGA Monitor UI (`apps/bench3d/ui_vga.cpp`), GL Texture (`vga_texture.{hpp,cpp}`), `--vga-monitor`, & PR #44 v3 `3.00×` layout/scaling fixes | PR #44 (`0a9a5678`) | **23** `bench3d.*` (`full-release`); **19** (`vhdl-ubsan`) |
| **7 M4c** | Phase 7 Provenance Tooling (`tools/phase7_provenance.py`, `cmake/Phase7Provenance.cmake`), Dual-Profile Pre-Seal Qualification & `docs/validation/phase7/` Seal | PR #45 (`7a1ce32e`) | **406 / 406** pre-seal (`407` reg., `full-release`); **242 / 242** pre-seal (`243` reg., `vhdl-ubsan`) |
| **7.5** | 100+ MHz Real-Time Batched PL Fast-Path (`vzlab_model_batch_entry_v1`, `user-rtl-v2` 4-tier analyzer, `ClockReset::park()`, bulk `VgaCapture`, `kOpSimPacingSet` `1× RT`/`Turbo`, RTX 5070 PRIME offload, Vivado `library tzlib;` sanitizer) | PR #46 (`ac9b1f39`) | **113 / 113** targeted (`full-release`); **107 / 107** targeted (`vhdl-ubsan`); **`1,648.22 Mcyc/s`** (`1,819×`) / **`99.99 MHz`** `1× RT` |
| **UI Slices 1–4** | HiDPI & WCAG 1.4.11 Contrast (Slice 1), Board-First `Bench\|Scope\|Video` & Keymap v2 (Slice 2), Tactile Hardware Deck & Smart Analyzer Lanes (Slice 3), Live 3D XDC AR Pins, Slow-Mo Clock, `HighlightBus` & Cause-Effect Scope (Slice 4) | PRs #47–#50 (`f66bfc54`..`190265cc`) | `bench3d.*` + `user_rtl.*` suites on `stable @ 190265cc` |

> **Phase 5C Merged (`stable`, PR #21 `adb773ad`):** Native Fedora 44 provenance sealing and full-stack qualification merged to `stable` — **339 / 339** `build/full-release`, **184 / 184** `build/vhdl-release`, **184 / 184** `build/vhdl-ubsan`, and `test_phase4_provenance` (**50** sealed source deliverables + **6** retained qualification artifacts).
> **Phase 6 M1 + Studio Overhaul & Wave 5 Merged (`stable`, PR #27 `956625a6`):** Issue `#23` (under `#22`), Studio/Rev D overhaul, and Wave 5 UI readability/ergonomics + Wave 5B CodeRabbit hardening (**17 / 20** findings resolved: **7 / 7** major, **10 / 13** minor + 3 manual fixes) merged to `stable` — **347 / 347** `build/full-release` and **190 / 190** `build/vhdl-ubsan`.
> **Phase 6 M2 Merged (`stable`, PR #28 `b7c3b082`, Issue `#24` closed):** Additive companion IPC v12 `BoardVisualState` live visual telemetry, PL/ARM live publishers, `vzlab-bench-3d` live streaming, and 5 Studio UI polish refinements merged to `stable` — **349 / 349** `build/full-release`, **192 / 192** `build/vhdl-ubsan`, `phase4.source-integrity` PASS, all **11** CodeRabbit audit findings + `phy_speed_code` fixed, and `1440×900` GPU captures verified (`AMD Radeon 860M`, 4× MSAA).
> **Phase 6 M3 Merged (`stable`, PR #29 `070aafdc`, Issue `#25` closed):** Live `PmodMux` (`27..58`) & IPC v12 `pmod_pins[32]`, 3D per-pin logic overlays, interactive click-to-probe & right-click fault menu, bidirectional waveform ↔ 3D cross-highlighting, and round 2–8 review hardening (`probe_mask_sync.hpp`, `Supervisor::collect()` status-before-ack ordering, oldest-`ready`-slot-evicting triple-buffer status transport) merged to `stable` — **353 / 353** `build/full-release`, **195 / 195** `build/vhdl-ubsan`, `phase4.source-integrity` PASS (`0/50` sealed files modified).
> **Phase 6 M4 Merged (`stable`, PR #30 `0d0ac3f6`, Issue `#26` closed):** Additive `kOpPmodAclSet` + `PmodAclVisualState`, worker `PmodCardRuntime` (`vzlab_pmod_oled.so` + `vzlab_pmod_acl.so`), snap-on 3D Pmod OLED (`oled[1]`) & draggable tilted Pmod ACL cards, backward-compatible `workspace3d.hpp`, native in-process RGBA8 `png_writer.hpp` (GUI + `--screenshot`), strict CLI flags, CodeRabbit PR #30 Rounds 1–4 hardening, and Phase 6 provenance sealing (`tools/phase6_provenance.py`, `cmake/Phase6Provenance.cmake`, `docs/validation/phase6/`) merged to `stable` — **359 / 359** pre-seal (`357.59 s`, **360** registered) `build/full-release`, **201 / 201** pre-seal (`28.32 s`, **202** registered, 0 UBSan errors) `build/vhdl-ubsan`, post-seal `phase4.*` + `phase6.*` + `bench3d.*` PASS (**22 / 22** `full-release`, **19 / 19** `vhdl-ubsan`), and live `1440×900` GPU `--screenshot` probe verified.
> **Phase 7 M0a–M4b Merged (`stable`, PRs #37–#44 `daccb042`..`0a9a5678`) & M4c Sealed (`feat/phase7-m4c-provenance-seal`):** Parallel-safe `-j4` CTest + `ADR-0002` + historical Phase 6 provenance (`PR #37`), `bench3d` modularization + `lab.py` 3D default (`PR #38`), custom user RTL/XDC drop-in (`PR #39`), bare-metal `--firmware` + `--linux-app` overlay (`PR #40`), C11 `vzlab_pmod_ssd.so` + 3D dual 7-segment card (`PR #41`), additive VGA capture SHM + PL/ARM VGA ABI (`PR #42`), `.coderabbit.yaml` (`PR #43`), Virtual VGA Monitor UI with PR #44 v3 `3.00×` scaling (`PR #44`), and Phase 7 M4c provenance sealing (**96** sealed files, **5** retained artifacts in `docs/validation/phase7/`) — **406 / 406** pre-seal (`256.89 s`, **407** reg.) `build/full-release`, **242 / 242** pre-seal (`126.11 s`, **243** reg., 0 UBSan errors) `build/vhdl-ubsan`, post-seal `^phase(4|6|7)\.` PASS (**6 / 6** on both profiles), and live `1440×900` native GPU probe verified.

---

## 4. Phase 5A Architecture & File Inventory

Phase 5A adds dual Cadence Gigabit Ethernet MAC controllers (`GEM0` at `0xE000B000`, GIC SPI #22 / IRQ 54, PHY `0`; `GEM1` at `0xE000C000`, GIC SPI #45 / IRQ 77, PHY `7`) integrated with QEMU Remote-Port and non-blocking host networking:

- **Controller, PHY & DMA:** `CadenceGem` models the UG585 register set, IEEE 802.3 Clause 22 Marvell 88E1512 MDIO PHY (`0x0141`/`0x0DD1`), and 8-byte scatter-gather RX/TX Buffer Descriptor rings bounded to the `128 MiB` DDR range (`0x00000000 - 0x07FFFFFF`).
- **Host Networking & Interconnect:** `TapBridge` binds `/dev/net/tun` (`tap-vz0`, overridable via `VZLAB_TAP_DEV`) with `O_NONBLOCK` + `epoll` and falls back to an unprivileged `AF_UNIX` `socketpair`, paired with `LoopbackSwitch` (MAC learning) and `EchoResponder` (single-thread ARP + ICMPv4 Echo). `DdrBus` multiplexes managed DMA, GEM0, and GEM1 TLM initiators into QEMU DDR (`remoteport_tlm_memory_slave`), while `GemMmioWindow` translates Remote-Port MMIO accesses (RP devices 12/13/14).
- **Single-Thread Event Loop:** `Platform::gem_service_loop` and `worker_main` single-thread `poll()` service TAP/echo FDs alongside Remote-Port without violating SystemC thread ownership.

| Component | Repository Files | Role |
| :--- | :--- | :--- |
| **GEM Core & PHY** | `src/gem/cadence_gem.{hpp,cpp}`, `src/gem/gem_regs.hpp`, `src/gem/phy_88e1512.hpp` | UG585 register file, MDIO state machine, Marvell 88E1512 PHY, IRQ/TX/RX engine |
| **DMA & TLM Bus** | `src/gem/gem_dma.hpp`, `src/gem/gem_bus.hpp` | Scatter-gather RX/TX BD ring DMA, `DdrBus`, `GemMmioWindow`, `EchoResponder` |
| **TAP / L2 Switch** | `src/gem/tap_bridge.{hpp,cpp}` | `/dev/net/tun` (`tap-vz0`) + `epoll`, `AF_UNIX` `socketpair` fallback, `LoopbackSwitch` |
| **ARM & Control** | `src/arm/{platform.{hpp,cpp},worker.cpp}`, `src/control/{arm_pair.{hpp,cpp},supervisor.cpp}`, `apps/ctl/{main.cpp,launch_info.hpp}`, `scripts/lab.py` | Remote-Port RP 12/13/14 wiring, `poll()` integration, `--gem` / `--gem-mode` / `--gem-echo` |
| **Guest & DT** | `boards/zedboard/phase5a/{hardware,guest}.dts`, `guest/gem/{kernel.config,init.c}` | QEMU hardware DT, Linux `cdns,zynq-gem` guest DT, `CONFIG_MACB` + `MARVELL_PHY` kernel & init harness |
| **Build & Tests** | `cmake/Gem.cmake`, `CMakeLists.txt`, `scripts/bootstrap_gem.py`, `tools/gem_{image,provenance}.py`, `tests/gem/{CMakeLists.txt,integration.py,test_gem_*.cpp}` | Standalone/full CMake targets, deterministic kernel/initramfs/provenance tools, 19 unit/TLM tests + Linux `macb` suite |

- **Qualification & PR #19 CodeRabbit Hardening Fixes:**
  - `src/arm/worker.cpp` & `src/gem/cadence_gem.hpp`: `has_pending_work()` liveness guard preventing `poll(..., -1)` stalls on admitted RX frames or pending GEM DMA while `rp.waiting == true`.
  - `src/gem/cadence_gem.{hpp,cpp}`: monotonic `reset_gen_` / `tx_gen_` / `rx_gen_` / `tx_start_gen_` abort checks after every blocking DMA call across reset pulses, `TXEN` clear, and `RXEN` clear/re-enable without clobbering post-reset state or a re-armed `TXSTART`, plus UG585 `THALT` post-frame halt semantics and `reset_released()` gating on `has_pending_work()`.
  - `src/gem/gem_regs.hpp` & `src/gem/cadence_gem.cpp`: `DMACFG.DRBS` + `NWCFG.RBOF` multi-descriptor RX DMA splitting with atomic `BUFFNA` drop on insufficient free BDs.
  - `cmake/Gem.cmake` & `tests/gem/test_gem_dma.cpp`: +2 registered GEM DMA regression CTests (`gem.dma-rx-multi-bd-split`, `gem.dma-tx-inflight-abort`), complementing earlier Phase 5A qualification fixes (`guest/gem/init.c` `poll()` sleep/carrier wait and `ISR` `~imr_` masking + `TXEN` pointer reset).
- **Verification Boundary:**
  - **Native Fedora 44 Qualification** (`x86_64`, GCC `16.2.1`, `arm-none-eabi-gcc` `15.2.0`, Wayland + XWayland, `/dev/net/tun` present; all 7 `scripts/bootstrap*.py` installers completed and verified with `--verify-only`):
    - **`build/full-release`** (all `VZLAB_*=ON`, `-std=c++20 -Wall -Wextra -Wpedantic -Werror`): **322 / 322** CTests passing (100% on first `-j4` run, 0 C/C++ warnings on GCC 16.2.1), including **22 / 22** `gem.*` tests (`gem.dma-rx-multi-bd-split`, `gem.dma-tx-inflight-abort`, `gem.build-provenance`, `gem.linux-probe-macb`, `gem.linux-ping-loopback` passing with `eth0`/`eth1` up and `rtt_us=69`).
    - **`build/vhdl-ubsan`** (`vhdl-ubsan` preset): **167 / 167** CTests passing (0 C/C++ warnings, 0 UBSan runtime errors), including **19 / 19** `gem.*` tests and **18 / 18** `vhdl.*` tests.
  - **Cloud VM Verification (Historical, CMake `4.4.5`, GCC `12.2.0`, SystemC `3.0.2`):** **17 / 17** GEM SystemC/TLM CTests passing in `build/gem-release` and `build/gem-ubsan` (`-std=c++20 -Wall -Wextra -Wpedantic -Werror`), Valgrind leak/FD clean, `cppcheck` clean, plus Python/C11/C++20 syntax checks.

---

## 5. Phase 5B Architecture & File Inventory

Phase 5B introduces canonical 64-net Pmod header multiplexing (`JA`–`JD`, Nets `27..58`), two strict-C11 Digilent Pmod peripheral plugins (OLED & ACL), and SystemC-free desktop bench widgets:

- **64-Net IPC v11 & Pmod Multiplexer:** Widened `ipc::version` to `11`, `analyzer_max_nets` to `64`, and `TriggerConfig::channel_mask` / `AnalyzerStatus` fault masks to 64 bits; `PmodMux` (`src/sim/pmod_mux.hpp`) implements the 32-pin four-state (`0/1/X/Z`) JA–JD routing matrix with fault injection, analyzer capture binding, and `make_plugin_graph`.
- **Strict C11 Hardware Plugins:** `plugins/pmod_oled/oled.c` (SSD1306 128×32 4-wire SPI, 512 B GDDRAM Page/Horiz/Vert modes, `VDD#`/`VBAT#` power-sequence fault detection) and `plugins/pmod_acl/acl.c` (ADXL345 dual SPI Mode 3 + open-drain I2C `0x53`/`0x1D`, registers `0x00..0x39`, 32-level FIFO, timer-driven kinematic engine, `INT1`/`INT2` & clear-on-read `INT_SOURCE`), both built with `-std=c11 -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden` and exporting solely `vzlab_plugin_entry_v1`.
- **SystemC-Free Desktop Widgets:** `src/bench/pmod_widgets.hpp` (`OledCanvasModel` phosphor persistence + `AclTiltModel` 3D tilt sphere/kinematics) integrated into `apps/bench/main.cpp` as the collapsible **`Pmod Peripherals (OLED & ACL)`** panel while preserving `bench.process-link-boundary`.

| Component | Repository Files | Role |
| :--- | :--- | :--- |
| **64-Net & IPC v11** | `src/ipc/protocol.hpp`, `src/trace/analyzer.{hpp,cpp}`, `src/bench/workspace.hpp`, `src/arm/platform.{hpp,cpp}`, `apps/ctl/main.cpp` | IPC layout v11 (`analyzer_max_nets = 64`), 64-bit trigger/fault masks, Nets `27..58` (`ja1..jd10` + OLED/ACL aliases) |
| **Pmod Multiplexer** | `src/sim/pmod_mux.hpp` | 32-pin four-state (`0/1/X/Z`) JA–JD routing matrix, fault injection, analyzer binding, `make_plugin_graph` |
| **Pmod OLED Plugin** | `plugins/pmod_oled/oled.c`, `include/vzlab/pmod_oled_ext_v1.h` | Pure-C11 SSD1306 128×32 4-wire SPI display plugin, 512 B GDDRAM, `VDD#`/`VBAT#` sequencing checks |
| **Pmod ACL Plugin** | `plugins/pmod_acl/acl.c`, `include/vzlab/pmod_acl_ext_v1.h` | Pure-C11 ADXL345 dual SPI Mode 3 / I2C (`0x53`/`0x1D`) accelerometer plugin, 32-level FIFO, kinematics & `INT1`/`INT2` |
| **Bench Pmod UI** | `src/bench/pmod_widgets.hpp`, `apps/bench/main.cpp`, `cmake/Desktop.cmake` | SystemC-free `OledCanvasModel` & `AclTiltModel`, collapsible `Pmod Peripherals (OLED & ACL)` bench panel |
| **Build & Tests** | `cmake/Pmod.cmake`, `CMakeLists.txt`, `tests/pmod/test_pmod_{mux,oled,acl,widgets}.cpp`, `tests/analyzer_tests.cpp` | Plugin/test CMake wiring, 14 `pmod.*` CTests (`mux`, `oled`, `acl`) + `bench.pmod-widgets` |

- **Verification Boundary (Native Fedora 44 Qualification, `feat/phase5b-pmod-plugins`):**
  - **`build/full-release`** (all `VZLAB_*=ON`, `-std=c++20 -Wall -Wextra -Wpedantic -Werror`): **337 / 337** CTests passing (0 C/C++ warnings on GCC 16.2.1; includes **14 / 14** `pmod.*`, **7 / 7** `bench.*` including `bench.pmod-widgets` and `bench.process-link-boundary`, and **22 / 22** `gem.*`).
  - **`build/vhdl-ubsan`** (`vhdl-ubsan` preset): **182 / 182** CTests passing (0 C/C++ warnings, 0 UBSan runtime errors).

---

## 6. Phase 5C Provenance Sealing & Retained Evidence

Phase 5C seals the Phase 4A–4C, Phase 5A, and Phase 5B deliverables and binds automated SHA-256 verification into CTest:

- **Provenance Tooling & CTest Target:** [`tools/phase4_provenance.py`](tools/phase_provenance.py) (`seal-sources`, `seal-retained`, `verify-sources`, `verify-retained`) and [`cmake/Phase4Provenance.cmake`](cmake/PhaseProvenance.cmake) register `phase4.source-integrity`, `phase4.retained-evidence`, and custom target `test_phase4_provenance`, validating immutable anchors (`phase-1a-baseline` `9abeea37` and frozen `main`/`origin/main` `eaa59d1e`).
- **Retained Evidence (`docs/validation/phase4/`):** [`source-integrity.json`](docs/validation/phase4/source-integrity.json) seals **50** source files (17 Phase 4A–4C, 22 Phase 5A, 11 Phase 5B) at base commit `33105740e952f2ace2f086be9154e8cbdd368c2d`; [`retained-sha256.json`](docs/validation/phase4/retained-sha256.json) seals **6** retained artifacts ([`qualification-summary.md`](docs/validation/phase4/qualification-summary.md), `source-integrity.json`, verbatim CTest logs for `full-release`/`vhdl-release`/`vhdl-ubsan`, and Wayland OpenGL 4.6 `logs/display-diagnostics.log`).
- **Native Fedora 44 Qualification:** **339 / 339** `build/full-release` (82.36s, 0 warnings), **184 / 184** `build/vhdl-release` (5.94s, 0 warnings), **184 / 184** `build/vhdl-ubsan` (6.45s, 0 warnings, 0 UBSan errors), and `test_phase4_provenance` exit 0.

---

## 7. Phase 6 Studio Hardware Workbench, Authentic Rev D 3D & Wave 5 UI Overhaul Inventory

Phase 6 (`feat/phase6-3d-zedboard-gui`, commits `3c821356`, `b302b604`, `03de829c` + Studio Hardware Workbench, Authentic Rev D 3D & Wave 5 UI Readability/Ergonomics Overhaul + Wave 5B Hardening) configures repository agent skills/ADR conventions and delivers a KeyShot-grade OpenGL 3.3 Core Digilent ZedBoard Rev D (`PB200-248 REV D`) Studio Workbench (`vzlab-bench-3d`) while leaving the sealed Phase 4/5 2D `vzlab-bench` and `docs/validation/phase4/` untouched:

- **Skills & ADR-0001 (`3c821356`):** Configured `/setup-matt-pocock-skills` (`AGENTS.md` `## Agent skills`, `docs/agents/{issue-tracker,triage-labels,domain}.md`), authored [`docs/adr/0001-phase6-3d-zedboard-bench.md`](docs/adr/0001-phase6-3d-zedboard-bench.md), and opened GitHub tracking issue **`#22`** (Phase 6 parent) with sub-issues **`#23`** (M1), **`#24`** (M2), **`#25`** (M3), **`#26`** (M4).
- **Studio Theme, Typography & Wave 5 Ergonomic Workbench (`src/bench/3d/theme.hpp`, `apps/bench3d/ui_widgets.hpp`, `src/bench/3d/workbench_layout.hpp`, `apps/bench3d/main.cpp`):**
  - Static TrueType typography (`OpenSans-Regular`/`Semibold`, `AdwaitaMono-Regular`/`Bold`, `OversampleH=2`, `OversampleV=1`, `PixelSnapH=true`, strict integer `12–18 px` type scale with `µs` / `·` / `…` / `−` glyph support).
  - Optional FreeType light hinting: `vzlab_imgui_freetype` (`ImGuiFreeType::GetFontLoader()` with `ImGuiFreeTypeLoaderFlags_LightHinting`, `VZLAB_BENCH3D_HAS_FREETYPE=1`) wired in `cmake/Bench3d.cmake` without touching sealed `cmake/Desktop.cmake`, with automatic `stb_truetype` fallback and `"font_backend": "freetype-light"` reported in `window_summary.json` and `F3` telemetry.
  - Upgraded Obsidian Studio & Precision Lab WCAG-verified color tokens (`text_primary >= 7.0:1`, `text_muted >= 4.5:1` on `surface1/2/3`, pure `#FFFFFF` cards on `#F8F6F2` warm stone in Precision Lab, crisp off-LED rings & structural hairlines) and borderless `ImDrawList` Studio widget kit with vector icons, ease-out hover animation, and feathered soft shadows.
  - Ergonomic 3-zone workbench: `48 px` top bar (primary green `Run/Pause`, `Step`/`Reset`, `64.000 µs` clock chip, `Search commands… Ctrl K` trigger, amber-tinted `Analyzer | Inspector` segmented toggles), `40 px` floating viewport pill (`0.88` idle glass / `1.0` text alpha), `286 px` flush bottom Logic Analyzer (all 8 channels `clk`..`i2c_sda` unclipped in `23/26 px` lanes, elongated-hexagon 8-bit bus waveforms `0x00`/`0x3C`/`0x5A`/`0xA5`, `Window 64 µs` ruler, responsive wrapping toolbar, unified `− 100% +` zoom bar), and balanced `360 px` Right Inspector (unified 8-column physical-order `BOARD I/O` with `LD7..LD0` over vertical `SW7..SW0` + `M15..F22` pin badges, interactive 5-way D-Pad + `PB1`/`PB2` `PUSH BUTTONS`, and `TELEMETRY` KPI tiles in `SW`/`LD` Mono Bold 18).
  - `F3`-gated telemetry, render-on-demand `SDL_WaitEventTimeout` loop, fuzzy `Ctrl+K` Command Palette with safe `fork`/`execlp` screenshot export, trusted IPC v11 `SO_PEERCRED` verification, and `--demo`/`--software`/`--preset`/`--builtin-font`/`--smoke-out`/`--window-out`/`--theme`/`--rig`/`--hover-part`/`--deterministic` CLI flags.
- **Wave 5B CodeRabbit Review & Hardening:** Resolved **17 / 20** findings (**7 / 7** major, **10 / 13** minor + 3 manual fixes) — `O_NOFOLLOW` FD screenshot export, async `std::future` PNG conversion, GLSL 3.30 `smoothstep` edge order, majority-vote MSAA Part-ID resolve, non-mutating `compute_workbench_rects`, and keyboard navigation on segmented controls.
- **KeyShot-Grade OpenGL 3.3 Core Pipeline (`src/bench/3d/gl_renderer.{hpp,cpp}`, `src/bench/3d/gl3_procs.hpp`):** Linear `GL_RGBA16F` + `GL_R16UI` Part-ID 4x MSAA MRT with Karis resolve + majority-vote Part-ID resolve (and automatic non-MSAA FBO fallback), Cook-Torrance GGX PBR + 128×128 CPU split-sum BRDF LUT + dielectric clearcoat + geometric specular AA + procedural studio softbox IBL (`Studio`/`KeyShot`/`DarkLab`), cached 2048²/1024² orthographic 9-tap Poisson hardware PCF shadows, seamless infinite studio cyclorama, 4-level Karis HDR Dual-Kawase bloom before Khronos PBR Neutral tonemapping + IGN 8-bit dither, and screen-space Part-ID silhouette hover/selection outline + 3D projected leader-line hardware callout.
- **Authentic Digilent ZedBoard Rev D (`PB200-248 REV D`) & PCB Atlas v2 (`src/bench/3d/{board_model,meshgen,silkscreen,scene}.hpp`):** **67 parts, 31,252 triangles** — 7×7 anodized pin-fin Zynq heatsink + 4×45° SMD capacitor banks, matte-black 160-pin FMC-LPC, brushed-steel DE-15 VGA with hex jackscrew standoffs, hollow pastel 3.5 mm audio jacks, RJ-45 MagJack, HDMI + ADV7511 QFP-64, 5 individual blue MIO jumpers + VADJ jumper, right-angle overhanging Pmods (`JA1–JE1`) with exposed gold pins, linear-sliding bottom-overhanging `SW7..SW0`, rimless smoked-glass `DISP1` OLED with Kapton flex ribbon, stamped-silver tactile buttons, brass hex standoffs on rounded-corner PCB, `VZP2` cache with self-contained Gerber anti-aliased vector stroke font, Rev D logos/barcode/`QC.OK` badge, and deterministic CPU box-filter mipmaps + 16x anisotropy.

| Component | Repository Files | Role |
| :--- | :--- | :--- |
| **Skills & ADR** | `AGENTS.md`, `docs/agents/{issue-tracker,triage-labels,domain}.md`, `docs/adr/0001-phase6-3d-zedboard-bench.md` | GitHub Issues tracker, 5 canonical triage labels, single-context domain docs, ADR-0001 |
| **Headless 3D Core & Theme** | `src/bench/3d/{math,theme,board_model,meshgen,silkscreen,workbench_layout,scene}.hpp` | SystemC/GL/SDL/ImGui-free 67-part Rev D geometry (31,252 tris), `VZP2` Gerber atlas + CPU mipmaps, WCAG-verified Obsidian/Precision Lab tokens, non-mutating 3-zone layout, OBB picking |
| **GL 3.3 PBR Renderer** | `src/bench/3d/gl3_procs.hpp`, `src/bench/3d/gl_renderer.{hpp,cpp}` | Dynamic GL3 loader (`Gl3Procs`), `GlRenderer` (`vzlab_bench_3d_gl`) with `GL_RGBA16F`+`GL_R16UI` 4x MSAA MRT + majority-vote Part-ID resolve, GGX PBR/IBL, PCF shadows, Dual-Kawase bloom, Khronos PBR Neutral + IGN dither, Part-ID silhouette outlines |
| **Studio Workbench App** | `apps/bench3d/{main.cpp,ui_widgets.hpp}` | `vzlab-bench-3d` full-bleed 3-zone UI, static TrueType scale, borderless `ImDrawList` Studio widget kit with keyboard segmented nav, 8-channel Logic Analyzer with hex bus waveforms, 8-column `BOARD I/O` & D-Pad Inspector, `Ctrl+K` Command Palette (`O_NOFOLLOW` + async `std::future` PNG export), IPC v11 `SO_PEERCRED` checks |
| **Build & Tests** | `cmake/Bench3d.cmake`, `CMakeLists.txt`, `tests/bench3d/{test_bench3d_headless.cpp,check_boundary.py,gl_smoke.py}` | Registers `vzlab-bench3d-tests`, `vzlab_bench_3d_gl`, `vzlab-bench-3d`, and 8 `bench3d.*` CTests |

- **Verification Boundary (clean `PATH`):**
  - **`build/full-release`**: **347 / 347** passed (`10 / 10` `bench3d|phase4`, including `ipc.build-provenance`, `phase4.source-integrity`, `phase4.retained-evidence`, and all **8 / 8** `bench3d.*` tests: `bench3d.board-model`, `bench3d.meshgen-golden`, `bench3d.silkscreen-golden`, `bench3d.scene-picking`, `bench3d.workbench-layout`, `bench3d.theme-contrast`, `bench3d.process-link-boundary`, `bench3d.gl-smoke-llvmpipe`).
  - **`build/vhdl-ubsan`**: **190 / 190** passed (`8 / 8` `bench3d|phase4`, including **6 / 6** headless `bench3d.*` tests, 0 failures, 0 UBSan runtime errors).
  - **Wave 5B CodeRabbit Review & Hardening:** **17 / 20** findings resolved (**7 / 7** major, **10 / 13** minor + 3 manual fixes); visual verification passed across both AMD Radeon 860M and Mesa `llvmpipe`. Merged to `stable` via PR #27 (`956625a6`).

---

## 8. Phase 6 Milestone M2: Additive Companion IPC v12 Visual Telemetry & Studio UI Polish

Phase 6 Milestone M2 (Issue **`#24`** closed, merged to `stable` at `b7c3b082` via PR #28 from `feat/phase6-m2-ipc-v12-visual-telemetry`) adds zero-regression companion IPC v12 visual telemetry from live PL and ARM/DMA/SMP workers into `vzlab-bench-3d` alongside 5 Studio UI polish refinements, while keeping `src/ipc/protocol.hpp`, `tests/pmod/test_pmod_mux.cpp`, and all **50** sealed Phase 4/5 deliverables untouched:

- **Additive Companion IPC v12 (`src/ipc/board_visual.hpp`, `src/ipc/transport.{hpp,cpp}`, `src/control/supervisor.cpp`):**
  - Preserves 100% IPC v11 wire compatibility (`src/ipc/protocol.hpp` and `tests/pmod/test_pmod_mux.cpp` unchanged; zero sealed Phase 4/5 files modified).
  - Companion sealed `memfd` (`BoardVisualState` 1280 B, triple-buffered seqlock `BoardVisualRegion` 4160 B), passed via `--visual-fd` (`posix_spawn_file_actions` collision-safe FD relocation) to `vzlab-plsim` and attached opt-in per peer via `SOCK_SEQPACKET` + `SCM_RIGHTS` (`request_board_visual_shared` / `board_visual_attach`), with multi-peer `epoch`-gated relay in `Supervisor::collect()`.
- **Live Workers (`apps/plsim/main.cpp`, `src/worker/worker.{hpp,cpp}`, `src/arm/worker.{hpp,cpp}`):**
  - PL worker attaches `PlLedPwmObserver` (`SC_METHOD` on `NetId::leds.changed_event()`) + ISO C++20 `PwmDutyAccumulator` for transition-accurate simulation-time duty (`0..7 = LD0..LD7`, `8 = LD13 POWER`, `9 = LD12 DONE`, `10 = ETH_LINK`, `11 = ETH_ACT`), X/Z/fault masks, and live 128×32 `DISP1` OLED status bitmap rendering (`render_worker_disp1_oled`).
  - ARM/DMA/SMP worker publishes read-only Marvell `88E1512` / `GEM0` link, `phy_speed_code` (`2 = 1G`), duplex, monotonic `phy_tx_frames`/`phy_rx_frames`, smoothed `phy_activity_q8`, and `ETH_LINK`/`ETH_ACT` PWM channels alongside `DISP1` OLED status.
- **`vzlab-bench-3d` Live Telemetry & 5 Studio UI Polish Refinements (`apps/bench3d/main.cpp`, `apps/bench3d/ui_widgets.hpp`, `src/bench/3d/{scene,theme}.hpp`):**
  - `VerifiedControlClient` opt-in v12 visual attach + late `BoardVisualAttachReply` socket draining + graceful v11 fallback + clean OLED reset on disconnect; continuous 0..1 PWM 3D & Inspector LED brightness; live `ETH_LINK`/`ETH_ACT`; dirty-tracked live `DISP1` OLED texture streaming; `IPC v12` / `IPC v11` / `Demo` badge and `Ethernet PHY` row in `TELEMETRY`.
  - Applied all 5 Studio UI polish refinements: `Freeze`/`Frozen` vs `Run`/`Pause` disambiguation, darkened Precision Lab off-switch tracks (`#C4BEB3`) & off-LED rings (`#9A9387` / `#E2DDD4`), upgraded caption/label contrast (`text_secondary`), neutral `Analyzer | Inspector` panel toggles, `"Board"` tab rename, `"Low-Key"` rig rename, stripped net prefixes in `kCanonicalNetItems`, and Hero `IsometricDesk` camera clearance (`target={0,3,4}`, `dist=474`).

| Component | Repository Files | Role |
| :--- | :--- | :--- |
| **Companion IPC v12** | `src/ipc/board_visual.hpp`, `src/ipc/transport.{hpp,cpp}`, `src/control/supervisor.cpp` | Sealed `memfd` (`BoardVisualState` 1280 B / triple-buffered seqlock `BoardVisualRegion` 4160 B), `--visual-fd` collision-safe FD relocation, `SOCK_SEQPACKET` + `SCM_RIGHTS` opt-in attach, multi-peer `epoch`-gated relay |
| **Live PL & ARM Workers** | `apps/plsim/main.cpp`, `src/worker/worker.{hpp,cpp}`, `src/arm/worker.{hpp,cpp}` | `PlLedPwmObserver` + `PwmDutyAccumulator` (channels `0..11`), X/Z/fault masks, `render_worker_disp1_oled`, ARM `88E1512`/`GEM0` PHY status & frame counters |
| **3D Live Telemetry & UI Polish** | `apps/bench3d/{main.cpp,ui_widgets.hpp}`, `src/bench/3d/{scene,theme}.hpp` | `VerifiedControlClient` v12 attach + v11 fallback, continuous PWM LEDs, live `ETH_LINK`/`ETH_ACT` & dirty-tracked `DISP1` OLED streaming, `IPC v12` badge, `Ethernet PHY` row, 5 Studio UI polish refinements |
| **Build & Tests** | `cmake/Bench3d.cmake`, `tests/bench3d/test_bench3d_headless.cpp` | Registers `bench3d.board-visual-ipc` and `bench3d.ipc-v12-live-worker` (including mid-window pulse transition duty checks) |

- **Verification Boundary (`-j6`, clean `PATH` without `ccache`, C++20 `-Wall -Wextra -Wpedantic -Werror`):**
  - **`build/full-release`**: **349 / 349** passed (`phase4.source-integrity` PASS).
  - **`build/vhdl-ubsan`**: **192 / 192** passed (`phase4.source-integrity` PASS).
  - **CodeRabbit Audit & Visual Captures:** All **11** actionable findings (3 major, 8 minor) + `phy_speed_code` enum consistency fixed; `1440×900` GPU captures (`AMD Radeon 860M`, 4× MSAA) verified across Obsidian Studio Demo, Precision Lab Demo, and live `vzlabctl` + `vzlab-plsim` `IPC v12` worker capture. Merged to `stable` via PR #28 (`b7c3b082`).

---

## 9. Phase 6 Milestone M3: Live `PmodMux`, 3D Per-Pin Logic Overlays, Pin Probing & Cross-Highlighting

Phase 6 Milestone M3 (Issue **`#25`** closed, merged to `stable` at `070aafdc` via PR #29 from `feat/phase6-m3-pmod-mux-pin-probing`) wires live `sim::PmodMux` (`27..58`) telemetry into IPC v12 `pmod_pins[32]`, adds GPU per-pin logic bead overlays and bidirectional waveform ↔ 3D board cross-highlighting, and brings interactive pin probing and fault injection into `vzlab-bench-3d` with zero sealed Phase 4/5 file edits:

- **Live `PmodMux` & IPC v12 `pmod_pins[32]` (`src/ipc/board_visual.hpp`, `src/worker/pmod_visual_bridge.hpp`, `src/worker/worker.cpp`, `src/arm/worker.cpp`):**
  - Instantiated `sim::PmodMux` (`27..58`) directly inside both PL and ARM/DMA/SMP workers via shared unsealed `src/worker/pmod_visual_bridge.hpp` (`PmodVisualBridge`, `PmodPinActivityTracker`), preserving exact `1280 B` `BoardVisualState` ABI and zero sealed Phase 4/5 edits.
  - Populated 32-pin telemetry (`PmodPinDir`, `PmodPinLevel`, `PmodPinFault`, `activity_q8`) + `kVisualFlagPmodValid`, seeded `Analyzer` on startup / `analyzer_configure` / `analyzer_control`, and routed `Op::fault_inject`/`Op::fault_clear` (`27..58` and `0xFFFFFFFFu`) alongside existing nets.
- **3D Per-Pin Logic Overlays & Bidirectional Cross-Highlighting (`src/bench/3d/scene.hpp`, `src/bench/3d/gl_renderer.cpp`):**
  - Pass 1b billboard shader `u_ring_mode == 3` compact logic beads (`1` emerald, `0` slate, `X` amber, `Z` hollow gray ring) with dark bezel + crimson fault halo + cyan probe collar + amber cross-highlight ring, plus Pass 3 `u_cross_id_min/max` silhouette outlines (`kExpectedMeshHash == 0xdfa3b3c378afda0fULL` and `meshgen.hpp` unchanged).
- **`vzlab-bench-3d` Pin Probing, Fault Menu & Metadata (`apps/bench3d/main.cpp`):**
  - Digilent ZedBoard Rev D Zynq-7020 CLG484 ball (`Y11..U5`) and role lookup + rich `PmodPin` HUD callouts & live pin state badges.
  - Left-click click-to-probe into dynamic Logic Analyzer tracks (`probed_pmod_nets_`, inline `×` unprobe, live 4-state `EventSlot` extraction + Demo SPI sync past 64 µs, queue-full retry for `analyzer_configure`).
  - Non-drag right-click `##PinContextMenu` per-pin fault injection/clearing (Live + Demo), bidirectional waveform ↔ 3D board cross-highlighting, and CLI `--preset` / `--probe-net` flags.

| Component | Repository Files | Role |
| :--- | :--- | :--- |
| **Live `PmodMux` & IPC v12** | `src/ipc/board_visual.hpp`, `src/worker/pmod_visual_bridge.hpp`, `src/worker/worker.cpp`, `src/arm/worker.cpp` | `sim::PmodMux` (`27..58`) instantiation via `PmodVisualBridge` / `PmodPinActivityTracker`, `pmod_pins[32]` + `kVisualFlagPmodValid` (`1280 B` ABI preserved), `Analyzer` seeding, `Op::fault_inject`/`Op::fault_clear` (`27..58` & `0xFFFFFFFFu`) |
| **3D Per-Pin Overlays & Cross-HL** | `src/bench/3d/scene.hpp`, `src/bench/3d/gl_renderer.cpp` | Pass 1b `u_ring_mode == 3` compact 4-state logic beads (bezel, fault halo, probe collar, cross-highlight ring) & Pass 3 `u_cross_id_min/max` outlines (`kExpectedMeshHash == 0xdfa3b3c378afda0fULL`, `meshgen.hpp` unchanged) |
| **Pin Probing & Fault Menu** | `apps/bench3d/main.cpp`, `src/bench/3d/probe_mask_sync.hpp` | CLG484 ball (`Y11..U5`) & role lookup, `PmodPin` HUD callouts, left-click click-to-probe (`probed_pmod_nets_`, inline `×`, live `EventSlot` + Demo SPI sync, `AnalyzerStatusFence` / `decide_probe_mask_sync` / `widen_probe_config`), right-click `##PinContextMenu`, bidirectional cross-highlighting, `--preset`/`--probe-net` |
| **Control & IPC Ordering** | `src/control/supervisor.cpp`, `src/ipc/transport.cpp` | `Supervisor::collect()` status-before-ack relay ordering and oldest-`ready`-slot-evicting triple-buffer status transport (zero supervisor event-loop spin-wait) |
| **Build & Tests** | `cmake/Bench3d.cmake`, `tests/bench3d/test_bench3d_headless.cpp`, `tests/control/supervisor_status_order.cpp` | Registers `bench3d.pmod-mux-live-worker`, `bench3d.cli-usage`, `bench3d.probe-mask-sync` (`13` `bench3d.*` CTests total), and `control.supervisor-status-before-ack` |

- **Verification Boundary (clean `PATH` without `ccache`, C++20 `-Wall -Wextra -Wpedantic -Werror`):**
  - **`build/full-release`**: **353 / 353** passed (100%, 358.16 s, fresh `VZLAB_SMP_TEST_OUTPUT`; 20/20 consecutive 8,000-pub / 800-ack 2-thread SPSC stress runs PASS).
  - **`build/vhdl-ubsan`**: **195 / 195** passed (100%, 28.74 s, 0 UBSan errors; 20/20 consecutive SPSC stress runs PASS).
  - **`phase4.source-integrity`**: PASS (`0/50` sealed files modified).
  - **CodeRabbit Audit & Visual Captures:** Local CodeRabbit CLI audit + PR #29 review rounds completed (`0` major issues; all inline threads resolved); three `1440×900` GPU captures (`AMD Radeon 860M`, 4× MSAA, FreeType-light) verified: `pmod_overlays_demo_gpu.png`, `pmod_live_probe_fault_gpu.png`, `pmod_light_gpu.png`. Merged to `stable` via PR #29 (`070aafdc`).

---

## 10. Phase 6 M4 & Phase 7 (M0a–M4c): User RTL/Firmware Drop-In, Pmod SSD, Live Virtual VGA Monitor & Provenance Sealing

Phase 6 Milestone M4 (Issue **`#26`**, merged to `stable` via **PR #30** `0d0ac3f6` off `070aafdc` / PR #29) completed the Phase 6 3D ZedBoard Workbench with snap-on 3D Pmod OLED & draggable tilted Pmod ACL cards backed by live C11 worker plugins, backward-compatible 3D workspace persistence, native in-process RGBA8 PNG export, and Phase 6 SHA-256 provenance sealing:

- **Additive IPC `kOpPmodAclSet` & `PmodAclVisualState` (`src/ipc/board_visual.hpp`):** Extends companion IPC v12 with `kOpPmodAclSet` and `PmodAclVisualState` inside `BoardVisualState` while preserving the `1280 B` ABI and 100% IPC v11 wire compatibility (zero sealed Phase 4/5 files modified).
- **Live Worker `PmodCardRuntime` (`src/worker/pmod_card_runtime.hpp`, `src/worker/pmod_visual_bridge.hpp`, `src/worker/worker.cpp`, `src/arm/worker.cpp`):** Loads `vzlab_pmod_oled.so` and `vzlab_pmod_acl.so` on `JA`–`JD` headers inside PL and ARM/DMA/SMP workers, publishing external `oled[1]` pixels and live ADXL345 tilt/kinematics (`PmodAclVisualState`) into IPC v12.
- **Snap-On 3D Pmod Cards, Backward-Compatible Workspace3D & Native PNG Export (`src/bench/3d/{pmod_cards,workspace3d,png_writer,scene}.hpp`, `src/bench/3d/gl_renderer.{hpp,cpp}`, `apps/bench3d/main.cpp`):**
  - Procedural snap-on 3D Pmod OLED (`oled[1]` live display) and draggable tilted Pmod ACL card rendering on `JA`–`JD` headers.
  - Backward-compatible 3D workspace JSON (`workspace3d.hpp`) extending Phase 4C workspace files with 3D view/theme/rig, probed Pmod nets, and attached Pmod cards.
  - Native in-process RGBA8 PNG writer (`png_writer.hpp`, `0600` permissions, `O_NOFOLLOW`, CRC32 + zlib IDAT) powering GUI export and `--screenshot <path.png>`.
  - Strict CLI validation for `--pmod-oled`, `--pmod-acl`, `--acl-tilt`, `--screenshot`, and `--size` (`tests/bench3d/cli_usage.py`).
- **Phase 6 Provenance Sealing (`tools/phase6_provenance.py`, `cmake/Phase6Provenance.cmake`, `CMakeLists.txt`, `docs/validation/phase6/`):**
  - [`source-integrity.json`](docs/validation/phase6/source-integrity.json) seals **26** Phase 6 M1–M4 files at base commit `070aafdcd121cc15ec8f6630eda85b864fb381e4` (**0** overlap with Phase 4/5's **50** sealed files).
  - [`retained-sha256.json`](docs/validation/phase6/retained-sha256.json) seals **5** retained qualification artifacts (`source-integrity.json`, `qualification-summary.md`, `logs/full-release-ctest.log`, `logs/vhdl-ubsan-ctest.log`, `logs/gpu-screenshot-probe.log`) and verifies immutable `phase-1a-baseline` (`9abeea37`) and frozen `main` / `origin/main` (`eaa59d1e`).

| Component | Repository Files | Role |
| :--- | :--- | :--- |
| **IPC & Worker Card Runtime** | `src/ipc/board_visual.hpp`, `src/worker/pmod_card_runtime.hpp`, `src/worker/pmod_visual_bridge.hpp`, `src/worker/worker.cpp`, `src/arm/worker.cpp` | Additive `kOpPmodAclSet` + `PmodAclVisualState` (`1280 B` ABI preserved), live `vzlab_pmod_oled.so` + `vzlab_pmod_acl.so` loading on `JA`–`JD`, `oled[1]` & tilt telemetry |
| **3D Cards, Workspace3D & PNG** | `src/bench/3d/{pmod_cards,workspace3d,png_writer,scene}.hpp`, `src/bench/3d/gl_renderer.{hpp,cpp}`, `apps/bench3d/main.cpp` | Snap-on 3D Pmod OLED & draggable tilted Pmod ACL rendering, backward-compatible 3D workspace JSON, native in-process RGBA8 PNG export (GUI + `--screenshot`), strict CLI flags |
| **Phase 6 Provenance & Evidence** | `tools/phase6_provenance.py`, `cmake/Phase6Provenance.cmake`, `CMakeLists.txt`, `docs/validation/phase6/{source-integrity.json,retained-sha256.json,qualification-summary.md,logs/*}` | SHA-256 sealing & CTest verification of **26** Phase 6 sources and **5** retained qualification artifacts (`phase6.source-integrity`, `phase6.retained-evidence`, `test_phase6_provenance`) |
| **Tests** | `cmake/Bench3d.cmake`, `tests/bench3d/{test_bench3d_headless.cpp,cli_usage.py}` | Adds `bench3d.png-writer`, `bench3d.workspace3d`, `bench3d.pmod-cards-geometry`, `bench3d.pmod-card-runtime`, `bench3d.pmod-cards-live-worker` (**18** `bench3d.*` CTests total in `full-release`, **15** headless in `vhdl-ubsan`) |

- **CodeRabbit PR #30 Rounds 1–4 Hardening:** Strict CLI live capture card readiness & exact timeout diagnostics, `PmodCardCommandTracker` with `PmodCardTrackedState`, shared `normalize_pmod_card_state(...)`, and independently flag-gated `pmod_card_visual_fallback(...)` (`kVisualFlagOled1Valid` / `kVisualFlagPmodAclValid`) restoring full rejected ports + ACL kinematics from last accepted worker state while supporting OLED-only visual packets and rejecting unvalidated zero-filled/colliding visual packets, drag termination on any rollback `acl_port` change, port-bound deferred Shock Impulse (`pending_pmod_acl_shock_port_`) with port-change cancellation & Free-Fall suppression, mouse-release hit revalidation, port-matched live ACL telemetry, dash-leading `--screenshot` rejection with relative-`--bin`, `xvfb-run`+`xauth` gating, and `PYTHONOPTIMIZE=1`-safe `require(...)` checks in `cli_usage.py`, single-encode atomic POSIX `link()`/`unlink()` `write_png_rgba_unique(...)` PNG export, explicit `VZLAB_PMOD_PLUGIN_DIR` on Pmod plugin CTests, base-first workspace restore with refused-command reporting, zero-dt (`step_sample(0.0)`) ACL telemetry refresh with transactional plugin pre-load/rollback in `PmodCardRuntime`, OLED dual-OBB tight picking, and `workspace3d.hpp` non-blocking POSIX loader (1 MiB valid-JSON size-cap verification, `S_ISREG`, `ELOOP`) + RFC 8259 `\uXXXX`/surrogate-pair decoding + unified camera bounds.
- **Verification Boundary (clean `PATH` without `ccache`, C++20 `-Wall -Wextra -Wpedantic -Werror`, 0 warnings):**
  - **Pre-Seal Sequential CTest (`-E '^phase6\.retained-evidence$'`):** **`build/full-release`** **359 / 359** passed (`357.59 s`, fresh `VZLAB_SMP_TEST_OUTPUT`), **`build/vhdl-ubsan`** **201 / 201** passed (`28.32 s`, 0 UBSan runtime errors).
  - **Post-Seal Verification (`seal-retained`, registered totals **360** `full-release` / **202** `vhdl-ubsan`):** `ctest -R "phase4\.|phase6\.|bench3d\."` **22 / 22** passed (`build/full-release`) and **19 / 19** passed (`build/vhdl-ubsan`, 0 UBSan errors), confirming `phase4.source-integrity` (**0/50** sealed files modified), `phase4.retained-evidence` (**6** artifacts), `phase6.source-integrity` (**26** sealed files, **0** overlap), and `phase6.retained-evidence` (**5** artifacts).
  - **Live GPU Native `--screenshot` Probe:** `m4_seal_demo_dark.png`, `m4_seal_demo_light.png`, `m4_seal_live_worker.png` (`1440×900` RGBA8, `AMD Radeon 860M Graphics`, 4× MSAA, FreeType-light), and `negative_unsettled_card_timeout` (`rc=1`, `png_written=False`) verified in [`docs/validation/phase6/logs/gpu-screenshot-probe.log`](docs/validation/phase6/logs/gpu-screenshot-probe.log).

### Phase 7 M0a–M4b Architecture & File Inventory (Merged via PRs #37–#44 `daccb042`..`0a9a5678`)

Phase 7 (`ADR-0002`, [`docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`](docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md)) turns the 3D ZedBoard Workbench into a full custom hardware/software co-simulation platform while keeping Phase 4 (`docs/validation/phase4/`) and Phase 6 (`docs/validation/phase6/`, verified at commit `0d0ac3f6`) cryptographically immutable:

| Component | Repository Files | Role |
| :--- | :--- | :--- |
| **Velocity, Historical P6 & Parallel CTest (M0a, PR #37)** | `AGENTS.md`, `docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`, `tools/phase6_provenance.py`, `cmake/ParallelTestLimits.cmake`, `tests/{smp/probe.py,plugin_tests.cpp}` | `antigravity`-only routing, `ADR-0002`, `git cat-file blob` Phase 6 verification at `0d0ac3f6`, `PROCESSORS 2` throttling & isolated temp dirs for `ctest -j4` |
| **`bench3d` Modularization & 3D Default (M0b, PR #38, `#32`)** | `apps/bench3d/{app.hpp,app_core.cpp,app_demo.cpp,app_session.cpp,artifacts.*,cli.*,fonts.*,net_meta.*,ui_*.cpp}`, `scripts/lab.py`, `cmake/Bench3d.cmake` | Splits `bench3d` into focused modules (+`bench3d.cli` test) and defaults `scripts/lab.py` to `vzlab-bench-3d` (`--legacy-2d` retained) |
| **User RTL & ZedBoard XDC Drop-In (M1, PR #39, `#33`)** | `tools/user_rtl.py`, `tools/zedboard_xdc.py`, `src/model/{private_abi.h,loader.*}`, `src/sim/session.*`, `cmake/UserRtl.cmake`, `tests/user_rtl/*` | Verilator (Verilog/SV) & GHDL (`--vhdl-std 08|93|93c`) drop-in with `.xdc` pin wrapper, cold-restart cached DSOs, optional `vzlab_model_ext_entry_v1`, **7** `user_rtl.*` CTests |
| **User Firmware & Linux Overlay (M2, PR #40, `#34`)** | `tools/user_firmware.py`, `firmware/template/*`, `guest/linux/*`, `src/arm/{model_abi.h,platform.*,worker.*}`, `cmake/UserFirmware.cmake`, `tests/user_firmware/*` | `--firmware` (`--profile bare`), `--linux-app` (`--profile linux`), `--rtl --mode arm|linux` AXI4-Lite PL co-sim, **5** `user_fw.*` CTests (`full-release`) |
| **Pmod Dual 7-Segment Display (M3, PR #41, `#35`)** | `include/vzlab/pmod_ssd_ext_v1.h`, `plugins/pmod_ssd/ssd.c`, `src/worker/pmod_card_runtime.hpp`, `src/bench/3d/{pmod_cards,scene}.hpp`, `cmake/Phase7Ssd.cmake`, `tests/pmod_ssd/*` | Pure-C11 `vzlab_pmod_ssd.so` (`JA..JD` & `JA+JB`/`JC+JD`), POV decay/mux, glowing 3D dual 7-segment card (`--pmod-ssd`), **4** `pmod_ssd.*` + `user_rtl.pmod-ssd-e2e` |
| **VGA Capture Backend & Companion SHM (M4a, PR #42)** | `src/ipc/vga_visual.hpp`, `src/worker/vga_capture.hpp`, `src/arm/model_abi.h`, `src/control/supervisor.cpp`, `cmake/Phase7Vga.cmake`, `tests/vga/*` | Independent `"VZLABVGA"` triple-buffered companion `memfd` (`VgaFrameInfo` 88 B, RGB444), `640×480` + fast/custom-raw raster capture, PL & `vzlab_arm_ext_api` VGA, **23** `vga.*` CTests |
| **CodeRabbit & Virtual VGA Monitor UI (PR #43, M4b PR #44)** | `.coderabbit.yaml`, `apps/bench3d/ui_vga.cpp`, `src/bench/3d/{vga_texture.{hpp,cpp},vga_test_pattern.hpp}`, `tests/bench3d/{gl_smoke.py,test_bench3d_headless.cpp,cli_usage.py}` | Collapsible `VGA Monitor · J10` panel, crisp nearest/bilinear GL texture, `--vga-monitor`, `bench3d.vga-*` CTests (**23** `bench3d.*` total), & PR #44 v3 `3.00×` scaling fixes (`feaf0716`, `54cf95a3`) |

### Phase 7 M4c Provenance Sealing & Qualification Evidence (`feat/phase7-m4c-provenance-seal`)

- **Provenance Tooling & CTest Target (`tools/phase7_provenance.py`, `cmake/Phase7Provenance.cmake`, `CMakeLists.txt`):**
  - Registers `phase7.source-integrity`, `phase7.retained-evidence`, and custom target `test_phase7_provenance`.
  - [`docs/validation/phase7/source-integrity.json`](docs/validation/phase7/source-integrity.json) seals **96** Phase 7 M0a–M4c files at base commit `0d0ac3f615684403429258c876facb78b220d44b` with **0** overlap against Phase 4/5's **50** sealed files.
  - [`docs/validation/phase7/retained-sha256.json`](docs/validation/phase7/retained-sha256.json) seals **5** retained artifacts (`source-integrity.json`, `qualification-summary.md`, `logs/full-release-ctest.log`, `logs/vhdl-ubsan-ctest.log`, `logs/gpu-screenshot-probe.log`) and verifies immutable `phase-1a-baseline` (`9abeea37`) and `main` / `origin/main` (`eaa59d1e`).
- **Verification Boundary (clean `PATH=/usr/bin:/bin:/usr/local/bin`, C++20/C11 `-Wall -Wextra -Wpedantic -Werror`, 0 warnings):**
  - **Pre-Seal `-j4` CTest (`-E '^phase7\.retained-evidence$'`):** **`build/full-release`** **406 / 406** passed (`256.89 s`), **`build/vhdl-ubsan`** **242 / 242** passed (`126.11 s`, 0 UBSan runtime errors).
  - **Post-Seal Verification (`-R '^phase(4|6|7)\.'`, registered totals **407** `full-release` / **243** `vhdl-ubsan`):** **6 / 6** passed on both `build/full-release` (`0.26 s`) and `build/vhdl-ubsan` (`0.25 s`, 0 UBSan errors); `bench3d.vga-demo-smoke` (`llvmpipe`, `1440×900`) `smpte_combined=10.14%`.
  - **Live GPU Native `--screenshot` Probe:** `phase7_seal_demo_dark.png`, `phase7_seal_demo_light.png`, `phase7_seal_live_vga160.png` (active VGA bbox `480×360`, `3.00×` integer scale), and `phase7_seal_live_novga_light.png` (`1440×900` RGBA8, `AMD Radeon 860M Graphics`, 4× MSAA, FreeType-light, `0600` mode, clean `pgrep -a vzlab`) verified in [`docs/validation/phase7/logs/gpu-screenshot-probe.log`](docs/validation/phase7/logs/gpu-screenshot-probe.log).

### Phase 7.5: 100+ MHz Real-Time PL Fast-Path Engine (`perf/phase75-realtime-100mhz-pl`)

- **Historical Provenance Anchor (`tools/phase7_provenance.py`):** Pins `PHASE7_QUALIFIED_COMMIT = "7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a"` (PR #45) while preserving all `docs/validation/{phase4,phase6,phase7}/**` artifacts untouched.
- **Additive Batched Fast-Path ABI (`src/model/{private_abi.h,loader.hpp,loader.cpp}`, `src/sim/session.{hpp,cpp}`):** Adds `vzlab_model_batch_entry_v1` / `vzlab_model_batch_api` / `vzlab_vga_bulk_state` alongside `ClockReset::park()` / `unpark()` and `Session::step_fast_batch()` (`sc_start` O(1) horizon jump, ~60 Hz wall-clock publish throttle).
- **4-Tier Static Analyzer & Snapshot Sanitizer (`tools/user_rtl.py`, `user-rtl-v2`):** Eliminates Verilator `VerilatedEvalLoop` dispatch and GCC `16.2.1` XMM→GPR store-forwarding stalls (`-fno-store-merging -fno-tree-slp-vectorize`), emits Tier 3b Stack-Shadow SRA + `__attribute__((flatten))` inner loops (`16` instructions, `0` loads/stores, `3.06` CPU clk/cyc = `98.0%` Zen 5 ceiling), and auto-sanitizes Vivado `library tzlib;` on snapshot copies (`user_rtl.vhdl-unused-lib`).
- **Built-in Model Batch (`src/sim/session.cpp`, `include/vzlab/combinational_rom_ext_v1.h`, `tests/batch_tests.cpp`):** Models without a batch entry run through `Session::run_fixture_batch()`, which reproduces the delta cycles of the RTL, ROM and external flop outside the kernel. `Session::can_fast_batch()` lists the conditions; everything else stays event-driven.
- **Bulk `VgaCapture`, Pmod Batch Edge Callbacks & IPC/UI Pacing (`src/worker/{vga_capture.hpp,pmod_card_runtime.hpp,worker.cpp}`, `src/ipc/board_visual.hpp`, `apps/bench3d/`, `scripts/lab.py`):** Adds `vzlab_vga_bulk_state` (`vga.bulk-parity`, bit-exact FNV-1a64 parity `c8d985503ab96d59` / `be13b47305d066d9`), `kOpSimPacingSet` (`SimPacingMode::MaxSpeed | RealTime1x | TargetHz`, `kBoardVisualVersion = 13`), `VZLAB_PL_PACING`, top-bar `1× RT` / `Turbo` pill + `Ctrl+K` palette command + `--pacing realtime|max`, and `scripts/lab.py` `--init-zero`, `--pacing`, and `--gpu auto|nvidia|amd` (RTX 5070 GLX PRIME offload).
- **Benchmark Showcase & Verification ([`docs/benchmarks/phase75-realtime-100mhz-pl.md`](docs/benchmarks/phase75-realtime-100mhz-pl.md)):** `teiler_zaehler_top` `0.906` → **`1,648.22 Mcyc/s`** (`1,819×`, `16.48×` silicon) / **`99.99 MHz`** `1× RT`; `teiler_zaehler_sim` **`2,467.18 Mcyc/s`** / **`99.87 MHz`** `1× RT` / **`20.02 Mcyc/s`** `TargetHz=20 MHz`; `vga640_div4` **`232.62 Mcyc/s`** / **`99.99 MHz`**; `vga160_div1` **`188.55 Mcyc/s`** / **`99.90 MHz`**; VHDL-08 `vga_bars.vhd` **`163.71 Mcyc/s`** / **`100.00 MHz`**. Dual-profile tests: **`113 / 113`** `build/full-release`, **`107 / 107`** `build/vhdl-ubsan` (0 warnings, 0 UBSan errors including user-RTL `.so`), post-doc `^phase(4|6|7)\.` **`6 / 6`** on both profiles, and **`0`** CodeRabbit findings across all 26 implementation files.

### Studio UI Slice 2: Board-First Workspace (`feat/bench3d-board-first-workspace`)

- **Pure helpers (header-only, tested by `vzlab-bench3d-tests`):** `src/bench/3d/workbench_layout.hpp` (`WorkspaceMode`, side stage, deck and proportional drawers), `src/bench/3d/top_bar_plan.hpp` (`plan_top_bar`), `src/bench/3d/keymap.hpp` (`kStudioKeymap`, `find_shortcut`, switch and D-pad bit maps), and `src/bench/3d/scene.hpp` (`OrbitCamera::solve_framing` / `frame_points`, `collect_board_framing_points`, `BenchScene::frame_board_to_viewport`).
- **App (`apps/bench3d/`):** `app_core.cpp` (`set_workspace_mode`, `sync_workspace_mode_from_layout`, `apply_pending_board_fit`, table-driven `dispatch_shortcut`), `ui_viewport.cpp` (plan-driven `draw_top_bar`, `draw_camera_dock`, `draw_launch_visibility_chip`, `draw_help_overlay`), `ui_vga.cpp` (`draw_vga_docked` / `draw_vga_floating` / `draw_vga_controls_row` / `draw_vga_screen` / `draw_vga_telemetry_card`), `ui_widgets.hpp` (`action_pill`, `draw_keycap`, disabled `segmented_pills`, `IconId::Close` / `PopOut`).
- **Persistence (`src/bench/3d/workspace3d.hpp`):** `Layout3dState` gains `workspace_mode` (int 0..2) and `vga_popped_out` (bool) at the end. Both are serialized as int/bool only, because the sealed parser rejects floats. Older workspaces default to Bench with a docked monitor.

### Studio UI Slice 3: Tactile Hardware Deck & Onboarding (`feat/bench3d-tactile-deck-onboarding`)

- **Pure helpers (header-only, tested by `vzlab-bench3d-tests`):** `src/bench/3d/deck_layout.hpp` (`compute_deck_zones` → `DeckZoneRects` with `bit_column(i)` / `rack_bay(b)`; `bench3d.deck-layout`) and `src/bench/3d/analyzer_lanes.hpp` (`select_default_analyzer_lanes`; `bench3d.analyzer-lanes`). The onboarding state helpers in `apps/bench3d/artifacts.cpp` (`onboarding_state_path`, `read_private_state_file`, `write_private_state_file`) are linked into the test binary and covered by `bench3d.onboarding-state`. `workbench_layout.hpp` now has `deck_open{true}` and stacks the column as viewport → deck → analyzer.
- **App (`apps/bench3d/`):** `ui_deck.cpp` (`draw_hardware_deck`, `draw_deck_pmod_rack`, `draw_panel_button`). `app_session.cpp` adds the `ButtonSource`-aware `press_button`, the panel hold/latch API (`set_ui_button_hold`, `set_ui_button_latch`, `unlatch_all_buttons`, `apply_panel_button_holds`) and the shared Pmod helpers. `ui_viewport.cpp` adds `draw_help_overlay(vp, safe, frame, w, h)` with leader lines, `draw_quick_start_strip` and `draw_launch_rim_pulse`. `artifacts.cpp` adds `onboarding_state_path`, `read_private_state_file` and `write_private_state_file`.
- **Persistence (`src/bench/3d/workspace3d.hpp`):** `Layout3dState` gains `deck_open` (bool) at the end. It is serialized as a bool only.

### Studio UI Slice 4: Live 3D XDC AR Pin Labels, Slow-Motion Clock, Tri-Surface HighlightBus & Cause-Effect Scope (`feat/bench3d-live-xdc-pins`)

- **Pure helpers & loader (tested by `vzlab-bench3d-tests`):** `src/bench/3d/label_layout.hpp` (`infer_ar_bus_runs`, `solve_ar_labels`; `bench3d.ar-label-layout`), `src/bench/3d/slow_motion.hpp` (`SlowMotionClock` at `0.5 / 2 / 10 / 100 Hz` via client-side `Op::advance`, zero IPC changes; `bench3d.slow-motion`), `src/bench/3d/highlight_bus.hpp` (`HighlightTarget`, `highlight_from_{part,net,deck_*}`; `bench3d.highlight-bus`), and `src/bench/3d/scope_markers.hpp` (`push_input_marker`, `first_net_change_at_or_after`, `format_effect_delta`; `bench3d.input-markers`). `apps/bench3d/rtl_bindings.{hpp,cpp}` (`RtlBindings::parse`, `load_rtl_bindings`) is linked into the test binary (`bench3d.rtl-bindings`).
- **RTL Pipeline & App (`tools/user_rtl.py`, `scripts/lab.py`, `apps/bench3d/`):** `tools/user_rtl.py` emits sanitized `bindings.tsv` (`render_bindings_tsv`, `_ensure_bindings_tsv`) next to `manifest.json`; `scripts/lab.py` passes `--rtl-bindings` (`cli.hpp` / `cli.cpp`). `ui_viewport.cpp` draws AR pin labels & bus brackets (`P` / `ShortcutAction::ArPinLabels` cycling `Off · Bound · All`), speed popup (`draw_speed_menu_items`), and top-bar design chip (`design_chip_text`). `app_core.cpp`, `app_session.cpp`, `ui_deck.cpp`, `ui_analyzer.cpp`, and `src/bench/3d/scene.hpp` integrate tri-surface `HighlightBus` and cause-and-effect scope markers.

### Showcase PRs #52–#55: Ship-Ready Bugfix, Core Hardening & Precision Lab Instrument (`stable` @ `760096f1`)

- **PR #52 (`b14c0d72`) — Ship-ready bugfix:** cursor-anchored scroll zoom (plus `=`/`-` keyboard zoom), fixed overhead top-view bench lamp, HUD z-order and the `PWR_SW` (`SW8`) virtual power rail (power-off pauses the worker, power-on cold-boot resets).
- **PR #53 (`7465d44d`) — Precision Lab Instrument v2:** bundled OFL fonts, 48 px top bar, live orientation puck (click toggles Top/Hero), Alt-hold (400 ms) Shortcut X-Ray, and 2-line Datasheet AR margin callouts.
- **PR #54 (`f7893fb1`) — Core P0 instrumentation / RTL / launcher hardening:** supervisor cursor sync, hello isolation, trigger pause, launcher trust and RTL bit-index fixes.
- **PR #55 (`760096f1`) — 100× Unslop redesign:** flat benchtop faceplate; stroked boxes cut from 55 to 0; truthful Scope / Video / Inspector (`bit SW0 ▾` trigger, 100 MHz `clk` envelope, `Integer` VGA scaling, recessed `well` bezel, unframed `SIGNAL` telemetry). Verified on the NVIDIA GeForce RTX 5070 (`"tier": "gpu"`).
- **Showcase refresh (`docs/unslop-showcase-refresh`, PR 4):** all six `docs/assets/readme/*.png` re-captured on the RTX 5070 via GLX PRIME offload (never `--software`; `window_summary.json` `"tier": "gpu"` verified for each); named `studio-release` CMake configure/build/test preset; README Trusted-RTL note and a repository-backed `vga_bars.vhd` + `zedboard_vga.xdc` quickstart; `S` documented as one full 100 MHz cycle (10 ns); **Hold view** (display freeze) distinguished from stopping worker acquisition; `docs/BUILD.md` `--i2c` corrected to `--profile i2c`.

### Studio redesign (PR #58)

What changed and why: [`docs/STUDIO_REDESIGN.md`](docs/STUDIO_REDESIGN.md).

- **Text size:** `display_metrics.hpp` multiplies the display scale by `kComfortScale` (1.25) and the user's text zoom (`Ctrl +/-/0`, 75 to 200 %). `studio_settings.hpp` stores zoom, theme, lighting and recent projects.
- **Layout:** `deck_layout.hpp` (144 pt deck, bus values as row headers), `top_bar_plan.hpp` (project button), `workbench_layout.hpp` (Scope may use 60 % of the height), `theme.hpp` (slate and gold palettes). All stay SDL/ImGui-free and are covered by `bench3d.*`.
- **Open a project:** `project_launcher.{hpp,cpp}` classifies the path, starts `scripts/lab.py` in its own session, follows `VZLAB_PROGRESS` lines and turns failures into a headline, a hint and the tool output. `ui_project.cpp` draws it. The old window closes only after the new session reports that it is connected.
- **Builds like Vivado:** `tools/user_rtl.py` treats Verilator style and width warnings as notes on stderr; multiple drivers and syntax errors still fail. Messages name the user's files, not the private snapshot.
- **Pins:** a single `.xdc` next to the HDL is used automatically. Without one, a single clock-like input (`clk_100`, `sysclk`, ...) is the clock. `bindings.tsv` carries `# unbound` and `# deadclock` comment lines, which the studio shows.
- **Protocols tab:** decodes the capture only when it changes, not every frame.
- **ARM start:** `ArmPair::resume()` takes the QMP `RESUME` event as confirmation of `cont`. Its return can be held back by a guest access to the PL, and the PL worker is resumed only afterwards (`linux.console-resume-confirmation`).

---

## 11. 5-Line Quickstart

```bash
# 1. Bootstrap offline dependencies (SystemC, Verilator, GHDL) into .deps/
python3 scripts/bootstrap.py --jobs 4

# 2. Configure build profile with CMake Presets
cmake --preset vhdl-release

# 3. Build project targets with bounded parallelism
cmake --build --preset vhdl-release -j4

# 4. Verify test suite
ctest --preset vhdl-release --output-on-failure

# 5. Launch 3D Studio workbench (default; add --rtl/--xdc, --pacing, --init-zero, --gpu, --firmware/--linux-app, or --vga-monitor)
python3 scripts/lab.py --build build/launch-release --profile pl
```
