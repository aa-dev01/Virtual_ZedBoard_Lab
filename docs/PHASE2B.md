# Phase 2B — minimal single-core Linux / existing RTL

Base: `75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4` (PR #4 merge of approved
`68394337f3d8b86c391a4278fd4460680526144f`). The v2.1 amendment governs.
This records the implementation/acceptance contract; results are reported
separately. None of the intended gates below is a claimed pass.

## Selected profile and sequence

`zedboard-linux-uio-v1`: one Cortex-A9, 128 MiB RAM, existing GP0 RTL at
0x43c00000/4 KiB, GIC, real Cadence UART and a Cortex-A9 global timer.
Linux 6.12.114 is pinned from kernel.org; a pinned Bootlin 2025.08-1 ARMv7
musl toolchain builds the kernel and a project-owned static PID1/test application.
No distribution image, shell, disk, network or second active CPU is needed.
Dependencies remain optional under `.deps/phase2b/`; normal CMake never fetches.
Exact archives, hashes, compiler identities, configurations and licenses belong
in the lock/receipts. Existing Phase 2A QEMU/RP pins and patches remain unchanged.

Implementation order: explicit dependency bootstrap; minimal kernel/DT/bootshim
and initramfs; production supervisor mode; real UIO MMIO/IRQ/bench interaction;
failure controls, lifecycle/debugger/GUI qualification; immutable evidence.

QEMU still directly enters a project ELF bootshim in the qualified generic
machine. The shim initializes the **real** SLCR with the supported fixed IO PLL /
FCLK0 constants, level shifters and active-low fabric reset, initializes UART,
checks RTL reset/ID and enters the raw Linux Image under the ARM boot protocol.
SLCR stays unlocked under the existing fixed-profile guard: unexpected kernel
clock-control writes therefore diagnose rather than being ignored as locked.
The guest DT deliberately exposes no dynamic SLCR clock provider.
No shadow SLCR, forced readback, arbitrary startup delay, clock-driver emulation
or general ps7_init/physical DDR/PLL-lock claim is permitted.

Proposed non-overlapping RAM placement: raw Image at 0x00008000; initramfs at
0x04000000; guest DTB at 0x06000000; bootshim/stack in the last MiB at
0x07f00000. The guest reserves the shim region. Artifact sizes must be checked
against these regions. The shim enters ARM SVC with MMU/data caches off, IRQ/FIQ
masked, r0=0, r1=~0 and r2=guest DTB. The kernel is UP ARMv7 with a generic DT
platform; the guest tree intentionally does not bind the Zynq dynamic SLCR clock
driver. Its declared fixed clocks match the hardware description. Incompatible
runtime SLCR writes retain the existing QEMU diagnostic.

The hardware DT constructs QEMU devices; the guest DT enumerates Linux hardware.
They are separate retained sources/artifacts. FCLK0 stays 100 MHz, distinct from
external GCLK. The timer's virtual-clock rate, GIC PPI, UART clock/SPI and PL SPI
must be derived from the actual pinned implementation and proved by boot/timers/
interrupt tests. ARM/RP remains approximate (icount shift 0, 1000 ns quantum);
SystemC remains the sole PL time authority and one kernel owner.

The selected finite hardware is:

| Resource | Hardware/guest contract |
|---|---|
| CPU | Cortex-A9 r3p0, MIDR 0x413fc090, UP; no second CPU node |
| RAM | 128 MiB at zero; last MiB reserved for shim, Linux section alignment leaves approximately 126 MiB usable |
| Global timer | 0xf8f00200, fixed 100 MHz, PPI11 = GIC ID27 |
| GIC | Distributor 0xf8f01000; CPU interface 0xf8f00100 |
| Cadence UART | 0xe0000000, uart_clk 50 MHz / pclk 100 MHz, SPI27 = ID59 |
| PL | RP GP0 channel7, IRQ channel9 line0, SPI29 = ID61; reset channel10 wire0 active-low |
| Fabric clock | FCLK0 100 MHz; independent identity from the PL-only external GCLK |

The QEMU hardware description instantiates `arm.cortex-a9-global-timer` with
`num-cpu=1` and `clock-frequency=100000000`; the guest binds the upstream
`arm,cortex-a9-global-timer` driver. The standard GIC DT SPI indices already
exclude 32; the binding adds it once. PPI indices exclude 16. These are distinct
from Linux's allocated virtual IRQ numbers. No IRQ-number conversion is guessed
from a guest `/proc/interrupts` value. Neither DT contains a Linux SLCR clock
provider, a network device, a second CPU or a DMA driver.

