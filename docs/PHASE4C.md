# Phase 4C — Composable Multi-Peripheral Session Manifests, Saved Workspace Configuration & General Pin/Protocol Fault Injection

## 1. Overview & Architectural Scope

Phase 4C completes the Phase 4 milestone suite by establishing an extensible hardware-in-the-loop debugging, fault injection, and session orchestration framework for `Virtual_ZedBoard_Lab`. Building on the bounded shared-memory raw-event capture ring (Phase 4A) and the clean-room C++20 0/1/X/Z protocol decoders and multi-resolution waveforms (Phase 4B), Phase 4C delivers:

1. **IPC Layout v10 General Pin/Protocol Fault Injection (`vzlab::ipc`, `vzlab::sim`, `vzlab::trace`):**
   - Universal fault injection across all 27 canonical signal channels (`0..20` PL nets, `21..25` SPI0 nets, and `10, 11, 26` I2C0 nets).
   - Five distinct IEEE 1164 four-state logic override modes: `stuck_0`, `stuck_1`, `force_x`, `open_z`, and `invert`, with optional 64-bit sub-bit masking.
   - Dynamic simulation resolution integration inside `vzlab::Net::update()` with automatic contention counter increment and diagnostic logging.
   - Live fault state tracking in `AnalyzerStatus` (`status_seq`, `active_fault_mask`, `fault_generation`, `net_fault_kind[32]`, `net_fault_mask[32]`, with `sizeof(AnalyzerStatus) == 448` and `sizeof(AnalyzerStatusSlot) == 512`).
   - Strict cold-restart fault isolation guaranteeing zero fault state leakage across supervisor restarts or worker process recycling.
2. **Saved Workspace Presets & Composable Multi-Peripheral Manifests (`vzlab::bench::workspace`):**
   - Deterministic workspace schema (`schema_version = 1`) capturing board slide switches, pushbuttons, logic analyzer trigger parameters, acquisition state (disarmed, armed, freerun), channel masks, display zoom window (`view_start_ps`, `view_end_ps`), pyramid LOD, active protocol decoder, and active fault presets.
   - Composable multi-peripheral attachment model (`PeripheralAttachment`) supporting SPI0, I2C0, and PMOD JA device definitions with base addresses and IRQ lines.
   - Zero-dependency, clean-room recursive descent JSON serializer (`serialize_workspace_json`) and strict validator parser (`parse_workspace_json`) enforcing schema validation and range checks.
   - Safe atomic file persistence (`save_workspace_file` and `load_workspace_file`) using sibling `.tmp` staging and atomic `std::filesystem::rename`.
3. **Unified CLI & Desktop Engineering Bench Integration:**
   - Dedicated CLI subcommands in `vzlabctl`:
     - `vzlabctl fault status`: Query active fault mask, generation, and per-net override kinds.
     - `vzlabctl fault inject <net> <kind> [--mask <val>]`: Inject four-state fault on specified net.
     - `vzlabctl fault clear [<net>|all]`: Clear faults on a specific net or across all nets.
     - `vzlabctl workspace save <path.json>`: Capture live simulation state into a workspace manifest.
     - `vzlabctl workspace load <path.json>`: Atomically restore switches, buttons, faults, triggers, and analyzer state.
   - Interactive desktop integration in `vzlab-bench`:
     - `--workspace <path.json>` startup argument for preloading workspaces at launch.
     - Interactive **Pin / Protocol Fault Injection** ImGui panel with net selector, fault kind dropdown, inject/clear buttons, and live fault indicators.
     - Interactive **Workspace Presets** ImGui panel for direct desktop file saving and loading.
4. **Full Verification Baseline (`300 / 300` CTests Passing):**
   - 100% release pass rate across all 300 CTest suites, including 5 new Phase 4C targets (`fault.*` and `workspace.*`) and all 10 build-provenance seals.
   - 100% pass on PL-only profiles (7/7 fault and workspace targets passing without ARM/QEMU).
   - 0 runtime diagnostics under UndefinedBehaviorSanitizer (38/38 targets passing).
   - Live X11/D3D12 hardware rendering validated on NVIDIA GeForce RTX 5070 Laptop GPU.

---

## 2. General Pin/Protocol Fault Injection Engine (IPC Layout v10)

### 2.1 IPC Protocol v10 Definitions (`src/ipc/protocol.hpp`)

IPC layout version is bumped to `version = 10` to incorporate fault injection commands and status reflection:

```cpp
namespace vzlab::ipc {

constexpr uint32_t version = 10; // Phase 4C composable session manifests & pin/protocol fault injection

enum class Op : uint32_t {
    status, inputs, pause, resume, step, advance,
    shutdown, restart, server_stop, sda_drive,
    analyzer_configure, analyzer_control,
    fault_inject, fault_clear
};

enum class FaultKind : uint32_t {
    none = 0,
    stuck_0 = 1,
    stuck_1 = 2,
    force_x = 3,
    open_z = 4,
    invert = 5
};

struct FaultConfig {
    uint32_t net_id{};
    FaultKind kind{FaultKind::none};
    uint64_t bit_mask{0xFFFFFFFFFFFFFFFFULL};
};

inline constexpr std::string_view fault_kind_name(FaultKind k) noexcept {
    switch (k) {
    case FaultKind::none:    return "none";
    case FaultKind::stuck_0: return "stuck_0";
    case FaultKind::stuck_1: return "stuck_1";
    case FaultKind::force_x: return "force_x";
    case FaultKind::open_z:  return "open_z";
    case FaultKind::invert:  return "invert";
    }
    return "unknown";
}

} // namespace vzlab::ipc
```

### 2.2 Live Fault State in `AnalyzerStatus`

`AnalyzerStatus` is updated with fixed 64-bit alignment and layout, adding fields to monitor active faults without adding dynamic locks:

```cpp
struct AnalyzerStatus {
    AnalyzerState state{AnalyzerState::disarmed};
    uint32_t pause_triggered{};
    uint64_t status_seq{};
    uint64_t config_epoch{};
    uint64_t total_events{};
    uint64_t written_events{};
    uint64_t overwritten_events{};
    uint64_t dropped_after_freeze{};
    uint64_t trigger_sequence{};
    uint64_t trigger_time_ps{};
    uint64_t trigger_delta{};
    uint32_t trigger_net_id{};
    uint32_t trigger_hit{};
    TriggerConfig active_config{};
    uint32_t active_fault_mask{};
    uint32_t fault_generation{};
    std::array<uint8_t, 32> net_fault_kind{};
    std::array<uint64_t, 32> net_fault_mask{};
};
static_assert(sizeof(AnalyzerStatus) == 448);
```

### 2.3 Four-State Resolution & Contention Modeling (`src/sim/net.cpp`)

Fault overrides are evaluated dynamically inside `Net::update()` immediately following driver resolution:

```cpp
void Net::update() {
    const auto delta = first_update_ && now_ps() == 0 ? 0 : local_delta();
    first_update_ = false;
    for (size_t i = 0; i < drivers_.size(); ++i) scratch_[i] = drivers_[i].staged;
    auto result = resolve(width_, pull_, scratch_);

    if (fault_kind_ != ipc::FaultKind::none) {
        const uint64_t width_mask = (width_ >= 64) ? ~0ULL : ((1ULL << width_) - 1ULL);
        const uint64_t mask = fault_mask_ & width_mask;
        auto& next = result.value;
        switch (fault_kind_) {
        case ipc::FaultKind::stuck_0:
            next.bits &= ~mask; next.x &= ~mask; next.z &= ~mask;
            break;
        case ipc::FaultKind::stuck_1:
            next.bits |= mask; next.x &= ~mask; next.z &= ~mask;
            break;
        case ipc::FaultKind::force_x:
            next.bits &= ~mask; next.z &= ~mask; next.x |= mask;
            ++result.contention;
            break;
        case ipc::FaultKind::open_z:
            next.bits &= ~mask; next.x &= ~mask; next.z |= mask;
            break;
        case ipc::FaultKind::invert: {
            uint64_t known = ~(next.x | next.z) & mask;
            next.bits ^= known;
            break;
        }
        case ipc::FaultKind::none:
            break;
        }
    }

    if (result.contention && result.contention != contention_)
        diagnostics_.push_back("contention on " + label_ + " at " + std::to_string(now_ps()) + " ps");
    contention_ = result.contention;
    if (result.value == resolved_) return;
    guard_.changed(label_);
    resolved_ = result.value;
    capture_->record(now_ps(), delta, capture_id_, label_, resolved_);
    changed_.notify(sc_core::SC_ZERO_TIME);
}
```

