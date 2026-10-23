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
