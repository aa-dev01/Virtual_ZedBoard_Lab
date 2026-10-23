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
selected pins. Archive hashes are in `arm-dependencies.lock.json`; applied patches
and build/compiler receipts are verified under `.deps/phase2a/`. Optional setup
leaves the existing core dependency lock unchanged.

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
The named virtual profile declares a nominal 33⅓ MHz PS reference, IO PLL
multiplier 30 (`IO_PLL_CTRL=0x0001e008`), and FCLK divide-by-10
(`FPGA0_CLK_CTRL=0x00100a00`). Firmware writes these supported constants while PL
reset is asserted. The real QEMU SLCR stores them; a small opt-in guard rejects
other PLL/fabric/clock-control writes. SystemC supplies the declared FCLK0 rather
than inferring an unexported clock from SLCR storage. This profile does not model
physical PLL lock, clock trees or general ps7_init; real-board startup is separate.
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
| 0x28 | INPUTS | RO switches[7:0], buttons[12:8]; actual external inputs, not reset storage |

AW and W are independently accepted and held until paired. B/R payloads stay
stable under backpressure. Reset clears incomplete AXI state, GPIO/counter/control
and IRQ state. One outstanding TLM transaction; acknowledged reads/writes only.
Naturally aligned 1/2/4-byte transfers within a word are supported; invalid length,
alignment, streaming/byte-enable policy or address must return explicit errors.
Unmapped words/windows return DECERR; RO writes return SLVERR without mutation.
Reset aborts every pending transport exactly once and a later read/write recovers.
Byte-enable arrays contain only 0x00/0xff with a nonzero period no larger than
its transfer; malformed masks return a TLM byte-enable error. Contiguous streaming
width must cover the transfer. Low address bits select lanes in the bridge; the
RTL adapter presents aligned word addresses. Reads sample pre-edge state; register
writes override a same-edge counter increment; IRQ acknowledgement overrides a
same-edge comparator set. IRQ_ENABLE gates the sticky IRQ_STATUS level. Equality
is tested against the incremented counter while enabled. No posted writes,
bursts or split 64-bit accesses exist; the upstream aligner is disabled.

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

The implementation pauses QEMU with SIGSTOP and confirms the owned process's
kernel stopped state, then waits for the worker's settled boundary acknowledgement.
A pending AXI transfer may remain suspended across pause; it is neither completed
nor aborted by pause. Resume uses SIGCONT; only the initial `-S` boot needs QMP
`cont`. A GDB halt therefore stays halted until GDB continues it. PL-only edge
step/advance and SDA controls return an explicit unsupported-operation error in
ARM mode. No warm-reset command is exposed.

ARM mode transitions (`pause`, `resume`, `shutdown`) have one in-flight barrier
through the worker's completion, including when the originating client disconnects.
A later transition receives EAGAIN **before** any QEMU effect or worker admission;
it must be retried explicitly. Accepted transitions are never silently replaced
or replayed. This ties the QEMU stop/run effect to its assigned worker boundary,
rather than relying on serialized broker function calls alone. Cold restart/stop
may cancel the generation and reconcile all pending actions as session loss.

Remote-Port reads/writes are overridden through two virtual hooks in the pinned
private adapter. Nonblocking I/O suspends its SC_THREAD and requests `sc_pause`;
the owner loop services IPC and polls transport readiness before resuming. The
owner advances at most 320 ns per kernel call. No helper thread calls SystemC.
Inputs, including while paused, are assigned current committed time + 1 ps;
scheduled clock activity at that time settles before the deferred net batch.

The supervisor confirms/reaps both old children before acknowledging replacement.
QEMU/worker death invalidates old mappings and produces session-loss outcomes.
Internal shutdown acknowledgements are drained after confirmed death so they
cannot poison a retained supervisor connection. Each pair has a private runtime
directory and new shared-memory generation; old commands are not replayed.
Normal shutdown requests owner cleanup; unresponsive children receive bounded
TERM/KILL and are reaped. A stopped QEMU is continued for termination.

Pair startup is transactional: spawn, mapping/setup and QMP failures terminate
and reap every newly launched peer, invalidate and release its worker mapping,
and remove its runtime directory before reporting restart failure. The root
diagnostic is retained. The supervisor listener remains available for an explicit
retry; old client connections/mappings still follow cold restart's loss contract.

IPC layout version 3 adds mode and QEMU PID: `Snapshot` is 968 bytes, signals
start at offset 104. Header/message/ring ownership contracts remain unchanged.
Version-2 peers are rejected and require a coherent rebuild. ARM signal slots
are: 0 FCLK0, 1 reset_n, 7 FCLK ticks (32 bits), 12 IRQ, 13 counter (32 bits),
16 switches, 17 buttons, 18 GPIO low byte. Unconnected slots have width zero.
The native bench hides PL-only ROM/SDA/segment interpretations in ARM mode and
shows the actual UART verdict, CPU/worker identity and whole-platform state loss.

## Patches and source-supported control finding

`patches/phase2a/` contains five small, separately reviewable changes:

1. Complete the transaction locally owned by W handling when reset aborts it.
2. Opt-in fixed-clock SLCR guard and Remote-Port IRQ-receipt timestamps.
3. Private virtual read/write hooks for owner-cooperative I/O.
4. Observe Cortex-A9 IRQ exception entry in QEMU, without changing delivery.
5. Schedule a Remote-Port read wakeup on the main AioContext instead of unlocking
   and relocking the BQL inside a vCPU virtual-timer callback. Fresh host
   backtraces showed the main thread holding BQL while waiting for that timer to
   finish, with the timer callback waiting to reacquire BQL. This caused
   intermittent GDB/QMP stop deadlocks. The deferred wakeup keeps coroutine entry
   on its owner context and holds a channel reference until the wakeup executes.

