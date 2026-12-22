# Virtual ZedBoard Lab — Milestone & Progress Ledger

## Speed, analyzer relay fix and smaller tooling

Measured on a 4-core cloud VM with `studio-release`, unlimited pacing, medians of three runs (about ±20 % noise):

| Case | Before | After |
|---|---|---|
| Default model | 0.16 Mcyc/s | 3.5 Mcyc/s (about 20x) |
| User LED design, analyzer armed | 0.29 Mcyc/s | 1.0 Mcyc/s (about 3.5x) |
| User VGA + SSD design, analyzer armed | 0.32 Mcyc/s | 0.9 Mcyc/s (about 2.8x) |
| User designs on the fast path | 1,500 and 50 Mcyc/s | unchanged |

- `Session` batches the built-in fixture with the same delta cycles as the kernel. `batch.*` compares every net, on random inputs, against the event-driven run.
- The event-driven path adapts its step size, follows the pacing setting and publishes at 60 to 120 Hz instead of on every loop. Pause on trigger stops on the edge that fires.
- An analyzer that is disarmed or has captured is detached from the nets. Because of that `total_events` does not count while disarmed, and `dropped_after_freeze` stops soon after the capture is complete.
- Fixed: the supervisor relayed a paused snapshot before the analyzer status and events that explain it. `analyzer.pl-worker-pause-on-trigger` failed in about half of the runs because of this.
- Fixed: `vga.seqlock` counted attempts instead of time and could give up after 80 ms.
- Fixed: `vzlabctl workspace save` could fail on a running session because it tried to read a snapshot only once.
- `tools/phase_provenance.py` replaces three near-identical tools. The user RTL shims are C++ in `src/model/user_shim_*.hpp`, and `tools/user_rtl.py` shrank from 4,504 to 2,744 lines.
- Known limit: `Analyzer::ingest_batch` copies the state of all nets twice per delta. The file is part of the Phase 4 seal, so it was left alone.

## Linux download, student guide and license

`packaging/build.sh` builds a relocatable download of the PL profile (`VZLAB_PORTABLE`), and `packaging/smoke.sh` tries it in clean Ubuntu, Debian and Fedora containers. New: `docs/STUDENT_GUIDE.md` and `README.de.md` in German and English, the MIT license and `THIRD_PARTY.md`. Fixed: VHDL designs failed when a folder or file name held a non-ASCII character such as `Ü`. New tests: `launch.installed-path`, `launch.download-start-script`.

## Studio redesign (PR #58)

Larger adjustable text, a new deck, top bar, Scope, Inspector and help, slate and gold themes, and opening Vivado or HDL projects from the app. The 3D board model is unchanged. Details: [`STUDIO_REDESIGN.md`](STUDIO_REDESIGN.md). New tests: `bench3d.studio-settings`, `bench3d.project-launcher`, `linux.console-resume-confirmation`.

Also fixed: starting an ARM session could end it after 500 ms on a busy machine, because the supervisor waited for the QMP return of `cont` while QEMU waited for the paused PL worker. The `RESUME` event now confirms the start.

Verified: 438 / 438 `full-release` and 273 / 273 `vhdl-ubsan` at `b84c9ac3`.

## Vivado project import (PR #57)

The launcher and user RTL builder accept unpacked and archived Vivado projects. The `user_rtl.vivado` regression uses temporary projects to cover source selection, library handling, XDC merging, cache invalidation, archive rejection and a headless PL session.

## Core instrumentation (PR 3a, landed as PR #54)

This separates worker event ordinals from peer ring positions, consumes manual trigger pauses before acknowledgment, and isolates failed client handshakes. Regression coverage lives in the IPC, launcher, user RTL and Studio binding suites. The Phase 4 analyzer fixture remains sealed. Studio cycle-step controls are deferred to PR 3b.

## 1. Earlier Baseline (Phases 1A–7.5 & Studio UI Slices 1–4 Landed on `stable @ 190265cc`)

