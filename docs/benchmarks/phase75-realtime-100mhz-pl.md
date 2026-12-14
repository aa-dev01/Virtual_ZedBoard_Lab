# Phase 7.5: 100+ MHz Real-Time Batched PL Fast-Path & Benchmark Dossier

**Branch:** `perf/phase75-realtime-100mhz-pl` (branched off `stable` @ `7a1ce32e`)  
**Scope:** Batched PL Fast-Path ABI (`vzlab_model_batch_entry_v1`), 4-Tier Static RTL Analyzer (`user-rtl-v2`), Real-Time 1× / TargetHz / Turbo PL Pacing (`kOpSimPacingSet`), NVIDIA RTX 5070 GLX PRIME Offload, and Unmodified Vivado VHDL Library Sanitization.

---

## 1. Executive Summary & Live IPC Before/After Comparison

Prior to Phase 7.5 (`stable` @ `7a1ce32e`), the PL simulation worker executed every RTL clock cycle through 32-cycle SystemC micro-chunks with per-`5 ns` `ClockReset` coroutine switches and Verilator's full `VerilatedEvalLoop` dispatch—throttling an unmodified 100 MHz Vivado VHDL lab (`teiler_zaehler_top`) to **`0.906 Mcyc/s`** (`~17.7 s` wall time per `160 ms` LED step).

Phase 7.5 introduces an additive **`vzlab_model_batch_entry_v1`** batched fast-path ABI paired with O(1) `ClockReset::park()` SystemC time-advancement, a 4-tier static C++ analyzer/code-generator (`tools/user_rtl.py`, cache schema `user-rtl-v2`), bulk-counter `VgaCapture`, and an adaptive IPC/CLI PL pacing governor (`VZLAB_PL_PACING`, `kOpSimPacingSet`, `--pacing realtime|max`).

Measured end-to-end across **live IPC (`build/full-release` + `vzlabctl` + `vzlab-plsim`)**:

| Workload | Legacy `stable` (`7a1ce32e`) | Phase 7.5 `MaxSpeed` (Turbo) | Speedup vs. Legacy | Speedup vs. 100 MHz Silicon | Phase 7.5 `1× RT` (`VZLAB_PL_PACING=realtime`) | `TargetHz=20 MHz` |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Unmodified Vivado VHDL Lab** (`teiler_zaehler_top`, `PERIOD_MS=160`, 100 MHz) | `0.906 Mcyc/s` (`~17.7 s` / 160 ms LED step) | **`1,648.22 Mcyc/s`** (`836,000,001` cyc / `0.5072 s`, LED `0 -> 52`) | **`1,819×`** | **`16.48×`** | **`99.99 MHz`** (`1.1300 sim s` / `1.1302 wall s`, LED `0 -> 1 -> ... -> 7` @ ~`160 ms`) | — |
| **SV 64-State Counter** (`teiler_zaehler_sim`) | — | **`2,467.18 Mcyc/s`** | — | **`24.67×`** | **`99.87 MHz`** | **`20.02 Mcyc/s`** |
| **Live 640×480 VGA** (`vga640_div4` + full `VgaCapture`) | — | **`232.62 Mcyc/s`** | — | **`2.33×`** | **`99.99 MHz`** | — |
| **Live 160×120 VGA** (`vga160_div1` + full `VgaCapture`) | — | **`188.55 Mcyc/s`** | — | **`1.89×`** | **`99.90 MHz`** | — |
| **VHDL-08 320×240 VGA** (`vga_bars.vhd` + XDC + full `VgaCapture`) | — | **`163.71 Mcyc/s`** | — | **`1.64×`** | **`100.00 MHz`** | — |

---

## 2. Test Machine & Silicon Audit

All measurements were collected on native Linux without `ccache` wrappers (`PATH=/usr/bin:/bin:/usr/local/bin`):

- **CPU:** **AMD Ryzen AI 7 350** (Krackan Point)
  - **4× Zen 5 P-cores:** max **`5.091 GHz`**, CPPC `pref=208`
  - **4× Zen 5c E-cores:** max **`3.506 GHz`**, CPPC `pref=135`
  - **Cache & ISA:** `48 KiB` L1d/core, `1 MiB` L2/core, `16 MiB` shared L3, AVX-512, **`46.48 GB/s`** single-core `memcpy`
  - **Affinity Impact:** Pinning the simulation thread to a Zen 5 P-core eliminates a **`1.452×`** Zen 5c E-core frequency/micro-architecture penalty.
