# Master Architecture v2.1 Reference & Specification

## 1. System Overview & Document Precedence
`Virtual_ZedBoard_Lab` is a hardware emulation platform modeling the AMD/Xilinx Zynq-7000 (ZedBoard) architecture. It couples a multi-core ARM Cortex-A9 Processing System (QEMU Remote-Port) with an event-driven Programmable Logic (PL) engine implemented in SystemC, C++20, Verilator, and GHDL.

**Document Precedence:**
This document records the binding architectural invariants established in the accepted **Master Architecture v2.1 amendment** (archived verbatim in [`docs/archive/Virtual_ZedBoard_New_Chat_Prompt.md`](archive/Virtual_ZedBoard_New_Chat_Prompt.md)). It supersedes outdated positions in [`docs/archive/Master_Architecture_v2.md`](archive/Master_Architecture_v2.md) and [`docs/archive/Architecture_Audit.md`](archive/Architecture_Audit.md). Active phase contracts and validation manifests govern milestone execution.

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
- **Pin & Protocol Fault Injection (Phase 4C):** The central resolver dynamically enforces four-state fault overrides (`stuck_0`, `stuck_1`, `force_x` with contention increment, `open_z`, and `invert`) across all 27 canonical signal channels (`0..20` PL nets, `21..25` SPI0 nets, and `10, 11, 26` I2C0 nets) with strict cold-restart isolation.

### Invariant 4: C11 Plugin ABI & Retired Dynamic Timers
- Plugins conform to the strict C11 ABI defined in [`include/vzlab/plugin_v1.h`](../include/vzlab/plugin_v1.h).
- Dynamic timer pools inside plugins are retired in favor of deterministic host-driven clock and step dispatch. Plugin callbacks are transactional: failed callbacks abort the session and prevent corrupted state advancement.

### Invariant 5: Reset-Patched AXI-Lite & Bounded Non-Posted DMA
- Upstream Remote-Port bridges are patched to cleanly abort in-flight transfers during fabric reset.
- PL-initiated DMA operations are strictly bounded to the exact managed DDR buffer aperture `[0, 0x08000000)` (128 MiB). Transfers targeting OCM, MMIO, or ACP are rejected by the trusted adapter. Posted writes bypassing memory barriers are forbidden.

### Invariant 6: Bulk Shared-Memory Leases
- Cross-process event streams, framebuffers, and traces use reference-counted, explicit memory leases.
- Consumers acquire bounded-lifetime read leases; crash recovery automatically reclaims abandoned lease slots without stalling the emulation pipeline.

### Invariant 7: Raw Ordered Event Capture & In-Process `libsigrokdecode` Ban
- **Raw Event Ordering:** Triggers, protocol decoders, and analyzers MUST consume raw ordered `(time_ps, local_delta, sequence)` event tuples directly from the capture engine, never lossy rendering or drawing summaries.
- **In-Process `libsigrokdecode` Ban:** Linking `libsigrokdecode` in-process is prohibited due to GPL-3.0 licensing constraints, `glib` runtime threading assumptions, and `GPrivate` destruction hazards in C++20 shared libraries.
- **Clean-Room In-Process Protocol Decoders (Phase 4B):** Protocol decoding for SPI Mode 0, I2C 7-bit, and UART 8N1 is implemented via clean-room, zero-dependency C++20 state machines with explicit IEEE 1164 0/1/X/Z taint propagation, open-drain pull-up modeling, and zero dynamic memory allocation during stream processing.

---

## 3. GP0 Peripheral Memory & IRQ Map

The Processing System connects to PL peripherals via the Zynq-7000 `M_AXI_GP0` port:

| Peripheral Base | Aperture | Target Module | Function / Details | IRQ Line |
| :--- | :--- | :--- | :--- | :--- |
| `0x00000000` | 128 MB | DDR Memory | Managed DDR Buffer Aperture `[0, 0x08000000)` (OCM/MMIO/ACP rejected) | — |
| `0x43C00000` | 64 KB | `lab_axil` | GPIO, LEDs, 8-bit Slide Switches, Pushbuttons | `IRQF2P[0]` (GIC 61) |
| `0x43C10000` | 64 KB | `lab_dma` | Coherent Scatter-Gather / Bounded Buffer DMA | `IRQF2P[1]` (GIC 62) |
| `0x43C20000` | 64 KB | `lab_spi` | SPI Controller & External EEPROM Peripheral | — |
| `0x43C30000` | 64 KB | `lab_i2c` | I2C Controller & Register Device Peripheral | — |

---

## 4. Architectural Roadmap & Current State

```
[Phase 1A..1C] Complete     [Phase 2A..2D] Complete     [Phase 3A..3D] Complete      [Phase 4A..4C] Complete
- Headless C++20 / SystemC   - ARM Cortex-A9 Boot        - Host PTY Linux UART        - SHM Event Capture Engine
- VHDL / GHDL Ingestion      - Linux UIO Integration     - SPI Device Plugins (EEPROM)- Protocol Decoders & LOD
- Native ImGui / Supervisor  - Coherent Buffer DMA       - I2C Device Plugins         - Composable Workspaces
                             - Dual-Core SMP Bringup     - Unified Lab Launch CLI     - General Fault Injection
```

### Explicit Deferrals & Non-Claims
- **In-Process Protocol Decoders:** External `libsigrokdecode` linkage is banned in-process; clean-room zero-dependency C++20 protocol decoders are implemented natively with four-state support.
- **Metastability:** Analog setup/hold violation and metastability physics are not simulated. Edge-coincident events follow deterministic digital ordering.
- **Instruction Replay:** Cross-domain replay between asynchronous QEMU execution and PL clock cycles is not claimed; deterministic replay applies to PL input vectors under recorded stimulus.
- **Host PTY Scope:** UART terminal relay operates over WSL/Linux pseudoterminals (`/dev/pts/*`); Windows COM port forwarding is not included.
