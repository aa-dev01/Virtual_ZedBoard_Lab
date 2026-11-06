# Phase 4B — Clean-Room C++20 0/1/X/Z Protocol Decoders & Multi-Resolution ImDrawList Digital Waveforms

## 1. Overview & Architectural Scope

Phase 4B builds directly upon the Phase 4A bounded raw-event capture ring (`vzlab::ipc::AnalyzerRegion`, IPC layout v9) and deterministic trigger engine (`vzlab::trace::Analyzer`) by introducing:
1. **Clean-Room C++20 0/1/X/Z Edge-Stream Protocol Decoders (`vzlab::trace`):**
   - Independent, zero-dependency protocol decoders for **SPI Mode 0** (`decode_spi`), **I2C 7-bit addressing** (`decode_i2c`), and **UART 8N1** (`decode_uart`).
   - Clean-room architecture with **zero linkage** to GPL libraries (e.g., `libsigrokdecode`), preserving MIT/BSD license compatibility and zero runtime dynamic dependencies.
   - Comprehensive IEEE 1164 four-state logic (`0`, `1`, `X`, `Z`) handling:
     - `X` (unknown) and `Z` (high-impedance) taint propagation.
     - Open-drain pull-up modeling (`treat_z_as_high`).
     - Bus contention detection and clock hazard flagging.
     - Protocol framing, glitch rejection, and unexpected termination diagnostics.
2. **Multi-Resolution Waveform Summary Pyramid (`vzlab::bench`):**
   - Fixed-size column bucketing and multi-resolution Level-of-Detail (LOD) pyramid generator (`build_channel_waveform` and `build_waveform_pyramid` in `src/bench/waveform.hpp`).
   - Per-column 4-state bitmasks, transition counts, edge preservation, and trigger hit markers.
   - $O(W)$ pairwise LOD pyramid merging for instant zoom and pan navigation without re-scanning thousands of raw events.
3. **Interactive Desktop GUI & CLI Integration:**
   - Real-time `ImDrawList` digital waveform canvas in `apps/bench/main.cpp` with multi-channel rails (`0` low rail, `1` high rail, `Z` orange mid-rail, `X` red hatched hazard box, high-density transition envelope, and vertical trigger line).
   - Synchronized protocol annotation ribbon and interactive `Decoded Protocol Frames` table.
   - CLI decode subcommands in `apps/ctl/main.cpp` supporting text and CSV export (`vzlabctl analyzer decode <spi|i2c|uart>`).

---

## 2. Clean-Room 4-State Protocol Decoders (`vzlab::trace`)

All decoders operate over standard spans of canonical event slots (`std::span<const ipc::EventSlot>`), extracting 4-state values via `extract_bit_state`:

```cpp
namespace vzlab::trace {

enum class BitState : uint8_t {
    zero = 0,
    one  = 1,
    x    = 2,
    z    = 3
};

inline BitState extract_bit_state(const ipc::Value& val, uint32_t bit_index = 0) noexcept {
    if (bit_index >= 64) return BitState::x;
    const uint64_t mask = 1ULL << bit_index;
    if ((val.x & mask) != 0) return BitState::x;
    if ((val.z & mask) != 0) return BitState::z;
    if ((val.bits & mask) != 0) return BitState::one;
    return BitState::zero;
}

} // namespace vzlab::trace
```

### 1. SPI Decoder (`decode_spi`)

The SPI decoder parses synchronous full-duplex transfers across Chip Select (`cs_n_net`), Serial Clock (`sclk_net`), Master-Out Slave-In (`mosi_net`), and Master-In Slave-Out (`miso_net`):

```cpp
struct SpiDecodeConfig {
    uint32_t sclk_net{21};
    uint32_t cs_n_net{22};
    uint32_t mosi_net{23};
    uint32_t miso_net{24};
    uint8_t  cpol{0};       // Clock polarity (0: idle low, 1: idle high)
    uint8_t  cpha{0};       // Clock phase (0: sample leading, 1: sample trailing)
    bool     msb_first{true};
};
```

