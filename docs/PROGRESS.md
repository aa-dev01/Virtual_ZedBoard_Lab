# Virtual ZedBoard Lab — Chronological Milestone & Handoff Ledger

This ledger tracks completed milestones, performance breakthroughs, and session handoffs in reverse-chronological order. For the current architectural overview and subsystem map, see [`IMPLEMENTATION.md`](../IMPLEMENTATION.md); for sealed qualification evidence, see `docs/validation/{phase4,phase6,phase7}/`.

---

## 1. Current Branch Handoff: `refactor/neon-overhaul` (Waves 1–5 + Strikes HC-1/2/3)

Full-stack architectural consolidation, bugfix sweep, performance engineering, and hyper-compression across unsealed C++20/C11/Python/CMake/Docs while preserving **zero drift** across all **50** Phase 4/5 live-sealed deliverables and all Phase 4/6/7 retained evidence:

- **Waves 1–5 (Core, 3D Engine, Bench3D UI, Python/CMake & Table-Driven Tests — `73d190a6`, `b22a1f82`, `42d4adbf`):**
  - Resolved **30+** concurrency, safety, security, and UI bugs (including `vga.seqlock` race fix, 10 Studio UI/session fixes, cached Scope/AR/VGA evaluation, hardened file/IPC checks, and table-driven test suites).
  - **Measured Speedups:** **150×** faster `OrbitCamera::solve_framing`, **25×** faster `user_rtl` cache-hit path, **9.6×** faster warm CMake reconfigure, and **3.3×** faster CTest suite execution.
- **Strike HC-1a (`66b7a185`) — 3D Engine Consolidation:** Collapsed `src/bench/3d/` from **16.0k → 7.3k LOC** into **3 core TUs** (`bench3d_core.cpp`, `bench3d_geo.cpp`, `gl_renderer.cpp`) with lean SDL/SystemC-free headers.
- **Strike HC-1b (`1ab0bfff`) — Bench3D App Consolidation:** Collapsed `apps/bench3d/` UI/session layers from **11.3k → 8.7k LOC** into **5 core TUs** (`app_core.cpp`, `app_session.cpp`, `ui_canvas.cpp`, `ui_panels.cpp`, `ui_widgets.cpp`).
- **Strikes HC-2a & HC-2b (`70db1f36`, `2609bbbd`) — Tooling, Runtime, CMake & Tests:** Extracted shared `src/model/{dso_bridge,user_rtl_shim_common}.hpp`, `src/worker/worker_common.hpp`, `tools/_{provenance,build,gen}_common.py`, and `cmake/Helpers.cmake`, hyper-compressing unsealed Python tools, scripts, CMake modules, `pmod_ssd`, and test suites.
- **Strike HC-3 — Non-Validation Docs Consolidation & Phase-6 Handoff:** Removed 39 superseded historical per-phase runbooks/results/archive drafts (all preserved in Git history), de-duplicated `IMPLEMENTATION.md` vs `docs/PROGRESS.md`, repaired all cross-links (0 broken links), and verified **6 / 6** provenance checks (`phase{4,6,7}` `verify-sources` + `verify-retained`) PASS with zero Phase-4 sealed drift.

---

## 2. Recent `stable` Milestones (Studio Redesign, Packaging, Vivado & Showcase)

### Linux Download, Student Guide & License
- Added `packaging/build.sh` (`VZLAB_PORTABLE=ON` relocatable PL tarball) and `packaging/smoke.sh` (clean Ubuntu/Debian/Fedora container verification), bilingual `docs/STUDENT_GUIDE.md` & `README.de.md`, `LICENSE` (MIT), and `THIRD_PARTY.md`.
- Fixed non-ASCII path handling (e.g. `Ü`) in VHDL user-RTL builds. New tests: `launch.installed-path`, `launch.download-start-script`.

### Studio Redesign (PR #58)
- Larger adjustable text (`display_metrics.hpp` `kComfortScale` 1.25× + `Ctrl +/-/0` 75–200%), persisted `studio_settings.hpp`, redesigned 144 pt deck & top bar, slate/gold themes, cached Protocols decoding, auto-`.xdc`/clock inference, and in-app Vivado/HDL project opener (`project_launcher.{hpp,cpp}`, `ui_project.cpp`). Details: [`STUDIO_REDESIGN.md`](STUDIO_REDESIGN.md).
- Fixed ARM startup 500 ms race by confirming `ArmPair::resume()` via QMP `RESUME` event (`linux.console-resume-confirmation`).
- Verified: **438 / 438** `full-release`, **273 / 273** `vhdl-ubsan` at `b84c9ac3`.