Historical E3/experiment sources remain unavailable. These fixtures, the observed
lock inversion and their results are fresh work, with their own evidence scope.

## Reproduce (optional integration dependencies)

On Fedora 44, optional host prerequisites were installed explicitly; exact RPM
identities accompany the validation evidence. The firmware compiler is pinned
to GCC 15.2.0 (Fedora `arm-none-eabi-gcc-cs-15.2.0-4.fc44`), binutils 2.45,
and direct GDB 17.2. Core SystemC/Verilator/GHDL and desktop locks are unchanged.

```bash
sudo dnf install glib2-devel pixman-devel libfdt-devel dtc meson libgcrypt-devel \
  arm-none-eabi-gcc-cs arm-none-eabi-binutils-cs gdb
python3 scripts/bootstrap.py --jobs 4
python3 scripts/bootstrap_desktop.py --jobs 4  # only for the native bench
python3 scripts/bootstrap_arm.py --jobs 4
python3 scripts/bootstrap_arm.py --verify-only
cmake --preset vhdl-debug -DVZLAB_ARM=ON -DVZLAB_BENCH=ON
cmake --build --preset vhdl-debug
ctest --preset vhdl-debug
```

Bootstrap verifies pinned archives and patches, reconstructs sources, cleans
QEMU objects, builds with downloads disabled, and records compiler/dependency
identities. Normal CMake configuration only verifies these installed inputs.
QEMU requires its pinned keycodemapdb and two Berkeley floating-point subprojects,
and this fork needs the gcrypt backend for its aarch64 link. No backend/pin was
replaced. Firmware ELF and hardware DTB generation commands are in `Arm.cmake`;
`ninja -C build/vhdl-debug -t commands vzlab-arm-firmware` prints them verbatim.
ELF debug paths are normalized; the DTB is generated from the retained hardware
DTS, with no Linux guest tree. DTC's `num-gpios` warnings concern the fork's
legacy numeric property names; functional wiring is tested through real firmware.

```bash
# Separate terminals:
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-arm.sock --arm serve
./build/vhdl-debug/vzlab-bench --socket /tmp/vzlab-arm.sock
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-arm.sock resume
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-arm.sock status
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-arm.sock pause
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-arm.sock restart
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-arm.sock shutdown
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-arm.sock stop
```

The supervisor prints the current private GDB Unix socket. Direct access:

```bash
gdb -q build/vhdl-debug/arm_generated/firmware.elf
# Inside GDB, substitute the current socket printed by vzlabctl:
set substitute-path /vzlab-source /home/abdullah/projects/Virtual_ZedBoard_Lab
target remote /tmp/vzarm-XXXXXX/gdb
info registers pc cpsr
continue
# Ctrl-C halts the actual QEMU CPU. Restart creates a different GDB socket.
```

Omit `--arm` for the existing PL-only workflow. Headless builds can disable
`VZLAB_BENCH`; PL-only builds can disable `VZLAB_ARM` entirely, without QEMU,
firmware tools, integration sources or desktop SDKs.

Capture is opt-in with `--arm-evidence DIR`; the normal bench has capture off.
UART/error tails retain 2 KiB each. Optional QEMU/UART recording has a shared
1 MiB per-session cap, and bus capture has a 1 MiB cap with a truncation marker.
Snapshot coalescing and functional command admission retain their separate
policies. This is bounded diagnostic capture, not an advanced waveform system.

## Timestamp meanings and qualification limits

The bus log's `IRQ ps` is the SystemC settled RTL level transition; its RTL tick
counter starts at fabric-reset release. Remote-Port packet `pl_ns` comes from
the adapter's quantum keeper and can differ from that physical assertion time.
QEMU receipt records both normalized RP virtual ns and raw `QEMU_CLOCK_VIRTUAL`
ns. The IRQ-entry hook records raw QEMU virtual ns at exception entry, before
the vector's branch into the C ISR. Firmware's `isr_observed_tick` is a later PL
TIME_LO read after C entry and MMIO transport; it is not the entry instant.
Compare receipt-to-entry in QEMU's own domain. Signed QEMU-minus-SystemC differences
are approximate cross-domain observations, not physical interrupt latency bounds.
Repeated runs need neither identical instruction counts nor visible divergence.

The HDL is a finite reviewed fixture: one clock, explicit asynchronous reset,
binary AXI/control, no raw inout/implicit initialization/metavalue control. Native
expected-known comparisons reject unknowns and bind the source contract. Existing
PL-only open-drain/X/Z behavior remains covered by its own regressions. The ARM
profile does not connect that ROM/SDA/segment graph or claim arbitrary HDL support.
Project UBSan instruments host/generated RTL/Remote-Port C/C++ and ImGui where
built. QEMU, firmware, SystemC, GHDL, SDL and graphics dependencies are ordinary
builds. No ASan/TSan, ARM instruction replay or physical board timing is certified.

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

To save a new full validation attempt, use a **new, nonexistent directory**:

```bash
python3 scripts/validate_phase2a.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output build/new-phase2a-review-evidence
```

The runner refuses to overwrite evidence, checks all 108 prior test names, retains
new native/compiled traces and paired-process logs, repeats direct GDB checks,
exercises both GUI modes on the available display, and binds artifacts/commands
to source/dependency inventories. Failure leaves an explicitly failed attempt;
`--skip-gui` records incomplete qualification and cannot justify a ready PR.