- **Frame Boundaries:**
  - Active-low CS# falling edge triggers `spi_frame_start` ("CS# ASSERT").
  - CS# rising edge triggers `spi_frame_end` ("CS# DEASSERT").
- **Byte Assembly & Taint Propagation:**
  - SCLK active edge (rising edge when `cpol == cpha`, falling edge otherwise) samples both MOSI and MISO bits.
  - Bits are accumulated into `primary_byte` (MOSI) and `secondary_byte` (MISO).
  - Every 8 bits, an `spi_byte` annotation is emitted (e.g. `MOSI:0x9F MISO:0xEF`).
  - If any sampled bit on MOSI or MISO was `BitState::x` or `BitState::z`, the annotation sets `has_unknown_x` or `has_high_z` and appends `[X]` / `[Z]` to its label.
- **Diagnostics & Error Detection (`spi_error`):**
  - **CS# Unknown X:** If CS# transitions to `BitState::x`, an `spi_error` ("CS# unknown X") is flagged immediately.
  - **Partial Byte Error:** If CS# deasserts when `bit_count % 8 != 0`, an `spi_error` ("Partial SPI byte") spanning from byte start to CS# rising edge is emitted.
  - **SCLK Hazards:** If SCLK enters `BitState::x` or `BitState::z` while CS# is asserted, an `spi_error` ("SCLK unknown X", "SCLK high Z", or "SCLK X/Z hazard") is flagged.

### 2. I2C Decoder (`decode_i2c`)

The I2C decoder models two-wire open-drain bus operations with pull-up resistors across SCL (`scl_net`) and SDA (`sda_net`):

```cpp
struct I2cDecodeConfig {
    uint32_t scl_net{10};
    uint32_t sda_net{11};
    bool     treat_z_as_high{true}; // High-Z pulled up to 1
};
```

- **Open-Drain Pull-Up Modeling:**
  - High-impedance `BitState::z` on SCL or SDA is resolved to `BitState::one` when `treat_z_as_high` is true.
  - If raw SDA is `BitState::x`, a bus contention error (`i2c_error`, "Bus X contention") is recorded immediately.
- **START, REPEATED_START, and STOP:**
  - Evaluated when effective SCL is high (`BitState::one`):
    - SDA falling edge ($1 \to 0$): emits `i2c_start` if bus was idle, or `i2c_repeated_start` if transaction was active.
    - SDA rising edge ($0 \to 1$): emits `i2c_stop` and returns bus to idle.
- **7-Bit Address + R/W:**
  - First byte following START is classified as `i2c_address`.
  - Emits 7-bit address (`primary_byte = byte >> 1`) and direction (`secondary_byte = byte & 1`, formatted as `ADDR 0x48 W` or `ADDR 0x48 R`).
- **Data Bytes & 9th-Clock ACK/NACK:**
  - Bits 0..7 sampled on SCL rising edge.
  - 8th bit completion emits `i2c_data_byte` (e.g. `DATA 0xA5`).
  - 9th SCL clock cycle samples the ACK bit:
    - SDA == 0: `i2c_ack` ("ACK").
    - SDA == 1 (or pulled-up Z): `i2c_nack` ("NACK").
    - SDA == X: `i2c_error` ("ACK X contention").
- **Mid-Byte Unexpected STOP:**
  - If a STOP condition arrives while `completed_bits > 0` (prior to the 9-bit transfer completion), an `i2c_error` ("Unexpected STOP mid-byte") is recorded.

### 3. UART 8N1 Decoder (`decode_uart`)

The UART decoder reconstructs asynchronous serial frames over a single receive net (`rx_net`):

```cpp
struct UartDecodeConfig {
    uint32_t rx_net{4};
    uint64_t bit_period_ps{8'680'555ULL}; // Default: 115200 baud (1/115200 s)
    uint32_t bit_index{0};
};
```

- **Piecewise-Constant Timeline Reconstruction:**
  - Events on `rx_net` are collected into a sorted chronological vector `rx_events`.
  - A timeline query lambda `query_rx(t)` uses `std::upper_bound` to query line state and sequence at arbitrary continuous time offsets $t$.