### Vivado Project Import (PR #57, `1a8331f0`)
- Native unpacked `.xpr` and bounded archive `.xpr.zip` support in `tools/vivado_xpr.py`, `tools/user_rtl.py`, and `scripts/lab.py` (synthesis run selection, GHDL library ordering, XDC merging, archive safety caps, Xilinx IP/BD diagnostics). Covered by `user_rtl.vivado`.

### Showcase Series & Core Hardening (PRs #52–#56, `b14c0d72`..`1f356e5a`)
- **PR #52 (`b14c0d72`):** Cursor-anchored scroll zoom, overhead bench lamp fix, HUD z-order, virtual `PWR_SW` (`SW8`) power rail.
- **PR #53 (`7465d44d`):** Bundled OFL fonts, live orientation puck, Alt-hold Shortcut X-Ray, 2-line Datasheet AR callouts.
- **PR #54 (`f7893fb1`):** Core P0 instrumentation hardening — independent worker event ordinals vs. peer IPC ring cursors, manual trigger pause consumption, failed client handshake isolation, launcher trust, and RTL `PinBinding.port_bit` fixes.
- **PR #55 (`760096f1`) & PR #56 (`1f356e5a`):** Precision Lab Instrument "Unslop" faceplate (0 stroked boxes), truthful Scope/Video/Inspector, named `studio-release` preset, and RTX 5070 PRIME-captured `docs/assets/readme/*.png` gallery.