Key semantics:
- **`stuck_0` / `stuck_1`:** Forces logic low or high across masked bits, clearing unknown `X` and high-impedance `Z`.
- **`force_x`:** Directly injects unknown logic state `X`, immediately incrementing the net's contention counter (`++result.contention`), triggering diagnostic logging and downstream protocol decoder hazard detection.
- **`open_z`:** Simulates wire disconnect or open pin by setting `Z`. If the net has an active pull-up or pull-down, subsequent resolution logic or decoder rules model pull behavior.
- **`invert`:** Bitwise inverts known 0/1 bits while leaving `X` and `Z` intact.
- **Capture & Decoders:** When a fault modifies a net, `capture_->record()` registers the new four-state value into the shared-memory event ring, allowing protocol decoders to flag framing errors or clock hazards.

### 2.4 Canonical Net Coverage (27 Channels)

Fault injection operates uniformly across all 27 canonical signal nets defined in `vzlab::trace::analyzer_net_name`:

| Net ID | Canonical Name | Domain / Subsystem | Description |
| :---: | :--- | :--- | :--- |
| `0` | `clk` | PL Core Clock | 100 MHz reference clock |
| `1` | `reset_n` | PL Core Reset | Active-low fabric reset |
| `2` | `rom_data` | PL Peripheral | Behavioral ROM data bus |
| `3` | `external_ff` | PL Core | Cross-clock domain test flop |
| `4` | `stimulus` | PL Input | External pattern stimulus |
| `5` | `pull_low` | PL Test | Pull-low test net |
| `6` | `sda` | PL Open-Drain | Open-drain test data net |
| `7` | `addr` | PL Address | Core address bus |
| `8` | `comb` | PL Combinational | Combinational logic net |
| `9` | `captured` | PL Status | Captured status register |
| `10` | `scl` / `i2c_scl` | I2C0 / PL | I2C0 Serial Clock line |
| `11` | `sda` / `i2c_sda` | I2C0 / PL | I2C0 Serial Data line |
| `12` | `irq` | PS Interrupt | Fabric-to-PS interrupt request (`IRQF2P[0]`) |
| `13` | `sync_count` | PL Status | Synchronous counter output |
| `14` | `skew_clk` | PL Clock | Skewed clock line |
| `15` | `loop` | PL Feedback | Internal loopback line |
| `16` | `switches` | PL User Input | 8-bit ZedBoard slide switches (`SW0..SW7`) |
| `17` | `buttons` | PL User Input | 5-bit ZedBoard pushbuttons (`BTNU/D/L/R/C`) |
| `18` | `leds` | PL User Output | 8-bit ZedBoard LEDs (`LD0..LD7`) |
| `19` | `seg_lo` | PL Display | 7-segment display lower digit |
| `20` | `seg_hi` | PL Display | 7-segment display upper digit |
| `21` | `spi_sclk` | SPI0 Interface | SPI Serial Clock |
| `22` | `spi_cs_n` | SPI0 Interface | SPI Chip Select (active-low) |
| `23` | `spi_mosi` | SPI0 Interface | SPI Master-Out Slave-In |
| `24` | `spi_miso` | SPI0 Interface | SPI Master-In Slave-Out |
| `25` | `spi_reset_n` | SPI0 Interface | SPI peripheral reset line |
| `26` | `i2c_reset_n` | I2C0 Interface | I2C peripheral reset line |

### 2.5 Cold-Restart Fault State Isolation

In accordance with Master Architecture Invariant 2 (Process Isolation & Cold Restart):
- Worker process recycling or supervisor `Op::restart` instantiates a fresh SystemC `Session` and `Analyzer`.
- All `Net` instances start with `fault_kind_ = FaultKind::none` and `fault_mask_ = ~0ULL`.
- Active faults in `AnalyzerStatus` reset to `active_fault_mask = 0` and `fault_generation = 0`.
- Fault states are strictly confined to the active simulation generation and cannot leak into subsequent sessions.

---

## 3. Composable Workspace Presets & Session Manifests (`src/bench/workspace.hpp`)

### 3.1 Data Structures & Schema Contract

