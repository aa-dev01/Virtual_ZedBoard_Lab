# Phase 5 — Zynq GEM TAP/TUN Network Emulation & Pmod Hardware Extensions

## 1. Executive Summary & Architectural Scope

Phase 5 extends `Virtual_ZedBoard_Lab` from isolated on-chip bus emulation, digital logic simulation, and basic serial communication (UART, SPI, I2C) to full network stack integration and external peripheral hardware expansion. Building upon the Phase 4 hardware debugging suite (1 MiB seqlock raw-event capture ring, 0/1/X/Z protocol decoders, multi-resolution waveform pyramid, composable workspace manifests, and four-state pin/protocol fault injection), Phase 5 delivers:

1. **Phase 5A: Zynq Gigabit Ethernet Controller (GEM0/GEM1) & Host TAP/TUN Network Emulation:**
   - Cadence Gigabit Ethernet Controller (GEM) TLM-2.0 peripheral modeling conforming to the Xilinx Zynq-7000 Technical Reference Manual (UG585).
   - Scatter-gather DMA descriptor ring engine managing TX/RX Buffer Descriptors (BDs) with coherent DDR memory access (`0x00000000 - 0x3FFFFFFF`).
   - Integrated MDIO / MII PHY management bus emulating a Marvell 88E1512 / 88E1116R Gigabit Ethernet PHY with standard IEEE 802.3 Clause 22 management registers.
   - Host Linux kernel network bridging via `/dev/net/tun` TAP device (`tap-vz0`), enabling real IP communication (ICMP ping, UDP/TCP sockets, HTTP, SSH) between the host system and the simulated dual-core ARM Cortex-A9 Linux guest (`macb` netdevice driver).
2. **Phase 5B: Pmod Header Multiplexing & C11 Hardware Extension Plugins:**
   - Standard Digilent 12-pin (2x6 dual-row) Pmod header multiplexer infrastructure for slots `JA`, `JB`, `JC`, and `JD`.
   - Four-state IEEE 1164 digital signal resolution (`0`, `1`, `X`, `Z`) across all 32 external Pmod physical pins, integrated into the canonical net registry and logic analyzer capture ring.
   - High-fidelity C11 dynamic peripheral plugins conforming to [`include/vzlab/plugin_v1.h`](../include/vzlab/plugin_v1.h):
     - **Digilent Pmod OLED (SPI):** 128x32 monochrome graphic OLED display driven by a Solomon Systech SSD1306 controller via 4-wire serial interface, with power-sequencing control pins (`VDD#`, `VBAT#`, `RES#`, `D/C#`) and live ImGui desktop raster rendering.
     - **Digilent Pmod ACL (I2C/SPI):** 3-axis digital accelerometer powered by the Analog Devices ADXL345, supporting SPI Mode 3 and I2C slave interfaces, programmable g-range (`±2g`, `±4g`, `±8g`, `±16g`), tap/double-tap interrupt generation, and simulated spatial acceleration kinematics.
3. **Phase 5C: Phase 4 Retained Qualification Artifacts & Provenance Sealing:**
   - Complete provenance audit and SHA-256 sealing of all Phase 4B and 4C source deliverables (`src/trace/decoder.*`, `src/bench/waveform.*`, `src/bench/workspace.*`, `tests/phase4c_tests.cpp`, etc.).
   - Generation of immutable manifest records under `docs/validation/phase4/` (`source-integrity.json`, `retained-sha256.json`), bound into the automated CTest build provenance verification suite.
4. **Targeted Verification Baseline:**
   - Expanding the test suite from the current **300 / 300** passing CTests to **330+ / 330+** passing tests with zero regressions across headless PL, ARM SMP, and desktop supervisor targets.

---

## 2. Phase 5A: Zynq Gigabit Ethernet Controller (GEM) Emulation & Host TAP/TUN Binding

### 2.1 Hardware Architecture & Memory Map