- **Glitch Rejection & Start Bit:**
  - Detects falling edge ($1 \to 0$ or $Z \to 0$) at $t_{\text{start}}$.
  - Verifies mid-start bit sample at $t_{\text{start}} + \frac{1}{2} T_{\text{bit}}$:
    - If line is not `BitState::zero` at mid-start, the falling edge is rejected as a glitch.
    - If verified, emits `uart_start_bit` ("START") spanning $[t_{\text{start}}, t_{\text{start}} + T_{\text{bit}}]$.
- **8 Data Bits (LSB First):**
  - Samples data bits $i \in [0..7]$ at centered instants:
    $$t_{\text{sample}}(i) = t_{\text{start}} + \frac{2i + 3}{2} T_{\text{bit}}$$
  - Reconstructs byte value with LSB first: $\text{byte} |= (\text{bit} \ll i)$.
  - Emits `uart_data_byte` with ASCII character annotation where printable (e.g., `DATA 0x5A 'Z'`).
  - Flags `uart_unknown_error` if any bit position samples `BitState::x` or `BitState::z`.
- **Stop Bit & Framing Error:**
  - Samples stop bit at centered instant $t_{\text{start}} + \frac{19}{2} T_{\text{bit}}$:
    - `BitState::one` or `BitState::z`: emits `uart_stop_bit` ("STOP").
    - `BitState::zero`: emits `uart_framing_error` ("Framing error (stop bit 0)").
    - `BitState::x`: emits `uart_unknown_error` ("Stop bit unknown X").

---

## 3. Multi-Resolution Waveform Summary Pyramid (`src/bench/waveform.hpp`)

Directly rendering raw event streams at 60 FPS across millions of cycles causes unacceptable UI stutter. Phase 4B introduces a column-bucketing and decimation engine to generate Level-of-Detail (LOD) pyramids.

### 1. Data Structures
```cpp
namespace vzlab::bench {

struct WaveformColumnSummary {
    uint32_t        transition_count{};   // Number of edge transitions in column
    uint8_t         state_mask{};         // Bitmask: bit 0: 0, bit 1: 1, bit 2: X, bit 3: Z
    trace::BitState first_state{trace::BitState::x};
    trace::BitState last_state{trace::BitState::x};
    bool            contains_trigger{false};
};

struct ChannelWaveformSummary {
    uint32_t net_id{};
    uint64_t view_start_ps{};
    uint64_t view_end_ps{};
    uint32_t width_px{};
    std::vector<WaveformColumnSummary> columns{};
};

} // namespace vzlab::bench
```

### 2. Base Column Generation (`build_channel_waveform`)
- Ingests raw `ipc::EventSlot` events, filtering by `net_id`.
- Scans preceding history to resolve initial signal state at `view_start_ps`.
- Buckets the time interval $[t_{\text{start}}, t_{\text{end}}]$ into $W$ horizontal columns ($W = \text{width\_px}$):
  $$\text{col\_start}(k) = t_{\text{start}} + \frac{k \cdot (t_{\text{end}} - t_{\text{start}})}{W}, \quad \text{col\_end}(k) = t_{\text{start}} + \frac{(k + 1) \cdot (t_{\text{end}} - t_{\text{start}})}{W}$$
- For each column:
  - Tracks `first_state` and `last_state`.
  - Accumulates `transition_count` on state changes.
  - Updates `state_mask` ($1 \ll \text{state}$).
  - Sets `contains_trigger` if `trigger_time_ps` falls within the column or any event bears `ipc::event_flag_trigger_hit`.

### 3. $O(W)$ Pyramid Mipmapping (`build_waveform_pyramid`)
- Constructs downsampled mipmap levels (L0, L1, L2) by pairwise merging adjacent columns:
  $$\text{next\_cols} = \left\lceil \frac{N}{2} \right\rceil$$