## Guest UIO and observations

Use the upstream `uio_pdrv_genirq` dedicated-interrupt driver with an explicit
guest compatible/of_id binding. GIC ID61 corresponds to standard SPI29, level
high; derive this from the actual hardware-DT wire. The shared register JSON
continues to generate firmware/guest constants; successful MMIO reaches the
unchanged compiled VHDL through Remote-Port and the qualified AXI-Lite bridge.

UIO maps the peripheral as device/noncached memory. The app uses volatile 32-bit
accesses with explicit ARM barriers and readbacks. The kernel handler masks the
dedicated IRQ; userspace reads its event count, disables the RTL source, writes
W1C ACK, verifies deassertion, then reenables UIO and rearms the source. Repeated
delivery must have consecutive counts and no extra event after deassertion.
No raw guest-RAM pointers or emulated-success host registers are introduced.
The pinned UIO physical mapping uses `pgprot_noncached` in `drivers/uio/uio.c`;
the userspace barriers/readbacks complement this ARM I/O mapping. Guest UART
records eight consecutive event counts and verifies no extra event while masked
or after ACK. The negative MMIO guest DT maps 0x43c01000 (unmapped GP0), requiring
an actual decode error and a caught SIGBUS `MMIO_BUS` diagnosis. The negative IRQ
guest DT uses SPI30; `IRQ_ROUTE` requires an asserted RTL source, enabled status,
counter progress and a working monotonic timer, plus host pin/transport evidence.

PID1 mounts proc/sysfs/devtmpfs, runs ID/version/reset/GPIO/counter/IRQ assertions,
emits a machine-readable UART PASS/FAIL record, and continues reading real RTL
switch/button inputs and publishing GPIO so the production bench demonstrates
both directions. Boot/panic and each guest wait have useful bounded diagnostics.

## Gates and preserved lifecycle

- Preserve all 130 existing full-suite names and the separate PL-only workflow.
- Real Linux boot, correct clocks/timer/UART, UIO mapping and RTL reset/readback.
- Bench-to-RTL-to-guest input and guest-to-RTL-to-bench LED correspondence.
- Repeated level IRQ delivery/ACK/rearm without storm; independent bus/pin evidence.
- Deliberately broken MMIO and IRQ paths fail specific assertions; an unrelated
  timeout is containment, not sensitivity proof.
- Linux paired pause/resume, overlap backpressure, disconnect/slot reuse, shutdown,
  partial startup failure, explicit successful retry, peer loss and cold restart
  with new processes/generations, no replay and no retained resources.
- Real GDB halt plus honest owner-side pause/shutdown/restart and actual-display
  GUI remain serviceable independently of guest progress.
- Debug/Release/UBSan, PL-only and actual-display Linux bench checks; exact source,
  artifact, kernel/toolchain/configuration identities and fresh failed-attempt
  evidence. Host sanitizers do not imply guest/QEMU instrumentation.

PR #4's R1–R3 fixes remain binding. Cold restart discards the entire guest and RAM;
live kernel/firmware/graph replacement is unsupported. Capture stays opt-in and
bounded. DMA, SMP, networking, dynamic FCLK, checkpoints, arbitrary HDL/boards and
new peripheral families remain deferred.

## Primary references