- **Integration Baseline:** `stable` at commit `190265cc` (PRs #46–#50 merging Phase 7.5 and Studio UI Slices 1–4 on top of Phase 7 M4c `7a1ce32e` / PR #45, Phase 6 M4 `0d0ac3f6` / PR #30, and Phase 4/5 `adb773ad` / PR #21).
- **Latest Landed Milestones on `stable` (`190265cc`):**
  - **Phase 7.5 (PR #46 `ac9b1f39`):** 100+ MHz Real-Time PL Fast-Path Engine (`vzlab_model_batch_entry_v1`, 4-tier `user-rtl-v2`, `ClockReset::park()`, bulk `VgaCapture`, `kOpSimPacingSet`, RTX 5070 GLX PRIME offload `--gpu`, `--init-zero`, `--pacing`, Vivado `library tzlib;` sanitization, historical Phase 7 provenance pin `7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a`). See [`docs/benchmarks/phase75-realtime-100mhz-pl.md`](benchmarks/phase75-realtime-100mhz-pl.md).
  - **Studio UI Slices 1–4 (PRs #47–#50 `f66bfc54`..`190265cc`):** Native HiDPI & WCAG 1.4.11 contrast (`PR #47`), board-first `Bench | Scope | Video` workspaces & Keymap v2 (`PR #48`), tactile Hardware Deck, onboarding & smart analyzer lanes (`PR #49`), and live 3D XDC AR pin labels & bus brackets, client-side slow-motion clock (`0.5/2/10/100 Hz`), tri-surface `HighlightBus`, and cause-and-effect scope markers (`PR #50`).
- **Subagent & Review Configuration:** Multi-model delegation via [`AGENTS.md`](../AGENTS.md) — `antigravity`-only routing across **Gemini 4 Neon** (architecture, scouting, review), **Gemini 4 Hydrogen** (routine implementation, build/test loops, git/PR ops, docs sync), and selective **Wise-Owl Claude Opus 5.5** (serious architectural, concurrency/timing, or visual/screenshot UI critiques with critical evaluation/pushback), plus **CodeRabbit** (`coderabbit` CLI `review --agent` + `.coderabbit.yaml` via PR #43 `1d51a967`) and GitHub Issue tracking (`docs/agents/{issue-tracker,triage-labels,domain}.md`).
- **Verification Coverage:**
  - **Qualified `stable` Baseline (Phase 6 M4, PR #30 `0d0ac3f6` → Phase 7 M4b, PR #44 `0a9a5678`):** Phases 1A–6 M4 sealed cleanly (**360** `full-release`, **202** `vhdl-ubsan`; historical Phase 6 sources verified against `0d0ac3f6` via `git cat-file blob`); Phase 7 M0a–M4b landed via PRs #37–#44.
  - **Phase 7.5 Verification (`perf/phase75-realtime-100mhz-pl`, clean `PATH=/usr/bin:/bin:/usr/local/bin` without `ccache`, C++20/C11 `-Wall -Wextra -Wpedantic -Werror`, 0 warnings):** **`build/full-release`** **113 / 113** passing, **`build/vhdl-ubsan`** **107 / 107** passing (0 UBSan runtime errors, plus user-RTL `.so` under `-fsanitize=undefined` 0 errors), post-doc `ctest -R '^phase(4|6|7)\.'` **6 / 6** passing on both profiles, **0** CodeRabbit findings across all 26 implementation files, and **`1,648.22 Mcyc/s`** (`1,819×` vs. `0.906 Mcyc/s` legacy `7a1ce32e`) / **`99.99 MHz`** `1× RT` live IPC throughput on `teiler_zaehler_top` ([benchmark showcase](benchmarks/phase75-realtime-100mhz-pl.md)).
  - **Phase 7 Milestone M4c (`stable` @ `7a1ce32e`, PR #45, clean `PATH=/usr/bin:/bin:/usr/local/bin` without `ccache`, C++20/C11 `-Wall -Wextra -Wpedantic -Werror`, 0 warnings):**
    - **Pre-seal `-j4` parallel-safe CTest (`-E '^phase7\.retained-evidence$'`):** **`build/full-release`** **406 / 406 passed** (`256.89 s`, including **23** `bench3d.*`, **23** `vga.*`, **4** `pmod_ssd.*`, **7** `user_rtl.*`, **5** `user_fw.*`), **`build/vhdl-ubsan`** **242 / 242 passed** (`126.11 s`, 0 UBSan runtime errors, including **19** headless `bench3d.*`, **22** `vga.*`, **4** `pmod_ssd.*`, **7** `user_rtl.*`, **1** `user_fw.*`).
    - **Post-seal verification (after `seal-retained`, registered totals **407** `full-release` / **243** `vhdl-ubsan`):** `ctest -R '^phase(4|6|7)\.'` **6 / 6 passed** on both `build/full-release` (`0.26 s`) and `build/vhdl-ubsan` (`0.25 s`, 0 UBSan errors).
    - **Triple Provenance Gates:** `phase4.source-integrity` (**50** files, **0** overlap) + `phase4.retained-evidence` (**6** artifacts), `phase6.source-integrity` (**26** files verified at `0d0ac3f61568`) + `phase6.retained-evidence` (**5** artifacts), and `phase7.source-integrity` (**96** sealed Phase 7 M0a–M4c files, **0** Phase 4 overlap) + `phase7.retained-evidence` (**5** retained artifacts under `docs/validation/phase7/`).
    - **Live GPU Native `--screenshot` Probe:** Four `1440×900` RGBA8 captures (`phase7_seal_demo_dark.png`, `phase7_seal_demo_light.png`, `phase7_seal_live_vga160.png` with measured active VGA bounding box `480×360` at `3.00×` integer scale, `phase7_seal_live_novga_light.png`; `AMD Radeon 860M Graphics`, 4× MSAA, FreeType-light, `0600` mode, clean `pgrep -a vzlab`) verified in [`docs/validation/phase7/logs/gpu-screenshot-probe.log`](validation/phase7/logs/gpu-screenshot-probe.log).
- **Environment & Qualification Evidence:**
  - Native Fedora 44 (`x86_64`, kernel `7.3.3-200.fc44.x86_64`, GCC `16.2.1`, `arm-none-eabi-gcc` `15.2.0`, CMake `4.3.0`, Ninja `1.13.2`, Wayland OpenGL 4.6 Mesa `AMD Radeon 860M Graphics`, `/dev/net/tun`); all `scripts/bootstrap*.py` installers completed and verified (`--verify-only`).
  - Retained provenance manifests, verbatim CTest logs, and diagnostics live in [`docs/validation/phase4/`](validation/phase4/qualification-summary.md), [`docs/validation/phase6/`](validation/phase6/qualification-summary.md), and [`docs/validation/phase7/`](validation/phase7/qualification-summary.md).
- **Immutable Roots:** Tag `phase-1a-baseline` (`9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`) and frozen `main` history (`eaa59d1e8deadf3c87472f0b75520dc30209f7dc`) remain preserved and cryptographically verified by `phase4.retained-evidence`, `phase6.retained-evidence`, and `phase7.retained-evidence`.

---

## 2. Chronological Milestone Ledger (Phases 1A – 5B)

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

### Phase 5A: Zynq GEM0/GEM1 & Host TAP/TUN Emulation
- **Commit:** Merged via PR #19 (`20c6d4db1ff5950e40247fd11bd52c924821af35` / `20c6d4db`) from approved head `fef4155e` (incorporating PR #17 `26335556` and PR #18 `17cfd2f7` subagent frontmatter alignment, plus Gemini 4 Neon & CodeRabbit workflow updates in `AGENTS.md`).
- **Test Results:** **322 / 322** `build/full-release` CTests passing (100% on first `-j4` run, 0 warnings on GCC 16.2.1; includes **22 / 22** `gem.*` tests with `gem.dma-rx-multi-bd-split`, `gem.dma-tx-inflight-abort`, `gem.build-provenance`, `gem.linux-probe-macb`, and `gem.linux-ping-loopback` passing with `eth0`/`eth1` up and `rtt_us=69`); **167 / 167** `build/vhdl-ubsan` CTests passing (**19 / 19** `gem.*`, **18 / 18** `vhdl.*`, 0 warnings / 0 UBSan runtime errors); earlier Cloud VM verification passed **17 / 17** GEM SystemC/TLM CTests with Valgrind leak/FD clean and `cppcheck` clean.
- **Deliverables:**
  - Dual Cadence GEM TLM-2.0 controllers (`src/gem/cadence_gem.{hpp,cpp}`, `src/gem/gem_regs.hpp`) for **GEM0** (`0xE000B000`, GIC SPI #22 / IRQ 54, PHY `0`) and **GEM1** (`0xE000C000`, GIC SPI #45 / IRQ 77, PHY `7`), IEEE 802.3 Clause 22 Marvell 88E1512 MDIO PHY (`src/gem/phy_88e1512.hpp`), and 128 MiB DDR-bounded scatter-gather RX/TX BD ring DMA (`src/gem/gem_dma.hpp`).
  - Non-blocking `/dev/net/tun` (`tap-vz0`) + `epoll` and unprivileged `AF_UNIX` `socketpair` host bridge (`src/gem/tap_bridge.{hpp,cpp}`), `LoopbackSwitch`, `EchoResponder` (ARP + ICMPv4 Echo), `DdrBus`, and `GemMmioWindow` (`src/gem/gem_bus.hpp`).
  - ARM Remote-Port RP 12/13/14 integration, single-thread `poll()` worker loop (`src/arm/platform.{hpp,cpp}`, `src/arm/worker.cpp`), and `--gem` / `--gem-mode` / `--gem-echo` launch wiring across `apps/ctl/`, `src/control/`, and `scripts/lab.py`.
  - Device trees (`boards/zedboard/phase5a/{hardware,guest}.dts`), Linux `CONFIG_MACB` + `MARVELL_PHY` guest harness (`guest/gem/{kernel.config,init.c}`), `cmake/Gem.cmake`, `scripts/bootstrap_gem.py`, `tools/gem_{image,provenance}.py`, and `tests/gem/` suites.
  - CodeRabbit qualification hardening: `poll()`-based `sleep_ms()` and carrier deadline in `guest/gem/init.c`; `ISR` `~imr_` IRQ gating and `TXEN` pointer reset; `has_pending_work()` worker liveness guard; monotonic generation counters (`reset_gen_`, `tx_gen_`, `rx_gen_`, `tx_start_gen_`) for clean in-flight DMA aborts, `rx_in_flight_` tracking, `THALT` post-frame semantics, and `DMACFG.DRBS` + `NWCFG.RBOF` multi-BD RX splitting with atomic `BUFFNA` handling.

### Phase 5B: Pmod Header Multiplexing, C11 Hardware Plugins & Bench Widgets
- **Commit:** Merged via PR #20 (`33105740e952f2ace2f086be9154e8cbdd368c2d` / `33105740`) from approved head `fbe57fb1`.
- **Test Results:** **337 / 337** `build/full-release` CTests passing (0 C/C++ warnings on GCC 16.2.1; includes **14 / 14** `pmod.*` tests, **7 / 7** `bench.*` tests including `bench.pmod-widgets` and `bench.process-link-boundary`, and **22 / 22** `gem.*` tests); **182 / 182** `build/vhdl-ubsan` CTests passing (0 warnings, 0 UBSan runtime errors).
- **Deliverables:**
  - **Slice 5B.1 — 64-Net Canonical Expansion & `PmodMux` (`5cc32c9e`):** Expanded canonical net addressing and IPC layout to **IPC v11** (`analyzer_max_nets = 64`), widened `TriggerConfig::channel_mask` and `AnalyzerStatus` fault masks to 64 bits, mapped Nets `27..58` (`ja1..jd10` + OLED/ACL aliases), and added `src/sim/pmod_mux.hpp` (`PmodMux` 32-pin `0/1/X/Z` routing matrix) + `cmake/Pmod.cmake` (+4 `pmod.mux-*` CTests in `tests/pmod/test_pmod_mux.cpp`).
  - **Slice 5B.2 — Digilent Pmod OLED Pure-C11 Plugin (`1aef786c`):** Implemented `plugins/pmod_oled/oled.c` + `include/vzlab/pmod_oled_ext_v1.h` (SSD1306 128×32 4-wire SPI, 512 B GDDRAM across Page/Horizontal/Vertical modes, `VDD#`/`VBAT#` power-sequencing checks, `-std=c11 -pedantic-errors -Wall -Wextra -Werror -fvisibility=hidden`) + 5 `pmod.oled-*` CTests (`tests/pmod/test_pmod_oled.cpp`).
  - **Slice 5B.3 — Digilent Pmod ACL Pure-C11 Plugin (`156bfdd0`):** Implemented `plugins/pmod_acl/acl.c` + `include/vzlab/pmod_acl_ext_v1.h` (ADXL345 dual SPI Mode 3 / 7-bit open-drain I2C `0x53`/`0x1D`, registers `0x00..0x39`, 32-level FIFO, kinematic/gravity engine, tap/free-fall `INT1`/`INT2` & clear-on-read `INT_SOURCE`) + 5 `pmod.acl-*` CTests (`tests/pmod/test_pmod_acl.cpp`).
  - **Slice 5B.4 — SystemC-Free Desktop Bench Pmod Widgets (`b4d803dd`):** Implemented `src/bench/pmod_widgets.hpp` (`OledCanvasModel` + `AclTiltModel`) and integrated the collapsible **`Pmod Peripherals (OLED & ACL)`** panel in `apps/bench/main.cpp` while preserving `bench.process-link-boundary` (+1 `bench.pmod-widgets` CTest in `tests/pmod/test_pmod_widgets.cpp`).

---

## 3. Phase 4 Milestone Suite Completion

With Phase 4C implemented and verified, the full Phase 4 hardware debugging suite is complete:
- **Phase 4A:** 1 MiB zero-copy shared-memory seqlock raw-event capture ring (`AnalyzerRegion`, IPC layout v9) and deterministic 4-state trigger engine with cross-net qualifiers.
- **Phase 4B:** Clean-room zero-dependency C++20 protocol decoders (SPI Mode 0, I2C 7-bit, UART 8N1) and multi-resolution `ImDrawList` digital waveforms. Merged via PR #15 (`e5d193eb`).
- **Phase 4C:** IPC v10 general pin/protocol fault injection, saved workspace presets, and composable multi-peripheral manifests. Merged via PR #16 (`19f4c63ee7f59ad7201b15b927d753444d698af4`).
- **Baseline Established:** **300 / 300** passing CTests with zero regressions across headless, PL-only, and ARM SMP profiles.

---

## 4. Phase 5C Implementation: Provenance Sealing & Retained Qualification (`feat/phase5c-provenance-sealing`)

- **Provenance Tooling & CMake / CTest Integration:**
  - Added [`tools/phase4_provenance.py`](../tools/phase_provenance.py) providing `seal-sources`, `seal-retained`, `verify-sources`, and `verify-retained` commands, verifying immutable `phase-1a-baseline` (`9abeea37`) and frozen `main` / `origin/main` (`eaa59d1e`) SHA anchors alongside manifest integrity.
  - Added [`cmake/Phase4Provenance.cmake`](../cmake/PhaseProvenance.cmake) registering CTests `phase4.source-integrity` and `phase4.retained-evidence` plus custom target `test_phase4_provenance`.
- **Retained Qualification Evidence (`docs/validation/phase4/`):**
  - [`source-integrity.json`](validation/phase4/source-integrity.json): SHA-256 seals **50** source deliverables at base commit `33105740e952f2ace2f086be9154e8cbdd368c2d` (**17** Phase 4A–4C, **22** Phase 5A, **11** Phase 5B).
  - [`retained-sha256.json`](validation/phase4/retained-sha256.json): SHA-256 seals **6** retained artifacts under `docs/validation/phase4/`:
    - [`qualification-summary.md`](validation/phase4/qualification-summary.md)
    - [`source-integrity.json`](validation/phase4/source-integrity.json)
    - Verbatim CTest logs: [`logs/full-release-ctest.log`](validation/phase4/logs/full-release-ctest.log), [`logs/vhdl-release-ctest.log`](validation/phase4/logs/vhdl-release-ctest.log), [`logs/vhdl-ubsan-ctest.log`](validation/phase4/logs/vhdl-ubsan-ctest.log)
    - Live Wayland OpenGL 4.6 display diagnostics (`scripts/lab.py doctor --build build/full-release --probe --backend wayland`, `driver=wayland`, `frames=3`, `1160x800`, `AMD Radeon 860M Graphics`, `Mesa 26.2.7`): [`logs/display-diagnostics.log`](validation/phase4/logs/display-diagnostics.log).
- **Exact Post-Seal Verification Boundary (Native Fedora 44 Qualification):**
  - **`build/full-release`**: **339 / 339 passed** (82.36s, 0 C/C++ warnings on GCC `16.2.1`)
  - **`build/vhdl-release`**: **184 / 184 passed** (5.94s, 0 C/C++ warnings)
  - **`build/vhdl-ubsan`**: **184 / 184 passed** (6.45s, 0 C/C++ warnings, 0 UBSan runtime errors)
  - **`test_phase4_provenance`**: `phase4.source-integrity` (**50** sealed deliverables) + `phase4.retained-evidence` (**6** retained artifacts) passing cleanly (exit 0).

### Roadmap Completion Status (`docs/PHASE5.md`, `docs/adr/0001-phase6-3d-zedboard-bench.md`, `docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`)
- **Phases 1A–5C (17 / 17 sub-phases):** Complete and qualified on `stable` (`adb773ad`, PR #21).
- **Phase 6 (3D ZedBoard Workbench, Issue `#22`):** Milestones **M1 (`#23`)** (PR #27 `956625a6`), **M2 (`#24`)** (PR #28 `b7c3b082`), **M3 (`#25`)** (PR #29 `070aafdc`), and **M4 (`#26`)** (PR #30 `0d0ac3f6`) merged to `stable` and sealed under `docs/validation/phase6/`.
- **Phase 7 (User RTL/Firmware Drop-In, Pmod SSD & Live Virtual VGA Monitor, ADR-0002):** Milestones **M0a** (PR #37 `daccb042`), **M0b (`#32`)** (PR #38 `3f5ce72e`), **M1 (`#33`)** (PR #39 `f3601c6c`), **M2 (`#34`)** (PR #40 `b9737c02`), **M3 (`#35`)** (PR #41 `ebd54fdc`), **M4a** (PR #42 `da49e21b`), **CodeRabbit config** (PR #43 `1d51a967`), **M4b** (PR #44 `0a9a5678`), and **M4c** provenance sealing (PR #45 `7a1ce32e`, **96** sealed files, **5** retained artifacts in `docs/validation/phase7/`) merged to `stable`.
- **Phase 7.5 (100+ MHz Real-Time PL Fast-Path Engine, PR #46 `ac9b1f39`) & Studio UI Slices 1–4 (PRs #47–#50 `f66bfc54`..`190265cc`):** Merged to `stable` (`190265cc`), lifting unmodified Vivado VHDL live IPC throughput from `0.906` to **`1,648.22 Mcyc/s`** (`1,819×`) with exact **`99.99 MHz`** `1× RT` pacing ([benchmark dossier](benchmarks/phase75-realtime-100mhz-pl.md)) and delivering HiDPI contrast, `Bench | Scope | Video` workspaces, Hardware Deck, live 3D XDC AR pins, Slow-Mo clock, `HighlightBus`, and cause-and-effect scope markers.

---

## 5. Phase 6 Milestone M1, Studio Workbench / Rev D 3D Overhaul & Wave 5 UI Overhaul (Merged via PR #27 `956625a6`)

- **Skills & Architecture Documentation (`3c821356`):**
  - Configured `/setup-matt-pocock-skills`: appended `## Agent skills` to [`AGENTS.md`](../AGENTS.md) and added [`docs/agents/issue-tracker.md`](agents/issue-tracker.md) (`PRs as a request surface: no.`), [`docs/agents/triage-labels.md`](agents/triage-labels.md) (`needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`), and [`docs/agents/domain.md`](agents/domain.md) (single-context layout).
  - Authored [`docs/adr/0001-phase6-3d-zedboard-bench.md`](adr/0001-phase6-3d-zedboard-bench.md) (**ADR-0001**) specifying the procedural OpenGL 3.3 Core Digilent ZedBoard Rev D workbench, 3-zone dark hardware-lab layout, deferred IPC v12 `BoardVisualState`, provenance boundary, and M1–M4 roadmap.
  - Created GitHub tracking issues in `aa-dev01/Virtual_ZedBoard_Lab`: **`#22`** (Phase 6 parent) and sub-issues **`#23`** (M1), **`#24`** (M2), **`#25`** (M3), **`#26`** (M4).
- **M1 Foundation (`b302b604` + `03de829c`) & Studio Hardware Workbench / Authentic Rev D 3D Overhaul:**
  - **Studio Theme & Borderless Widget Kit (`src/bench/3d/theme.hpp`, `apps/bench3d/ui_widgets.hpp`):**
    - Obsidian Studio & Precision Lab WCAG-verified color tokens (`bench3d.theme-contrast`) and borderless `ImDrawList` Studio widget kit with vector icons, ease-out hover animation, and feathered soft shadows.
  - **3-Zone Studio Workbench Application (`apps/bench3d/main.cpp`, `src/bench/3d/workbench_layout.hpp`):**
    - Full-bleed DPI-scaled 3-zone workbench, `F3`-gated telemetry, render-on-demand `SDL_WaitEventTimeout` event loop, Saleae-style digital waveform analyzer, and fuzzy `Ctrl+K` Command Palette with safe `fork`/`execlp` screenshot export.
    - Live IPC v11 connection with trusted socket UID/permission + `SO_PEERCRED` checks, plus `--demo`, `--software`, `--preset`, `--builtin-font`, `--smoke-out`, `--window-out`, `--theme`, `--rig`, `--hover-part`, and `--deterministic` CLI flags. Sealed Phase 4/5 2D `vzlab-bench` remains completely untouched.
  - **KeyShot-Grade OpenGL 3.3 Core Pipeline (`src/bench/3d/gl_renderer.{hpp,cpp}`, `src/bench/3d/gl3_procs.hpp`):**
    - Linear `GL_RGBA16F` + `GL_R16UI` Part-ID 4x MSAA MRT with Karis resolve (and automatic non-MSAA fallback), Cook-Torrance GGX PBR + 128×128 CPU split-sum BRDF LUT + dielectric clearcoat + geometric specular AA + procedural studio softbox IBL (`Studio`/`KeyShot`/`DarkLab`).
    - Cached 2048²/1024² orthographic 9-tap Poisson hardware PCF shadows, seamless infinite studio cyclorama, 4-level Karis HDR Dual-Kawase bloom before Khronos PBR Neutral tonemapping + IGN 8-bit dither, and screen-space Part-ID silhouette hover/selection outline + 3D projected leader-line hardware callout.
  - **Authentic Digilent ZedBoard Rev D (`PB200-248 REV D`) Procedural Model & PCB Atlas v2 (`src/bench/3d/{board_model,meshgen,silkscreen,scene}.hpp`):**
    - **67 parts, 31,252 triangles**: 7×7 anodized pin-fin Zynq heatsink + 4×45° SMD capacitor banks, matte-black 160-pin FMC-LPC, brushed-steel DE-15 VGA with hex jackscrew standoffs, hollow pastel 3.5 mm audio jacks, RJ-45 MagJack, HDMI + ADV7511 QFP-64, 5 individual blue MIO jumpers + VADJ jumper, right-angle overhanging Pmods (`JA1–JE1`) with exposed gold pins, linear-sliding bottom-overhanging `SW7..SW0`, rimless smoked-glass `DISP1` OLED with Kapton flex ribbon, stamped-silver tactile buttons, and brass hex standoffs on a rounded-corner PCB.
    - `VZP2` disk cache (`$XDG_CACHE_HOME`) with self-contained Gerber anti-aliased vector stroke font, Rev D logos/barcode/`QC.OK` badge, and deterministic CPU box-filter mipmaps + 16x anisotropy.
- **Wave 5 — UI Readability, Typography, Contrast & Ergonomics Overhaul + Wave 5B CodeRabbit Hardening:**
  - **Static TrueType Typography:** Loaded `OpenSans-Regular`/`Semibold` and `AdwaitaMono-Regular`/`Bold` (`OversampleH=2`, `OversampleV=1`, `PixelSnapH=true`) on a strict integer `12–18 px` type scale with `µs` / `·` / `…` / `−` glyph coverage.
  - **Optional FreeType Light Hinting (`cmake/Bench3d.cmake`):** Wired optional `vzlab_imgui_freetype` (`ImGuiFreeType::GetFontLoader()` with `ImGuiFreeTypeLoaderFlags_LightHinting`, `VZLAB_BENCH3D_HAS_FREETYPE=1`) in `cmake/Bench3d.cmake` without touching sealed `cmake/Desktop.cmake`, with automatic `stb_truetype` fallback and `"font_backend": "freetype-light"` reported in `window_summary.json` and `F3` telemetry.
  - **Upgraded WCAG-Verified Theme Tokens (`src/bench/3d/theme.hpp`):** Enforced `text_primary >= 7.0:1` and `text_muted >= 4.5:1` across `surface1/2/3`, pure `#FFFFFF` cards on `#F8F6F2` warm stone in Precision Lab, crisp off-LED rings, and structural hairlines.
  - **Ergonomic Workbench Overhaul (`apps/bench3d/{main.cpp,ui_widgets.hpp}`, `src/bench/3d/workbench_layout.hpp`):**
    - `48 px` top bar with primary green `Run/Pause`, `Step`/`Reset`, `64.000 µs` clock chip, `Search commands… Ctrl K` trigger, and amber-tinted `Analyzer | Inspector` segmented toggles.
    - `40 px` floating viewport pill with `0.88` idle glass / `1.0` text alpha.
    - `286 px` flush bottom Logic Analyzer fitting all 8 channels (`clk`..`i2c_sda`) unclipped with `23/26 px` lanes, elongated-hexagon 8-bit bus waveforms (`0x00`/`0x3C`/`0x5A`/`0xA5`), `Window 64 µs` ruler, responsive wrapping toolbar, and unified `− 100% +` zoom bar.
    - Balanced `360 px` Right Inspector with unified 8-column physical-order `BOARD I/O` (`LD7..LD0` over vertical `SW7..SW0` + `M15..F22` pin badges), interactive 5-way D-Pad + `PB1`/`PB2` `PUSH BUTTONS`, and `TELEMETRY` KPI tiles (`SW`/`LD` Mono Bold 18).
  - **Wave 5B CodeRabbit Review & Hardening:** Resolved **17 / 20** findings (**7 / 7** major, **10 / 13** minor + 3 manual fixes) — `O_NOFOLLOW` FD screenshot export, async `std::future` PNG conversion, GLSL 3.30 `smoothstep` edge order, majority-vote MSAA Part-ID resolve, non-mutating `compute_workbench_rects`, and keyboard navigation on segmented controls.
- **CMake & CTest Coverage (`cmake/Bench3d.cmake`, `tests/bench3d/{test_bench3d_headless.cpp,check_boundary.py,gl_smoke.py}`):**
  - Registers **8** `bench3d.*` CTests: `bench3d.board-model`, `bench3d.meshgen-golden`, `bench3d.silkscreen-golden`, `bench3d.scene-picking`, `bench3d.workbench-layout`, `bench3d.theme-contrast`, `bench3d.process-link-boundary`, and `bench3d.gl-smoke-llvmpipe`.
- **Verified Test, Review & Visual Results (with clean `PATH`):**
  - **`ctest --test-dir build/full-release -j4 --output-on-failure`**: **347 / 347 passed** (`10 / 10` `bench3d|phase4`, including `ipc.build-provenance`, `phase4.source-integrity`, `phase4.retained-evidence`, and all **8 / 8** `bench3d.*` tests).
  - **`ctest --preset vhdl-ubsan -j4 --output-on-failure`**: **190 / 190 passed** (`8 / 8` `bench3d|phase4`, including **6 / 6** headless `bench3d.*` tests, 0 failures, 0 UBSan runtime errors).
  - **Visual Verification:** Verified across both AMD Radeon 860M and Mesa `llvmpipe`.

---

## 6. Phase 6 Milestone M2: Additive Companion IPC v12 Visual Telemetry & Studio UI Polish (Merged via PR #28 `b7c3b082`, Issue `#24` Closed)

- **Commit & Base:** Merged to `stable` at `b7c3b082` via PR #28 from `feat/phase6-m2-ipc-v12-visual-telemetry` (branched off `956625a6` / PR #27); Issue `#24` closed.
- **Additive Companion IPC v12 (`src/ipc/board_visual.hpp`, `src/ipc/transport.{hpp,cpp}`, `src/control/supervisor.cpp`):**
  - Preserves 100% IPC v11 wire compatibility (`src/ipc/protocol.hpp` and `tests/pmod/test_pmod_mux.cpp` unchanged; zero sealed Phase 4/5 files modified).
  - Companion sealed `memfd` (`BoardVisualState` 1280 B, triple-buffered seqlock `BoardVisualRegion` 4160 B), passed via `--visual-fd` (`posix_spawn_file_actions` collision-safe FD relocation) to `vzlab-plsim` and attached opt-in per peer via `SOCK_SEQPACKET` + `SCM_RIGHTS` (`request_board_visual_shared` / `board_visual_attach`), with multi-peer `epoch`-gated relay in `Supervisor::collect()`.
- **Live Workers (`apps/plsim/main.cpp`, `src/worker/worker.{hpp,cpp}`, `src/arm/worker.{hpp,cpp}`):**
  - PL worker attaches `PlLedPwmObserver` (`SC_METHOD` on `NetId::leds.changed_event()`) + ISO C++20 `PwmDutyAccumulator` for transition-accurate simulation-time duty (`0..7 = LD0..LD7`, `8 = LD13 POWER`, `9 = LD12 DONE`, `10 = ETH_LINK`, `11 = ETH_ACT`), X/Z/fault masks, and live 128×32 `DISP1` OLED status bitmap rendering (`render_worker_disp1_oled`).
  - ARM/DMA/SMP worker publishes read-only Marvell `88E1512` / `GEM0` link, `phy_speed_code` (`2 = 1G`), duplex, monotonic `phy_tx_frames`/`phy_rx_frames`, smoothed `phy_activity_q8`, and `ETH_LINK`/`ETH_ACT` PWM channels alongside `DISP1` OLED status.
- **`vzlab-bench-3d` Live Telemetry & 5 Studio UI Polish Refinements (`apps/bench3d/main.cpp`, `apps/bench3d/ui_widgets.hpp`, `src/bench/3d/{scene,theme}.hpp`):**
  - `VerifiedControlClient` opt-in v12 visual attach + late `BoardVisualAttachReply` socket draining + graceful v11 fallback + clean OLED reset on disconnect; continuous 0..1 PWM 3D & Inspector LED brightness; live `ETH_LINK`/`ETH_ACT`; dirty-tracked live `DISP1` OLED texture streaming; `IPC v12` / `IPC v11` / `Demo` badge and `Ethernet PHY` row in `TELEMETRY`.
  - Applied all 5 Studio UI polish refinements: `Freeze`/`Frozen` vs `Run`/`Pause` disambiguation, darkened Precision Lab off-switch tracks (`#C4BEB3`) & off-LED rings (`#9A9387` / `#E2DDD4`), upgraded caption/label contrast (`text_secondary`), neutral `Analyzer | Inspector` panel toggles, `"Board"` tab rename, `"Low-Key"` rig rename, stripped net prefixes in `kCanonicalNetItems`, and Hero `IsometricDesk` camera clearance (`target={0,3,4}`, `dist=474`).
- **Verification & Quality Gates (`cmake/Bench3d.cmake`, `tests/bench3d/test_bench3d_headless.cpp`):**
  - Registered 2 new CTests: `bench3d.board-visual-ipc` and `bench3d.ipc-v12-live-worker` (including mid-window pulse transition duty checks).
  - Local CodeRabbit audit completed: all **11** actionable findings (3 major, 8 minor) + `phy_speed_code` enum consistency fixed.
  - Full CTest suites verified across both profiles (`-j6`, clean `PATH` without `ccache`, C++20 `-Wall -Wextra -Wpedantic -Werror`):
    - **`build/full-release`**: **349 / 349 passed** (`phase4.source-integrity` PASS).
    - **`build/vhdl-ubsan`**: **192 / 192 passed** (`phase4.source-integrity` PASS).
  - Verified `1440×900` GPU captures (`AMD Radeon 860M`, 4× MSAA): Obsidian Studio Demo, Precision Lab Demo, and live `vzlabctl` + `vzlab-plsim` `IPC v12` worker capture.

---

## 7. Phase 6 Milestone M3: Live `PmodMux`, 3D Per-Pin Logic Overlays, Pin Probing & Cross-Highlighting (Merged via PR #29 `070aafdc`, Issue `#25` Closed)

- **Commit & Base:** Merged to `stable` at `070aafdc` via PR #29 from `feat/phase6-m3-pmod-mux-pin-probing` (branched off `b7c3b082` / PR #28); Issue `#25` closed.
- **Live `PmodMux` & IPC v12 `pmod_pins[32]` (`src/ipc/board_visual.hpp`, `src/worker/pmod_visual_bridge.hpp`, `src/worker/worker.cpp`, `src/arm/worker.cpp`):**
  - Instantiated `sim::PmodMux` (`27..58`) directly inside both PL and ARM/DMA/SMP workers via shared unsealed `src/worker/pmod_visual_bridge.hpp` (`PmodVisualBridge`, `PmodPinActivityTracker`), preserving exact `1280 B` `BoardVisualState` ABI and zero sealed Phase 4/5 edits.
  - Populated 32-pin telemetry (`PmodPinDir`, `PmodPinLevel`, `PmodPinFault`, `activity_q8`) + `kVisualFlagPmodValid`, seeded `Analyzer` on startup / `analyzer_configure` / `analyzer_control`, and routed `Op::fault_inject`/`Op::fault_clear` (`27..58` and `0xFFFFFFFFu`) alongside existing nets.
- **3D Per-Pin Logic Overlays & Bidirectional Cross-Highlighting (`src/bench/3d/scene.hpp`, `src/bench/3d/gl_renderer.cpp`):**
  - Pass 1b billboard shader `u_ring_mode == 3` compact logic beads (`1` emerald, `0` slate, `X` amber, `Z` hollow gray ring) with dark bezel + crimson fault halo + cyan probe collar + amber cross-highlight ring, plus Pass 3 `u_cross_id_min/max` silhouette outlines (`kExpectedMeshHash == 0xdfa3b3c378afda0fULL` and `meshgen.hpp` unchanged).
- **`vzlab-bench-3d` Pin Probing, Fault Menu & Metadata (`apps/bench3d/main.cpp`):**
  - Digilent ZedBoard Rev D Zynq-7020 CLG484 ball (`Y11..U5`) and role lookup + rich `PmodPin` HUD callouts & live pin state badges.
  - Left-click click-to-probe into dynamic Logic Analyzer tracks (`probed_pmod_nets_`, inline `×` unprobe, live 4-state `EventSlot` extraction + Demo SPI sync past 64 µs, queue-full retry for `analyzer_configure`).
  - Non-drag right-click `##PinContextMenu` per-pin fault injection/clearing (Live + Demo), bidirectional waveform ↔ 3D board cross-highlighting, and CLI `--preset` / `--probe-net` flags.
- **Review Hardening (Rounds 2–8, `src/bench/3d/probe_mask_sync.hpp`, `src/control/supervisor.cpp`, `src/ipc/transport.cpp`, `tests/control/supervisor_status_order.cpp`):**
  - Added header-only `src/bench/3d/probe_mask_sync.hpp` (`AnalyzerStatusFence` + `decide_probe_mask_sync` + `widen_probe_config`) for non-disruptive probe-mask reconciliation across acks.
  - Enforced `Supervisor::collect()` status-before-ack relay ordering (`src/control/supervisor.cpp`) and oldest-`ready`-slot-evicting triple-buffer status transport (`src/ipc/transport.cpp`, zero supervisor event-loop spin-wait) with wrap-safe `latest_analyzer_status()` re-scan.
- **Verification & Quality Gates (`cmake/Bench3d.cmake`, `tests/bench3d/test_bench3d_headless.cpp`, `tests/control/supervisor_status_order.cpp`):**
  - Registered `bench3d.pmod-mux-live-worker`, `bench3d.cli-usage`, `bench3d.probe-mask-sync` (`13` `bench3d.*` CTests total), and `control.supervisor-status-before-ack`.
  - Local CodeRabbit CLI audit + PR #29 review rounds completed (`0` major issues; all inline threads resolved).
  - Dual-profile CTest results (clean `PATH` without `ccache`, C++20 `-Wall -Wextra -Wpedantic -Werror`):
    - **`build/full-release`**: **353 / 353 passed** (100%, 358.16 s, fresh `VZLAB_SMP_TEST_OUTPUT`; 20/20 consecutive 8,000-pub / 800-ack 2-thread SPSC stress runs PASS).
    - **`build/vhdl-ubsan`**: **195 / 195 passed** (100%, 28.74 s, 0 UBSan errors; 20/20 consecutive SPSC stress runs PASS).
    - **`phase4.source-integrity`**: PASS (`0/50` sealed files modified).
  - Three `1440×900` GPU captures (`AMD Radeon 860M`, 4× MSAA, FreeType-light): `pmod_overlays_demo_gpu.png`, `pmod_live_probe_fault_gpu.png`, `pmod_light_gpu.png`.
- **Merged:** PR #29 (`070aafdc`), Issue `#25` closed.

---

## 8. Phase 6 Milestone M4: 3D Snap-On Pmod Cards, Workspace3D, Native PNG Export & Phase 6 Provenance Sealing (Merged via PR #30 `0d0ac3f6`, Issue `#26` Closed)

- **Commit & Base:** Merged to `stable` at `0d0ac3f615684403429258c876facb78b220d44b` via PR #30 from `feat/phase6-m4-pmod-cards-seal` (branched off `stable` `070aafdc` / PR #29); Issue `#26` closed.
- **Additive IPC `kOpPmodAclSet` & `PmodAclVisualState` (`src/ipc/board_visual.hpp`):**
  - Added `kOpPmodAclSet` command opcode and `PmodAclVisualState` telemetry fields inside `BoardVisualState` while preserving the exact `1280 B` ABI, 100% IPC v11 wire compatibility, and zero edits to sealed Phase 4/5 files (`0/50`).
- **Live Worker Pmod Card Runtime (`src/worker/pmod_card_runtime.hpp`, `src/worker/pmod_visual_bridge.hpp`, `src/worker/worker.cpp`, `src/arm/worker.cpp`):**
  - Dynamically loads pure-C11 `vzlab_pmod_oled.so` and `vzlab_pmod_acl.so` hardware plugins onto `JA`–`JD` headers inside both PL and ARM/DMA/SMP workers, streaming live external OLED pixel state (`oled[1]`) and ADXL345 tilt/kinematics (`PmodAclVisualState`) into IPC v12 `BoardVisualState`.
- **Snap-On 3D Pmod Cards, Backward-Compatible Workspace3D & Native PNG Export (`src/bench/3d/{pmod_cards,workspace3d,png_writer,scene}.hpp`, `src/bench/3d/gl_renderer.{hpp,cpp}`, `apps/bench3d/main.cpp`):**
  - **Snap-On 3D Cards (`pmod_cards.hpp`):** Procedural 3D Digilent Pmod OLED card (`oled[1]` live framebuffer streaming) and draggable tilted Pmod ACL card rendered directly onto `JA`–`JD` headers with real-time tilt feedback and port collision guards.
  - **Backward-Compatible 3D Workspace JSON (`workspace3d.hpp`):** Extends workspace persistence with 3D camera/theme/rig, probed Pmod pins, and attached Pmod OLED/ACL card configuration while remaining backward-compatible with Phase 4C workspace JSON files.
  - **Native In-Process RGBA8 PNG Export (`png_writer.hpp`):** Zero-subprocess RGBA8 PNG encoder (`0600` permissions, `O_NOFOLLOW`, CRC32 + stored/zlib IDAT) powering both interactive GUI screenshot capture and headless CLI `--screenshot <path.png>`.
  - **Strict CLI Flags (`apps/bench3d/main.cpp`, `tests/bench3d/cli_usage.py`):** Added strict validation for `--pmod-oled JA|JB|JC|JD`, `--pmod-acl JA|JB|JC|JD` (including port collision rejection), `--acl-tilt P,R`, `--screenshot PATH.png`, and `--size WxH`.
- **Phase 6 Provenance Sealing (`tools/phase6_provenance.py`, `cmake/Phase6Provenance.cmake`, `CMakeLists.txt`, `docs/validation/phase6/`):**
  - Added [`tools/phase6_provenance.py`](../tools/phase_provenance.py) (`seal-sources`, `seal-retained`, `verify-sources`, `verify-retained`) and [`cmake/Phase6Provenance.cmake`](../cmake/PhaseProvenance.cmake) registering `phase6.source-integrity`, `phase6.retained-evidence`, and custom target `test_phase6_provenance`.
  - [`docs/validation/phase6/source-integrity.json`](validation/phase6/source-integrity.json) seals **26** Phase 6 M1–M4 files at base commit `070aafdcd121cc15ec8f6630eda85b864fb381e4` (**0** overlap with Phase 4/5's **50** sealed files).
  - [`docs/validation/phase6/retained-sha256.json`](validation/phase6/retained-sha256.json) seals **5** retained qualification artifacts (`source-integrity.json`, `qualification-summary.md`, `logs/full-release-ctest.log`, `logs/vhdl-ubsan-ctest.log`, `logs/gpu-screenshot-probe.log`) and verifies immutable `phase-1a-baseline` (`9abeea37`) and frozen `main` / `origin/main` (`eaa59d1e`).
- **CodeRabbit PR #30 Rounds 1–4 Review Hardening:**
  - **Round 1:** Hardened CLI live capture readiness (removed 1800 ms silent fallback when CLI cards are requested; explicit missing-card timeout diagnostic), config revision tracking preserving newer edits on IPC rejection, retained one-shot Shock Impulse (`pending_pmod_acl_shock_`), mouse-release card hit revalidation, port-matched live ACL telemetry (`has_matching_live_pmod_acl`), dash-leading `--screenshot` rejection, atomic POSIX `link()`/`unlink()` no-replace PNG export, base-first workspace restore with refused-command reporting, zero-dt (`step_sample(0.0)`) ACL telemetry refresh with transactional plugin pre-load/rollback in `PmodCardRuntime`, OLED dual-OBB tight picking, and `workspace3d.hpp` non-blocking POSIX file loading (1 MiB cap, `S_ISREG`, `ELOOP`) + RFC 8259 `\uXXXX`/surrogate-pair decoding + unified camera bounds.
  - **Round 2:** Extracted `PmodCardCommandTracker` (`src/bench/3d/pmod_cards.hpp`) so rejected card port moves restore the last worker-accepted `(oled_port, acl_port)` pair rather than a lagging `BoardVisualState` sample; suppressed live/deferred Shock Impulse while Free-Fall is enabled; set explicit `VZLAB_PMOD_PLUGIN_DIR=$<TARGET_FILE_DIR:vzlab_pmod_acl>` on Pmod plugin CTests in `cmake/Bench3d.cmake`; resolved `--bin` before `cwd=tmpdir` with display-free parser acceptance + display/`xvfb-run` render gating in `tests/bench3d/cli_usage.py`; verified `kMaxWorkspace3dBytes` using valid serialized JSON + trailing padding; added single-encode `write_png_rgba_unique(...)` in `src/bench/3d/png_writer.hpp` + regression unit tests for tracker rollback and unique PNG collision safety.
  - **Round 3:** Extended `PmodCardCommandTracker` with `PmodCardTrackedState` & validated `pmod_card_visual_fallback(...)` (full ACL kinematics rollback + rejecting unvalidated/colliding visual packets on first-ever rejection); ended `dragging_acl_card_` on any rollback `acl_port` change; bound deferred Shock Impulse to `pending_pmod_acl_shock_port_` with port-change cancellation & toast; required `xvfb-run` + `xauth` and replaced `assert` with `require(...)` (`PYTHONOPTIMIZE=1`-safe) in `tests/bench3d/cli_usage.py`; expanded `bench3d.pmod-cards-geometry` regression tests.
  - **Round 4:** Consolidated Pmod card state normalization into shared `normalize_pmod_card_state(...)` in `src/bench/3d/pmod_cards.hpp` across `pmod_card_visual_fallback()`, `current_tracked_pmod_state()`, `apply_tracked_pmod_state()`, and `enqueue_pmod_cards_command()`; independently gated `oled_port` on `kVisualFlagOled1Valid` and `acl_port` + ACL kinematics on `kVisualFlagPmodAclValid` so OLED-only visual packets restore properly while legacy zero-filled and dual-flag colliding packets still return detached `(-1, -1)`; expanded `bench3d.pmod-cards-geometry` regression tests.
- **Verification & Quality Gates (`cmake/Bench3d.cmake`, `tests/bench3d/test_bench3d_headless.cpp`, `tests/bench3d/cli_usage.py`):**
  - Registered **5** new `bench3d.*` CTests (`bench3d.png-writer`, `bench3d.workspace3d`, `bench3d.pmod-cards-geometry`, `bench3d.pmod-card-runtime`, `bench3d.pmod-cards-live-worker` — **18** `bench3d.*` CTests total in `full-release`, **15** headless in `vhdl-ubsan`) plus `phase6.source-integrity` and `phase6.retained-evidence`.
  - **Pre-Seal Sequential CTest (`-E '^phase6\.retained-evidence$'`):** `build/full-release` **359 / 359 passed** (`357.59 s`, fresh `VZLAB_SMP_TEST_OUTPUT`), `build/vhdl-ubsan` **201 / 201 passed** (`28.32 s`, 0 UBSan runtime errors).
  - **Post-Seal Verification (clean `PATH`, C++20 `-Wall -Wextra -Wpedantic -Werror`, 0 warnings; registered totals **360** `full-release` / **202** `vhdl-ubsan`):**
    - **`build/full-release`** (`ctest -R "phase4\.|phase6\.|bench3d\."`): **22 / 22 passed** (`phase4.source-integrity` **0/50**, `phase4.retained-evidence` **6**, `phase6.source-integrity` **26**, `phase6.retained-evidence` **5**, **18 / 18** `bench3d.*`).
    - **`build/vhdl-ubsan`** (`ctest -R "phase4\.|phase6\.|bench3d\."`): **19 / 19 passed** (`phase4.*` + `phase6.*` + **15 / 15** headless `bench3d.*`, 0 UBSan runtime errors).
  - **Live GPU Native `--screenshot` Probe:** Verified `m4_seal_demo_dark.png`, `m4_seal_demo_light.png`, `m4_seal_live_worker.png` (`1440×900` RGBA8, `AMD Radeon 860M Graphics`, 4× MSAA, FreeType-light, `0600` mode, clean `pgrep`), and `negative_unsettled_card_timeout` (`rc=1`, `png_written=False`) in [`docs/validation/phase6/logs/gpu-screenshot-probe.log`](validation/phase6/logs/gpu-screenshot-probe.log).

---

## 9. Phase 7: User RTL/Firmware Drop-In, Pmod SSD, Live Virtual VGA Monitor & Provenance Sealing (M0a–M4b Merged `PRs #37–#44`; M4c Sealed on `feat/phase7-m4c-provenance-seal`)

- **M0a — Velocity Foundation, `ADR-0002`, Historical Phase 6 Provenance & Parallel-Safe CTest (PR #37 `daccb042`):**
  - Authored [`docs/adr/0002-phase7-user-rtl-firmware-vga-7seg.md`](adr/0002-phase7-user-rtl-firmware-vga-7seg.md) (**ADR-0002**), standardized `antigravity`-only routing in [`AGENTS.md`](../AGENTS.md), converted `tools/phase6_provenance.py verify-sources` to verify historical commit `0d0ac3f615684403429258c876facb78b220d44b` via `git cat-file blob` (with `--live-tree` opt-in), and isolated `ctest -j4` temp dirs & `PROCESSORS 2` weights via `cmake/ParallelTestLimits.cmake`, `tests/smp/probe.py`, and `tests/plugin_tests.cpp`.
- **M0b — `bench3d` Modularization & Default 3D Launcher (PR #38 `3f5ce72e`, Issue `#32` Closed):**
  - Modularized `apps/bench3d/` into `app.hpp`, `app_core.cpp`, `app_demo.cpp`, `app_session.cpp`, `artifacts.{hpp,cpp}`, `cli.{hpp,cpp}`, `fonts.{hpp,cpp}`, `net_meta.{hpp,cpp}`, `ui_analyzer.cpp`, `ui_inspector.cpp`, and `ui_viewport.cpp`, added unit test `bench3d.cli`, and updated `scripts/lab.py` to launch `vzlab-bench-3d` by default while retaining `--legacy-2d`.
- **M1 — Custom User RTL + ZedBoard `.xdc` Drop-In & Optional Ext ABI (PR #39 `f3601c6c`, Issue `#33` Closed):**
  - Added `tools/user_rtl.py`, `tools/zedboard_xdc.py`, `cmake/UserRtl.cmake`, and `tests/user_rtl/{probe.cpp,test_user_rtl.py}` supporting custom Verilog/SystemVerilog (Verilator) and VHDL (`--vhdl-std 08|93|93c`, GHDL) drop-in via `scripts/lab.py --rtl <path> [--top <mod>] [--xdc <file.xdc>] [--vhdl-std ...]` into content-addressed cached DSOs executed via cold restarts (`src/model/private_abi.h` optional `vzlab_model_ext_entry_v1`, `VZLAB_MODEL_CAP_PMOD` / `VZLAB_MODEL_CAP_VGA`). Registered **7** `user_rtl.*` CTests (`xdc-parser`, `verilog-e2e`, `vhdl08-e2e`, `vhdl93c-e2e`, `mixed-e2e`, `error-diagnostics`, plus M3 `pmod-ssd-e2e`).
- **M2 — Bare-Metal `--firmware`, `--linux-app` Overlay & Custom AXI4-Lite PL Co-Sim (PR #40 `b9737c02`, Issue `#34` Closed):**
  - Added `tools/user_firmware.py`, `cmake/UserFirmware.cmake`, `firmware/template/{example_blink.c,link.ld,start.S,vzlab_bare.h}`, `guest/linux/{user_boot.c,user_init.c}`, `src/arm/model_abi.h`, and `tests/user_firmware/test_user_firmware.py` enabling `--firmware` (`--profile bare`), `--linux-app` (`--profile linux`), and `--rtl --mode arm|linux` AXI4-Lite PL co-simulation (**5** `user_fw.*` CTests in `full-release`, **1** in `vhdl-ubsan`).
- **M3 — Pmod Dual 7-Segment Display Plugin, POV Mux Runtime & 3D Card (PR #41 `ebd54fdc`, Issue `#35` Closed):**
  - Implemented pure-C11 `plugins/pmod_ssd/ssd.c` + `include/vzlab/pmod_ssd_ext_v1.h` (`vzlab_pmod_ssd.so`, `72 B` `vzlab_pmod_ssd_state_v1`, `24 B` `vzlab_pmod_ssd_ext_v1`, single-header 8-pin `JA..JD` and dual-header top-row `JA+JB`/`JC+JD` pinouts) with simulation-time POV decay/mux in `PmodCardRuntime`, glowing 3D dual 7-segment rendering in `src/bench/3d/{pmod_cards,scene}.hpp` and `gl_renderer.{hpp,cpp}`, `--pmod-ssd` CLI flag, and **4** `pmod_ssd.*` CTests + `user_rtl.pmod-ssd-e2e`.
- **M4a — Additive VGA Capture Backend & Companion SHM (PR #42 `da49e21b`):**
  - Added `src/ipc/vga_visual.hpp` (independent `kVgaVisualMagic` `"VZLABVGA"` triple-buffered companion `memfd`, `VgaFrameInfo` 88 B, RGB444 packed pixel words), `src/worker/vga_capture.hpp` (standard `640×480` + fast `160×120`/`320×240`/custom-raw raster decoder), `vzlab_arm_ext_api` (`read_vga`) in `src/arm/model_abi.h`, PL/ARM worker & supervisor wiring, `cmake/Phase7Vga.cmake`, and **23** `vga.*` CTests (`full-release`; **22** in `vhdl-ubsan`).
- **CodeRabbit Config & M4b — Virtual VGA Monitor UI, GL Texture & E2E Smoke (PR #43 `1d51a967`, PR #44 `0a9a5678`):**
  - Added validated `.coderabbit.yaml` (PR #43) and implemented the collapsible `VGA Monitor · J10` panel (`apps/bench3d/ui_vga.cpp`), crisp nearest/bilinear GL texture (`src/bench/3d/vga_texture.{hpp,cpp}`), `--vga-monitor` CLI flag, `bench3d.vga-caps-gating` / `bench3d.vga-attach-timeout` / `bench3d.vga-attach-rejected` / `bench3d.vga-demo-smoke` CTests (`23` `bench3d.*` total in `full-release`, `19` in `vhdl-ubsan`), and PR #44 v3 vertical-chrome & camera-pill clearance fixes (`feaf0716`, `54cf95a3`) preserving exact `3.00×` (`480×360`) integer live RTL scaling.
- **M4c — Provenance Tooling, Dual-Profile Pre-Seal Qualification & Retention Seal (`feat/phase7-m4c-provenance-seal`):**
  - Added [`tools/phase7_provenance.py`](../tools/phase_provenance.py) (`seal-sources`, `seal-retained`, `verify-sources [--live-tree]`, `verify-retained` with `PHASE7_QUALIFIED_COMMIT = None` live-tree mode, 30s Git timeouts, and symlink confinement), [`cmake/Phase7Provenance.cmake`](../cmake/PhaseProvenance.cmake), and `CMakeLists.txt` wiring (`phase7.source-integrity`, `phase7.retained-evidence`, `test_phase7_provenance`).
  - Sealed **96** Phase 7 M0a–M4c files in [`docs/validation/phase7/source-integrity.json`](validation/phase7/source-integrity.json) (**0** overlap with Phase 4/5's **50** sealed files) and **5** retained artifacts in [`docs/validation/phase7/retained-sha256.json`](validation/phase7/retained-sha256.json) (`source-integrity.json`, `qualification-summary.md`, `logs/full-release-ctest.log`, `logs/vhdl-ubsan-ctest.log`, `logs/gpu-screenshot-probe.log`).
  - **Pre-Seal `-j4` CTest (`-E '^phase7\.retained-evidence$'`):** `build/full-release` **406 / 406 passed** (`256.89 s`, 0 compiler warnings), `build/vhdl-ubsan` **242 / 242 passed** (`126.11 s`, 0 warnings, 0 UBSan runtime errors).
  - **Post-Seal Verification (`-R '^phase(4|6|7)\.'`, registered totals **407** `full-release` / **243** `vhdl-ubsan`):** **6 / 6 passed** on both `build/full-release` (`0.26 s`) and `build/vhdl-ubsan` (`0.25 s`, 0 UBSan errors); `bench3d.vga-demo-smoke` (`llvmpipe`, `1440×900`) `smpte_combined=10.14%`.
  - **Live GPU Native `--screenshot` Probe:** Verified `phase7_seal_demo_dark.png`, `phase7_seal_demo_light.png`, `phase7_seal_live_vga160.png` (active VGA bbox `480×360`, `3.00×` integer scale), and `phase7_seal_live_novga_light.png` (`1440×900` RGBA8, `AMD Radeon 860M Graphics`, 4× MSAA, FreeType-light, `0600` mode, clean `pgrep -a vzlab`) in [`docs/validation/phase7/logs/gpu-screenshot-probe.log`](validation/phase7/logs/gpu-screenshot-probe.log).

---

## 10. Phase 7.5: 100+ MHz Real-Time PL Fast-Path Engine (`perf/phase75-realtime-100mhz-pl`)

- **Branch & Historical Provenance Anchor:** Branched off `stable` @ `7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a` (PR #45); pins `PHASE7_QUALIFIED_COMMIT = "7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a"` in [`tools/phase7_provenance.py`](../tools/phase_provenance.py) while keeping `docs/validation/{phase4,phase6,phase7}/**` untouched.
- **Additive Batched Fast-Path ABI & O(1) SystemC Advancement:**
  - Added `vzlab_model_batch_entry_v1` / `vzlab_model_batch_api` / `vzlab_vga_bulk_state` in `src/model/private_abi.h` and `src/model/loader.{hpp,cpp}`, plus `ClockReset::park()` / `unpark()` and `Session::step_fast_batch()` in `src/sim/session.{hpp,cpp}` (`sc_start` O(1) horizon jump, ~60 Hz wall-clock visual publish throttle).
  - Implemented the 4-tier static analyzer and code generator (`tools/user_rtl.py`, cache schema `user-rtl-v2`) with `-fno-store-merging -fno-tree-slp-vectorize` (eliminating GCC 16.2.1 XMM→GPR partial store-forwarding stalls), Tier 3b Stack-Shadow SRA + `__attribute__((flatten))`, and snapshot-only Vivado `library tzlib;` sanitization (`user_rtl.vhdl-unused-lib`).
  - Integrated bulk-counter `VgaCapture` (`vga.bulk-parity`, bit-exact FNV-1a64 parity `c8d985503ab96d59` on `vga160_div1` and `be13b47305d066d9` on `vga640_div4`) and `PmodCardRuntime` batch edge callbacks in `src/worker/{vga_capture.hpp,pmod_card_runtime.hpp,worker.cpp}`.
- **IPC/UI Real-Time Pacing & RTX 5070 PRIME Offload:**
  - Added `kOpSimPacingSet` (`SimPacingMode::MaxSpeed | RealTime1x | TargetHz`, `kBoardVisualVersion = 13`) in `src/ipc/board_visual.hpp`, `VZLAB_PL_PACING` in `src/worker/worker.cpp`, top-bar `1× RT` / `Turbo` toggle + `Ctrl+K` palette command + `--pacing realtime|max` in `apps/bench3d/`, and `--init-zero`, `--pacing`, and `--gpu auto|nvidia|amd` (GLX PRIME offload `__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia`) in `scripts/lab.py`.
- **Benchmark Showcase & Verification Summary ([`docs/benchmarks/phase75-realtime-100mhz-pl.md`](benchmarks/phase75-realtime-100mhz-pl.md)):**
  - **Live IPC (`build/full-release` + `vzlabctl` + `vzlab-plsim`):** `teiler_zaehler_top` `0.906` → **`1,648.22 Mcyc/s`** (`1,819×` faster, `16.48×` real ZedBoard) / **`99.99 MHz`** `1× RT`; `teiler_zaehler_sim` **`2,467.18 Mcyc/s`** / **`99.87 MHz`** `1× RT` / **`20.02 Mcyc/s`** `TargetHz=20 MHz`; `vga640_div4` **`232.62 Mcyc/s`** / **`99.99 MHz`** `1× RT`; `vga160_div1` **`188.55 Mcyc/s`** / **`99.90 MHz`** `1× RT`; VHDL-08 `vga_bars.vhd` **`163.71 Mcyc/s`** / **`100.00 MHz`** `1× RT`.
  - **Dual-Profile Tests & Review:** `build/full-release` **113 / 113** passing, `build/vhdl-ubsan` **107 / 107** passing (0 compiler warnings, 0 UBSan errors including user-RTL `.so` under `-fsanitize=undefined`), post-doc `^phase(4|6|7)\.` **6 / 6** passing on both profiles, and **0** CodeRabbit findings across all 26 implementation files.

## 11. Studio UI Slice 2: Board-First Workspace (`feat/bench3d-board-first-workspace`)

- **Branch:** from `stable` @ `f66bfc54` (PR #47). No `docs/validation/**`, `apps/bench/main.cpp`, `cmake/Desktop.cmake` or `src/bench/workspace.hpp` changes.
- **Workspaces & layout (`src/bench/3d/workbench_layout.hpp`):** `WorkspaceMode {Bench, Scope, Video}`; board-first defaults (all drawers closed, 44 pt top bar). Below 1440 pt the Inspector is capped at 30 % of the width (floor 260 pt) and the analyzer at 42 % of the height below the bar. Video docks a 560 pt VGA side stage (scaled below 1440 pt) beside the board; the board keeps ≥ 40 % of the width and the two never overlap. Safe viewport at 1440×900: Bench 95.1 %, Scope 62.8 %, Video 58.1 %.
- **Top bar (`src/bench/3d/top_bar_plan.hpp`):** pure tier plan (Full ≥ 1360, Medium ≥ 1160, Compact ≥ 960, Ultra) with a fixed degrade ladder. Run/Pause, Step, Reset, the sim clock, the Bench|Scope|Video switcher, `?` and `•••` are never dropped. The clock shows time and PL cycles. `[1× RT | Turbo]` keeps its place in Demo, disabled with an explanation. Lighting rigs moved into `•••`. Resizable windows keep a minimum size of `max(960, top_bar_min_width() × UI scale)` × `max(620, workbench_min_scope_height_pt() × UI scale)`, so at 200–300 % X11 scaling the bar does not overlap and Scope keeps its analyzer.
- **Viewport:** bottom-left Camera Dock (`Hero|Top|I/O|Pmod|Ports`, `Fit` (Home), `Ortho` (O)). Pmod-aware `frame_board_to_viewport` (6 % margin; the solve enforces the 40–1800 mm distance bounds and leaves the camera unchanged when no in-range fit exists) refits on layout changes until the user orbits, pans or zooms; `OrbitCamera::preset_params` is unchanged. First-run hint chip. The F2 visibility acknowledgement is a chip at the top-left of the board view instead of a top-bar button.
- **VGA monitor (`apps/bench3d/ui_vga.cpp`):** docked `##VgaMonitorDocked` (540×405 SMPTE image at 1440×900, signal telemetry card) and a floating `VGA Monitor · J10##VgaMonitorFloat` with Pop out / Dock. `--vga-monitor` alone selects Video.
- **Keymap v2 (`src/bench/3d/keymap.hpp`):** one table (`kStudioKeymap`, no duplicate key+modifier pairs) drives dispatch, the F1/`?` Help overlay, palette keycaps and tooltips. Space = Run/Pause, S = Step, Ctrl+R = Reset, 1–8 = SW7–SW0, arrows/Enter = D-pad, Ctrl+1/2/3 = workspaces, Alt+1–5 = cameras. F2 only confirms visibility.
- **CLI:** `--workspace bench|scope|video`, alongside the existing `--workspace PATH.json`. Path operands must contain `/` or `.`, so typos such as `--workspace vidoe` are rejected.
- **Tests:** `bench3d.workbench-layout` (rewritten), new `bench3d.top-bar-plan`, `bench3d.keymap-uniqueness`, `bench3d.board-framing`; extended `bench3d.cli`, `bench3d.workspace3d` and `bench3d.cli-usage`.

## 12. Studio UI Slice 3: Tactile Hardware Deck & Onboarding (`feat/bench3d-tactile-deck-onboarding`)

- **Branch:** from `stable` @ `ff4e6287` (PR #48). No `docs/validation/**`, `apps/bench/main.cpp`, `cmake/Desktop.cmake` or `src/bench/workspace.hpp` changes.
- **Hardware Deck (`apps/bench3d/ui_deck.cpp`, `src/bench/3d/deck_layout.hpp`):** an always-visible strip directly beneath the board in Bench and Video (124 pt, or 112 pt below 1360 pt; Scope collapses it; `•••` → Hardware Deck toggles it). It has four zones and never scrolls. **(1)** LD7..LD0 lamps, live 1/0 switch digits, SW7..SW0 slide switches, `[1]..[8]` keycaps and unboxed M15..F22 pins, with a nibble gap between bits 4 and 3. **(2)** Recessed `SW` / `LD` readouts: `0b1010_0101 · 0xA5 · 165` at ≥ 1360 pt, otherwise `0xA5 · 1010_0101`. **(3)** A 5-way D-pad: click and hold for a momentary press, Shift+Click to latch (amber lock badge), and a plain click to unlatch. **(4)** A JA|JB|JC|JD Pmod rack with 2×6 pin dots and module badges; clicking a bay opens an attach/detach popover. `compute_deck_zones` falls back to a compact readout, then a 2×2 rack, then tighter gaps, then hidden readouts, so narrow Video decks still fit.
- **Button holds fix (`app_core.cpp` / `app_session.cpp`):** before this change, panel holds were released whenever the Inspector Board tab was hidden. Now momentary holds stay alive while the Deck *or* the Inspector Board tab is visible. Keyboard, 3D pointer and panel inputs are OR-ed per button (`ButtonSource`). Latches survive focus loss and panel hiding, and are cleared only by unlatching, Reset or session reset.
- **Shared Pmod helpers:** `set_pmod_oled_port`, `set_pmod_acl_port`, `set_pmod_ssd_port` (dual only JA+JB / JC+JD) and `detach_pmod_bay`, used by both the Deck rack and the Inspector. They refuse occupied headers with the existing toasts and never swap modules automatically.
- **PS/PL separation (Inspector):** PB1 (MIO50) and PB2 (MIO51) move to a `PS · MIO (not wired to PL)` card, which is hidden in live PL-only sessions. The Inspector tab `Decoders` is renamed `Protocols`.
- **Help overlay:** a `BOARD KEYS` footer strip (`[1]..[8]` → SW7..SW0, `↑ ← ↵ → ↓`) with amber leader lines projected onto parts 1–8 and BTNC (18). Lines are skipped when a part is behind the camera, off-viewport, seen from below the PCB, or under the card. When the switch row is visible, the card lifts above it and its body scrolls behind a fade if needed. It is still a single window that closes on an outside click.
- **Onboarding (interactive sessions only):** a Quick-Start strip at the top centre of the board view, with three steps that check themselves off: ① flip a switch, ② press a button or watch the LEDs, ③ Run/Pause and Step. `×` dismisses it, and `•••` → Quick-Start Guide brings it back. A 1.2 s rim pulse around SW7..SW0 and the D-pad runs on first launch. State lives in `$XDG_STATE_HOME/vzlab/onboarding.state` (fallback `~/.local/state/vzlab/`, never `/tmp`), written with a 0700 directory, a 0600 file opened with `O_NOFOLLOW|O_CLOEXEC`, and an atomic `renameat`. Reads use `O_NOFOLLOW|O_NONBLOCK` and accept only a regular file of at most 4 KiB that the user owns, so a symlink or FIFO placed at the path cannot redirect the write or hang startup. Deterministic and capture runs (`--screenshot`, `--window-out`, `--smoke-out`, display probe) never read or write it.
- **Smart analyzer lanes (`src/bench/3d/analyzer_lanes.hpp`):** the default lanes are CLK, SW and LD. SPI is added with a Pmod OLED or a live PS session; I²C is added with a Pmod ACL or a live PS session. Probed Pmod nets are appended unchanged. A live analyzer with no events shows "No signals captured yet" with `[▶ Run]` / `[Wait for trigger]`. Labels now use plain language: `Capture`, `One-shot | Continuous`, `Wait for trigger`, `Hold view`, `↑ Rising | ↓ Falling | ↕ Any edge` (Inter has no `⇅`; the protocol has no High/Low trigger kinds).
- **Polish:** darker inset Run keycap; light-theme readout and status-chip borders moved toward `border_control`; the VGA `Fit | 1:1` control disables 1:1 ("Display pane smaller than native frame — scaling to Fit") when a native frame cannot fit.
- **Persistence:** `Layout3dState.deck_open` (bool, last field; older workspaces keep the deck open).
- **Tests:** new `bench3d.deck-layout`, `bench3d.analyzer-lanes` and `bench3d.onboarding-state` (XDG/HOME path precedence, 0700/0600 modes, atomic overwrite with no temp leftovers, rejection of symlinks, FIFOs, oversized files and relative paths); `bench3d.workbench-layout` updated (deck on by default, Bench ≥ 78 % @1440×900 and ≥ 72 % @1280×720, Scope collapses the deck, Video keeps the deck plus a full-height side stage); `bench3d.workspace3d` adds a `deck_open` round trip.

## 13. Studio UI Slice 4: Live 3D XDC AR Pin Labels, Slow-Motion Clock, Tri-Surface HighlightBus & Cause-Effect Scope (`feat/bench3d-live-xdc-pins`)

- **Branch & Boundaries:** Branched off `origin/stable` @ `9275f0cb`. Zero IPC v12 wire format / `src/ipc/protocol.hpp` changes; no `docs/validation/**`, `apps/bench/main.cpp`, `cmake/Desktop.cmake`, or `src/bench/workspace.hpp` changes.
- **Live 3D XDC AR Pin Labels & Bus Brackets (`tools/user_rtl.py`, `scripts/lab.py`, `apps/bench3d/rtl_bindings.{hpp,cpp}`, `src/bench/3d/label_layout.hpp`, `apps/bench3d/ui_viewport.cpp`, `src/bench/3d/keymap.hpp`):**
  - `tools/user_rtl.py` emits `bindings.tsv` (`render_bindings_tsv`, `_ensure_bindings_tsv`, `_write_text_atomic` with `O_EXCL | O_NOFOLLOW` replacing symlinks cleanly and backfilling older cache entries) beside `manifest.json`; `scripts/lab.py` forwards `--rtl-bindings PATH.tsv` to `vzlab-bench-3d`.
  - `load_rtl_bindings` reads `bindings.tsv` via `O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC` (regular file only, `<= 64 KiB`, `<= 256` rows) and maps ZedBoard Rev D.2 CLG484 balls (`kBalls`, 68 entries) onto `ArPinGroup` (`Switch`, `Led`, `Button`, `Pmod`, `Vga`, `Clock`).
  - `infer_ar_bus_runs` collapses physically adjacent switches/LEDs driven by consecutive port bits into bus brackets (e.g. `led(5:0)`), aggregates Pmod bay and J10 VGA callouts, and `solve_ar_labels` deterministically places non-overlapping pills inside the safe viewport clear of HUD rects, anchors, and bus brackets. Key `P` (`ShortcutAction::ArPinLabels`) cycles `Off · Bound · All`.
- **Client-Side Slow-Motion PL Clock (`src/bench/3d/slow_motion.hpp`, `apps/bench3d/{app_session.cpp,ui_viewport.cpp}`):**
  - `SlowMotionClock` provides `0.5 Hz`, `2 Hz`, `10 Hz`, and `100 Hz` (`SpeedMode::Slow0_5Hz`..`Slow100Hz`) alongside worker pacing (`RealTime1x`, `MaxSpeed`), accumulating bounded wall time (`kSlowMotionMaxDtS = 2.0`, `kSlowMotionMaxBacklog = 1024.0`, `kPlCyclePs = 10'000ULL`) and dispatching whole 10 ns PL cycles purely client-side via `Op::advance` (`kSlowMotionMaxCyclesPerDispatch = 256u`, queue-idle gated with `refund`) with zero IPC protocol changes.
- **Tri-Surface `HighlightBus` (`src/bench/3d/highlight_bus.hpp`, `src/bench/3d/scene.hpp`, `apps/bench3d/{app_core.cpp,ui_deck.cpp,ui_analyzer.cpp,ui_viewport.cpp}`):**
  - `HighlightTarget` (`highlight_from_part`, `highlight_from_net`, `highlight_from_deck_{sw,led,btn,pmod}`) keeps 3D board parts (`SceneInput::cross_highlight_part_min/max`), Hardware Deck controls (`deck_ring_target()`), AR pin labels (`HighlightSource::ArLabel`), and Logic Analyzer lanes synchronized across hover and click pulses.
- **Cause-and-Effect Scope Markers (`src/bench/3d/scope_markers.hpp`, `apps/bench3d/{app_session.cpp,ui_analyzer.cpp}`):**
  - `push_input_marker` stamps student switch/button edges (`kInputMarkerCap = 32u`, e.g. `en ↑ (you)`) on the analyzer timeline; `first_net_change_at_or_after` and `format_effect_delta` measure and format the first subsequent LED transition (`0 ns (comb)`, `+800 ps (comb)`, `+3 cyc (30 ns)`).
- **Tests (`cmake/Bench3d.cmake`, `tests/bench3d/test_bench3d_headless.cpp`, `tests/bench3d/cli_usage.py`, `tests/user_rtl/test_user_rtl.py`):**
  - Added `bench3d.ar-label-layout`, `bench3d.rtl-bindings`, `bench3d.highlight-bus`, `bench3d.slow-motion`, and `bench3d.input-markers`; extended `bench3d.cli`, `bench3d.keymap-uniqueness`, `bench3d.cli-usage`, `user_rtl.xdc-parser`, and `user_rtl.verilog-e2e`.

### Showcase PRs #52–#55: Ship-Ready Bugfix, Core Hardening & Precision Lab Instrument (`stable` @ `760096f1`)

- **PR #52 (`b14c0d72`) — Ship-ready bugfix:** cursor-anchored scroll zoom (plus `=`/`-` keyboard zoom), fixed overhead top-view bench lamp, HUD z-order and the `PWR_SW` (`SW8`) virtual power rail (power-off pauses the worker, power-on cold-boot resets).
- **PR #53 (`7465d44d`) — Precision Lab Instrument v2:** bundled OFL fonts, 48 px top bar, live orientation puck (click toggles Top/Hero), Alt-hold (400 ms) Shortcut X-Ray, and 2-line Datasheet AR margin callouts.
- **PR #54 (`f7893fb1`) — Core P0 instrumentation / RTL / launcher hardening:** supervisor cursor sync, hello isolation, trigger pause, launcher trust and RTL bit-index fixes.
- **PR #55 (`760096f1`) — 100× Unslop redesign:** flat benchtop faceplate; stroked boxes cut from 55 to 0; truthful Scope / Video / Inspector (`bit SW0 ▾` trigger, 100 MHz `clk` envelope, `Integer` VGA scaling, recessed `well` bezel, unframed `SIGNAL` telemetry). Verified on the NVIDIA GeForce RTX 5070 (`"tier": "gpu"`).
- **Showcase refresh (`docs/unslop-showcase-refresh`, PR 4):** all six `docs/assets/readme/*.png` re-captured on the RTX 5070 via GLX PRIME offload (never `--software`; `window_summary.json` `"tier": "gpu"` verified for each); named `studio-release` CMake configure/build/test preset; README Trusted-RTL note and a repository-backed `vga_bars.vhd` + `zedboard_vga.xdc` quickstart; `S` documented as one full 100 MHz cycle (10 ns); **Hold view** (display freeze) distinguished from stopping worker acquisition; `docs/BUILD.md` `--i2c` corrected to `--profile i2c`.
