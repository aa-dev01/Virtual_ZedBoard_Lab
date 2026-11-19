# Virtual ZedBoard Lab — Milestone & Progress Ledger

## 1. Current Baseline (Phase 5A: Zynq GEM0/GEM1 & Host TAP/TUN Emulation)

- **Integration Baseline:** `stable` at commit `17cfd2f76f960818c8743d5e8afe301c6c7b9c1e` (PR #18, incorporating PR #16 `19f4c63ee7f59ad7201b15b927d753444d698af4` Phase 4C and PR #17 `26335556` Gemini 4 Hydrogen subagent upgrade & Phase 5 roadmap).
- **Active Feature Branch:** `feat/phase5a-gem-tap` (carrying Slices 5A.1–5A.5 implementation, subagent frontmatter tool restoration `ef175ae3`, Native Fedora 44 qualification fixes, and documentation handoff).
- **Subagent & Review Configuration:** Delegating via `AGENTS.md` to **Gemini 4 Neon (High)** (`Model='inherit'` for `invoke_subagent`, `model='gemini-4-neon-high'` for `swarm` workers) with converter-supported YAML frontmatter tool names in `.agents/agents/*.md` (`model:` key omitted; `subagent: true`, `mainAgent: false`), plus **CodeRabbit plugin** (`coderabbit` CLI `review --agent` / `code-reviewer`) verification in Phase 5.
- **Verification Coverage:**
  - **Qualified `stable` Baseline (Phase 4C):** **300 / 300** full CTests passing across presets (including Phase 4B protocol decoders/waveforms, Phase 4C fault injection and workspace presets, and all 10 build-provenance seals); **140 / 140** PL-only tests passing; **38 / 38** UBSan tests passing (0 runtime diagnostics).
  - **Phase 5A Native Fedora 44 Qualification (`feat/phase5a-gem-tap`):**
    - **`build/full-release`** (all `VZLAB_*=ON`, `-std=c++20 -Wall -Wextra -Wpedantic -Werror`): **322 / 322** CTests passing (100% on first `-j4` run, 0 C/C++ warnings on GCC 16.2.1), including **22 / 22** `gem.*` tests (`gem.dma-rx-multi-bd-split`, `gem.dma-tx-inflight-abort`, `gem.build-provenance`, `gem.linux-probe-macb`, `gem.linux-ping-loopback` passing with `eth0`/`eth1` up and `rtt_us=69`).
    - **`build/vhdl-ubsan`** (`vhdl-ubsan` preset): **167 / 167** CTests passing (0 C/C++ warnings, 0 UBSan runtime errors), including **19 / 19** `gem.*` tests and **18 / 18** `vhdl.*` tests.
  - **Phase 5A Cloud VM Verification (Historical, `feat/phase5a-gem-tap`):** **17 / 17** GEM SystemC/TLM CTests passing in both `build/gem-release` and `build/gem-ubsan` (`-std=c++20 -Wall -Wextra -Wpedantic -Werror`), Valgrind leak/FD clean, `cppcheck` clean, plus Python/C11/C++20 syntax checks.
- **Environment & Qualification Evidence:**
  - Native Fedora 44 (`x86_64`, GCC `16.2.1`, `arm-none-eabi-gcc` `15.2.0`, Wayland + XWayland, `/dev/net/tun` present); all 7 `scripts/bootstrap*.py` installers completed and verified (`--verify-only`).
  - `stable` baseline qualified on Fedora 44 WSL 3.0.3.0 (kernel 6.18.54.1, GCC 16.2.1, Ninja 1.13.2); live desktop X11 probe validated on `D3D12 (NVIDIA GeForce RTX 5070 Laptop GPU)` (`OpenGL 4.6 Core Profile`).
  - Earlier Phase 5A unit/TLM verification executed in Antigravity Cloud VM (CMake `4.4.5`, GCC `12.2.0`, SystemC `3.0.2`).
- **Immutable Roots:** Tag `phase-1a-baseline` (`9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`) and frozen `main` history (`eaa59d1e8deadf3c87472f0b75520dc30209f7dc`) remain preserved.

---

## 2. Chronological Milestone Ledger (Phases 1A – 4C)

### Phase 1A: Headless C++20 / SystemC Core & Verilator Fast Path
- **Commit:** Merged via PR #1 (`7629b16766941c55e89aaab6cc56760a8d909fdc`) from approved head `65cf590c`. Tagged `phase-1a-baseline` (`9abeea37`).
- **Test Results:** 48 / 48 full CTests passing.
- **Measured Throughput (100k cycles @ 100 MHz):**
  - Capture disabled: **580,167 cycles/s** (0.005802 simulated s / wall s).
  - Raw capture enabled: **213,051 cycles/s** (0.002131 simulated s / wall s).

### Phase 1B: GHDL VHDL Synthesis & Public C11 Device Plugins
- **Commit:** PR #2 merge `4c6b7b018a2486cdd7e492904a81afc4881d0353` (head `68b06d5e`); PR #3 merge `954f0a06c24150e614d0d9804f65b625a57e1664` (timer-retirement follow-up head `438c3c7b`).
- **Test Results:** 89 / 89 CTests passing.
- **Measured VHDL Fast-Path Throughput:**
  - Capture disabled: **1,087,562 cycles/s** (0.010876 simulated s / wall s).
  - Raw capture enabled: **316,079 cycles/s** (0.003161 simulated s / wall s).

### Phase 1C: Native ImGui Bench & Shared-Memory Supervisor
- **Commit:** Merged into integration baseline with 108 / 108 full CTests passing.
- **Deliverables:** SDL3 / Dear ImGui desktop supervisor, process-isolated simulation worker, shared-memory IPC, and interactive stepping controls.

### Phase 2A: ARM Cortex-A9 Bringup via QEMU Remote-Port
- **Commit:** PR #4 merge `75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4` (approved head `68394337f3d8b86c391a4278fd4460680526144f`).
- **Test Results:** 130 / 130 full CTests; 87 / 87 PL-only tests.
- **Deliverables:** Direct-entry bare-metal ARM firmware, reset-patched AXI-Lite bridge (`lab_axil.vhd`), Remote-Port TLM initiator, and direct GDB debugging.

### Phase 2B: Linux UIO Guest Bringup & Remote-Port Fabric
- **Commit:** PR #5 merge `3b2b8d3859e44fc624728bae76fb0f28e7ac995d` (approved head `212b6d9a8935643625228b9dd703048493b8af3b`).
- **Test Results:** 144 / 144 full CTests; 91 / 91 PL-only tests.
- **Deliverables:** Minimal Linux kernel booting static musl PID1, UIO register mapping, 8 repeated IRQs, and direct GDB breakpoint receipts.

### Phase 2C: Coherent Buffer DMA Controller
- **Commit:** PR #7 merge `1d8cd735fdda483c45a85aeb1bcc7777ae853471` (approved head `523c9bdcb93cf1ef42b73245604f98cb33d7b68e`).
- **Test Results:** 180 / 180 full CTests; 91 / 91 PL-only tests.
- **Deliverables:** Bounded DDR scatter-gather DMA engine (`lab_dma.vhd`), Linux DMA-API coherent buffer driver, same-edge R1 cancellation fix, and 190 bound implementation inputs.

### Phase 2D: Dual-Core ARM Cortex-A9 SMP Emulation
- **Commit:** PR #8 merge `7e12833242e72d33d0a18d5548c751e5e9c89db3` (approved head `25022a233ec5e40d3fe33a33e3051f0cef27c2a6`).
- **Test Results:** 191 / 191 full CTests; 91 / 91 PL-only tests.
- **Deliverables:** Pinned QEMU PSCI secondary CPU boot, concurrent MMIO verification, serialized DMA jobs across cores, and 209 bound implementation inputs.

### Phase 3A: Host PTY Linux UART Endpoint
- **Commit:** PR #9 merge `2e961a81c1eb71ec639942a3117850ddf17bb417` (approved head `a941cdd18e04df905fc90b40cdbe00500b89eb4b`).
- **Test Results:** 209 / 209 full CTests; 97 / 97 PL-only tests.
- **Deliverables:** Bounded session-owned raw Linux pseudoterminal (`/dev/pts/*`), terminal mirror, backpressure queueing, and 221 bound implementation inputs.

### Phase 3B: SPI Master Controller & EEPROM Device Plugin
- **Commit:** PR #10 merge `fca5cef9042fdb0af5b79a8970933a9d3717dd7d` (approved head `48043e1061a80bf813c30f08d28f85ea64012462`).
- **Test Results:** 233 / 233 full CTests; 97 / 97 PL-only tests.
- **Deliverables:** Mode-0 synthesizable SPI master (`lab_spi.vhd`), four-state central pin resolver, public C11 256-byte EEPROM plugin, R1 1 MiB strict quota cap, and 250 bound inputs.

### Phase 3C: I2C Controller & Register Device Plugin
- **Commit:** PR #11 merge `588f1994746fcd8d246ff4af300426ab3f3277fd` (approved head `c39a08be6250f6f3d5517721affb5dd6a4dc69ec`).
- **Test Results:** 236 / 236 full CTests; 97 / 97 PL-only tests.
- **Deliverables:** Synthesizable I2C master (`lab_i2c.vhd`), open-drain SCL/SDA resolution, clock stretching, repeated START/STOP, public C11 register slave, and 272 bound inputs.

### Phase 3D: Unified Lab Launch Workflow (`lab.py`) & Profile Hardening
- **Commit:** PR #12 merge `89da920509f16d22fd43db0ae709687989c7d3c3` (approved head `d485d9fa77db17e0def94e61b5bc059aed8aaebc`).
- **Test Results:** 283 / 283 full CTests; 112 / 112 PL-only tests; 44 / 44 UP-headless I2C tests.
- **Deliverables:** Unified foreground CLI launcher (`scripts/lab.py`), automatic display/headless diagnosis, preflight sanity checks, WSL 3 D3D12/X11 rendering verification, and 280 bound inputs.

### Phase 4A: Bounded Shared-Memory Raw-Event Capture Ring & Trigger Engine
- **Commit / Branch:** `feat/raw-event-analyzer` prepared for PR #14.
- **Test Results:** **290 / 290** full CTests (100%, including 7 new `analyzer.*` suites and 8 build-provenance seals); **140 / 140** PL-only tests; **48 / 48** UBSan tests; live X11 probe rendered 3 frames on `D3D12 (NVIDIA GeForce RTX 5070 Laptop GPU)` (`OpenGL 4.6 Core Profile`).
- **Deliverables:**
  - 1 MiB zero-copy shared-memory seqlock raw-event capture ring (`AnalyzerRegion` in IPC layout v9, 8,192 x 128B `EventSlot`, `sizeof(Header) == 80`, `analyzer_offset`).
  - Canonical 32-channel net registry (`0..20` PL nets, `21..26` PS/MIO SPI0 and I2C0) with invariant `Net::capture_id_`.
  - Deterministic four-state trigger engine (`rising_edge` 0->1 only, `falling_edge` 1->0 only, `any_edge`, `value_eq`, `has_unknown_x`, `has_high_z`) on canonically ordered batches.
  - Cross-net level qualifiers with same-delta pre-update resolution, post-trigger acquisition window freeze, and buffer overflow drop accounting.
  - Settled delta boundary `pause_on_trigger` for PL workers (explicitly rejected with `Status::invalid` in ARM worker while capture freeze remains active).
  - CLI control subcommands: `vzlabctl analyzer status|arm|freerun|disarm|clear|dump`.
  - Dear ImGui **Logic Analyzer** bench panel with color-coded status badges, trigger hit readout, event counters, controls, and scrolling event table.
  - New source/test files: `src/trace/analyzer.hpp`, `src/trace/analyzer.cpp`, `tests/analyzer_tests.cpp`, [`docs/PHASE4A.md`](PHASE4A.md).

### Phase 4B: Clean-Room C++20 0/1/X/Z Protocol Decoders & Multi-Resolution ImDrawList Digital Waveforms
- **Commit:** Merged via PR #15 (`e5d193eb0c96c4a5c531a7f453aeb30d47d4db51` / `e5d193eb`) from approved head `e4d5dfb8`.
- **Test Results:** **295 / 295** full CTests passing (100%, including 4 `decoder.*` suites, `bench.waveform-pyramid`, and all 10 build-provenance seals); 31 / 31 PL-only targeted tests; 32 / 32 UBSan targeted tests.
- **Deliverables:**
  - Zero-allocation C++20 four-state protocol decoders in `src/trace/decoder.hpp` and `src/trace/decoder.cpp`:
    - SPI Mode 0/cpol/cpha decoder with CS# frame boundaries, partial-byte detection, and SCLK/CS#/MOSI/MISO X/Z hazard flagging.
    - I2C 7-bit addressing decoder with open-drain pull-up mapping (`treat_z_as_high`), START/REPEATED_START/STOP detection, 9th-clock ACK/NACK verification, bus X contention detection, and mid-byte unexpected STOP detection.
    - UART 8N1 piecewise-constant timeline decoder with falling-edge start-bit qualification, mid-bit sample centering, stop-bit framing error verification, and X/Z hazard tracking.
  - Multi-resolution waveform pyramid engine in `src/bench/waveform.hpp`:
    - Linear-time column summarizer with 0/1/X/Z state bitmasks, transition envelope counts, and trigger marker flags.
    - $O(W)$ pairwise LOD pyramid merging across mipmap levels.
  - Interactive Dear ImGui desktop bench integration in `apps/bench/main.cpp`:
    - Multi-channel `ImDrawList` digital waveform canvas rendering low/high rails, orange mid-rail Z lines, red hatched X hazard boxes, transition envelope blocks, and vertical trigger lines.
    - Zoom/span controls, LOD level selector, protocol decoder ribbon, and interactive `Decoded Protocol Frames` table.
  - CLI decoder integration in `apps/ctl/main.cpp`:
    - `vzlabctl analyzer decode <spi|i2c|uart> [--limit N] [--baud B] [--rx-net NET] [--csv]`.
  - Comprehensive unit test suites in `tests/decoder_tests.cpp` and `tests/bench_controls.cpp`.
  - Full specification and qualification report: [`docs/PHASE4B.md`](PHASE4B.md).

### Phase 4C: Composable Multi-Peripheral Session Manifests, Saved Workspace Presets & General Pin/Protocol Fault Injection
- **Commit:** Merged via PR #16 (`19f4c63ee7f59ad7201b15b927d753444d698af4`) from approved head `a722fcef`.
- **Test Results:** **300 / 300** full CTests passing (100%, including 5 new `fault.*` / `workspace.*` suites and all 10 build-provenance seals); 7 / 7 PL-only targeted tests; 38 / 38 UBSan targeted tests; live X11 probe rendered 3 frames on `D3D12 (NVIDIA GeForce RTX 5070 Laptop GPU)` (`OpenGL 4.6 Core Profile`).
- **Deliverables:**
  - IPC layout version 10 with general pin/protocol fault injection commands (`Op::fault_inject`, `Op::fault_clear`), four-state fault kinds (`stuck_0`, `stuck_1`, `force_x`, `open_z`, `invert`), and live reflection in `AnalyzerStatus` (`status_seq`, `net_fault_mask[32]`, `sizeof(AnalyzerStatus) == 448`, `sizeof(AnalyzerStatusSlot) == 512`).
  - Simulation netlist integration across all 27 canonical signal channels (`0..20` PL nets, `21..25` SPI0 nets, and `10, 11, 26` I2C0 nets) with contention counter increment and diagnostic event reporting.
  - Zero-dependency recursive descent workspace JSON serializer and strict validator parser (`WorkspaceConfig`, `schema_version = 1`, `PeripheralAttachment`, `FaultPresetEntry`) with atomic temporary-file-and-rename persistence (`save_workspace_file` / `load_workspace_file`).
  - CLI commands in `vzlabctl`: `fault status|inject|clear` and `workspace save|load <path.json>`.
  - Desktop supervisor integration in `vzlab-bench`: `--workspace <path.json>` startup preloading, **Pin / Protocol Fault Injection** panel with live fault status badge, and **Workspace Presets** panel for runtime manifest save and restore.
  - Comprehensive unit test suites in `tests/phase4c_tests.cpp`.
  - Full specification and qualification report: [`docs/PHASE4C.md`](PHASE4C.md).

---

## 3. Phase 4 Milestone Suite Completion

With Phase 4C implemented and verified, the full Phase 4 hardware debugging suite is complete:
- **Phase 4A:** 1 MiB zero-copy shared-memory seqlock raw-event capture ring (`AnalyzerRegion`, IPC layout v9) and deterministic 4-state trigger engine with cross-net qualifiers.
- **Phase 4B:** Clean-room zero-dependency C++20 protocol decoders (SPI Mode 0, I2C 7-bit, UART 8N1) and multi-resolution `ImDrawList` digital waveforms. Merged via PR #15 (`e5d193eb`).
- **Phase 4C:** IPC v10 general pin/protocol fault injection, saved workspace presets, and composable multi-peripheral manifests. Merged via PR #16 (`19f4c63ee7f59ad7201b15b927d753444d698af4`).
- **Baseline Established:** **300 / 300** passing CTests with zero regressions across headless, PL-only, and ARM SMP profiles.

---

## 4. Current Work: Subagent Configuration & Phase 5A Implementation

### Subagent Model Upgrade & Frontmatter Tool Alignment (`PR #17` / `PR #18`)
- Orchestrator rules and subagent configuration files updated to target **Gemini 4 Hydrogen** with converter-supported YAML frontmatter tool names:
  - `AGENTS.md`: Updated delegation rules to pass `Model='inherit'` for `invoke_subagent` (inheriting Gemini 4 Hydrogen when selected) and `model='gemini-4-hydrogen-high'` for `swarm` workers.
  - `.agents/agents/codebase-scout.md`: Omitted `model:` YAML frontmatter key (preventing `INVALID_ARGUMENT` code 400), preserved `subagent: true` / `mainAgent: false`, and restored read-only converter-supported tools (`view_file`, `grep_search`, `find_by_name`, `list_dir`).
  - `.agents/agents/flash-worker.md`: Omitted `model:` YAML frontmatter key, preserved `subagent: true` / `mainAgent: false`, and restored converter-supported tools (`view_file`, `replace_file_content`, `write_to_file`, `run_command`).
  - `.agents/agents/repo-cleaner.md`: Omitted `model:` YAML frontmatter key, preserved `subagent: true` / `mainAgent: false`, and restored converter-supported tools (`view_file`, `replace_file_content`, `write_to_file`, `run_command`).
- Merged PR #17 (`26335556`) and PR #18 (`17cfd2f7` from `fix/cloud-agent-frontmatter`) into `stable`; converter-supported tool names restored in commit `ef175ae3` on `feat/phase5a-gem-tap`.
- Updated `AGENTS.md` on `feat/phase5a-gem-tap` to target **Gemini 4 Neon (High)** (`Model='inherit'` for `invoke_subagent`, `model='gemini-4-neon-high'` for `swarm` workers) and require **CodeRabbit plugin** (`coderabbit` CLI `review --agent` / `code-reviewer`) verification in Phase 5 prior to committing or finalizing a PR.

### Phase 5A Implementation: Zynq GEM0/GEM1 & Host TAP/TUN Bridge (`feat/phase5a-gem-tap`)
- **Core TLM-2.0 Peripheral, PHY & DMA Engine (`src/gem/`):**
  - Implemented `CadenceGem` (`src/gem/cadence_gem.hpp`, `src/gem/cadence_gem.cpp`, `src/gem/gem_regs.hpp`) for **GEM0** (`0xE000B000`, `4 KiB`, GIC SPI #22 / IRQ 54, PHY `0`) and **GEM1** (`0xE000C000`, `4 KiB`, GIC SPI #45 / IRQ 77, PHY `7`).
  - Implemented IEEE 802.3 Clause 22 **Marvell 88E1512 MDIO PHY** (`src/gem/phy_88e1512.hpp`, OUI `0x0141`, Model `0x0DD1`).
  - Implemented **scatter-gather RX/TX Buffer Descriptor (BD) ring DMA** (`src/gem/gem_dma.hpp`) bounded to the `128 MiB` DDR range (`0x00000000 - 0x07FFFFFF`), supporting multi-fragment TX frames, `WRAP`, `USED`, `BUFFNA`, `RCOMP`/`TXCOMP` completion interrupts, and out-of-bounds `HRESP` faults.
- **TAP/Socketpair Bridge & TLM Interconnect (`src/gem/tap_bridge.*`, `src/gem/gem_bus.hpp`):**
  - Implemented `TapBridge` (`src/gem/tap_bridge.hpp`, `src/gem/tap_bridge.cpp`) with `/dev/net/tun` `tap-vz0` (`IFF_TAP | IFF_NO_PI`), `VZLAB_TAP_DEV` override, non-blocking `O_NONBLOCK` + `epoll`, automatic unprivileged `AF_UNIX` `socketpair` fallback, `LoopbackSwitch`, and `EchoResponder` (ARP RFC 826 + ICMPv4 Echo RFC 792).
  - Implemented `DdrBus` (multi-passthrough TLM bus combining DMA, GEM0, and GEM1 initiators) and `GemMmioWindow` (MMIO address translator for Remote-Port masters).
- **ARM Platform, Worker & CLI Supervisor Wiring (`src/arm/`, `src/control/`, `apps/ctl/`, `scripts/`):**
  - Integrated GEM0/GEM1 Remote-Port devices (channels 12/13/14), `DdrBus`, `Platform::gem_service_loop`, and `worker_main` single-thread `poll()` multiplexing (`src/arm/platform.{hpp,cpp}`, `src/arm/worker.cpp`).
  - Added `ctl` `--gem`, `--gem-mode <auto|tap|socketpair|switch>`, and `--gem-echo` flags across `apps/ctl/main.cpp`, `apps/ctl/launch_info.hpp`, `src/control/arm_pair.{hpp,cpp}`, `src/control/supervisor.cpp`, and `scripts/lab.py`.
- **Device Trees, Guest Firmware, Build & Provenance (`boards/`, `guest/`, `cmake/`, `tools/`, `scripts/`):**
  - Added `boards/zedboard/phase5a/{hardware,guest}.dts`, `guest/gem/{kernel.config,init.c}`, `scripts/bootstrap_gem.py`, `tools/gem_{image,provenance}.py`, `cmake/Gem.cmake`, `CMakeLists.txt` wiring, and `tests/gem/{CMakeLists.txt,integration.py,test_gem_*.cpp}`.
- **Qualification & PR #19 CodeRabbit Hardening Fixes (`feat/phase5a-gem-tap`):**
  - `guest/gem/init.c`: Added `poll(NULL, 0, timeout)`-based `sleep_ms()` helper and 5 s monotonic `eth0` carrier deadline (fixing `ENOSYS` from `nanosleep`/`usleep` on `allnoconfig` kernel without `CONFIG_COMPAT_32BIT_TIME`).
  - `src/gem/cadence_gem.cpp` & `tests/gem/test_gem_regs.cpp`: Gated `CadenceGem::raise_irq_bits()` on `~imr_` (matching UG585 / QEMU `gem_set_isr()` to fix Linux `macb_interrupt()` hard-IRQ spin on masked `ISR.MFD`), added `NWCTRL.TXEN` `1 -> 0` TX BD pointer reset, and added a `macb_interrupt()` MDIO-masked regression test.
  - `src/arm/worker.cpp` & `src/gem/cadence_gem.hpp`: Added `has_pending_work()` liveness guard so admitted RX frames and pending GEM DMA never stall in `poll(..., -1)` while `rp.waiting == true`.
  - `src/gem/cadence_gem.{hpp,cpp}`: Added monotonic `reset_gen_` / `tx_gen_` / `rx_gen_` / `tx_start_gen_` abort checks after every blocking DMA call (aborting in-flight DMA cleanly across reset pulses, `TXEN` clear, and `RXEN` clear/re-enable without clobbering post-reset state or a re-armed `TXSTART`), plus UG585 `THALT` post-frame halt semantics and `reset_released()` gating on `has_pending_work()`.
  - `src/gem/gem_regs.hpp` & `src/gem/cadence_gem.cpp`: Implemented `DMACFG.DRBS` + `NWCFG.RBOF` multi-descriptor RX DMA splitting with atomic `BUFFNA` drop on insufficient free BDs.
  - `cmake/Gem.cmake` & `tests/gem/test_gem_dma.cpp`: Added 2 registered GEM DMA regression CTests (`gem.dma-rx-multi-bd-split`, `gem.dma-tx-inflight-abort`).
- **Exact Verification Boundary:**
  - **Native Fedora 44 Qualification** (`x86_64`, GCC `16.2.1`, `arm-none-eabi-gcc` `15.2.0`, Wayland + XWayland, `/dev/net/tun` present; all 7 `scripts/bootstrap*.py` installers completed and verified via `--verify-only`):
    - **`build/full-release`** (all `VZLAB_*=ON`, `-std=c++20 -Wall -Wextra -Wpedantic -Werror`): **322 / 322** CTests passing (100% on first `-j4` run, 0 C/C++ warnings on GCC 16.2.1), including **22 / 22** `gem.*` tests (`gem.dma-rx-multi-bd-split`, `gem.dma-tx-inflight-abort`, `gem.build-provenance`, `gem.linux-probe-macb`, `gem.linux-ping-loopback` passing with `eth0`/`eth1` up and `rtt_us=69`).
    - **`build/vhdl-ubsan`** (`vhdl-ubsan` preset): **167 / 167** CTests passing (0 C/C++ warnings, 0 UBSan runtime errors), including **19 / 19** `gem.*` tests and **18 / 18** `vhdl.*` tests.
  - **Verified in Cloud VM (Historical)** (CMake `4.4.5`, GCC `12.2.0`, SystemC `3.0.2`):
    - **17 / 17** GEM SystemC/TLM CTests passing in both `build/gem-release` and `build/gem-ubsan` (`-std=c++20 -Wall -Wextra -Wpedantic -Werror`: `gem.regs-*`, `gem.mdio-*`, `gem.dma-*`, `gem.irq-assertion-clear`, `gem.tap-*`, `gem.platform-mmio-irq`).
    - Valgrind leak/FD clean and `cppcheck` clean.
    - Python/C11/C++20 syntax checks passing on `scripts/bootstrap_gem.py`, `tools/gem_*.py`, `tests/gem/integration.py`, `guest/gem/init.c`, `src/control/*.cpp`, and `apps/ctl/main.cpp`.

### Phase 5 Remaining Roadmap (`docs/PHASE5.md`)
- **Phase 5B:** Pmod header multiplexer (JA/JB/JC/JD), Digilent Pmod OLED (SPI) & Pmod ACL (I2C/SPI) C11 plugins.
- **Phase 5C:** Phase 4 & Phase 5 retained qualification artifacts & provenance sealing.