The Zynq-7000 Processing System (PS) integrates two Cadence Gigabit Ethernet MAC controllers: GEM0 and GEM1. In Phase 5A, GEM0 is modeled as a SystemC TLM-2.0 target peripheral connected to the Central Interconnect (NIC-301) and an AXI Master TLM initiator socket bound to DDR SDRAM for DMA transfers.

```
       +-------------------------------------------------------+
       |                  Host Linux OS (WSL2)                 |
       |  +--------------------+       +--------------------+  |
       |  |  Host Application  |       |   Kernel Network   |  |
       |  |  (ping / curl / nc)|       |    Routing / IP    |  |
       |  +---------+----------+       +---------+----------+  |
       |            |                            |             |
       |            +------------+---------------+             |
       |                         |                             |
       |               +---------v---------+                   |
       |               | TAP Device (/dev/ |                   |
       |               | net/tun: tap-vz0) |                   |
       |               +---------+---------+                   |
       +-------------------------|-----------------------------+
                                 | Non-blocking Raw Frames
       +-------------------------|-----------------------------+
       |   Virtual_ZedBoard_Lab (vzlab-sim / worker process)   |
       |                         |                             |
       |                 +-------v-------+                     |
       |                 | TAP Interface |                     |
       |                 | Bridge (Async)|                     |
       |                 +-------+-------+                     |
       |                         | Frame Ring                  |
       |  +----------------------v--------------------------+  |
       |  |          Zynq GEM0 Controller Emulation         |  |
       |  |                                                 |  |
       |  |  +--------------------+   +------------------+  |  |
       |  |  | Register Interface |   |  DMA Scatter-    |  |  |
       |  |  | (0xE000B000, 4KB)  |   |  Gather Engine   |  |  |
       |  |  +----------+---------+   +--------+---------+  |  |
       |  |             |                      |            |  |
       |  |  +----------v---------+            |            |  |
       |  |  | MDIO / PHY Model   |            |            |  |
       |  |  | (Marvell 88E1512)  |            |            |  |
       |  |  +--------------------+            |            |  |
       |  +------------------------------------|------------+  |
       |                                       |               |
       |         +-----------------------------+               |
       |         | TLM-2.0 Initiator (DMA)                     |
       |         v                                             |
       |  +-------------------------------------------------+  |
       |  |       DDR SDRAM Memory (0x00000000 - 0x3FFFFFFF) |  |
       |  |   TX Buffer Descriptors    RX Buffer Descriptors|  |
       |  +-------------------------------------------------+  |
       |                         ^                             |
       |                         | Direct RAM Access           |
       |  +----------------------|--------------------------+  |
       |  | Dual-Core ARM Cortex-A9 Guest (QEMU Remote-Port)|  |
       |  |   Linux Kernel macb Network Driver (eth0)       |  |
       |  +-------------------------------------------------+  |
       +-------------------------------------------------------+
```

#### Memory Map & Interrupt Configuration

| Peripheral | Base Address | Size | GIC SPI ID | IRQ Number | Description |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **GEM0** | `0xE000B000` | 4 KiB | SPI #22 | IRQ 54 | Cadence Gigabit Ethernet MAC 0 (Primary) |
| **GEM1** | `0xE000C000` | 4 KiB | SPI #45 | IRQ 77 | Cadence Gigabit Ethernet MAC 1 (Secondary) |

### 2.2 Register Specification (`0xE000B000`)

The GEM model implements the core register subset required by the Linux `cadence_gem` / `macb` driver:

| Offset | Mnemonic | Name | Access | Reset | Description |
| :---: | :--- | :--- | :---: | :---: | :--- |
| `0x000` | `NWCTRL` | Network Control | R/W | `0x00000000` | Transmit enable (`TXEN`), Receive enable (`RXEN`), MDIO enable (`MDEN`), Clear statistics, Backpressure. |
| `0x004` | `NWCFG` | Network Configuration | R/W | `0x00080000` | Speed (10/100/1000 Mbps), Full duplex, Promiscuous mode, Copy all frames, Jumbo frames, Receive checksum offload. |
| `0x008` | `NWSR` | Network Status | RO | `0x00000004` | MDIO idle (`MDIO_IDLE`), PHY link status. |
| `0x014` | `TXSR` | Transmit Status | R/W1C | `0x00000000` | Transmit complete (`TXCOMP`), Transmit underrun, Retry limit exceeded, Collision occurred. |
| `0x018` | `RBQP` | RX Buffer Queue Pointer | R/W | `0x00000000` | Physical 32-bit base address of the receive descriptor ring in DDR memory. |
| `0x01C` | `TBQP` | TX Buffer Queue Pointer | R/W | `0x00000000` | Physical 32-bit base address of the transmit descriptor ring in DDR memory. |
| `0x020` | `RXSR` | Receive Status | R/W1C | `0x00000000` | Frame received (`FRMREC`), Buffer not available (`BUFFNA`), Overrun. |
| `0x024` | `ISR` | Interrupt Status | R/W1C | `0x00000000` | Pending interrupts: `RCOMP`, `RXUBR`, `TXUBR`, `TXCOMP`, `ROVR`, `HRESP`. |
| `0x028` | `IER` | Interrupt Enable | WO | `0x00000000` | Set corresponding bits in `IMR`. |
| `0x02C` | `IDR` | Interrupt Disable | WO | `0x00000000` | Clear corresponding bits in `IMR`. |
| `0x030` | `IMR` | Interrupt Mask | RO | `0x07FFFFFF` | Active interrupt mask (1 = disabled, 0 = enabled). |
| `0x034` | `PHYMNT` | PHY Maintenance | R/W | `0x00000000` | MDIO Clause 22 frame: Operation (read/write), PHY address (5 bits), Register address (5 bits), Data (16 bits). |
| `0x088` | `SAB1` | Specific Address 1 Bottom | R/W | `0x00000000` | Lower 32 bits of station MAC address (`MAC[31:0]`). |
| `0x08C` | `SAT1` | Specific Address 1 Top | R/W | `0x00000000` | Upper 16 bits of station MAC address (`MAC[47:32]`). |
| `0x0FC` | `DESIGNCFG_DEBUG1` | Design Configuration | RO | `0x00201100` | Hardware synthesis parameters: DMA bus width (32-bit), FIFO depth, Checksum engine present. |

### 2.3 Buffer Descriptor Ring Engine

DMA operations use circular rings of 2-word (8-byte) Buffer Descriptors located in DDR SDRAM:

```
Receive Buffer Descriptor:
+---------------------------------------------------------------+
| Word 0 [31:2] Buffer Address (Physical)       | [1] Wrap | [0] Used |
+---------------------------------------------------------------+
| Word 1 [31] Broadcast | [30] Multicast | ... | [12:0] Frame Length |
+---------------------------------------------------------------+

Transmit Buffer Descriptor:
+---------------------------------------------------------------+
| Word 0 [31:0] Buffer Address (Physical)                       |
+---------------------------------------------------------------+
| Word 1 [31] Used | [30] Wrap | [15] Last Buffer | [13:0] Length|
+---------------------------------------------------------------+
```

1. **Receive Operation:**
   - The DMA controller fetches the descriptor at `current_rx_bd_ptr`.
   - If the `Used` bit (`bit 0`) is `1` (indicating the host has not yet read/cleared the buffer), the controller asserts the `BUFFNA` (Buffer Not Available) status flag and drops or halts reception.
   - If `Used == 0`, incoming frame payload is streamed into `Buffer Address` via TLM DMA writes.
   - Upon frame completion, the controller sets frame length, flags (SOF, EOF, address match), sets `Used = 1`, and generates an `RCOMP` interrupt.
   - If the `Wrap` bit (`bit 1`) is set, `current_rx_bd_ptr` resets to `RBQP`; otherwise, it advances by 8 bytes.
