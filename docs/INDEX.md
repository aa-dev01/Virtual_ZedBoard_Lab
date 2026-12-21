# Virtual ZedBoard Lab — Documentation Hub

Welcome to the `Virtual_ZedBoard_Lab` documentation index. Use this guide to navigate system specifications, architecture decisions, benchmarks, and milestone verification evidence.

---

## 1. Start Here & Daily Usage

- **[Landing Showcase](../README.md)** ([Deutsch](../README.de.md)): Flagship overview, 60-second quickstart, 3D Studio gallery, architecture diagram, and Keymap v2 controls.
- **[Student Guide](STUDENT_GUIDE.md)** ([Deutsch](STUDENT_GUIDE.de.md)): One page from the Linux download to a first design.
- **[Project Entry Point](../IMPLEMENTATION.md)**: Current system status repository module map, architecture overview, and 5-line quickstart.
- **[Build & Setup Guide](BUILD.md)**: Host requirements, pinned dependency bootstrap (SystemC, Verilator, GHDL, SDL3, ImGui, QEMU), and CMake presets.
- **[Manual Quickstart](MANUAL_QUICKSTART.md)**: All 8 launch profiles, Keymap v2 shortcuts, custom `--rtl` / `--xdc` / `--firmware` / `--linux-app` usage, GPU selection, and UART/GDB attachment.
- **[Desktop & Display Diagnostics](DESKTOP_DIAGNOSTICS.md)**: Display backend verification, OpenGL/D3D12 render validation, and `scripts/lab.py doctor --probe` guide.
- **[Native Fedora Guide](NATIVE_FEDORA.md)**: Qualified bare-metal installation instructions for Fedora Linux workstations.

---

## 2. Architecture, Benchmarks & Contributor Rules

- **[Master Architecture v2.1 Reference](ARCHITECTURE_V2_1.md)**: Binding architectural invariants, SystemC single-thread ownership, four-state pin resolution, C11 plugin ABI, and GP0 peripheral memory/IRQ map.
- **[Phase 7.5 100+ MHz Real-Time PL Benchmark Dossier](benchmarks/phase75-realtime-100mhz-pl.md)**: Batched PL fast-path ABI (`vzlab_model_batch_entry_v1`), 4-tier static analyzer (`user-rtl-v2`), `1× RT` vs. `1.65 GHz` Turbo throughput, and RTX 5070 PRIME offload metrics.
- **[Architecture Decision Records (`docs/adr/`)](adr/0001-phase6-3d-zedboard-bench.md)**:
  - [`0001-phase6-3d-zedboard-bench.md`](adr/0001-phase6-3d-zedboard-bench.md) — Phase 6 OpenGL 3.3 Core 3D ZedBoard Workbench.
  - [`0002-phase7-user-rtl-firmware-vga-7seg.md`](adr/0002-phase7-user-rtl-firmware-vga-7seg.md) — Phase 7 User RTL/XDC Drop-In, Firmware/Linux Overlays, Pmod SSD & Virtual VGA Monitor.
- **[Agent & Domain Conventions (`docs/agents/`)](agents/domain.md)**: [`issue-tracker.md`](agents/issue-tracker.md), [`triage-labels.md`](agents/triage-labels.md), and [`domain.md`](agents/domain.md).
- **[Contributing & Workflow Guide](../CONTRIBUTING.md)**: Branching policy (`stable` vs. frozen `main`), exact head-SHA merge guards, hygiene rules, and PR ledger.
- **[Studio Redesign](STUDIO_REDESIGN.md)**: What changed in the 3D studio and why.
- **[Milestone & Handoff Ledger](PROGRESS.md)**: Chronological changelog across Phases 1A–7.5, the Studio UI slices and the studio redesign.

---

## 3. Phase Specifications & Validation Results

