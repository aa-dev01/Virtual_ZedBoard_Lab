# Virtual ZedBoard Lab — System Architecture & Implementation

Welcome to `Virtual_ZedBoard_Lab`. This document serves as the primary technical entry point for developers and system architects.

---

## 1. System Status & Verification Baseline

- **Integration Baseline:** `stable` branch at commit `89da920509f16d22fd43db0ae709687989c7d3c3`; active feature branch `feat/raw-event-analyzer` (PR #14).
- **Test Coverage:** **290 / 290** full CTests passing across Release/Debug profiles (100%, including 7 new `analyzer.*` suites and 8 build-provenance seals); **140 / 140** PL-only tests passing; **48 / 48** UBSan tests passing (0 runtime errors).
- **Documentation Hub:** Consult [`docs/INDEX.md`](docs/INDEX.md) for complete documentation indexing and [`docs/PHASE4A.md`](docs/PHASE4A.md) for the Phase 4A specification.
- **Architectural Rules:** The authoritative Master Architecture v2.1 invariants and memory map are defined in [`docs/ARCHITECTURE_V2_1.md`](docs/ARCHITECTURE_V2_1.md).
- **Contributing & Hygiene:** Contributor policies, git hygiene, and review procedures are maintained in [`CONTRIBUTING.md`](CONTRIBUTING.md).

---

## 2. Repository Architecture & Module Map

The codebase is organized into modular layers connecting the software Processing System (PS) to the hardware Programmable Logic (PL):

- **`src/` (Core Emulation Engine):**
  - `sim/`: SystemC top-level session runner, netlist graph, and simulation loop.
  - `model/`: Dynamic C++ model loader, private ABI bridges, and symbol lookup.
  - `trace/`: Cycle-accurate, bounded circular trace buffer, canonical CSV event logger, and Phase 4A raw-event trigger engine (`analyzer.hpp`, `analyzer.cpp`).
  - `ipc/`: Process-shared transport (`transport.hpp`, `transport.cpp`) and layout v9 protocol (`protocol.hpp`) with 1 MiB lock-free seqlock `AnalyzerRegion`.
  - `arm/`: AMD QEMU Remote-Port TLM initiator socket and AXI-Lite translation transactor.
  - `dma/`: Coherent scatter-gather DMA engine bounded to DDR aperture.
  - `spi/` & `i2c/`: High-level controller engines with four-state pin resolution and `capture_id_` binding.
  - `control/`: Interactive session supervisor, IPC client/server, and host PTY UART bridge.
  - `worker/`: Process-isolated simulation worker managing child execution, cold restarts, and `pause_on_trigger`.
- **`apps/` (User Applications):**
  - `plsim`: Fast headless CLI simulation runner.
  - `bench`: Interactive SDL3 / Dear ImGui graphical engineering supervisor with real-time **Logic Analyzer** panel.
  - `ctl`: Command-line session control utility with `analyzer status|arm|freerun|disarm|clear|dump` commands.
- **`designs/` (Synthesizable & Behavioral Hardware RTL):**
  - `semantic_top.sv`: Verilated SystemVerilog digital core logic.
  - `vhdl/`: GHDL-synthesized cores, counter debounce modules, and explicit initialization testbenches.
  - `arm/`, `dma/`, `spi/`, `i2c/`: Synthesizable VHDL peripheral wrappers (`lab_axil`, `lab_dma`, `lab_spi`, `lab_i2c`).
- **`plugins/` (Peripheral Device Models):** Strict C11 dynamic plugins conforming to [`include/vzlab/plugin_v1.h`](include/vzlab/plugin_v1.h) (`open_drain`, `rom`, `spi` EEPROM, `i2c` register slave).
- **`scripts/` (Automation & Orchestration):** `lab.py` (unified lab launch CLI), `bootstrap*.py` (reproducible dependency installers), and `validate*.py` (qualification test runners).
- **`boards/` (Hardware Descriptions):** ZedBoard device tree sources (`hardware.dts`, `guest.dts`).

---

## 3. Completed Milestone Ledger (Phases 1A – 4A)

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
| **4A** | Bounded SHM Raw-Event Capture Ring & Trigger Engine | Branch `feat/raw-event-analyzer` (PR #14) | **290 / 290** |

> **Next Milestone (Phase 4B):** Clean-Room C++20 `0/1/X/Z` Protocol Decoders & Multi-Resolution `ImDrawList` Waveforms.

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