- [Kernel releases](https://www.kernel.org/releases.html) and
  [signed archive hashes](https://cdn.kernel.org/pub/linux/kernel/v6.x/sha256sums.asc).
- [ARM Linux entry protocol](https://docs.kernel.org/arch/arm/booting.html).
- [UIO dedicated IRQ contract](https://docs.kernel.org/driver-api/uio-howto.html).
- [Bootlin published toolchains](https://toolchains.bootlin.com/).
The exact selected kernel/QEMU sources are the implementation-level reference.

## Build, launch and direct debugging

```bash
sudo dnf install bc flex bison openssl-devel
python3 scripts/bootstrap.py --jobs 4
python3 scripts/bootstrap_arm.py --jobs 4
python3 scripts/bootstrap_linux.py --jobs 6
python3 scripts/bootstrap_linux.py --verify-only --verify-sources
python3 scripts/bootstrap_desktop.py --jobs 4 # optional display target
cmake --preset vhdl-debug -DVZLAB_ARM=ON -DVZLAB_LINUX=ON -DVZLAB_BENCH=ON
cmake --build --preset vhdl-debug
ctest --preset vhdl-debug
# All historical + Linux gates, three profiles, three GUI modes and PL-only:
python3 scripts/validate_linux.py --output docs/validation/linux/final
```

Linux bootstrap reconstructs verified archives and cleans old kernel objects
before rebuilding, so edited dependency sources cannot be blessed as the pin.
Normal configure verifies installed images and the SDK compiler/header/static
library inputs; explicit `--verify-sources` also rehashes complete dependency
trees. No configure/build downloads occur. Licenses, SDK build source/tag/commit,
configs and exact compiler/build commands are in the lock/receipts.

```bash
./build/vhdl-debug/vzlabctl --socket /tmp/vzlinux.sock --linux serve
./build/vhdl-debug/vzlab-bench --socket /tmp/vzlinux.sock # separate terminal
./build/vhdl-debug/vzlabctl --socket /tmp/vzlinux.sock resume
# pause, inputs SWITCHES BUTTONS, restart, shutdown and stop retain existing semantics
gdb -q .deps/phase2b/install/vmlinux
# GDB: target remote /tmp/vzarm-<current>/gdb  (printed by the supervisor)
# GDB: info registers pc cpsr; x/i $pc; continue
```

The kernel retains symbols, without DWARF debug info; this example qualifies a
real halt/register/instruction inspection, not source-level guest debugging.
`--arm` still selects the old bare-metal profile. Linux/ARM both retain IPC mode
1 and the existing layout: signal meanings and lifecycle are the same; bounded
diagnostics identify the Linux profile and latch guest results independently of
the rolling UART tail. No native pointer or kernel object is placed in IPC.

### Console verdict and debugger qualification corrections

PR #5's independent audit of `5dd65a7` found two P2 qualification defects,
reproduced before correction. Console bytes are now processed incrementally
**before** display-tail eviction, across reads and collection batches. A bounded
20-byte suffix recognizes PASS/FAIL and kernel-panic markers even on long lines;
the first failure is sticky for the generation and retains up to 170 printable
characters of its first-line diagnostic. Later PASS/output cannot clear it.
Cold `ArmPair::start()` clears complete and partial verdict state after stopping
the old pair; stop retains the old generation's diagnostic. The 2 KiB display
tail, four-read service budget and capped opt-in capture policy are unchanged.
This recognizes trusted guest notification markers; it is not arbitrary console
JSON certification or a guarantee that uncollected bytes survive process loss.

Linux headless and actual-display GDB gates share `tests/linux/debugger.py`.
Direct GDB runs a batch/Python command file. Attach, connected remote inferior,
stopped thread, target PC/CPSR register reads and instruction inspection must all
succeed before GDB atomically publishes a nonce-bound stopped-target receipt.
Errors identify their stage and exit nonzero; a printed marker or exit zero
alone is never sufficient. The parent requires the matching receipt and a live
debugger before confirming the GUI flag. It rejects a saved receipt after GDB
exits, including exit zero, and reaps GDB on failure/timeout. A release token
holds the debugger across pause/restart/shutdown tests; connection-loss messages
after deliberately terminating the target are expected during final release,
not accepted as attachment/inspection proof. The receipt describes the inspected
stop on that target, not continuous execution or the replacement worker's state.

Fresh correction evidence/results are in [PHASE2B_HARDENING.md](PHASE2B_HARDENING.md).
The original 138-test/GUI author records remain historical: their unconditional
Linux GDB marker gate did not prove successful attachment. Independent review
verified the 148 source hashes and 95 selected headless regressions, not these
new correction runs.

The GDB script uses the documented [stopped-thread API](https://sourceware.org/gdb/current/onlinedocs/gdb.html/Threads-In-Python.html)
and [batch error semantics](https://sourceware.org/gdb/current/onlinedocs/gdb.html/Mode-Options.html),
qualified with the actual Fedora GDB 17.2 executable, not inferred from exit zero.

The Bootlin SDK is GCC 14.3.0, binutils 2.43.1, musl 1.2.5 and GDB 15.2;
its retained README/buildroot.config specifies the source reproduction tag
`toolchains.bootlin.com-2025.08.1` of bootlin/buildroot-toolchains. The kernel
fragment enables COMPILE_TEST solely to expose the otherwise hidden global-timer
driver option on the generic UP DT platform; the generated configuration is
retained and checked. This does not instantiate additional hardware or enable
the Zynq SLCR clock driver.
The Linux hardware profile declares Cortex-A9 r3p0 MIDR 0x413fc090, matching
the pinned fork's Zynq machine revision constant. The generic CPU default r0p0
is rejected by Linux's global-timer driver (erratum 740657); the first retained
boot probe diagnosed that failure. This is a documented CPU profile property,
not a kernel workaround or a change to the qualified bare-metal profile.
