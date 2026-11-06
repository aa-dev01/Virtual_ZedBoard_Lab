# Phase 4A — Bounded Shared-Memory Raw-Event Capture Ring & Trigger Engine

## 1. Overview & Architectural Scope

Phase 4A introduces a bounded, lock-free, zero-copy shared-memory raw-event capture ring and an exact, deterministic four-state trigger engine into `Virtual_ZedBoard_Lab`. This infrastructure provides logic-analyzer instrumentation across all 32 hardware nets spanning Programmable Logic (PL) cores, Processing System (PS) MIO pins, and active peripheral buses (SPI0, I2C0, UART), without degrading simulation throughput or breaking established SystemC and C11 plugin ABI invariants.

### Key Architectural Invariants
1. **Zero-Copy Lock-Free Ring Buffer (`AnalyzerRegion` in IPC v9):**
   - The shared memory layout is bumped to IPC layout version 9 (`vzlab::ipc::version = 9`).
   - A dedicated 1 MiB circular buffer (`AnalyzerRegion`) is embedded in `vzlab::ipc::Region` at offset `analyzer_offset`.
   - Capacity: exactly 8,192 event slots (`analyzer_capacity = 8192`).
   - Slot layout: each `EventSlot` is 128 bytes with 64-byte alignment (`alignas(64)`), padded with 56 reserved bytes to prevent false sharing across CPU cache lines. Total event buffer size is $8,192 \times 128 = 1,048,576\text{ bytes}$ (1 MiB).
   - Slot synchronization: process-shared seqlock protocol. Readers verify `write_seq` equality (`seq1 == seq2` and `seq1 == 2 * (ord + 1)`), guaranteeing atomic, tear-free reads without kernel futexes or mutex locks.
   - Status publication: triple-buffered status slot array (`std::array<AnalyzerStatusSlot, snapshot_slots>`) operating via compare-and-swap (CAS) lock-free lease acquisition (`claim(ownership, free_slot/ready, writing)`), matching the verified C11 `Snapshot` publication model.
   - Region header size: `sizeof(Header) == 80` bytes, validated across all client connections.

2. **Deterministic Ordered-Event Trigger Engine (`vzlab::trace::Analyzer`):**
   - Ingests canonical raw event batches from `vzlab::Capture` sorted deterministically by `(time_ps, local_delta, net_id)`.
   - Supports 4-state IEEE 1164 logic evaluation (`0`, `1`, `X`, `Z`) across edge and level triggers.
   - Supports cross-net level qualifiers with same-delta pre-update evaluation.
   - Governs pre-trigger continuous ring circular overwrite, post-trigger capture window acquisition, and final buffer freeze.
   - Implements settled delta boundary `pause_on_trigger` for PL simulation workers.

---

## 2. Shared-Memory IPC Layout (IPC v9)

The layout of `vzlab::ipc::Region` is extended with `AnalyzerRegion` while preserving existing command rings, acknowledgment rings, and snapshot slots:

```
+---------------------------------------------------------------------------------+
| Region Header (80 bytes)                                                        |
| magic (0x565a4c4142495043) | version (9) | header_bytes (80) | region_bytes     |
| generation | commands_offset | acks_offset | slots_offset | analyzer_offset     |
| slot_bytes | slot_count (3) | capacity (32) | role                              |
+---------------------------------------------------------------------------------+
| Atomic alive (64 B) | Atomic dropped (64 B)                                     |
+---------------------------------------------------------------------------------+
| SPSC Commands Ring (Ring<Message>, 32 entries)                                  |
+---------------------------------------------------------------------------------+
| SPSC Acks Ring (Ring<Message>, 32 entries)                                      |
+---------------------------------------------------------------------------------+
| Snapshot Triple-Slots (3 x Slot, 1152 B each, alignas(64))                      |
+---------------------------------------------------------------------------------+
| AnalyzerRegion (alignas(64)):                                                   |
|   Atomic write_cursor (64 B)                                                    |
|   3 x AnalyzerStatusSlot (256 B each, alignas(64))                              |
|   8192 x EventSlot (128 B each, alignas(64)) = 1,048,576 B (1 MiB)              |
+---------------------------------------------------------------------------------+
```