- **Discrete GPU (3D Workbench Render Offload):** **NVIDIA GeForce RTX 5070 Laptop GPU** (`8,151 MiB` VRAM, Blackwell `GB206M`, `3,090 MHz` max SM clock, PCIe Gen4 x8)
  - Invoked automatically by `scripts/lab.py` (`--gpu auto|nvidia|amd`) via GLX PRIME offload (`__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia`) at `1440×900`, `4× MSAA`, `4096` PCB atlas, and `2048` shadow map.
  - Offloading 3D PBR rendering to the discrete RTX 5070 isolates the shared APU SoC TDP, L3 cache, and DDR5 memory bandwidth budget for the CPU-bound PL worker.
- **Integrated GPU & NPU:** **AMD Radeon 860M** iGPU and **XDNA 2** NPU. Serial loop-carried RTL execution at `0.60 ns/cyc` (`1.667 GHz` effective clock-step rate on `teiler_zaehler_top`) cannot be offloaded across `~5–15 µs` PCIe kernel launch boundaries, making Zen 5 single-thread scalar throughput the primary PL scaling axis while the dGPU handles 3D visualization.
- **Toolchain & OS:** Fedora 44, Linux kernel `7.3.6`, GCC `16.2.1`, Verilator `5.052`, GHDL `6.0.0`.

---

## 3. Micro-Architectural Escalation Table & Chunk Sensitivity

### 3.1 Raw C / Verilator Ceilings (Zen 5 `cpu4`, `Mcyc/s`)

| Optimization Tier | Mechanism | `teiler_zaehler_top` (Vivado VHDL Lab) | `vga160_div1` (`160×120` + `VgaCapture`) | `vga640_div4` (`640×480` + `VgaCapture`) | `vga_bars.vhd` (VHDL-08 `320×240` + `VgaCapture`) |
| :--- | :--- | :---: | :---: | :---: | :---: |
| **Tier 0a** | Legacy live SystemC IPC (`32`-cycle chunks) | `0.906` | — | — | — |
| **Tier 0b** | Raw `dlopen` baseline (unbatched `step()`) | `27.28` | `27.76` | `27.00` | `11.47` |
| **Tier 1** | Batched `r.eval() × 2` inside C++ wrapper | `38.56` | `32.07` | `32.38` | `24.92` |
| **Tier 1.5** | General dual-edge direct evaluation | `503.65` | — | — | — |
| **Tier 2a** | Direct Verilator `___eval_nba` fast loop | `309.26` | `131.93` | `134.36` | `100.81` |
| **Tier 3a** | `+ -fno-store-merging -fno-tree-slp-vectorize` | `1,235.86` | `175.14` | `146.65` | `101.97` |
| **Tier 3b** | **Stack-Shadow SRA + `flatten` + Bulk `VgaCapture`** | **`1,667.82`** | **`341.45`** (`12,934 FPS`) | **`378.10`** (`225.1 FPS` @ `640×480`) | **`127.55`** |

### 3.2 Batch Chunk-Size Sensitivity (`teiler_zaehler_top`, Tier 3b SRA)

Across batch sizes from `10k` cycles (`100 µs` simulated window) up to `20M` cycles, Tier 3b Stack-Shadow SRA maintains virtually flat throughput (`1,663.80` to `1,667.82 Mcyc/s`): **`< 0.2%` chunk overhead**, preserving sub-millisecond interactive input responsiveness (switches, buttons, and Pmod stimulus) without sacrificing GHz-class PL throughput.

---

## 4. Root Causes & x86-64 Disassembly (`objdump -d`) Findings

1. **SystemC Coroutine & Micro-Chunk Publish Elimination (`ClockReset::park()`):**
   - Legacy execution woke the SystemC scheduler every `5 ns` half-period and published snapshots every `32` cycles.
   - `Session::step_fast_batch` (`src/sim/session.cpp`) now engages `ParkGuard` (`ClockReset::park()`), executes up to millions of cycles inside `vzlab_model_batch_api::step_batch`, reschedules `clock_tick_` via `ClockReset::unpark(advance_ps)`, and advances SystemC time in a single O(1) `sc_core::sc_start(ps(advance_ps), sc_core::SC_RUN_TO_TIME)` call, throttled on the IPC side to `~60 Hz` wall-clock visual publishing.