| Phase | Milestone & Topic | Specification / Evidence | Merged PR / Baseline Commit | Key Verification Coverage |
| :--- | :--- | :--- | :--- | :--- |
| **1A** | Headless C++20 / SystemC Top | [`PHASE1A.md`](PHASE1A.md) · [`HARDENING.md`](HARDENING.md) | PR #1 (`7629b167`) | 48 / 48 CTests |
| **1B** | VHDL GHDL Synthesis & C11 Plugins | [`VHDL.md`](VHDL.md) · [`PLUGINS.md`](PLUGINS.md) · [`VHDL_RESULTS.md`](VHDL_RESULTS.md) · [`TIMER_RETIREMENT.md`](TIMER_RETIREMENT.md) | PR #2 (`4c6b7b01`), PR #3 (`954f0a06`) | 89 / 89 CTests |
| **1C** | Native ImGui Bench & Supervisor | [`PHASE1C.md`](PHASE1C.md) · [`NATIVE_BENCH_RESULTS.md`](NATIVE_BENCH_RESULTS.md) | Baseline Integration | 108 / 108 CTests |
| **2A** | ARM Cortex-A9 Bringup (QEMU RP) | [`PHASE2A.md`](PHASE2A.md) · [`PHASE2A_RESULTS.md`](PHASE2A_RESULTS.md) · [`PHASE2A_HARDENING.md`](PHASE2A_HARDENING.md) | PR #4 (`75b48b81`) | 130 / 130 CTests |
| **2B** | Linux UIO & Remote-Port Fabric | [`PHASE2B.md`](PHASE2B.md) · [`PHASE2B_RESULTS.md`](PHASE2B_RESULTS.md) · [`PHASE2B_HARDENING.md`](PHASE2B_HARDENING.md) | PR #5 (`3b2b8d38`) | 144 / 144 CTests |
| **2C** | Coherent Buffer DMA Controller | [`PHASE2C.md`](PHASE2C.md) · [`PHASE2C_RESULTS.md`](PHASE2C_RESULTS.md) · [`PHASE2C_R1.md`](PHASE2C_R1.md) | PR #7 (`1d8cd735`) | 180 / 180 CTests |
| **2D** | Dual-Core ARM Cortex-A9 SMP | [`PHASE2D.md`](PHASE2D.md) · [`PHASE2D_RESULTS.md`](PHASE2D_RESULTS.md) | PR #8 (`7e128332`) | 191 / 191 CTests |
| **3A** | Host PTY Linux UART Endpoint | [`PHASE3A.md`](PHASE3A.md) · [`PHASE3A_RESULTS.md`](PHASE3A_RESULTS.md) | PR #9 (`2e961a81`) | 209 / 209 CTests |
| **3B** | SPI Controller & EEPROM Plugin | [`PHASE3B.md`](PHASE3B.md) · [`PHASE3B_RESULTS.md`](PHASE3B_RESULTS.md) · [`PHASE3B_R1.md`](PHASE3B_R1.md) | PR #10 (`fca5cef9`) | 233 / 233 CTests |
| **3C** | I2C Controller & Register Device | [`PHASE3C.md`](PHASE3C.md) · [`PHASE3C_RESULTS.md`](PHASE3C_RESULTS.md) | PR #11 (`588f1994`) | 236 / 236 CTests |
| **3D** | Unified Lab Launch CLI (`lab.py`) | [`PHASE3D.md`](PHASE3D.md) · [`PHASE3D_RESULTS.md`](PHASE3D_RESULTS.md) | PR #12 (`89da9205`) | 283 / 283 CTests |
| **4A** | SHM Raw-Event Capture & Triggers | [`PHASE4A.md`](PHASE4A.md) | PR #14 (`4b2c41c9`) | 290 / 290 CTests |
| **4B** | Clean-Room C++20 Decoders & Waveforms | [`PHASE4B.md`](PHASE4B.md) | PR #15 (`e5d193eb`) | 295 / 295 CTests |
| **4C** | Composable Workspaces & Fault Injection | [`PHASE4C.md`](PHASE4C.md) | PR #16 (`19f4c63e`) | 300 / 300 CTests |
| **5A** | Zynq GEM0/GEM1 & Host TAP/Socketpair | [`PHASE5.md`](PHASE5.md) | PR #19 (`20c6d4db`) | 322 (`full-release`); 167 (`vhdl-ubsan`) |
| **5B** | Pmod Mux (JA–JD), OLED/ACL & Widgets | [`PHASE5.md`](PHASE5.md) | PR #20 (`33105740`) | 337 (`full-release`); 182 (`vhdl-ubsan`) |
| **5C** | Phase 4/5 Qualification & Sealing | [`validation/phase4/qualification-summary.md`](validation/phase4/qualification-summary.md) | PR #21 (`adb773ad`) | 339 (`full-release`); 184 (`vhdl-release`, `vhdl-ubsan`) |
| **6 (M1–M4)** | 3D ZedBoard PBR Studio, IPC v12, Pin Probing, Snap-On Pmod Cards & Phase 6 Seal | [`adr/0001-phase6-3d-zedboard-bench.md`](adr/0001-phase6-3d-zedboard-bench.md) · [`validation/phase6/qualification-summary.md`](validation/phase6/qualification-summary.md) | PRs #27–#30 (`956625a6`..`0d0ac3f6`) | 360 (`full-release`); 202 (`vhdl-ubsan`) |
| **7 (M0a–M4c)** | User RTL/XDC Drop-In, Firmware/Linux Overlays, Pmod SSD, Virtual VGA Monitor & Phase 7 Seal | [`adr/0002-phase7-user-rtl-firmware-vga-7seg.md`](adr/0002-phase7-user-rtl-firmware-vga-7seg.md) · [`validation/phase7/qualification-summary.md`](validation/phase7/qualification-summary.md) | PRs #37–#45 (`daccb042`..`7a1ce32e`) | 407 (`full-release`); 243 (`vhdl-ubsan`) |
| **7.5** | 100+ MHz Real-Time PL Fast-Path (`1× RT` + `1,648.22 Mcyc/s` Turbo) | [`benchmarks/phase75-realtime-100mhz-pl.md`](benchmarks/phase75-realtime-100mhz-pl.md) | PR #46 (`ac9b1f39`) | 113 / 113 targeted (`full-release`), 107 / 107 targeted (`vhdl-ubsan`), `99.99 MHz` `1× RT` |
| **UI Slices 1–4** | HiDPI Contrast, Board-First Workspaces, Tactile Deck, Live 3D XDC AR Pins, Slow-Mo & `HighlightBus` | [`../IMPLEMENTATION.md`](../IMPLEMENTATION.md) · [`PROGRESS.md`](PROGRESS.md) | PRs #47–#50 (`f66bfc54`..`190265cc`) | `stable @ 190265cc` |
| **Showcase** | Ship-Ready Fixes, Core Hardening & Precision Lab Instrument | [`../IMPLEMENTATION.md`](../IMPLEMENTATION.md) | PRs #52–#56 (`b14c0d72`..`1f356e5a`) | `bench3d.*`, `ipc.*`, `user_rtl.*` |
| **Vivado import** | Native `.xpr` / `.xpr.zip` Projects | [`MANUAL_QUICKSTART.md`](MANUAL_QUICKSTART.md) | PR #57 (`1a8331f0`) | `user_rtl.vivado` |
| **Studio redesign** | Larger Text, New Studio UI & Opening Projects from the App | [`STUDIO_REDESIGN.md`](STUDIO_REDESIGN.md) | PR #58 | 438 / 438 (`full-release`), 273 / 273 (`vhdl-ubsan`) |

---

## 4. Historical Archive

Historical audit findings, early architecture drafts, and resolved review records are cataloged in **[`docs/archive/README.md`](archive/README.md)**:
- [`docs/archive/Architecture_Audit.md`](archive/Architecture_Audit.md)
- [`docs/archive/Master_Architecture_v2.md`](archive/Master_Architecture_v2.md)
- [`docs/archive/Virtual_ZedBoard_New_Chat_Prompt.md`](archive/Virtual_ZedBoard_New_Chat_Prompt.md) (Verbatim v2.1 text)
- [`docs/archive/reviews/`](archive/reviews/) (Closed reviews for `edd3c32`, PR #2, and Phase 2A)