### EventSlot Data Structure
```cpp
struct alignas(64) EventSlot {
    uint64_t write_seq;     // Seqlock write sequence (odd: writing, even: stable)
    uint64_t time_ps;       // Simulation timestamp in picoseconds
    uint64_t local_delta;   // SystemC delta cycle index
    uint64_t sequence;      // Monotonic event sequence number
    uint32_t net_id;        // Canonical 32-channel net ID (0..31)
    uint32_t flags;         // Event flags (bit 0: event_flag_trigger_hit)
    Value    value;         // 4-state logic value (bits, x, z, width, reserved)
    uint8_t  pad[56];       // Cache-line padding to 128 bytes
};
static_assert(sizeof(EventSlot) == 128 && alignof(EventSlot) == 64);
```

### Seqlock Read/Write Protocol
- **Writer (`append_analyzer_event`):**
  1. Load current `ord = load(write_cursor)`.
  2. Index into ring: `target = events[ord % analyzer_capacity]`.
  3. Store odd sequence `2 * ord + 1` with `std::memory_order_release` to indicate an in-progress update.
  4. Copy `time_ps`, `local_delta`, `sequence`, `net_id`, `flags`, and `value`.
  5. Store even sequence `2 * (ord + 1)` with `std::memory_order_release` to mark the slot committed.
  6. Increment `write_cursor` to `ord + 1`.
- **Reader (`read_analyzer_events`):**
  1. Determine valid ring slice from `write_cursor`: `start = max(cursor - capacity, 0)`.
  2. For each `ord` from `start` to `cursor`:
     - Load `seq1 = target.write_seq` with `std::memory_order_acquire`.
     - Read slot fields into a local copy.
     - Load `seq2 = target.write_seq` with `std::memory_order_acquire`.
     - Accept slot if and only if `seq1 == seq2` and `seq1 == 2 * (ord + 1)`. If torn by a subsequent ring wrap, the slot is safely discarded.

---

## 3. Canonical 32-Channel Net Registry & Invariant Elaboration

The analyzer registers up to 32 canonical channels (`0..31`). In order to maintain stability across disparate simulation modes (PL-only, ARM bare-metal, Linux UIO, dual-A9 SMP) and preserve `DriverHandle` validation invariants in `vzlab::Net`, a dedicated `capture_id_` is separated from the net's internal elaboration handle ID (`id_`):

```cpp
class Net : public sc_prim_channel {
    // ...
    uint16_t id_;           // DriverHandle elaboration index (invariant)
    uint32_t capture_id_{}; // Public analyzer channel index (0..31)
    Capture* capture_{};
public:
    void rebind_capture(Capture& capture, uint32_t capture_id) {
        capture_ = &capture;
        capture_id_ = capture_id;
    }
};
```

### Net Channel Allocations

| Channel ID | Canonical Name | Mode / Context | Description |
| :--- | :--- | :--- | :--- |
| `0` | `clk` | PL / Top | Master clock (100 MHz, 10,000 ps period) |
| `1` | `reset_n` / `fabric_reset` | PL / ARM PS | Active-low reset (PL reset or PS fabric reset 0) |
| `2` | `rom_data` | PL | ROM peripheral data bus (8-bit) |
| `3` | `external_ff` | PL | External flip-flop test net |
| `4` | `stimulus` | PL | Internal stimulus generator |
| `5` | `pull_low` | PL | Open-drain pull-down net |
| `6` | `sda` | PL | I2C open-drain test net |
| `7` | `addr` | PL | Peripheral address bus (8-bit) |
| `8` | `comb` | PL | Combinational logic output |
| `9` | `captured` | PL | Testbench capture probe |
| `10` | `cross_capture` / `i2c_scl` | PL / I2C0 MIO | Cross-domain capture net or I2C0 SCL |
| `11` | `stim_capture` / `i2c_sda` | PL / I2C0 MIO | Stimulus capture net or I2C0 SDA |
| `12` | `sda_read` / `irq` | PL / ARM PS | SDA read-back net or PS fabric IRQ |
| `13` | `sync_count` | PL | Synchronous edge counter output |
| `14` | `skew_clk` | PL | Skewed clock domain test net |
| `15` | `loop` | PL | Feedback loop net |
| `16` | `switches` | PL / Front Panel | 8-bit slide switches (`sw0..7`) |
| `17` | `buttons` | PL / Front Panel | 5-bit push buttons (`btn0..4`) |
| `18` | `leds` / `gpio` | PL / Front Panel | 8-bit user LEDs (`led0..7`) or MIO GPIO |
| `19` | `segments_lo` | PL / Pmod | Lower 7-segment display / Pmod JA (`ja1..4`) |
| `20` | `segments_hi` | PL / Pmod | Upper 7-segment display / Pmod JB |
| `21` | `spi_sclk` | PS / SPI0 MIO | SPI Master Serial Clock |
| `22` | `spi_cs_n` / `spi_cs` | PS / SPI0 MIO | SPI Active-Low Chip Select 0 |
| `23` | `spi_mosi` | PS / SPI0 MIO | SPI Master-Out Slave-In |
| `24` | `spi_miso` | PS / SPI0 MIO | SPI Master-In Slave-Out |
| `25` | `spi_reset_n` | PS / SPI0 MIO | SPI Peripheral Hardware Reset |
| `26` | `i2c_reset_n` | PS / I2C0 MIO | I2C Peripheral Reset / Alert (`i2c0_alert_n`) |
| `27..31` | `reserved` | — | Unassigned future expansion channels |

