# Virtual ZedBoard Lab — System Architecture & Implementation

Welcome to `Virtual_ZedBoard_Lab`. This document serves as the primary technical entry point for developers and system architects.

---

## 1. System Status & Verification Baseline

- **Integration Baseline:** `stable` branch at commit `33105740e952f2ace2f086be9154e8cbdd368c2d` (PR #20, Phase 5B head `fbe57fb1`); active qualification branch `feat/phase5c-provenance-sealing` (Phase 5C: all 17 sub-phases across Phases 1A–5C qualified).
- **Test Coverage:**
  - **Qualified `stable` Baseline (Phase 5B, PR #20 `33105740`):** **337 / 337** full CTests passing in `build/full-release` (0 C/C++ warnings on GCC 16.2.1) and **182 / 182** CTests passing in `build/vhdl-ubsan` (0 warnings, 0 UBSan runtime errors).
  - **Phase 5C Native Fedora 44 Qualification (`feat/phase5c-provenance-sealing`):** **339 / 339** passing in `build/full-release` (82.36s, 0 C/C++ warnings on GCC `16.2.1`), **184 / 184** passing in `build/vhdl-release` (5.94s, 0 warnings), **184 / 184** passing in `build/vhdl-ubsan` (6.45s, 0 warnings, 0 UBSan runtime errors), and `test_phase4_provenance` (`phase4.source-integrity` sealing **50** deliverables + `phase4.retained-evidence` sealing **6** retained artifacts) passing cleanly. Live Wayland OpenGL 4.6 (`Mesa 26.2.7`, `AMD Radeon 860M Graphics`, `1160x800`) probe verified.
- **Documentation Hub:** Consult [`docs/INDEX.md`](docs/INDEX.md) for complete documentation indexing, [`docs/PROGRESS.md`](docs/PROGRESS.md) for the milestone progress ledger, [`docs/PHASE4C.md`](docs/PHASE4C.md) for the Phase 4C specification, and [`docs/PHASE5.md`](docs/PHASE5.md) for the Phase 5 specification.
- **Architectural Rules:** The authoritative Master Architecture v2.1 invariants and memory map are defined in [`docs/ARCHITECTURE_V2_1.md`](docs/ARCHITECTURE_V2_1.md).
- **Contributing & Hygiene:** Contributor policies, git hygiene, and review procedures are maintained in [`CONTRIBUTING.md`](CONTRIBUTING.md).

---

## 2. Repository Architecture & Module Map

The codebase is organized into modular layers connecting the software Processing System (PS) to the hardware Programmable Logic (PL):

- **`src/` (Core Emulation Engine):**
  - `sim/`: SystemC top-level session runner, netlist graph, simulation loop, and 32-pin four-state JA–JD Pmod routing matrix (`pmod_mux.hpp`).
  - `model/`: Dynamic C++ model loader, private ABI bridges, and symbol lookup.
  - `trace/`: Cycle-accurate, bounded circular trace buffer, canonical CSV event logger, 64-net raw-event trigger engine (`analyzer.hpp`, `analyzer.cpp`), and clean-room C++20 0/1/X/Z protocol decoders (`decoder.hpp`, `decoder.cpp`).
  - `bench/`: Multi-resolution waveform pyramid engine (`waveform.hpp`), composable workspace manifest serializer/parser (`workspace.hpp`), and SystemC-free OLED/ACL desktop widget models (`pmod_widgets.hpp`).
  - `ipc/`: Process-shared transport (`transport.hpp`, `transport.cpp`) and layout v11 protocol (`protocol.hpp`) with 1 MiB lock-free seqlock `AnalyzerRegion`, 64-net trigger/fault masks, and pin/protocol fault injection.
  - `arm/`: AMD QEMU Remote-Port TLM initiator socket and AXI-Lite translation transactor.
  - `dma/`: Coherent scatter-gather DMA engine bounded to DDR aperture.
  - `gem/`: Cadence GEM0/GEM1 SystemC TLM-2.0 controllers (`cadence_gem.*`, `gem_regs.hpp`), scatter-gather BD ring DMA (`gem_dma.hpp`), Marvell 88E1512 MDIO PHY (`phy_88e1512.hpp`), TLM interconnect/echo (`gem_bus.hpp`), and `/dev/net/tun` TAP / `socketpair` bridge (`tap_bridge.*`).
  - `spi/` & `i2c/`: High-level controller engines with four-state pin resolution and `capture_id_` binding.
  - `control/`: Interactive session supervisor, IPC client/server, and host PTY UART bridge.
  - `worker/`: Process-isolated simulation worker managing child execution, cold restarts, and `pause_on_trigger`.
- **`apps/` (User Applications):**
  - `plsim`: Fast headless CLI simulation runner.
  - `bench`: Interactive SDL3 / Dear ImGui graphical engineering supervisor with real-time **Logic Analyzer** panel, multi-channel `ImDrawList` waveforms, protocol packet inspector table, **Pin / Protocol Fault Injection** controls, **Workspace Presets** management, and **Pmod Peripherals (OLED & ACL)** collapsible panel.
  - `ctl`: Command-line session control utility with `--gem` / `--gem-mode` / `--gem-echo` launch options, `analyzer status|arm|freerun|disarm|clear|dump|decode`, `fault status|inject|clear`, and `workspace save|load` commands.
- **`designs/` (Synthesizable & Behavioral Hardware RTL):**
  - `semantic_top.sv`: Verilated SystemVerilog digital core logic.
  - `vhdl/`: GHDL-synthesized cores, counter debounce modules, and explicit initialization testbenches.
  - `arm/`, `dma/`, `spi/`, `i2c/`: Synthesizable VHDL peripheral wrappers (`lab_axil`, `lab_dma`, `lab_spi`, `lab_i2c`).
- **`plugins/` (Peripheral Device Models):** Strict C11 dynamic plugins conforming to [`include/vzlab/plugin_v1.h`](include/vzlab/plugin_v1.h) (`open_drain`, `rom`, `spi` EEPROM, `i2c` register slave, `pmod_oled` SSD1306 128×32 SPI display, `pmod_acl` ADXL345 dual SPI/I2C accelerometer).
- **`scripts/` & `tools/` (Automation, Builders & Provenance):** `lab.py` (unified lab launch CLI supporting `gem`), `bootstrap*.py` (including `bootstrap_gem.py`), `gem_image.py`, `gem_provenance.py`, `phase4_provenance.py` (Phase 4/5 source-integrity and retained-evidence SHA-256 sealing/verification), and `validate*.py`.
- **`cmake/` & `docs/validation/phase4/` (Modular Build Rules & Sealed Qualification Evidence):** `cmake/Gem.cmake`, `cmake/Pmod.cmake`, `cmake/Phase4Provenance.cmake` (`phase4.source-integrity`, `phase4.retained-evidence`, `test_phase4_provenance`), and retained Phase 4/5 SHA-256 manifests, verbatim CTest logs, and Wayland display diagnostics in `docs/validation/phase4/`.
- **`boards/` & `guest/` (Hardware Descriptions & Firmware):** ZedBoard device tree sources (`hardware.dts`, `guest.dts`, `phase5a/{hardware,guest}.dts`) and guest kernel/initramfs harnesses (`guest/gem/{kernel.config,init.c}`).

---

## 3. Completed Milestone Ledger (Phases 1A – 5C)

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
| **5C** | Phase 4 & Phase 5 Retained Qualification Artifacts & Provenance Sealing | `feat/phase5c-provenance-sealing` (Qualified) | **339 / 339** (`full-release`); **184 / 184** (`vhdl-release`, `vhdl-ubsan`) |

> **Phase 5B Complete (`stable`, PR #20 `33105740`):** Merged to `stable` — **337 / 337** CTests passing in `build/full-release` (**14 / 14** `pmod.*`, **7 / 7** `bench.*` including `bench.pmod-widgets` and `bench.process-link-boundary`, **22 / 22** `gem.*`, 0 warnings on GCC 16.2.1) and **182 / 182** in `build/vhdl-ubsan` (0 warnings / 0 UBSan errors).
> **Phase 5C Qualified (`feat/phase5c-provenance-sealing`):** Native Fedora 44 provenance sealing and full-stack qualification complete across all 3 profiles — **339 / 339** `build/full-release`, **184 / 184** `build/vhdl-release`, **184 / 184** `build/vhdl-ubsan`, and `test_phase4_provenance` (**50** sealed source deliverables + **6** retained qualification artifacts).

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

- **Provenance Tooling & CTest Target:** [`tools/phase4_provenance.py`](tools/phase4_provenance.py) (`seal-sources`, `seal-retained`, `verify-sources`, `verify-retained`) and [`cmake/Phase4Provenance.cmake`](cmake/Phase4Provenance.cmake) register `phase4.source-integrity`, `phase4.retained-evidence`, and custom target `test_phase4_provenance`, validating immutable anchors (`phase-1a-baseline` `9abeea37` and frozen `main`/`origin/main` `eaa59d1e`).
- **Retained Evidence (`docs/validation/phase4/`):** [`source-integrity.json`](docs/validation/phase4/source-integrity.json) seals **50** source files (17 Phase 4A–4C, 22 Phase 5A, 11 Phase 5B) at base commit `33105740e952f2ace2f086be9154e8cbdd368c2d`; [`retained-sha256.json`](docs/validation/phase4/retained-sha256.json) seals **6** retained artifacts ([`qualification-summary.md`](docs/validation/phase4/qualification-summary.md), `source-integrity.json`, verbatim CTest logs for `full-release`/`vhdl-release`/`vhdl-ubsan`, and Wayland OpenGL 4.6 `logs/display-diagnostics.log`).
- **Native Fedora 44 Qualification:** **339 / 339** `build/full-release` (82.36s, 0 warnings), **184 / 184** `build/vhdl-release` (5.94s, 0 warnings), **184 / 184** `build/vhdl-ubsan` (6.45s, 0 warnings, 0 UBSan errors), and `test_phase4_provenance` exit 0.

---

## 7. 5-Line Quickstart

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