- Pairwise Merge Rules for columns $A$ and $B$:
  - `first_state = colA.first_state`
  - `last_state = colB.last_state`
  - `transition_count = colA.transition_count + colB.transition_count + (colA.last_state != colB.first_state ? 1 : 0)`
  - `state_mask = colA.state_mask | colB.state_mask`
  - `contains_trigger = colA.contains_trigger || colB.contains_trigger`
- Rendering can immediately select the optimal pyramid level matching screen pixel density, bounding per-frame drawing time to $O(W)$.

---

## 4. UI & CLI Integration

### 1. `vzlabctl analyzer decode` CLI
The `vzlabctl` CLI exposes protocol decoding directly to the terminal or automated scripts:

```bash
# Decode SPI transactions from captured buffer
vzlabctl --socket /path/to/sock analyzer decode spi

# Decode I2C bus activity and export CSV format
vzlabctl --socket /path/to/sock analyzer decode i2c --csv

# Decode UART serial stream with custom baud rate and RX net
vzlabctl --socket /path/to/sock analyzer decode uart --baud 115200 --rx-net 4
```

#### CSV Output Format
```csv
protocol,kind,start_ps,end_ps,start_seq,end_seq,primary_hex,secondary_hex,x,z,label
SPI,spi_frame_start,1000,1000,1,1,0x00,0x00,0,0,"CS# ASSERT"
SPI,spi_byte,2000,17500,2,33,0x9F,0xEF,0,0,"MOSI:0x9F MISO:0xEF"
SPI,spi_frame_end,18000,18000,34,34,0x00,0x00,0,0,"CS# DEASSERT"
I2C,i2c_start,1000,1000,3,3,0x00,0x00,0,0,"START"
I2C,i2c_address,2000,9500,4,35,0x48,0x00,0,0,"ADDR 0x48 W"
I2C,i2c_ack,10500,10500,37,37,0x00,0x00,0,0,"ACK"
I2C,i2c_data_byte,11000,18500,39,70,0xA5,0x00,0,0,"DATA 0xA5"
I2C,i2c_ack,19500,19500,72,72,0x00,0x00,0,0,"ACK"
I2C,i2c_stop,20600,20600,75,75,0x00,0x00,0,0,"STOP"
UART,uart_start_bit,10000000,18680555,2,3,0x00,0x00,0,0,"START"
UART,uart_data_byte,18680555,88124995,3,9,0x5A,0x00,0,0,"DATA 0x5A 'Z'"
UART,uart_stop_bit,88124995,96805550,9,10,0x00,0x00,0,0,"STOP"
```

### 2. Desktop GUI: `vzlab-bench` Waveform Canvas & Inspector
The desktop engineering bench (`apps/bench/main.cpp`) integrates a digital logic analyzer canvas rendered with Dear ImGui `ImDrawList`:

1. **Digital Signal Rails:**
   - **`0` (Low Rail):** Green line at bottom rail $y_{\text{lo}}$ (`IM_COL32(50, 210, 90, 255)`).
   - **`1` (High Rail):** Green line at top rail $y_{\text{hi}}$ (`IM_COL32(50, 210, 90, 255)`).
   - **Edges:** Vertical step connection $x_0 \to x_m \to x_1$ between rails.
   - **`Z` (High-Z):** Orange line at mid-rail $y_{\text{mid}}$ (`IM_COL32(255, 150, 30, 255)`).
   - **`X` (Hazard / Contention):** Red hatched box spanning top to bottom rails (`IM_COL32(200, 30, 30, 180)` with red border `IM_COL32(255, 100, 100, 255)`).
   - **High-Density Transitions:** Shaded blue envelope box (`IM_COL32(40, 90, 150, 140)`) with cyan top/bottom rails (`IM_COL32(80, 170, 240, 255)`).
2. **Markers & Navigation:**
   - **Trigger Marker:** Red vertical line spanning the full height of the waveform canvas (`IM_COL32(255, 50, 50, 220)`).
   - **Navigation Controls:** `Auto-Fit` (computes bounding span of captured events), `Zoom In` ($\times 2$), `Zoom Out` ($\div 2$), `LOD` selector (`Auto`, `L0`, `L1`, `L2`), and `Decoder` selector (`SPI`, `I2C`, `UART`).