Parsing helper `trace::parse_analyzer_net` accepts either decimal IDs (`0`..`26`) or canonical/alias strings (`clk`, `reset_n`, `fabric_reset`, `spi_sclk`, `spi_cs_n`, `i2c_scl`, `i2c_sda`, `irq`, `gpio`, etc.).

---

## 4. Trigger & Qualifier Evaluation Semantics

The trigger engine (`vzlab::trace::Analyzer`) supports comprehensive 4-state logic semantics. Unlike standard 2-state simulators, unknown (`X`) and high-impedance (`Z`) states are explicitly differentiated from clean binary values (`0` and `1`).

### 1. Trigger Conditions (`TriggerKind`)
- **`rising_edge`:** Trigger matches **only** on a strict transition from clean `0` to clean `1` under `mask`:
  $$\text{prev} = 0 \land \text{curr} = 1 \land \text{prev}.x = 0 \land \text{prev}.z = 0 \land \text{curr}.x = 0 \land \text{curr}.z = 0$$
  Transitions involving `X` or `Z` (e.g., $0 \to X$, $X \to 1$, $Z \to 1$) do **not** trigger.
- **`falling_edge`:** Trigger matches **only** on a strict transition from clean `1` to clean `0` under `mask`:
  $$\text{prev} = 1 \land \text{curr} = 0 \land \text{prev}.x = 0 \land \text{prev}.z = 0 \land \text{curr}.x = 0 \land \text{curr}.z = 0$$
  Transitions involving `X` or `Z` (e.g., $1 \to Z$, $Z \to 0$, $X \to 0$) do **not** trigger.
- **`any_edge`:** Matches any change in `bits`, `x`, or `z` under `mask` where `had_prev` is true:
  $$((prev.bits \oplus curr.bits) \ \& \ mask) \ne 0 \lor ((prev.x \oplus curr.x) \ \& \ mask) \ne 0 \lor ((prev.z \oplus curr.z) \ \& \ mask) \ne 0$$
- **`value_eq`:** Matches when the current signal state contains clean bits matching `expected & mask` with zero `X` or `Z` under `mask`:
  $$(curr.x \ \& \ mask) = 0 \land (curr.z \ \& \ mask) = 0 \land (curr.bits \ \& \ mask) = (expected \ \& \ mask)$$
- **`has_unknown_x`:** Matches if any bits under `mask` are in unknown state `X`:
  $$(curr.x \ \& \ mask) \ne 0$$
- **`has_high_z`:** Matches if any bits under `mask` are in high-impedance state `Z`:
  $$(curr.z \ \& \ mask) \ne 0$$

### 2. Canonical Batch Ordering & Same-Delta Qualifier Resolution
During simulation, signals can change across multiple delta cycles at the same picosecond timestamp. In `vzlab::Capture::commit()`, pending raw events are stably sorted:
$$\text{order} = (\text{time\_ps}, \text{local\_delta}, \text{net\_id})$$

When evaluating cross-net level qualifiers (`qual_enabled == 1`, checking `qual_net_id` against `qual_mask` and `qual_expected`):
- All events within the same `(time_ps, local_delta)` batch are pre-scanned into a local `post_delta` state vector before evaluating triggers in that delta.
- This ensures that if the qualifier net updates in the same delta cycle as the trigger net, the qualifier accurately observes the post-update settled state, preventing false negatives or race conditions caused by channel elaboration order.

### 3. Capture Window Lifecycle & Buffer Freeze