2. **Transmit Operation:**
   - When software writes `NWCTRL.TXSTART`, the DMA controller fetches the descriptor at `current_tx_bd_ptr`.
   - If `Used == 0`, data is read from `Buffer Address` via TLM DMA reads up to `Length` bytes.
   - Once all descriptors up to `Last Buffer == 1` are transmitted, the frame is assembled and delivered to the host TAP device.
   - The controller sets `Used = 1` in the first descriptor Word 1, asserts `TXCOMP` in `TXSR`, and raises the `TXCOMP` interrupt.
   - If `Wrap == 1`, pointer resets to `TBQP`; otherwise, advances by 8 bytes.

### 2.4 MDIO & Marvell 88E1512 PHY Emulation

The embedded MDIO state machine decodes `PHYMNT` accesses directed at the default PHY address (configured via Device Tree, typically `0` or `7`). The PHY model responds with standard IEEE 802.3 Clause 22 registers:
- `BMCR (0x00)`: Basic Control (Autonegotiation Enable, Duplex Mode, Speed Selection 1000 Mbps).
- `BMSR (0x01)`: Basic Status (Autonegotiation Complete = 1, Link Status = 1, 1000BASE-T capable).
- `PHYID1 (0x02)`: `0x0141` (Marvell OUI).
- `PHYID2 (0x03)`: `0x0DD1` (Model 88E1512).
- `ANAR (0x04)`: Autonegotiation Advertisement (100BaseTX, 10BaseT full/half duplex).
- `ANLPAR (0x05)`: Link Partner Ability (Mirroring advertising full capabilities).
- `1000BTSR (0x0A)`: 1000BASE-T Status (Link partner full duplex 1000BASE-T capable).

### 2.5 Host Linux TAP/TUN Integration (`tap-vz0`)

1. **Device Allocation:**
   - The simulation runner opens `/dev/net/tun` with `IFF_TAP | IFF_NO_PI` and names the interface `tap-vz0` (or uses an environment override `VZLAB_TAP_DEV`).
   - If user permissions do not allow TAP allocation, an automated fallback to user-space socket pair loopback mode ensures all unit tests pass without requiring root/`CAP_NET_ADMIN`.
2. **Non-blocking Event Loop:**
   - The TAP file descriptor is managed with `O_NONBLOCK` and registered with an `epoll` instance.
   - Incoming frames on TAP trigger a SystemC notification, scheduling discrete packet delivery into the GEM receive FIFO.
3. **Loopback & Cross-Station Testing:**
   - A deterministic virtual loopback switch allows two virtual instances or virtual-to-host ping packets with predictable network delays.

---

## 3. Phase 5B: Pmod Header Multiplexing & C11 Hardware Plugins

### 3.1 Pmod Header Infrastructure & Canonical Pin Mapping

ZedBoard provides four standard Digilent 12-pin Pmod connectors (`JA`, `JB`, `JC`, `JD`) wired to PL bank I/O pins. Each connector consists of two rows of 6 pins:
- **Top Row (Pins 1-6):** 4 digital signals, GND, 3.3V VDD.
- **Bottom Row (Pins 7-12):** 4 digital signals, GND, 3.3V VDD.

```
          Digilent 12-Pin Pmod Pinout:
         +---+---+---+---+---+---+
Top:     | 1 | 2 | 3 | 4 | 5 | 6 |   (1-4: Signals, 5: GND, 6: VDD)
         +---+---+---+---+---+---+
Bottom:  | 7 | 8 | 9 |10 |11 |12 |   (7-10: Signals, 11: GND, 12: VDD)
         +---+---+---+---+---+---+
```

#### Canonical Net Assignment for Pmod Pins

To allow full logic analyzer tracing, digital waveform rendering, and four-state fault injection, Pmod pins are mapped to canonical net IDs in `vzlab::sim`:

