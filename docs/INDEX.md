# Virtual ZedBoard Lab — Documentation Hub

Welcome to the `Virtual_ZedBoard_Lab` documentation index. Use this guide to navigate system specifications, development workflows, and milestone verification evidence.

---

## 1. Start Here & Daily Usage

- **[Project Entry Point](../IMPLEMENTATION.md)**: Current system status, repository map, architecture overview, and 5-line quickstart.
- **[Build & Setup Guide](BUILD.md)**: Host requirements, pinned dependency bootstrap (SystemC, Verilator, GHDL, QEMU), and CMake presets.
- **[Manual Quickstart](MANUAL_QUICKSTART.md)**: CLI supervisor commands, interactive desktop launch, and WSL 3 GPU selection.
- **[Desktop & Display Diagnostics](DESKTOP_DIAGNOSTICS.md)**: WSLg/X11 display verification, OpenGL/D3D12 render validation, and hardware probe guide.
- **[Native Fedora Guide](NATIVE_FEDORA.md)**: Direct bare-metal installation instructions for Fedora Linux workstations.

---

## 2. Architecture & Contributor Rules

- **[Master Architecture v2.1 Reference](ARCHITECTURE_V2_1.md)**: Binding architectural invariants, SystemC single-thread ownership, four-state pin resolution, C11 plugin ABI, and GP0 peripheral memory/IRQ map.
- **[Contributing & Workflow Guide](../CONTRIBUTING.md)**: Branching policy (`stable` vs frozen `main`), exact head-SHA merge guards, hygiene rules, and full PR ledger (#1–#12).
- **[Milestone & Handoff Ledger](PROGRESS.md)**: Historical changelog, test coverage milestones, subagent model configuration, and Phase 5 roadmap.
- **[Phase 5 Architecture & Roadmap](PHASE5.md)**: Zynq Gigabit Ethernet Controller (GEM0/GEM1) TAP/TUN emulation, Pmod header multiplexer (JA/JB/JC/JD), Digilent Pmod OLED & ACL C11 plugins, and retained qualification seals.

---

## 3. Phase Specifications & Validation Results

| Phase | Milestone & Topic | Specification Contract | Validation Evidence | Merged PR / Baseline Commit | Full CTests |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **1A** | Headless C++20 / SystemC Top | [`PHASE1A.md`](PHASE1A.md) | [`HARDENING.md`](HARDENING.md) | PR #1 (`7629b167`) | 48 / 48 |
| **1B** | VHDL GHDL Synthesis & C11 Plugins | [`VHDL.md`](VHDL.md), [`PLUGINS.md`](PLUGINS.md) | [`VHDL_RESULTS.md`](VHDL_RESULTS.md), [`TIMER_RETIREMENT.md`](TIMER_RETIREMENT.md) | PR #2 (`4c6b7b01`), PR #3 (`954f0a06`) | 89 / 89 |
| **1C** | Native ImGui Bench & Supervisor | [`PHASE1C.md`](PHASE1C.md) | [`NATIVE_BENCH_RESULTS.md`](NATIVE_BENCH_RESULTS.md) | Baseline Integration | 108 / 108 |
| **2A** | ARM Cortex-A9 Bringup (QEMU RP) | [`PHASE2A.md`](PHASE2A.md) | [`PHASE2A_RESULTS.md`](PHASE2A_RESULTS.md), [`PHASE2A_HARDENING.md`](PHASE2A_HARDENING.md) | PR #4 (`75b48b81`) | 130 / 130 |
| **2B** | Linux UIO & Remote-Port Fabric | [`PHASE2B.md`](PHASE2B.md) | [`PHASE2B_RESULTS.md`](PHASE2B_RESULTS.md), [`PHASE2B_HARDENING.md`](PHASE2B_HARDENING.md) | PR #5 (`3b2b8d38`) | 144 / 144 |
| **2C** | Coherent Buffer DMA Controller | [`PHASE2C.md`](PHASE2C.md) | [`PHASE2C_RESULTS.md`](PHASE2C_RESULTS.md), [`PHASE2C_R1.md`](PHASE2C_R1.md) | PR #7 (`1d8cd735`) | 180 / 180 |
| **2D** | Dual-Core ARM Cortex-A9 SMP | [`PHASE2D.md`](PHASE2D.md) | [`PHASE2D_RESULTS.md`](PHASE2D_RESULTS.md) | PR #8 (`7e128332`) | 191 / 191 |
| **3A** | Host PTY Linux UART Endpoint | [`PHASE3A.md`](PHASE3A.md) | [`PHASE3A_RESULTS.md`](PHASE3A_RESULTS.md) | PR #9 (`2e961a81`) | 209 / 209 |
| **3B** | SPI Controller & EEPROM Plugin | [`PHASE3B.md`](PHASE3B.md) | [`PHASE3B_RESULTS.md`](PHASE3B_RESULTS.md), [`PHASE3B_R1.md`](PHASE3B_R1.md) | PR #10 (`fca5cef9`) | 233 / 233 |
| **3C** | I2C Controller & Register Device | [`PHASE3C.md`](PHASE3C.md) | [`PHASE3C_RESULTS.md`](PHASE3C_RESULTS.md) | PR #11 (`588f1994`) | 236 / 236 |
| **3D** | Unified Lab Launch CLI (`lab.py`)| [`PHASE3D.md`](PHASE3D.md) | [`PHASE3D_RESULTS.md`](PHASE3D_RESULTS.md) | PR #12 (`89da9205`) | 283 / 283 |
| **4A** | SHM Raw-Event Capture & Triggers | [`PHASE4A.md`](PHASE4A.md) | [`PHASE4A.md`](PHASE4A.md) | PR #14 (`4b2c41c9`) | 290 / 290 |
| **4B** | Clean-Room C++20 Decoders & Waveforms | [`PHASE4B.md`](PHASE4B.md) | [`PHASE4B.md`](PHASE4B.md) | PR #15 (`e5d193eb`) | 295 / 295 |
| **4C** | Composable Workspaces & Fault Injection | [`PHASE4C.md`](PHASE4C.md) | [`PHASE4C.md`](PHASE4C.md) | PR #16 (`19f4c63ee7f59ad7201b15b927d753444d698af4`) | **300 / 300** |
| **5** | Zynq GEM TAP/TUN & Pmod Extensions | [`PHASE5.md`](PHASE5.md) | Architectural Specification | Topic Branch (`feat/gemini4-hydrogen-and-roadmap`) | Planned (330+) |

> **Phase 4 Suite Complete (Phases 4A, 4B, 4C):** Full 300 / 300 CTest baseline established across headless, PL-only, ARM SMP, and desktop supervisor profiles.
> **Phase 5 Architectural Roadmap:** Detailed specification and subsystem designs documented in [`PHASE5.md`](PHASE5.md).

---

## 4. Historical Archive

Historical audit findings, early architecture drafts, and resolved review records are cataloged in **[`docs/archive/README.md`](archive/README.md)**:
- [`docs/archive/Architecture_Audit.md`](archive/Architecture_Audit.md)
- [`docs/archive/Master_Architecture_v2.md`](archive/Master_Architecture_v2.md)
- [`docs/archive/Virtual_ZedBoard_New_Chat_Prompt.md`](archive/Virtual_ZedBoard_New_Chat_Prompt.md) (Verbatim v2.1 text)
- [`docs/archive/reviews/`](archive/reviews/) (Closed reviews for `edd3c32`, PR #2, and Phase 2A)