```
 +-------------------------------------------------------------------------------+
 |                               Analyzer States                                 |
 +-------------------------------------------------------------------------------+
   [disarmed]
       |
       |-- configure(freerun) --> [freerun] (circular wrap, overwrites oldest)
       |
       |-- configure(armed) ----> [armed] (circular wrap, evaluating trigger)
                                     |
                                     |-- Trigger Condition Met (trigger_hit = 1)
                                     v
                                [triggered] (records post_trigger_limit events)
                                     |
                                     |-- post_trigger_remaining == 0
                                     v
                                [captured] (FROZEN: drops incoming events)
```

- **`disarmed`:** Event ingestion is ignored; counters remain stable.
- **`freerun`:** Circular acquisition. Events are continuously appended to the 8,192-slot ring. Once the capacity is exceeded, oldest slots are overwritten, incrementing `overwritten_events`.
- **`armed`:** Continuous ring capture while evaluating trigger conditions. Oldest slots are overwritten if the ring wraps prior to trigger.
- **`triggered`:** Trigger condition satisfied. The triggering event is tagged with `flags |= event_flag_trigger_hit`. The engine continues capturing up to `post_trigger_limit` events.
- **`captured`:** Post-trigger window satisfied. The buffer is completely frozen. Any subsequent events are dropped without modifying the ring, incrementing `dropped_after_freeze`.

### 4. `pause_on_trigger` Execution Semantics
When `config.pause_on_trigger != 0`:
- **Programmable Logic (PL) Worker:**
  - The worker switches execution loop from coarse-grained batch runs (`run_until(now + 320000)`) to fine-grained cycle stepping (`session.step_edge()`).
  - At the exact settled delta cycle where the trigger condition is satisfied, `analyzer.consume_pause_trigger()` returns true.
  - The worker sets `running = false` and publishes a final paused snapshot at the exact trigger boundary.
- **ARM Cortex-A9 Asynchronous Worker:**
  - ARM emulation runs in a separate thread/process coordinated via Remote-Port TLM synchronization and QEMU timers.
  - Coarse boundary halting cannot cleanly freeze ARM pipeline and cache state without deadlocking TLM sockets.
  - Therefore, `ipc::Op::analyzer_configure` with `pause_on_trigger != 0` is **explicitly rejected** with `ack.status = ipc::Status::invalid` and diagnostic `"pause_on_trigger is not supported in ARM asynchronous mode"`.
  - While execution pause is rejected, full trigger capture, post-trigger acquisition, and capture buffer freezing remain completely functional and verified under ARM workloads.

---

## 5. Control & Visualization Surfaces

### 1. CLI Control via `vzlabctl analyzer`

The `vzlabctl` command-line utility provides direct subcommands for the analyzer:

```bash
# 1. Query analyzer status
vzlabctl --socket /path/to/sock analyzer status
# Output:
# analyzer state=armed total_events=1420 written_events=1420 overwritten_events=0 dropped=0 trigger_hit=0 trigger_seq=0 trigger_time_ps=0 trigger_delta=0 trigger_net=clk(0) pause_triggered=0

# 2. Arm rising-edge trigger on net 13 (sync_count) with pause_on_trigger
vzlabctl --socket /path/to/sock analyzer arm --net sync_count --kind rising_edge --post 32 --pause

# 3. Arm protocol-qualified trigger (SDA falling edge qualified by SCL high)
vzlabctl --socket /path/to/sock analyzer arm --net i2c_sda --kind falling_edge --qual-net i2c_scl --qual-mask 1 --qual-expected 1 --post 100

# 4. Start free-running capture
vzlabctl --socket /path/to/sock analyzer freerun --channels 0x07FFFFFF

# 5. Disarm or clear buffer
vzlabctl --socket /path/to/sock analyzer disarm
vzlabctl --socket /path/to/sock analyzer clear

# 6. Dump captured ring buffer (console or CSV)
vzlabctl --socket /path/to/sock analyzer dump --limit 64
vzlabctl --socket /path/to/sock analyzer dump --csv /tmp/capture.csv
```

### 2. Desktop GUI: `vzlab-bench` Logic Analyzer Panel

The Dear ImGui engineering bench integrates a dedicated **Logic analyzer** panel:
- **State Badges:** Color-coded status indication:
  - `[DISARMED]` (Gray)
  - `[FREE-RUN]` (Blue)
  - `[ARMED]` (Yellow)
  - `[TRIGGERED]` (Orange)
  - `[CAPTURED]` (Green)