| Header | Pin Index | Pin Name | Canonical Net ID | Default Function / Driver |
| :--- | :---: | :--- | :---: | :--- |
| **JA** | Pin 1 | `JA1` | Net 27 | SPI CS# / GPIO Out |
| **JA** | Pin 2 | `JA2` | Net 28 | SPI MOSI / SDIN |
| **JA** | Pin 3 | `JA3` | Net 29 | SPI MISO / NC |
| **JA** | Pin 4 | `JA4` | Net 30 | SPI SCLK |
| **JA** | Pin 7 | `JA7` | Net 31 | OLED D/C# (Data/Command) |
| **JA** | Pin 8 | `JA8` | Net 32 | OLED RES# (Reset) |
| **JA** | Pin 9 | `JA9` | Net 33 | OLED VBAT# (Power Enable) |
| **JA** | Pin 10 | `JA10` | Net 34 | OLED VDD# (Logic Enable) |
| **JB** | Pin 1 | `JB1` | Net 35 | ADXL345 CS# |
| **JB** | Pin 2 | `JB2` | Net 36 | ADXL345 SDO / MISO |
| **JB** | Pin 3 | `JB3` | Net 37 | ADXL345 SDA / SDI / MOSI |
| **JB** | Pin 4 | `JB4` | Net 38 | ADXL345 SCL / SCLK |
| **JB** | Pin 7 | `JB7` | Net 39 | ADXL345 INT1 (Interrupt 1) |
| **JB** | Pin 8 | `JB8` | Net 40 | ADXL345 INT2 (Interrupt 2) |
| **JB** | Pin 9..10 | `JB9..10` | Net 41..42 | Reserved / Auxiliary GPIO |
| **JC / JD** | Pin 1..10 | `JC/JD*` | Net 43..58 | Auxiliary Pmod Channels (Expandable) |

### 3.2 Digilent Pmod OLED C11 Plugin (`plugins/pmod_oled/`)

The Pmod OLED features a 128x32 pixel monochrome OLED panel powered by a Solomon Systech SSD1306 display controller.

#### Display Controller Emulation Details
- **Bus Interface:** 4-wire SPI. Data bytes are shifted on SCLK rising edges when CS# is LOW.
- **Data/Command Discrimination:** The `D/C#` signal (pin `JA7`) selects interpretation:
  - `D/C# == 0`: Instruction command byte (e.g. Set Display Clock, Set Multiplex Ratio, Set Contrast, Page/Column Addressing).
  - `D/C# == 1`: Graphic Display Data RAM (GDDRAM) pixel data byte.
- **Graphic Memory Structure:** 4 pages of 128 bytes each = 512 bytes total. Each byte represents a vertical column of 8 pixels (LSB at top, MSB at bottom).
- **Power Sequencing & Protection:**
  - Emulates required hardware power sequencing: `VDD#` powered before `VBAT#`.
  - Violations in power sequencing or reset assertions set an internal display fault status readable via diagnostics.
- **Supervisor Desktop Preview:**
  - Integrates an ImGui rendering canvas: 128x32 monochrome bitmap dynamically scaled (e.g. 4x zoom to 512x128 pixels) in the supervisor bench.
  - Phosphor persistence simulation: Subtle decay visualization for authentic organic LED appearance.

### 3.3 Digilent Pmod ACL Accelerometer C11 Plugin (`plugins/pmod_acl/`)

The Pmod ACL features an Analog Devices ADXL345 3-axis ultra-low-power digital accelerometer.

