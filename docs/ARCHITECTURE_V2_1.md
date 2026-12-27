# Master Architecture v2.1 Reference & Specification

## 1. System Overview & Document Precedence
`Virtual_ZedBoard_Lab` is a hardware emulation platform modeling the AMD/Xilinx Zynq-7000 (ZedBoard) architecture. It couples a multi-core ARM Cortex-A9 Processing System (QEMU Remote-Port) with an event-driven Programmable Logic (PL) engine implemented in SystemC, C++20, Verilator, and GHDL.

**Document Precedence:**
This document records the binding architectural invariants established by the accepted **Master Architecture v2.1 amendment** (historical pre-v2.1 drafts and review logs remain preserved in Git history). Active ADRs under [`docs/adr/`](adr/0001-phase6-3d-zedboard-bench.md) and sealed validation manifests under `docs/validation/` govern milestone execution.

---

## 2. Core v2.1 Architectural Invariants

### Invariant 1: Single Time Authority & External Stimulus Admission Barrier
- **Kernel Ownership:** A single simulation owner thread enters SystemC. SystemC is the sole authority for physical emulation time.
- **Deferred-Update Channels:** Actor boundaries communicate via deferred-update channels. Direct cross-actor state mutation is prohibited.
- **External Admission Barrier:** External stimuli due at time $T$ are admitted strictly *after* the kernel processes and settles scheduled clock activity at $T$. Admitted stimuli trigger an additional settling pass at the same physical timestamp, ensuring deterministic post-edge semantics without artificial resolver delay hops.

### Invariant 2: Process Isolation & Cold Restart (No `dlclose`)
- To avoid glibc/TLS unloading hazards and destructor leaks inherent in C++ shared libraries, dynamic reloading via `dlclose` is prohibited.
- Component replacement or worker recovery executes via process-level cold restart. The supervisor guarantees clean resource reclamation.

### Invariant 3: Four-State Pin Resolution & Explicit Open-Drain Triples
- Top-level bidirectional model boundaries are strictly decomposed into explicit signal triples:
  - `pin_i`: Resolved input value (0, 1, X, Z).
  - `pin_o`: Output drive value.
  - `pin_oe`: Output enable (`0` = released/high-impedance, `1` = active drive).
- **Open-Drain Protocol:** Devices drive `pin_o = 0` with `pin_oe = 1` to pull low, or `pin_oe = 0` to release to pull-up resistors.
- Automatic synthesis-based top-level inout extraction (`--pins-inout-enables`) is quarantined. An explicit four-state central resolver resolves pull-ups, bus contention, and floating lines.
- **Pin & Protocol Fault Injection:** The central resolver dynamically enforces four-state fault overrides (`stuck_0`, `stuck_1`, `force_x` with contention increment, `open_z`, and `invert`) across canonical signal channels (`0..20` PL nets, `21..26` SPI0/I2C0 nets, and `27..58` JA–JD Pmod header nets via `PmodMux`) with strict cold-restart isolation.

### Invariant 4: C11 Plugin ABI & Retired Dynamic Timers
- Plugins conform to the strict C11 ABI defined in [`include/vzlab/plugin_v1.h`](../include/vzlab/plugin_v1.h) (exporting solely `vzlab_plugin_entry_v1`).
- Dynamic timer pools inside plugins are retired in favor of deterministic host-driven clock and step dispatch. Plugin callbacks are transactional: failed callbacks abort the session and prevent corrupted state advancement.

### Invariant 5: Reset-Patched AXI-Lite & Bounded Non-Posted DMA
- Upstream Remote-Port bridges are patched to cleanly abort in-flight transfers during fabric reset.
- PL-initiated DMA operations are strictly bounded to the exact managed DDR buffer aperture `[0, 0x08000000)` (128 MiB). Transfers targeting OCM, MMIO, or ACP are rejected by the trusted adapter. Posted writes bypassing memory barriers are forbidden.

### Invariant 6: Bulk Shared-Memory Leases
- Cross-process event streams, framebuffers, and traces use reference-counted or seqlock-guarded shared memory (`memfd` / POSIX SHM).
- Consumers acquire bounded-lifetime read leases; crash recovery automatically reclaims abandoned lease slots without stalling the emulation pipeline.

### Invariant 7: Raw Ordered Event Capture & In-Process `libsigrokdecode` Ban
- **Raw Event Ordering:** Triggers, protocol decoders, and analyzers MUST consume raw ordered `(time_ps, local_delta, sequence)` event tuples directly from the capture engine, never lossy rendering or drawing summaries.
- **In-Process `libsigrokdecode` Ban:** Linking `libsigrokdecode` in-process is prohibited due to GPL-3.0 licensing constraints, `glib` runtime threading assumptions, and `GPrivate` destruction hazards in C++20 shared libraries.
- **Clean-Room In-Process Protocol Decoders:** Protocol decoding for SPI Mode 0, I2C 7-bit, and UART 8N1 is implemented via clean-room, zero-dependency C++20 state machines with explicit IEEE 1164 0/1/X/Z taint propagation, open-drain pull-up modeling, and zero dynamic memory allocation during stream processing.

---

## 3. Peripheral Memory & IRQ Map

The Processing System connects to PL peripherals via Zynq-7000 `M_AXI_GP0` and PS peripherals via Remote-Port:

| Peripheral Base | Aperture | Target Module | Function / Details | IRQ Line |
| :--- | :--- | :--- | :--- | :--- |
| `0x00000000` | 128 MB | DDR Memory | Managed DDR Buffer Aperture `[0, 0x08000000)` (OCM/MMIO/ACP rejected) | — |
| `0x43C00000` | 64 KB | `lab_axil` | GPIO, LEDs, 8-bit Slide Switches, Pushbuttons | `IRQF2P[0]` (GIC 61) |
| `0x43C10000` | 64 KB | `lab_dma` | Coherent Scatter-Gather / Bounded Buffer DMA | `IRQF2P[1]` (GIC 62) |
| `0x43C20000` | 64 KB | `lab_spi` | SPI Master Controller (`0x56535031`) & External EEPROM Plugin | — |
| `0x43C30000` | 64 KB | `lab_i2c` | I2C Master Controller (`0x56493231`) & Open-Drain Register Device | — |
| `0xE000B000` | 4 KB | `GEM0` | Cadence Gigabit Ethernet MAC (PHY `0`, Marvell `88E1512`) | GIC SPI #22 (IRQ 54) |
| `0xE000C000` | 4 KB | `GEM1` | Cadence Gigabit Ethernet MAC (PHY `7`, Marvell `88E1512`) | GIC SPI #45 (IRQ 77) |

---

## 4. Architectural Milestones & Current State

See [`PROGRESS.md`](PROGRESS.md) for the complete milestone ledger (Phases 1A–7.5, Studio UI Slices 1–4, Showcase/Vivado/Redesign PRs, and the Neon architectural overhaul) and [`../IMPLEMENTATION.md`](../IMPLEMENTATION.md) for the current module map.

### Explicit Deferrals & Non-Claims
- **In-Process Protocol Decoders:** External `libsigrokdecode` linkage is banned in-process; clean-room zero-dependency C++20 protocol decoders are implemented natively with four-state support.
- **Metastability:** Analog setup/hold violation and metastability physics are not simulated. Edge-coincident events follow deterministic digital ordering.
- **Instruction Replay:** Cross-domain replay between asynchronous QEMU execution and PL clock cycles is not claimed; deterministic replay applies to PL input vectors under recorded stimulus.
- **Host PTY Scope:** UART terminal relay operates over WSL/Linux pseudoterminals (`/dev/pts/*`); Windows COM port forwarding is not included.