3. **Protocol Annotation Ribbon:**
   - Horizontally aligned pill boxes placed below the digital signal channels.
   - Blue fill for normal frames (`IM_COL32(35, 90, 130, 210)`).
   - Amber fill for High-Z state (`IM_COL32(170, 110, 25, 210)`).
   - Red fill for protocol errors, framing violations, or unknown X contention (`IM_COL32(170, 35, 35, 210)`).
   - Text clipped cleanly to pill boundaries.
4. **Decoded Protocol Frames Table:**
   - Scrolling table listing decoded annotations with columns: `Time(ps)`, `Proto`, `Kind`, `Label`, and `State`.
   - Explicit `X` (red) and `Z` (amber) badges in the `State` column.

---

## 5. Verification & Test Coverage

Phase 4B verification was conducted across Release, PL-only, and UBSan profiles:

| Profile / Test Target | Command / Preset | Result | Status |
| :--- | :--- | :--- | :--- |
| **Full Release CTest Suite** | `ctest --test-dir build/phase4a-release --output-on-failure` | **295 / 295 passed** (100%) | `PASS` |
| **PL-Only Fast Path Suite** | `ctest --test-dir build/phase4a-pl-only -R "decoder\|analyzer\|ipc\|bench"` | **31 / 31 passed** (100%) | `PASS` |
| **Undefined Behavior Sanitizer** | `ctest --test-dir build/phase4a-ubsan -R "decoder\|analyzer\|ipc\|bench"` | **32 / 32 passed** (0 diagnostics) | `PASS` |
| **Build Provenance Seals** | `ctest --test-dir build/phase4a-release -R provenance` | **10 / 10 passed** (100%) | `PASS` |
| **Live RTX 5070 GPU Probe** | `MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA vzlab-bench` | **3 frames rendered** on D3D12 NVIDIA RTX 5070 | `PASS` |

### Specific Phase 4B Test Cases (`tests/decoder_tests.cpp` & `tests/bench_controls.cpp`):
1. **`decoder.spi-mode0-and-xz-hazards`:**
   - Full 8-bit SPI mode 0 transfer (`0x9F` MOSI, `0xEF` MISO).
   - Partial-byte error detection upon early CS# deassertion.
   - CS# unknown `X` error detection.
   - SCLK unknown `X` and high `Z` hazard detection.
   - MOSI / MISO sample instant `X` / `Z` taint propagation with `[X]` / `[Z]` labels.
2. **`decoder.i2c-transactions-and-contention`:**
   - Complete I2C write transaction: START $\to$ 7-bit ADDR 0x48 W $\to$ ACK $\to$ DATA 0xA5 $\to$ ACK $\to$ STOP.
   - Repeated START detection and NACK verification with open-drain pull-up.
   - SDA bus contention `X` error reporting.
   - Mid-byte unexpected STOP error detection.
3. **`decoder.uart-8n1-and-framing-errors`:**
   - Clean 115200 baud UART transmission of ASCII character `'Z'` (`0x5A`).
   - Stop-bit framing error verification when stop bit is sampled as `0`.
   - Line glitch rejection prior to mid-start sample point.
   - Unknown `X`/`Z` hazard tracking within data bits.
4. **`decoder.live-spi-i2c-capture-and-cli`:**
   - Live supervisor server launch with CLI client interaction.
   - Verification of `vzlabctl analyzer decode <spi|i2c|uart> --csv` zero-exit status.
   - Co-simulation fixture connecting `vzlab::spi::Engine` and `vzlab::i2c::Engine` to `vzlab::Capture` and `vzlab::trace::Analyzer`, executing live transaction decode directly from SystemC simulation.
5. **`bench.waveform-pyramid`:**
   - Static 0, static 1, X hazard, Z state, and rapid multi-transition signal columns.
   - Trigger column hit marker verification.
   - Pairwise mipmap reduction verification across pyramid levels L0 (10 cols), L1 (5 cols), and L2 (3 cols).
   - Zero-width and zero-level edge case handling.
