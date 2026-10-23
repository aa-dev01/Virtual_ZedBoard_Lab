# Phase 2B executed results — 23 October 2026

Phase 2B is implemented on `feat/linux-pl-bringup`; [PR #5](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/5)
is left unmerged for independent review. The stable baseline is
`75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4`, whose tree matches approved
`68394337f3d8b86c391a4278fd4460680526144f`. The v2.1 amendment governs.

Executed implementation commit: `5f7fe838d66df7690b8e6f08c152bb381895a8d9`.
All **148** recorded implementation hashes match that Git tree and the final
working sources. The subsequent evidence/handoff commit changes no listed
implementation bytes; use the PR's full head SHA for independent review.
The original `phase-1a-baseline` remains
`9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`; historical evidence is unchanged.
These are **author execution results**, not an independent Phase 2B review.
Phase 2A's independent selected checks remain distinct from its author full
suites/GUI. No tests were rerun merely to merge PR #4.

## Working production path

Linux 6.12.114 boots on one real QEMU Cortex-A9 r3p0, with a 128 MiB RAM
layout, actual global timer/GIC/Cadence UART and separate hardware and guest DTs.
A directly entered ELF shim initializes the real SLCR, releases fabric reset,
checks the RTL ID and reset state, then follows the ARM32 Linux DT entry protocol.
It establishes the fixed 100 MHz FCLK0 profile; Linux has no dynamic SLCR clock
provider, and the existing emulator clock-write guard remains enabled.

The project-owned static musl PID1 maps the existing peripheral using upstream
UIO. ID/version, zero GPIO/control/counter/IRQ status/enable, GPIO readback,
counter progress and eight consecutive UIO IRQ counts pass through:

**guest application → QEMU → Remote-Port → SystemC / qualified AXI-Lite bridge
→ compiled VHDL → readback/IRQ → Linux UIO → UART PASS.**

The GPIO write `0xa55a00a5` is read back in full; low bits A5 appear on real
worker LED snapshots and the bench. After PASS, switch/button changes travel
through RTL INPUTS to Linux; the guest writes `switches XOR buttons` to GPIO.
Independent host expectations check vectors (5a,3), (ff,1f), (0,0) and paused
input admission followed by guest resume. Actual bus logs independently confirm
ID, version, GPIO and INPUTS transactions. The RTL/register map, private model
and public C device ABI are unchanged; the existing native GHDL comparisons and
initialization regressions still run.

UIO's device/noncached mapping, volatile 32-bit access and ARM barriers/readbacks
are explicit. Dedicated level IRQ masking, event read, source disable, W1C ACK,
deassertion and UIO rearming produce counts 1 through 8 without extra events.
The host independently checks exactly eight high/low RTL IRQ pairs. The PL wire
is RP channel9 line0 → GIC ID61 / DT SPI29; there is one SPI offset conversion.
The complete hardware, MMIO, memory and timing contract is in [PHASE2B.md](PHASE2B.md).

## Actual validation

| Profile | Full CTest | Resume to guest PASS | GUI GDB-held pause confirmation | Maximum Linux GUI frame gap |
|---|---:|---:|---:|---:|
| vhdl-debug | 138/138 | 8.307 s | 32.172 ms | 22.916 ms |
| vhdl-release | 138/138 | 6.139 s | 32.165 ms | 21.659 ms |
| vhdl-ubsan | 138/138 | 17.849 s | 32.064 ms | 29.675 ms |

Every full suite retains **all 130 historical tests** and adds eight Linux tests:
boot, broken MMIO, broken IRQ, control ordering, startup rollback, paired lifecycle,
real GDB and source/artifact provenance. All three full XML suites have zero
failures/skips. The separate Debug PL-only cache passes **91/91**, with ARM,
Linux, VHDL and desktop targets disabled and only SystemC/Verilator prefixes.

The actual display ran **PL-only, bare-metal ARM and Linux bench modes in each
profile**. Linux paths include SDL switch/button press/release, guest LED
response, eight IRQs, real external GDB halt, owner-confirmed pause, cold restart
while halted, fresh Linux PASS, QEMU death, whole-platform loss and shutdown.
Eight Linux screenshots per profile are retained. The observed backend was WSLg
X11, OpenGL 4.6 Core / Mesa 26.2.5, D3D12 AMD Radeon Graphics (the app requests
OpenGL 3.3). This is executed automated SDL interaction on the actual display;
manual usability, Wayland, high DPI and other GPUs are unqualified.

The table reports wall times under the recorded concurrent test load, measured
from successful resume to observing UART PASS. GUI pause includes event/render
and confirmation frames. Across the headless Linux session measurements, maximum
pause was 4.080 ms, cold-pair setup/restart 51.016 ms and shutdown request return
2.129 ms. Shutdown return is owner acceptance, not itself proof of death; tests
separately require confirmed reaping/resource removal within 3 s. GDB-held pause
also verifies stopped QEMU and stable owner time. These observations establish no
hard real-time bound, CPU cycle accuracy, replay guarantee or quantum-sized IRQ
latency bound. Remote-Port remains icount shift0 / 1000 ns synchronization.

Each profile exercises five real Linux boots in paired lifecycle tests and two
in direct-GDB tests, plus explicit repaired retries after pre-worker ENOENT and
post-worker QMP failure. Old peers are reaped; runtime directories/mappings are
invalidated; descriptor counts stay bounded; stale pending inputs are not replayed.
The existing pending-command fixture verifies explicit loss after killing either
peer. Both control orderings, two clients and disconnect/slot reuse preserve the
R1–R3 admission/lifetime/rollback fixes. Their historical reviewed-binary negative
controls also rerun and reject the specific original defects. No lifecycle fix
was bypassed for Linux, and no SystemC API moved to a helper thread.

Negative MMIO uses a deliberately wrong guest DT page, 0x43c01000. It must produce
caught guest `MMIO_BUS` **and** an actual GP0 read decode error (`status=-2`).
Negative IRQ maps SPI30 instead of SPI29; `IRQ_ROUTE` requires real RTL asserted
status, source enable, counter progress and a functioning monotonic timer, plus
host IRQ-pin evidence. Both fail specifically in all three profiles. Outer boot
and process timeouts are containment, not sensitivity evidence.

UBSan instruments project host C/C++, generated Verilator models, C11 device DSOs
and the Remote-Port sources/bridge rebuilt by the project CMake targets. The
focused R1 executable separately uses ASan (including leak checking). Ordinary
QEMU, SystemC, GHDL, SDL/OpenGL, kernel, bootshim and guest musl executable are
**not covered** by project UBSan/ASan. Exact commands/flags and linked host hashes
are retained; no guest sanitizer qualification is claimed.

## Reproduce and inspect

The explicit bootstrap actually executed on this host was:

```bash
sudo -n dnf install -y bc openssl-devel
python3 scripts/bootstrap_linux.py --jobs 6
python3 scripts/bootstrap_linux.py --verify-only --verify-sources
cmake --preset vhdl-debug -DVZLAB_ARM=ON -DVZLAB_BENCH=ON -DVZLAB_LINUX=ON
cmake --build --preset vhdl-debug
ctest --test-dir build/vhdl-debug -R '^linux\.' --output-on-failure -j4
python3 scripts/validate_linux_gui.py --build build/vhdl-debug --output build/linux-gui-probe
python3 scripts/validate_linux.py --output docs/validation/linux/final
```

Core, ARM and desktop dependencies were already explicitly bootstrapped at their
existing pins. For a clean machine, full setup/launch/control/direct-GDB commands
are in [PHASE2B.md](PHASE2B.md). Use a **new** evidence destination when repeating
the final command; historical records are never overwritten. The final runner
executes configure/build/CTest for all three profiles with ARM/Linux/bench ON,
all three GUI modes, repeated real bare-metal GDB, reviewed negative controls,
provenance checks and a separately configured PL-only build. Every subprocess
command, return code and duration is recorded. Normal configuration/build never
fetches dependencies; `--arm` continues to select bare metal, and `--linux`
selects the explicit Linux profile. Disable `VZLAB_LINUX` explicitly when reusing
a Linux-enabled cache for an ARM-only build.

Linux archive: 6.12.114, SHA-256
`7a8589912bd7a8adb07fed074283652cf482a35facef8954554654f0154b4af3`.
Bootlin ARMv7-musl stable2025.08-1 SDK SHA-256
`2f3a34458c3a8b961bd09f89669130fcdc4c1dbc6e31ada720527e4ad3741c11`;
GCC14.3.0 / binutils2.43.1 / musl1.2.5. SDK build source is pinned at
`83947c7bb6158072bc2f52b58e90891cd3dc04a2`. Shim compiler remains the qualified
arm-none-eabi GCC15.2.0; host GCC16.1.1, CMake4.3.0, dtc1.8.1 and GDB17.2.
Bootstrap/validation shell `python3` is 3.14.6; CMake's selected interpreter is
`/home/abdullah/.local/bin/python3.11` version 3.11.15. Both paths were exercised.
Licenses, source URLs/configuration and SDK README are in the lock/receipt.
Both complete dependency source trees and SDK build inputs were rehashed.

Existing Xilinx QEMU `488775712d92e26f0bae2af8993a2f073371004b`,
libsystemctlm-soc `788e8b24b5d658780a55e97511082b1540fe92ab` and
qemu-devicetrees `f5fc4213431edb730a8b808119c693f34d863822` remain unchanged,
including the five qualified Phase 2A patches. There are **no new kernel or
emulator source patches**. QEMU executable SHA-256 remains
`64cfb0b80e9a05906097be1e6dfe1ec5bebf990f96a8f7535984732527dfd0ef`.

| Boot artifact | SHA-256 (identical across all three profiles) |
|---|---|
| Linux Image | `fe4c787416bab2abb6da7a7b7489764688b054317bc972f73ecd62795f909e17` |
| Kernel vmlinux | `2a300b6d72988c4853b05bb02629738ed4b8af8f796c29c8e62d058f5f0f1513` |
| Kernel .config | `d9a776f659f0d179b7823fddd32b9c58e1a61f4830a3817eff3376cfdef3513e` |
| init | `7ad21283969ccbcfbd983bb45652e979f64021f0df8f2081327f93c20a123953` |
| initramfs.cpio.gz | `f5285c293a6fe4a3ee9e221267f899b791d816a39c59f3cdb844917c2f9da6ef` |
| boot.elf | `5d27696ddc0a7b9a571f8339dcc9b6c774ee0c960d3993a87b81763654045024` |
| hardware.dtb | `da3d225e8cabab42382e0b0ceda09a5e1ab6b5a79c7694f4a65b96810a3ef330` |
| guest.dtb | `442e5a218106d82794029c3e9dad62560f9411c9eff45594eacd587c17215213` |

Host executable/DSO identities, generated VHDL/Verilog/model inputs, firmware and
actual compilation commands are bound separately per profile. Executables,
dependency archives and DTBs are rebuildable and excluded from Git; text
provenance, raw observations and screenshots are intentionally retained.

## Evidence and limitations

The [evidence index](validation/linux/README.md) maps the fresh `final/` run to
its XML, source/dependency/build receipts, UART/bus observations, lifecycle/GDB
logs and actual screenshots. Both nested evidence inventories verify; the final
post-run audit checked 2,223 recorded evidence entries and all 148 source hashes.
[Development attempts](validation/linux/development/README.md) retain the initial
r0p0 timer rejection, an incorrect negative-MMIO fixture assumption, reused-output
log failures and the first successful GUI probe. They are not claimed as final
source-bound passes. A9 r3p0 is an explicit finite profile choice, not a kernel
workaround or a change to the qualified bare-metal CPU profile.

No required gate remains blocked. Scope remains one finite UP Linux/UIO fixture:
no distribution shell, block/network devices, SMP, DMA, dynamic clocks, arbitrary
HDL/boards, checkpoints, guest preservation across replacement or physical-board
boot fidelity. Linux uses approximately 126 MiB after reserved-region/section
alignment. Kernel symbols permit the executed GDB halt/register/instruction
checks; source-level kernel/userspace debugging is unqualified. Trusted native
peers/plugins, Linux x86-64 IPC, bounded coalescing snapshots and opt-in capped
CLI evidence retain their existing restrictions. Whole-platform cold restart
loses Linux, RAM and PL state. Capture remains off in the production bench.