#### Sensor Architecture & Register Map
- **Bus Interface:** Supports both SPI (4-wire, Mode 3: CPOL=1, CPHA=1) and I2C (address `0x1D` when ALT ADDRESS pin is pulled high, or `0x53`).
- **Core Registers:**
  - `0x00` (`DEVID`): Device ID (constant `0xE5`).
  - `0x1D`..`0x2A`: Thresholds for tap, window, latency, activity, and free-fall detection.
  - `0x2C` (`BW_RATE`): Output data rate (ODR) and power mode (0.10 Hz to 3200 Hz).
  - `0x2D` (`POWER_CTL`): Measure enable, sleep, wakeup rate.
  - `0x2E` (`INT_ENABLE`): Interrupt enable mask (`DATA_READY`, `SINGLE_TAP`, `DOUBLE_TAP`, `ACTIVITY`, `FREE_FALL`).
  - `0x2F` (`INT_MAP`): Interrupt mapping to physical pins `INT1` (`JB7`) and `INT2` (`JB8`).
  - `0x30` (`INT_SOURCE`): Interrupt status flags (cleared on read).
  - `0x31` (`DATA_FORMAT`): Full resolution mode, justification, range selection (`±2g`, `±4g`, `±8g`, `±16g`).
  - `0x32`..`0x37` (`DATAX0`..`DATAZ1`): Two's complement 16-bit raw acceleration data words for X, Y, and Z axes.
  - `0x38` (`FIFO_CTL`): 32-level FIFO buffer mode (Bypass, FIFO, Stream, Trigger).
- **Kinematic Simulation Engine:**
  - Programmable gravity vector ($1g = 256 \text{ LSB}$ in full resolution mode).
  - Desktop supervisor controls: Interactive 3D tilt sphere and X/Y/Z slider controls in `vzlab-bench`.
  - Waveform synthesis: Sine vibration patterns, impact shocks, and free-fall transitions for automated interrupt qualification.

---

## 4. Phase 5C: Phase 4 Retained Qualification Artifacts & Provenance Sealing

To uphold the project's strict qualification invariants (Master Architecture v2.1 §6), all Phase 4B and 4C deliverables must be cryptographically hashed, validated against regressions, and recorded in immutable validation manifests.

### 4.1 Retained Qualification Directory Hierarchy

```
docs/validation/phase4/
├── retained-sha256.json          # Sealed hashes of Phase 4 build logs and test outputs
├── source-integrity.json         # SHA-256 hashes of all Phase 4 source/header implementations
├── qualification-summary.md      # Formal qualification report signed off by Lead Architect
├── logs/
│   ├── release-ctest-300.log     # Verbatim 300/300 CTest execution log
│   ├── pl-only-ctest.log         # Headless PL worker test log (140/140 passed)
│   ├── ubsan-ctest.log           # UndefinedBehaviorSanitizer log (38/38 clean)
│   └── display-diagnostics.log   # X11 D3D12/OpenGL 4.6 Core probe verification log
└── screenshots/
    ├── phase4b-waveforms.png     # Live ImDrawList digital waveforms screenshot
    ├── phase4b-decoder-table.png # Protocol decoder packet inspection table
    ├── phase4c-fault-panel.png   # Live pin/protocol fault injection UI
    └── phase4c-workspace-mgr.png # Composable workspace preset save/load UI
```

### 4.2 Automated Provenance Verification Target

A new build provenance verification target (`test_phase4_provenance`) will be registered in `tests/CMakeLists.txt`:
- Compares on-disk files against `docs/validation/phase4/source-integrity.json`.
- Fails build/test execution immediately if any Phase 4 deliverable has been modified or corrupted without an approved architectural qualification amendment.

---

## 5. Implementation Roadmap & Verification Gates