2. **Bypassing Verilator `5.052` `VerilatedEvalLoop` Overhead:**
   - Standard `eval()` dispatch through `VerilatedEvalLoop` incurred **`23` virtual calls** plus **`2×` `VlDeleter::deleteAll()`** invocations per clock cycle.
   - Tier 2+ generated wrappers invoke the specialized sequential/comb evaluation path directly across the batch horizon.
3. **Eliminating GCC `16.2.1` XMM→GPR Partial Store-Forwarding Stalls (`3.93×` Jump):**
   - `objdump -d` inspection of Tier 2a exposed GCC `16.2.1` `-fstore-merging` and `-ftree-slp-vectorize` packing neighboring `VlSelf` byte/halfword fields with `vmovd`/`vpshufd`/`vmovq` vector stores, triggering cross-width store-to-load forwarding stalls on scalar reads (**`16.2` CPU clk/cyc**).
   - Compiling the specialized batch translation unit with `-fno-store-merging -fno-tree-slp-vectorize` eliminated the XMM→GPR forwarding hazard, dropping execution to **`4.12` CPU clk/cyc** — an immediate **`3.93×` speedup** (`309.26` → `1,235.86 Mcyc/s` on `teiler_zaehler_top`).
4. **Tier 3b Stack-Shadow Scalar Replacement of Aggregates (SRA) + `__attribute__((flatten))`:**
   - Hoisting loop-carried `VlSelf` register state into local scalar stack/register variables and flattening the batch kernel produced a **`16`-instruction x86-64 inner loop** with **`0` memory loads and `0` memory stores**.
   - Measured execution reached **`3.06` CPU clk/cyc** — **`98.0%`** of Zen 5's theoretical `3`-cycle integer ALU dataflow ceiling (`1,667.82 Mcyc/s` @ `5.091 GHz`).
5. **Bulk-Counter `VgaCapture` (`vzlab_vga_bulk_state`):**
   - Per-cycle C++ callbacks for VGA signal inspection cost **`3.87 ns/cyc`**.
   - `vzlab_vga_bulk_state` (`src/model/private_abi.h`, `src/worker/vga_capture.hpp`) tracks horizontal/vertical sync counters and pixel sampling inline across active scanlines, cutting capture overhead to **`0.23 ns/cyc`** while preserving bit-exact **FNV-1a64** framebuffer parity:
     - `vga160_div1`: **`c8d985503ab96d59`**
     - `vga640_div4`: **`be13b47305d066d9`**

---

## 5. Usability, Correctness & Verification Summary

- **Unmodified Vivado VHDL Library Support:** `tools/user_rtl.py` automatically detects and sanitizes Vivado library clauses (`library tzlib;`) on the staged snapshot copy without mutating user source files (verified by `user_rtl.vhdl-unused-lib`).
- **Deterministic Initialization & Async Reset Verification:** `--init-zero` vs. async `BTNC` reset verified across **`1,024,000,001` cycles** on `teiler_zaehler_top`, stepping cleanly `0 -> 1 -> ... -> 63 -> 0` at exact **`16,000,000`-cycle** intervals.
- **Dual-Profile Builds, UBSan & CodeRabbit Verification:**
  - `build/full-release`: **`113 / 113`** targeted/qualified CTests passing (`0` compiler warnings under `-std=c++20` / `-std=c11 -Wall -Wextra -Wpedantic -Werror`).
  - `build/vhdl-ubsan`: **`107 / 107`** targeted/qualified CTests passing (`0` warnings, `0` UBSan runtime errors), plus user-RTL `.so` execution under `-fsanitize=undefined` with **`0` UBSan errors**.
  - **Provenance Integrity:** Post-doc `ctest -R '^phase(4|6|7)\.'` **`6 / 6`** passing on both `build/full-release` and `build/vhdl-ubsan`; `docs/validation/{phase4,phase6,phase7}/**` untouched (`PHASE7_QUALIFIED_COMMIT` pinned to `7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a`).
  - **CodeRabbit CLI Review:** **`0` actionable findings** across all **26** Phase 7.5 implementation files and clean review across documentation updates.