```cpp
namespace vzlab::bench {

struct FaultPresetEntry {
    uint32_t net_id{};
    ipc::FaultKind kind{ipc::FaultKind::none};
    uint64_t bit_mask{0xFFFFFFFFFFFFFFFFULL};
};

struct PeripheralAttachment {
    std::string type;          // e.g. "spi_eeprom", "i2c_slave", "pmod_ja"
    std::string model;         // Plugin path or behavioural model
    std::string device;        // Device backing image
    uint32_t base_address{};   // MMIO base address
    uint32_t irq_line{};       // GIC IRQ line
};

struct WorkspaceConfig {
    uint32_t schema_version{1};
    std::string profile{"pl"};
    uint8_t switches{0};
    uint8_t buttons{0};
    ipc::TriggerConfig trigger{};
    bool analyzer_armed{false};
    bool analyzer_freerun{false};
    uint32_t channel_mask{0xFFFFFFFFu};
    uint64_t view_start_ps{0};
    uint64_t view_end_ps{100'000'000ULL};
    uint32_t pyramid_lod{0};
    uint32_t active_decoder{0};
    uint32_t uart_baud{115200};
    uint32_t uart_rx_net{2};
    std::vector<PeripheralAttachment> peripherals{};
    std::vector<FaultPresetEntry> faults{};
};

} // namespace vzlab::bench
```

### 3.2 Manifest Schema Example (`workspace.json`)

```json
{
  "schema_version": 1,
  "profile": "linux",
  "switches": 90,
  "buttons": 19,
  "trigger": {
    "kind": "rising_edge",
    "net_id": 13,
    "mask": 1,
    "expected": 1,
    "qual_enabled": true,
    "qual_net_id": 16,
    "qual_mask": 255,
    "qual_expected": 90,
    "post_trigger_limit": 2048,
    "channel_mask": 134217727,
    "pause_on_trigger": true
  },
  "analyzer_armed": true,
  "analyzer_freerun": false,
  "channel_mask": 134217727,
  "view_start_ps": 50000,
  "view_end_ps": 150000,
  "pyramid_lod": 1,
  "active_decoder": 2,
  "uart_baud": 57600,
  "uart_rx_net": 2,
  "peripherals": [
    {
      "type": "spi_eeprom",
      "model": "plugins/libspi_eeprom.so",
      "device": "eeprom.bin",
      "base_address": 1136656384,
      "irq_line": 0
    }
  ],
  "faults": [
    {
      "net_id": 16,
      "kind": "stuck_1",
      "bit_mask": 15
    },
    {
      "net_id": 18,
      "kind": "invert",
      "bit_mask": 255
    },
    {
      "net_id": 23,
      "kind": "force_x",
      "bit_mask": 1
    }
  ]
}
```

### 3.3 Clean-Room JSON Serialization & Strict Parser

- **Serializer (`serialize_workspace_json`):** Formats clean, deterministic JSON with proper string escaping (`\n`, `\t`, `\"`, `\\`) and readable 2-space indentation.
- **Strict Parser (`parse_workspace_json`):**
  - Reject malformed tokens, trailing garbage, and unescaped characters.
  - Enforce `schema_version == 1`; rejects unversioned or future schema revisions.
  - Bounds-checks `net_id < 32` for triggers, qualifiers, and fault entries.
  - Maps string literals (`"stuck_0"`, `"force_x"`, `"rising_edge"`, etc.) and integer enum values safely.
- **Atomic File Persistence (`save_workspace_file` / `load_workspace_file`):**
  - Files are written to a temporary sibling file (`path.string() + ".tmp"`).
  - Stream buffer is flushed and closed before performing an atomic `std::filesystem::rename`.
  - In case of failure, temporary files are removed and an informative error string is populated.

---

## 4. CLI & Desktop Engineering Bench Integration

### 4.1 CLI Control Interface (`vzlabctl`)

`apps/ctl/main.cpp` exposes comprehensive commands for runtime fault injection and workspace management:

```bash
# Query active faults
vzlabctl fault status

# Inject faults across PL or peripheral nets
vzlabctl fault inject switches stuck_1 --mask 0x0F
vzlabctl fault inject spi_mosi force_x
vzlabctl fault inject 18 invert

# Clear faults
vzlabctl fault clear 16
vzlabctl fault clear all

# Save live simulation workspace manifest
vzlabctl workspace save /tmp/my_workspace.json

# Restore workspace manifest into live session
vzlabctl workspace load /tmp/my_workspace.json
```

### 4.2 Interactive Desktop Bench Integration (`vzlab-bench`)

1. **Preload Support:**
   ```bash
   vzlab-bench --workspace /path/to/workspace.json
   ```
   Automatically configures switches, buttons, triggers, analyzer state, and fault injections on startup.