```
+---------------------------------------------------------------------------------+
|                       PHASE 5 EXECUTION ROADMAP                                 |
+---------------------------------------------------------------------------------+
                                      |
         +----------------------------+----------------------------+
         |                                                         |
         v                                                         v
+-------------------------------+                         +-------------------------------+
| Sprint 5A: GEM Network Engine |                         | Sprint 5B: Pmod Ext. Plugins  |
+-------------------------------+                         +-------------------------------+
| 5A.1: TLM-2.0 GEM Register    |                         | 5B.1: Pmod JA..JD Multiplexer |
|       Model & MDIO PHY Model  |                         |       and Net Routing Matrix  |
| 5A.2: DMA Scatter-Gather Ring |                         | 5B.2: Digilent Pmod OLED      |
|       Engine & Buffer Mgmt    |                         |       SSD1306 SPI C11 Plugin  |
| 5A.3: TAP/TUN Host Driver     |                         | 5B.3: Digilent Pmod ACL       |
|       & Linux macb Netdevice  |                         |       ADXL345 I2C/SPI Plugin  |
| 5A.4: ICMP / UDP / TCP CTests |                         | 5B.4: ImGui Display & 3D Tilt |
+-------------------------------+                         +-------------------------------+
         |                                                         |
         +----------------------------+----------------------------+
                                      |
                                      v
                  +---------------------------------------+
                  | Sprint 5C: Qualification & Sealing   |
                  +---------------------------------------+
                  | 5C.1: SHA-256 Provenance Ledger       |
                  | 5C.2: Automated Sealing CTests        |
                  | 5C.3: Multi-Profile Qualification     |
                  | 5C.4: Documentation & Stable Merge    |
                  +---------------------------------------+
```

### 5.1 Sprint Breakdown & Target Deliverables

| Sprint | Focus | Key Deliverables | Estimated CTest Delta |
| :--- | :--- | :--- | :---: |
| **5A.1** | GEM Register & MDIO Model | `src/gem/gem_regs.hpp`, `src/gem/phy_88e1512.hpp`, register access tests | +6 tests |
| **5A.2** | GEM DMA Engine & Buffers | `src/gem/gem_dma.hpp`, scatter-gather descriptor traversal, RAM coherent TLM | +6 tests |
| **5A.3** | Host TAP/TUN Binding | `src/gem/tap_bridge.hpp`, frame encapsulation, non-blocking epoll loop | +4 tests |
| **5A.4** | Linux Guest Networking | Kernel `CONFIG_MACB` enablement, Device Tree node, guest-to-host ICMP ping test | +4 tests |
| **5B.1** | Pmod Header Multiplexer | `src/sim/pmod_mux.hpp`, 32-pin canonical routing matrix, four-state resolution | +4 tests |
| **5B.2** | Digilent Pmod OLED Plugin | `plugins/pmod_oled/`, SSD1306 command engine, GDDRAM, supervisor ImGui raster | +5 tests |
| **5B.3** | Digilent Pmod ACL Plugin | `plugins/pmod_acl/`, ADXL345 SPI/I2C model, kinematics, tap/fall interrupt tests | +5 tests |
| **5C.1** | Provenance Sealing | `docs/validation/phase4/`, hash generator script, `test_phase4_provenance` target | +2 tests |
| **Total** | **Phase 5 Delivery** | **Complete Networked Emulation & External Pmod Sensor Platform** | **+36 tests (Target 336)** |

### 5.2 Verification Gates & Acceptance Criteria

Every PR in the Phase 5 cycle must satisfy the following strict criteria:
1. **Compilation Cleanliness:** Zero warnings under `-std=c++20` (C++) and `-std=c11` (C) with `-Wall -Wextra -Wpedantic -Werror`.
2. **Deterministic Test Execution:** 100% pass rate on `ctest --preset vhdl-release` with bounded jobs (`-j4`).
3. **No Memory Leaks / Sanitizer Clean:** Zero issues reported under AddressSanitizer and UndefinedBehaviorSanitizer (`ubsan-release` preset).
4. **Single Simulation Thread Invariant:** All SystemC discrete events, DMA scheduling, and pin resolutions run strictly on the single simulation engine thread.
5. **No Raw Owning Pointers:** All dynamic resources managed via `std::unique_ptr` and standard RAII containers.
6. **Immutable Baseline Integrity:** Zero alterations to historical frozen commits on `main` (`eaa59d1`) or tag `phase-1a-baseline` (`9abeea37`).
