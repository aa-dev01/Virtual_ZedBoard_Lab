# Virtual ZedBoard Lab — System Architecture & Implementation

Welcome to `Virtual_ZedBoard_Lab`. This document serves as the primary technical entry point for developers and system architects.

---

## 1. System Status & Verification Baseline

- **Integration Baseline:** `stable` branch at commit `19f4c63ee7f59ad7201b15b927d753444d698af4`; active topic branch `feat/gemini4-hydrogen-and-roadmap`.
- **Test Coverage:** **300 / 300** full CTests passing across Release/Debug profiles (100%, including 5 new Phase 4C tests, 4 `decoder.*` suites, `bench.waveform-pyramid`, and all 10 build-provenance seals); **140 / 140** PL-only tests passing; **38 / 38** UBSan tests passing (0 runtime errors).
- **Documentation Hub:** Consult [`docs/INDEX.md`](docs/INDEX.md) for complete documentation indexing, [`docs/PROGRESS.md`](docs/PROGRESS.md) for the milestone progress ledger, and [`docs/PHASE4C.md`](docs/PHASE4C.md) for the Phase 4C specification.
- **Architectural Rules:** The authoritative Master Architecture v2.1 invariants and memory map are defined in [`docs/ARCHITECTURE_V2_1.md`](docs/ARCHITECTURE_V2_1.md).
- **Contributing & Hygiene:** Contributor policies, git hygiene, and review procedures are maintained in [`CONTRIBUTING.md`](CONTRIBUTING.md).

---

## 2. Repository Architecture & Module Map

The codebase is organized into modular layers connecting the software Processing System (PS) to the hardware Programmable Logic (PL):

- **`src/` (Core Emulation Engine):**
  - `sim/`: SystemC top-level session runner, netlist graph, and simulation loop.
  - `model/`: Dynamic C++ model loader, private ABI bridges, and symbol lookup.
  - `trace/`: Cycle-accurate, bounded circular trace buffer, canonical CSV event logger, raw-event trigger engine (`analyzer.hpp`, `analyzer.cpp`), and clean-room C++20 0/1/X/Z protocol decoders (`decoder.hpp`, `decoder.cpp`).
  - `bench/`: Multi-resolution waveform pyramid engine (`waveform.hpp`) and composable workspace manifest serializer/parser (`workspace.hpp`).
  - `ipc/`: Process-shared transport (`transport.hpp`, `transport.cpp`) and layout v10 protocol (`protocol.hpp`) with 1 MiB lock-free seqlock `AnalyzerRegion` and pin/protocol fault injection.
  - `arm/`: AMD QEMU Remote-Port TLM initiator socket and AXI-Lite translation transactor.
  - `dma/`: Coherent scatter-gather DMA engine bounded to DDR aperture.
  - `spi/` & `i2c/`: High-level controller engines with four-state pin resolution and `capture_id_` binding.
  - `control/`: Interactive session supervisor, IPC client/server, and host PTY UART bridge.
  - `worker/`: Process-isolated simulation worker managing child execution, cold restarts, and `pause_on_trigger`.
- **`apps/` (User Applications):**
  - `plsim`: Fast headless CLI simulation runner.
  - `bench`: Interactive SDL3 / Dear ImGui graphical engineering supervisor with real-time **Logic Analyzer** panel, multi-channel `ImDrawList` waveforms, protocol packet inspector table, **Pin / Protocol Fault Injection** controls, and **Workspace Presets** management.
  - `ctl`: Command-line session control utility with `analyzer status|arm|freerun|disarm|clear|dump|decode`, `fault status|inject|clear`, and `workspace save|load` commands.
- **`designs/` (Synthesizable & Behavioral Hardware RTL):**
  - `semantic_top.sv`: Verilated SystemVerilog digital core logic.
  - `vhdl/`: GHDL-synthesized cores, counter debounce modules, and explicit initialization testbenches.
  - `arm/`, `dma/`, `spi/`, `i2c/`: Synthesizable VHDL peripheral wrappers (`lab_axil`, `lab_dma`, `lab_spi`, `lab_i2c`).
- **`plugins/` (Peripheral Device Models):** Strict C11 dynamic plugins conforming to [`include/vzlab/plugin_v1.h`](include/vzlab/plugin_v1.h) (`open_drain`, `rom`, `spi` EEPROM, `i2c` register slave).
- **`scripts/` (Automation & Orchestration):** `lab.py` (unified lab launch CLI), `bootstrap*.py` (reproducible dependency installers), and `validate*.py` (qualification test runners).
- **`boards/` (Hardware Descriptions):** ZedBoard device tree sources (`hardware.dts`, `guest.dts`).

---

## 3. Completed Milestone Ledger (Phases 1A – 4C)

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
| **5** | Phase 5: Zynq GEM TAP/TUN Network Emulation & Pmod Hardware Extensions | Architecture & Roadmap ([`docs/PHASE5.md`](docs/PHASE5.md)) | Target 330+ / 330+ |

> **Phase 4 Suite Complete (Phases 4A, 4B, 4C):** Full 300 / 300 CTest baseline established across headless, PL-only, ARM SMP, and desktop supervisor profiles.
> **Phase 5 in Progress:** Specification and architectural roadmap authored in [`docs/PHASE5.md`](docs/PHASE5.md).

---

## 4. 5-Line Quickstart

```bash
# 1. Bootstrap offline dependencies (SystemC, Verilator, GHDL) into .deps/
python3 scripts/bootstrap.py --jobs 4

# 2. Configure build profile with CMake Presets
cmake --preset vhdl-release

# 3. Build project targets with bounded parallelism
cmake --build --preset vhdl-release -j4

# 4. Verify test suite
ctest --preset vhdl-release --output-on-failure

# 5. Launch interactive engineering lab
python3 scripts/lab.py --build build/launch-release --profile pl
```