- **Trigger HIT Readout:** Displays `HIT <net_name>(<net_id>) @ <time_ps>ps` in bright red when triggered.
- **Counter Summary:** Displays real-time written and dropped event counters (`Events: <wr> wr / <drop> drop`).
- **Interactive Controls:**
  - Net selector combo (channels `0` through `26`).
  - Trigger kind combo (`none`, `rising_edge`, `falling_edge`, `any_edge`, `value_eq`, `has_x`, `has_z`).
  - `Pause on trig` checkbox.
  - Direct action buttons: **Arm**, **Free-Run**, **Disarm**, and **Clear**.
- **Real-Time Scrolling Event Table:**
  - Displays the 32 most recent event slots.
  - Columns: `Time(ps)`, `Net`, `Val` (hexadecimal logic bits), `Flags`.
  - Trigger hit rows are prominently highlighted with a red `[TRIG]` indicator.

---

## 6. Verification Summary & Test Evidence

Phase 4A qualification was executed across multiple build presets and runtime profiles:

| Build Profile | Test Target / Command | Results | Details |
| :--- | :--- | :--- | :--- |
| **`build/phase4a-release`** | `ctest --output-on-failure` | **290 / 290 PASSED** (100%) | Complete test suite including 7 new analyzer suites and all 8 provenance seals |
| **`build/phase4a-pl-only`** | `ctest --output-on-failure` | **140 / 140 PASSED** (100%) | Zero QEMU/ARM dependency headless PL test suite |
| **`build/phase4a-ubsan`** | `ctest --output-on-failure` | **48 / 48 PASSED** (100%) | UndefinedBehaviorSanitizer run; 0 runtime diagnostics |
| **`build/phase4a-rtx5070-probe`** | Live X11 probe | **PASSED** (3 frames) | Rendered on `D3D12 (NVIDIA GeForce RTX 5070 Laptop GPU)` (`OpenGL 4.6 Core Profile`) |

### Analyzer Test Suites (`vzlab-analyzer-tests`)
1. **`analyzer.canonical-ordering`:** Verifies canonical net names, aliases, parsing, and strict `(time_ps, local_delta, net_id)` event ordering.
2. **`analyzer.four-state-triggers`:** Verifies clean `0->1` rising edge, clean `1->0` falling edge, `any_edge` on X/Z transitions, masked `value_eq`, `has_unknown_x`, and `has_high_z`.
3. **`analyzer.qualified-protocol`:** Verifies I2C START condition detection (SDA falling while SCL is high) and same-delta qualifier state resolution.
4. **`analyzer.ring-wrap-and-freeze`:** Tests circular 8,192-slot wrap in free-run mode, post-trigger acquisition, and frozen buffer drop accounting.
5. **`analyzer.pl-worker-pause-on-trigger`:** Spawns live supervisor and worker, verifies hardware trigger on `sync_count` increment, settled delta boundary pause, and shared-memory status publication.
6. **`analyzer.cold-restart-isolation`:** Verifies supervisor cold restart (`Op::restart`), generation advance, clean analyzer disarm, and zero residual event leakage in the new shared-memory session.
7. **`analyzer.arm-spi-i2c-pin-capture`:** Instantiates synthesizable SPI and I2C engines under SystemC TLM-2.0 MMIO, triggers on `spi_cs_n` assertion, and verifies raw pin event capture across `spi_sclk`, `spi_mosi`, and `i2c_scl`.

---

## 7. Build Provenance & File Integrity Seals

All 8 authoritative build provenance seals remain intact and verified:
1. `ipc.build-provenance` (`tools/phase1c_provenance.py`)
2. `arm.build-provenance` (`tools/arm_provenance.py`)
3. `dma.build-provenance` (`tools/dma_provenance.py`)
4. `linux.build-provenance` (`tools/linux_provenance.py`)
5. `smp.build-provenance` (`tools/smp_provenance.py`)
6. `uart.build-provenance` (`tools/uart_provenance.py`)
7. `spi.build-provenance` (`tools/spi_provenance.py`)
8. `i2c.build-provenance` (`tools/i2c_registers.py` / `tools/i2c_provenance.py`)

No historical qualification files (`docs/validation/**`), Phase 3B/3C references (`docs/PHASE3B*.md`), or project readmes (`README.md`) were modified.
