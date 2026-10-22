# Phase 2A — direct-entry ARM/PL contract

Implementation branch: `feat/arm-pl-bringup`, from reviewed Phase 1C merge
`954f0a06c24150e614d0d9804f65b625a57e1664` (approved source head
`438c3c7b64217fa3d53e1e0331e467a4c36a41e5`). The v2.1 amendment governs.
This document records the intended acceptance contract; executed results belong
in a separate Phase 2A results report. An unchecked requirement is not a pass.

## Selected integration

AMD/Xilinx QEMU `488775712d92e26f0bae2af8993a2f073371004b`,
libsystemctlm-soc `788e8b24b5d658780a55e97511082b1540fe92ab`, and
qemu-devicetrees `f5fc4213431edb730a8b808119c693f34d863822` are the retrieved
candidate pins. Archive hashes, applied patches and build receipts will be locked
separately. Optional setup must not change the existing core dependency lock.

Source inspection selects `qemu-system-aarch64` and the `arm-generic-fdt` machine
with a project-owned minimal Zynq hardware description. The pinned fork registers
its legacy `7series` machine only for the aarch64 executable; that machine also
creates an MPCore block and lacks the generic machine's explicit memory-error
property. The minimal DT machine instantiates one Cortex-A9, the real Zynq SLCR,
Cadence UART and GIC. There is no second CPU to park; firmware also parks any
nonzero MPIDR defensively. RAM has an explicit `reg-extended` system-memory binding.
Hardware-DT booleans use numeric cells (`sync = <1>`), unlike conventional Linux
empty boolean properties. The aarch64 executable runs this 32-bit ARM firmware.

The production path is ARM ELF → real QEMU Remote-Port GP0 → the selected
`tlm2axilite_bridge<32,32>` with its aligner disabled → AXI4-Lite pins →
GHDL-synthesized/Verilated project VHDL → read response and IRQF2P0 → GIC61 →
firmware ISR/UART. No successful register access may be emulated by host storage.
The exact bridge, including its reset patch, must pass entry qualification first.
The upstream missing completion in write-data reset is a fresh reproduction
target; the historical experiment sources are unavailable.

## Boot and clocks

Named profile: `zedboard-direct-elf-v1`. RAM is 128 MiB at 0; the ELF starts at
0x00100000, with separate SVC/IRQ stacks and a vector table selected through VBAR.
One Cortex-A9 executes; any instantiated second CPU is parked explicitly.
No Linux bootloader, guest DT, DDR training or general ps7_init claim is made.
The QEMU `-hw-dtb` describes emulator hardware and Remote-Port wiring. It is not
a Linux guest device tree. Its reproducible source must be retained.

Firmware unlocks the real SLCR (0xf8000008 = 0xdf0d), enables level shifters
(0xf8000900 = 0xf), programs the supported fixed FCLK0 profile, and releases
FPGA reset (0xf8000240). The first four exported reset bits invert the register
bits: exported wire 0 is active-low reset_n. Startup checks the initial asserted
wire and its actual release before accepting an ID read. Unsupported FCLK-control
writes must diagnose at QEMU's real SLCR, not an independent shadow register.

FCLK0 is fixed at 100 MHz (10 ns period) with 1 ps SystemC resolution. It is a
PS fabric clock, distinct from the Phase 1 external GCLK even at equal frequency.
SystemC alone advances PL physical time. Initial Remote-Port quantum: 1000 ns on
both sides; QEMU icount shift 0 (one nominal ns/instruction). This is approximate
functional timing, with no cycle-accurate ARM, replay or quantum-sized IRQ bound.

## Registers and transactions

One 4 KiB peripheral at `0x43c00000` inside GP0. A single machine-readable map
generates firmware constants and the VHDL package. Planned 32-bit words:

| Offset | Register | Contract |
|---|---|---|
| 0x00 | ID | RO 0x565a4c32 |
| 0x04 | VERSION | RO 0x00020001 |
| 0x08 | GPIO | RW; byte strobes; reset 0; low eight bits drive LEDs |
| 0x0c | COUNTER | RW; increments each FCLK while CONTROL bit0 set; reset 0 |
| 0x10 | CONTROL | RW bit0 count enable; reset 0 |
| 0x14 | IRQ_COMPARE | RW; equality sets sticky IRQ_STATUS; reset 0 |
| 0x18 | IRQ_STATUS | RO sticky bit0; reset 0 |
| 0x1c | IRQ_ENABLE | RW bit0; reset 0 |
| 0x20 | IRQ_ACK | WO W1C bit0; reset has no side effect |
| 0x24 | TIME_LO | RO current RTL FCLK tick low word, for timestamp correlation |

AW and W are independently accepted and held until paired. B/R payloads stay
stable under backpressure. Reset clears incomplete AXI state, GPIO/counter/control
and IRQ state. One outstanding TLM transaction; acknowledged reads/writes only.
Naturally aligned 1/2/4-byte transfers within a word are supported; invalid length,
alignment, streaming/byte-enable policy or address must return explicit errors.
Unmapped words/windows return DECERR; RO writes return SLVERR without mutation.
Reset aborts every pending transport exactly once and a later read/write recovers.

## Ownership and control

The supervisor owns QEMU and the PL worker as one generation. Cold restart reaps
both, destroys old communication state, and boots fresh RAM/firmware. Either peer
loss invalidates the platform and all pending outcomes; no action is replayed.
The PL-only workflow remains independently usable.

Only the worker owner enters SystemC. Remote-Port I/O must yield cooperatively
when stalled so pause/stop/shutdown/restart remain serviceable. A pause completion
means a settled PL boundary plus a confirmed stopped QEMU; pending pause must
remain visible until that state exists. Direct QEMU GDB is used, with no RSP proxy.
ARM/PL stepping must have an explicitly supported meaning or be rejected.

## Entry gates

1. Exact upstream reset failure and patched recovery: AW/W/B/AR/R, independently
   delayed address/data, held responses, exactly-once completion, later accesses.
2. Native GHDL versus generated model: declared known outputs after settled edges,
   zero/one/16 recorded seeds, reset and byte lanes, independent register oracle,
   deliberate defective RTL and bridge controls.
3. Real direct-entry firmware: SLCR/reset/ID, GPIO, counter, GIC interrupt/ack,
   explicit UART PASS/FAIL correlated with bus and RTL records.
4. IRQ in RAM computation, MMIO polling and WFI: repeated runs record PL assertion,
   QEMU receipt where observable and ISR observations, with domain limits stated.
5. Paired peer death/restart, stale generations, pending outcomes, resource cleanup,
   actual GDB halt and honest bounded control, actual-display ARM/PL GUI.
6. All existing 108 tests where targets enabled, plus new tests, in Debug/Release/
   UBSan; fresh immutable evidence binding source, firmware, DTB, netlists, patches
   and build commands. Ordinary QEMU/dependency builds are not project UBSan.

Linux, second active CPU, DMA, networking, checkpoints, arbitrary board ingestion,
advanced debugging and in-process replacement remain deferred. Keep the PR draft
until every required gate has executed successfully or a blocker is reported.