2. **Pin / Protocol Fault Injection Panel:**
   - Channel selector combo: all 27 canonical signal nets (`0: clk` through `26: i2c_reset_n`).
   - Fault kind combo: `none`, `stuck_0`, `stuck_1`, `force_x`, `open_z`, `invert`.
   - **Inject Fault** button: issues `Op::fault_inject`.
   - **Clear Net** / **Clear All Faults** buttons: issues `Op::fault_clear`.
   - Active Faults display: live badge listing active nets and kinds updated via `AnalyzerStatus`.

3. **Workspace Presets Panel:**
   - Text path input box for target `.json` file.
   - **Save Workspace** button: queries current simulation snapshot, trigger config, and fault table, then atomically writes out JSON.
   - **Load Workspace** button: reads workspace file, clears existing faults, reapplies configured faults, programs trigger registers, and configures analyzer state.
   - Dynamic inline feedback message confirming save/load or reporting parse errors.

---

## 5. Verification & Qualification Manifest

### 5.1 Verification Test Results

| Build Configuration | Command | Pass Rate | Diagnostic Results |
| :--- | :--- | :---: | :--- |
| **Release Build Profile** | `ctest --test-dir build/phase4a-release` | **300 / 300** (100%) | All 300 test suites passed cleanly (including 10/10 build provenance seals). |
| **PL-Only Profile** | `ctest --test-dir build/phase4a-pl-only -R "fault\|workspace"` | **7 / 7** (100%) | 0 ARM/QEMU dependency; headless PL worker verified. |
| **UBSan Sanitizer Profile** | `ctest --test-dir build/phase4a-ubsan -R "fault\|workspace\|decoder\|analyzer\|ipc\|bench"` | **38 / 38** (100%) | 0 runtime undefined behavior warnings, clean memory alignments. |
| **Display Diagnostics** | `ctest --test-dir build/phase4a-release -R launch.display-diagnostics` | **1 / 1** (100%) | SDL3 video driver, OpenGL 4.6 Core, D3D12 hardware rendering confirmed. |

### 5.2 Phase 4C Dedicated Test Suites (`tests/phase4c_tests.cpp`)

| Test Name | CTest Index | Verification Focus | Result |
| :--- | :---: | :--- | :---: |
| `fault.four-state-pin-overrides` | Test #120 | Unit-level verification of `stuck_0`, `stuck_1`, `force_x` (contention counter), `open_z`, and `invert` with 64-bit sub-bit masking in `Net::resolve()`. | **PASS** |
| `fault.protocol-decoder-hazards` | Test #121 | Injects `force_x` and `stuck_0` into SPI/UART event streams; verifies protocol decoders flag `has_unknown_x` and `uart_framing_error`. | **PASS** |
| `fault.worker-ipc-and-cli` | Test #122 | End-to-end multi-process verification: supervisor fork, `vzlabctl fault status|inject|clear` execution, and `AnalyzerStatus` reflection. | **PASS** |
| `workspace.json-roundtrip-and-atomic-save` | Test #123 | Serialization round-trip, atomic temporary-file-and-rename verification, and strict syntax/schema/range error rejection. | **PASS** |
| `workspace.live-session-restore` | Test #124 | Live supervisor session save via CLI, state modification (inputs, faults, triggers), and full state restoration verification via CLI load. | **PASS** |

### 5.3 Live Hardware Display Probe

- **Hardware Adapter:** NVIDIA GeForce RTX 5070 Laptop GPU (`MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA`).
- **Display System:** WSLg / X11 (`DISPLAY=:0`).
- **OpenGL Profile:** OpenGL 4.6 Core Profile (`Mesa 25.0.2`).
- **Render Validation:** 3 frames rendered cleanly with zero visual artifacts.

---

## 6. Architectural Invariants & Full Phase 4 Completion

With Phase 4C verified and qualified:
1. **Full Milestone Suite Complete:** Phase 4 (`4A` Bounded Capture Ring & Trigger Engine + `4B` Clean-Room Decoders & Waveform Pyramid + `4C` Composable Workspaces & Fault Injection) is 100% complete.
2. **Master Architecture v2.1 Compliance:**
   - Single simulation owner thread in SystemC strictly preserved.
   - Clean-room zero-dependency C++20 implementations (zero GPL linkage, zero `libsigrokdecode` in-process taint).
   - Process-isolated cold-restart guarantees intact.
   - Four-state IEEE 1164 digital logic handling preserved across all channels.
3. **300 / 300 CTest Baseline Established:** The overall system test count increases from 295 to **300** passing CTests.