### Studio UI Slices 1–4 (PRs #47–#50, `f66bfc54`..`190265cc`)
- **Slice 1 (PR #47):** Native HiDPI scaling & WCAG 1.4.11 contrast tokens.
- **Slice 2 (PR #48):** Board-first `Bench | Scope | Video` workspaces, pure tier `top_bar_plan.hpp`, table-driven Keymap v2 (`keymap.hpp`), Pmod-aware `frame_board_to_viewport`, and docked/floating VGA monitor.
- **Slice 3 (PR #49):** Always-visible 4-zone tactile Hardware Deck (`deck_layout.hpp`), persistent panel button holds/latches, PS/PL Inspector split, interactive Help leader lines, private XDG onboarding state, and smart analyzer lanes (`analyzer_lanes.hpp`).
- **Slice 4 (PR #50):** Live 3D XDC AR pin labels & bus brackets (`bindings.tsv`, `label_layout.hpp`), client-side Slow-Motion clock (`0.5 / 2 / 10 / 100 Hz`, `slow_motion.hpp`), tri-surface `HighlightBus` (`highlight_bus.hpp`), and cause-and-effect scope markers (`scope_markers.hpp`).

---

## 3. Phase 7.5: 100+ MHz Real-Time PL Fast-Path Engine (PR #46, `ac9b1f39`)

- Additive batched fast-path ABI (`vzlab_model_batch_entry_v1`, `vzlab_vga_bulk_state`), `ClockReset::park()` O(1) `sc_start` horizon jump, 4-tier `user-rtl-v2` static analyzer & Tier 3b Stack-Shadow SRA (`-fno-store-merging -fno-tree-slp-vectorize`), bulk `VgaCapture` (`vga.bulk-parity`), `kOpSimPacingSet` (`kBoardVisualVersion = 13`, `1× RT` / `Turbo`), RTX 5070 GLX PRIME `--gpu`, `--init-zero`, and Vivado `library tzlib;` sanitization.
- **Measured Live IPC Throughput ([benchmark dossier](benchmarks/phase75-realtime-100mhz-pl.md)):** `teiler_zaehler_top` `0.906` → **`1,648.22 Mcyc/s`** (`1,819×`, `16.48×` real ZedBoard) / **`99.99 MHz`** `1× RT`; `vga640_div4` **`232.62 Mcyc/s`**; VHDL-08 `vga_bars.vhd` **`163.71 Mcyc/s`**.
- **Verification:** `113 / 113` targeted (`full-release`), `107 / 107` targeted (`vhdl-ubsan`, 0 UBSan errors), **6 / 6** provenance checks, **0** CodeRabbit findings. Pinned historical Phase 7 provenance anchor `7a1ce32e` in [`tools/phase7_provenance.py`](../tools/phase7_provenance.py).

---

## 4. Phase 7: User RTL/Firmware Drop-In, Pmod SSD & Virtual VGA (PRs #37–#45, `daccb042`..`7a1ce32e`)

Governed by [`ADR-0002`](adr/0002-phase7-user-rtl-firmware-vga-7seg.md):

- **M0a–M0b (PR #37, PR #38):** `antigravity`-only routing in [`AGENTS.md`](../AGENTS.md), historical Phase 6 provenance (`0d0ac3f6`), parallel-safe `ctest -j4` (`cmake/ParallelTestLimits.cmake`), `bench3d` modularization, and `scripts/lab.py` 3D default (`--legacy-2d` retained).
- **M1–M2 (PR #39, PR #40):** Custom Verilog/SV/VHDL + ZedBoard `.xdc` drop-in (`tools/user_rtl.py`, `tools/zedboard_xdc.py`, `vzlab_model_ext_entry_v1`), bare-metal `--firmware`, `--linux-app` overlay, and AXI4-Lite PL co-simulation (`tools/user_firmware.py`).
- **M3 (PR #41):** Strict C11 `vzlab_pmod_ssd.so` dual 7-segment plugin, POV mux runtime, and glowing 3D card (`--pmod-ssd`).
- **M4a–M4b (PR #42, PR #43, PR #44):** Independent `"VZLABVGA"` companion SHM (`vga_visual.hpp`), 12-bit raster decoder (`vga_capture.hpp`), PL & ARM VGA ABI, `.coderabbit.yaml`, and collapsible `VGA Monitor · J10` UI (`3.00×` integer live scaling).
- **M4c Provenance Seal (PR #45, `7a1ce32e`):** Sealed **96** Phase 7 files & **5** retained artifacts in [`docs/validation/phase7/qualification-summary.md`](validation/phase7/qualification-summary.md) via [`tools/phase7_provenance.py`](../tools/phase7_provenance.py) — **406 / 406** pre-seal (`407` reg.) `full-release`, **242 / 242** pre-seal (`243` reg.) `vhdl-ubsan`, live `1440×900` GPU probes verified.

---

## 5. Phase 6: 3D ZedBoard Rev D PBR Studio Workbench (PRs #27–#30, `956625a6`..`0d0ac3f6`)

Governed by [`ADR-0001`](adr/0001-phase6-3d-zedboard-bench.md):

- **M1 + Studio / Wave 5 (PR #27, `956625a6`):** Agent skills & `ADR-0001`, OpenGL 3.3 Core KeyShot-grade PBR renderer (`GL_RGBA16F` + `GL_R16UI` 4× MSAA MRT, GGX/IBL, PCF shadows, Dual-Kawase bloom, Khronos PBR Neutral), procedural 67-part Digilent ZedBoard Rev D (`PB200-248 REV D`), WCAG themes, FreeType-light typography, and Wave 5B hardening (**347** `full-release` / **190** `vhdl-ubsan`).
- **M2 (PR #28, `b7c3b082`):** Additive companion IPC v12 `BoardVisualState` live visual telemetry (PL PWM LEDs + OLED + ARM `88E1512`/`GEM0` PHY) with 100% IPC v11 compatibility (**349** / **192**).
- **M3 (PR #29, `070aafdc`):** Live `PmodMux` (`27..58`) telemetry, 3D per-pin 4-state logic beads, click-to-probe, right-click fault menu, bidirectional cross-highlighting, and status-before-ack ordering (**353** / **195**).
- **M4 Provenance Seal (PR #30, `0d0ac3f6`):** Snap-on 3D Pmod OLED & draggable tilted Pmod ACL cards backed by live C11 worker plugins, backward-compatible `workspace3d.hpp`, native in-process RGBA8 `png_writer.hpp` (`--screenshot`), and Phase 6 SHA-256 sealing (**26** files, **5** retained artifacts in [`docs/validation/phase6/qualification-summary.md`](validation/phase6/qualification-summary.md) via [`tools/phase6_provenance.py`](../tools/phase6_provenance.py)) — **359 / 359** pre-seal (`360` reg.) `full-release`, **201 / 201** pre-seal (`202` reg.) `vhdl-ubsan`.

---

## 6. Phases 1A – 5C Historical Ledger (PRs #1–#21, Sealed at `adb773ad`)

| Phase | Milestone & Key Deliverables | Merged PR / Commit | Full Test Suite |
| :--- | :--- | :--- | :--- |
| **1A** | Headless C++20/SystemC top & Verilator fast path (`580 kcyc/s`); immutable tag `phase-1a-baseline` (`9abeea37`) | PR #1 (`7629b167`) | 48 / 48 |
| **1B** | GHDL 6.0.0 VHDL synthesis (`1.09 Mcyc/s`), strict C11 plugin ABI (`plugin_v1.h`), timer retirement | PR #2 (`4c6b7b01`), PR #3 (`954f0a06`) | 89 / 89 |
| **1C** | Native SDL3 / Dear ImGui supervisor (`vzlab-bench`), isolated worker & SHM IPC | Baseline Integration | 108 / 108 |
| **2A** | ARM Cortex-A9 bare-metal bringup via QEMU Remote-Port & reset-patched AXI-Lite (`lab_axil`) | PR #4 (`75b48b81`) | 130 / 130 |
| **2B** | Minimal Linux guest, static musl PID1, UIO registers, repeated IRQs & GDB gates | PR #5 (`3b2b8d38`) | 144 / 144 |
| **2C** | Bounded 128 MiB DDR coherent scatter-gather DMA (`lab_dma`) & R1 cancellation fix | PR #7 (`1d8cd735`) | 180 / 180 |
| **2D** | Dual-core ARM Cortex-A9 SMP bringup (PSCI secondary boot, concurrent MMIO/DMA) | PR #8 (`7e128332`) | 191 / 191 |
| **3A** | Bounded session-owned host Linux PTY UART endpoint (`/dev/pts/*`) | PR #9 (`2e961a81`) | 209 / 209 |
| **3B** | Synthesizable Mode-0 SPI master (`lab_spi`) & C11 256 B EEPROM plugin | PR #10 (`fca5cef9`) | 233 / 233 |
| **3C** | Synthesizable open-drain I2C master (`lab_i2c`) & C11 register slave plugin | PR #11 (`588f1994`) | 236 / 236 |
| **3D** | Unified foreground launcher (`scripts/lab.py`) & display diagnostics | PR #12 (`89da9205`) | 283 / 283 |
| **4A** | 1 MiB zero-copy seqlock raw-event capture ring (`AnalyzerRegion`) & 4-state trigger engine | PR #14 (`4b2c41c9`) | 290 / 290 |
| **4B** | Clean-room C++20 0/1/X/Z SPI/I2C/UART decoders & O(W) LOD waveform pyramid | PR #15 (`e5d193eb`) | 295 / 295 |
| **4C** | Composable JSON workspaces, manifests & general 4-state pin/protocol fault injection | PR #16 (`19f4c63e`) | 300 / 300 |
| **5A** | Dual Cadence GEM0/GEM1 TLM-2.0 MACs, Marvell 88E1512 PHY, `/dev/net/tun` TAP / `socketpair` & Linux `macb` | PR #19 (`20c6d4db`) | 322 (`full-release`) / 167 (`vhdl-ubsan`) |
| **5B** | 64-net IPC v11, JA–JD `PmodMux`, pure-C11 `pmod_oled` (SSD1306) & `pmod_acl` (ADXL345) plugins, bench widgets | PR #20 (`33105740`) | 337 (`full-release`) / 182 (`vhdl-ubsan`) |
| **5C** | Phase 4/5 provenance sealing (**50** live-tree files, **6** retained artifacts in [`docs/validation/phase4/qualification-summary.md`](validation/phase4/qualification-summary.md) via [`tools/phase4_provenance.py`](../tools/phase4_provenance.py)) | PR #21 (`adb773ad`) | 339 (`full-release`) / 184 (`vhdl-release`, `vhdl-ubsan`) |

---

## 7. Immutable Anchors

- **Frozen `main`:** `eaa59d1e8deadf3c87472f0b75520dc30209f7dc` (never receives commits/merges).
- **Immutable Tag `phase-1a-baseline`:** `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`.
- All three provenance verifiers (`phase4`, `phase6`, `phase7`) enforce both root anchors alongside their sealed manifests.
