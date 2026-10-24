# Phase 2D author qualification — 24 October 2026

PR #8: <https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/8>,
`feat/dual-core-bringup`, left unmerged for independent review.
Base/PR #7 merge: `1d8cd735fdda483c45a85aeb1bcc7777ae853471`.
Approved parent: `523c9bdcb93cf1ef42b73245604f98cb33d7b68e`;
previous stable: `3b2b8d3859e44fc624728bae76fb0f28e7ac995d`.
The exact head guard, identical merge tree and all **190 reviewed hashes** are
recorded in [merge.json](validation/smp/merge.json) and the supplemental Git-blob
check. The baseline tag remains `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`.
No tests were rerun merely for the merge. Prior focused independent approval
and retained Phase 2C author full-suite/display results keep their attribution.

This new execution qualifies **209 implementation inputs** at
`143d22ebe23002c792e4ee82efb54b52d1f2bfb1`. The final evidence/handoff commit
changes documentation/evidence only; its implementation hashes must match this
inventory. These are author results, not an independent review or CI service.
[The contract](PHASE2D.md) and [evidence index](validation/smp/README.md) record
startup, timing, memory, lifecycle and failed development attempts.

## Actual results

| Profile | Full suite | Guest acceptance wall time | Boot-inclusive payload rate | GUI joint pause | Maximum render gap |
| --- | --- | --- | --- | --- | --- |
| Debug | 191/191 | 15.993 s | 305.1 B/s | 32.439 ms | 41.641 ms |
| Release | 191/191 | 11.068 s | 440.9 B/s | 32.123 ms | 44.998 ms |
| Ubsan | 191/191 | 36.747 s | 132.8 B/s | 32.427 ms | 61.629 ms |

All **180 prior test names** remain, including every native/compiled/adapter R1
cancellation sensitivity case. Eleven SMP tests add positive production work,
missing secondary, corrupted handoff, two-context GDB, lifecycle, pending
shutdown, wrong GDB CPU count, startup count rollback, provenance, explicit PSCI
probe and omitted CPU_ON control. The focused preflight passed 11/11 before broad
qualification. Separate PL-only passed **91/91**, configured with only the
SystemC/Verilator dependency prefix and ARM/Linux/DMA/SMP/VHDL/desktop disabled.
All process cases have timeouts; a timeout is not a success assertion.

Each real guest run required online set 0-1, actual execution pinned to each CPU,
per-CPU timer wakeups, 32 handoff rounds/CPU with 64 checked words in each direction,
and concurrent real RTL MMIO plus 16 tagged DMA jobs. Four later DMA jobs exercise
IRQ affinity on each CPU. Exactly 20 admitted/retired jobs, 10 submissions/CPU,
max_active=1, positive contention (observed 5), 4880 payload bytes, 2440 independently
checked managed read/write beats and 20 unique terminal/IRQ outcomes passed.
Both entire 4096-byte source/destination buffers and guards were checked for all
20 jobs. Final writes precede terminal success/IRQ. Actual IRQ counters show
18 DMA interrupts on CPU0 and 2 on CPU1; four additional UIO affinity/ack/rearm
checks pass. This establishes functional serialization and ownership rather
than relying on a two-CPU banner or successful requested affinity writes.

The real no-CPU_ON probe fails `secondary_participation`; the Linux maxcpus=1
control fails `SMP_two_cpu_participation`; corrupted shared data fails
`SMP_shared_forward_data`. A real single-CPU QEMU fails the two-context GDB gate
at `CPU contexts` with `expected 2 CPU contexts, got 1`; it creates no halt
receipt or gdb-halted marker and GDB is reaped. A one-CPU hardware DT supplied
to --smp is rejected through actual QMP inventory and startup rollback.

Direct GDB stops at the actual kernel `lab_dma_started` instruction with BUSY
and fewer than 1024 completed bytes, then inspects both stopped PC/CPSR contexts
and disassembles both PCs before publishing its nonce receipt. Signed CPSR
presentation is converted only after validating 32-bit width. Paused PL time and
completed bytes stay fixed. Resume preserves pending work; pending shutdown,
either peer dying, debugger-held cold restart and repeated fresh generations
pass. Each lifecycle case observed/reaped 12 peer PIDs per profile; quiescent
FD observations show no growth and old runtime sockets disappear. Maximum
observed lifecycle control call was 44.124 ms across the three profiles. These
observations are not a guaranteed host scheduling or interrupt-latency bound.

The available display was actual WSLg/X11, SDL3/OpenGL, D3D12 AMD Radeon/Mesa
26.2.5. Two-core runs in all three profiles retain seven PNG stages each:
cold, pending/GDB-paused, restarted, completed, peer-lost, reboot-completed and
shutdown. SDL mouse/keyboard input traverses real supervisor/worker/RTL/guest GPIO.
Release also passed original single-core DMA, Linux/UIO, bare-metal and PL display
workflows. The bare-metal display gate now uses the strict direct-GDB helper too.
No manual, Wayland, high-DPI or alternate-driver qualification is claimed.

Rates above divide 4880 bytes by host wall time for Linux boot, old UIO checks,
shared work and all DMA jobs. Guest per-job monotonic durations are retained.
These are observed integration rates, not hardware DDR/HP bandwidth or a CPU
cache benchmark. CPU instruction counts/repeat interleavings need not match.

## Reproducible commands actually executed

```bash
python3 scripts/bootstrap_smp.py --jobs 8
cmake -S . -B build/smp-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DVZLAB_VHDL=ON -DVZLAB_ARM=ON -DVZLAB_LINUX=ON \
  -DVZLAB_DMA=ON -DVZLAB_SMP=ON -DVZLAB_BENCH=ON
cmake --build build/smp-debug -j8
ctest --test-dir build/smp-debug -R '^smp\.' -j3 --output-on-failure
python3 scripts/validate_smp_gui.py --build build/smp-debug \
  --output docs/validation/smp/gui-attempt2
python3 scripts/validate_smp.py --output docs/validation/smp/full-attempt1
python3 scripts/bootstrap_arm.py --verify-only
python3 scripts/bootstrap_linux.py --verify-only --verify-sources
```

The full entry records exact Debug/Release/UBSan configure/build/CTest commands,
per-test QEMU/GDB invocations, GUI commands and separate PL-only commands in
[results.json](validation/smp/full-attempt1/results.json). For reproduction use
a **new** output directory, preserving every prior attempt. Launch/control/GDB
instructions are in PHASE2D.md; normal configure/build never downloads dependencies.
Full kernel source/SDK verification, selected QEMU/Linux source inspections and
tool executable/version hashes are in `validation/smp/integrity-attempt1/` and
`inspected-integration.json`. All initial warning, configuration, signed-register,
input-seal and display-argument failures remain separately attributed.

## Dependencies, artifacts and sanitizer limits

Pins remain SystemC 3.0.2, Verilator 5.052, GHDL 6.0.0, SDL3 3.2.28, ImGui 1.92.6;
QEMU `488775712d92e26f0bae2af8993a2f073371004b`, libsystemctlm-soc
`788e8b24b5d658780a55e97511082b1540fe92ab`, devicetrees
`f5fc4213431edb730a8b808119c693f34d863822`. Existing five integration patches are
unchanged; **no new integration dependency patch** was required. Linux 6.12.114
and Bootlin 2025.08-1/GCC 14.3.0/musl 1.2.5 archives stay pinned. The separate SMP
kernel enables NR_CPUS2/PSCI/global timer/legacy time ABI and applies the narrow
read-only counter overlay. Exact configuration, overlay diff, commands, source
tree and archive hashes are retained. Host GCC 16.1.1, firmware GCC 15.2.0, CMake
4.3.0, Ninja 1.13.2, DTC 1.8.1 and actual qualification GDB 17.2 are recorded.

The UBSan profile instruments project C/C++, generated Verilator models and
locally built Remote-Port/ImGui sources. Installed SystemC, QEMU, SDL3, graphics
driver, Linux kernel/guest/firmware and toolchain are ordinary builds. Existing
separate ASan control fixtures retain their own scope. A passing project UBSan
suite does not claim sanitizer coverage of QEMU or guest code.

All three profiles produced identical guest artifacts. Principal SHA-256 values:

| Artifact | SHA-256 |
| --- | --- |
| hardware.dtb | `25b0dfc4c8cb69617d7f7df12705f9ea07d0c2ae582b49cea0c2c893d648283c` |
| guest.dtb | `2289b8328014427630f740e2f9246b638ac2d3a97987ab5454bc5b0fac69582f` |
| boot.elf | `5d27696ddc0a7b9a571f8339dcc9b6c774ee0c960d3993a87b81763654045024` |
| init | `1bae230be52bfe9e60b247a0a049850c89ecfc3218ba157eaa38eab1accd4f7f` |
| initramfs.cpio.gz | `9cc9c7e3f16fd264f8aa3ba9a445aad23f6a5bad3dc09be08f68f2117b096198` |
| Image | `5f4daa1a1a1177bb7cbda09db2a4e57054823617a82700e98e343d5d181a4e2e` |

Each profile's `smp_receipts/record.json` also binds host DSOs/binaries, generated
VHDL-to-Verilog inputs, compile commands, guest receipt and kernel. The original
HDL and corrected DMA engine are unchanged in this milestone and all previous
native-GHDL initialization/reset/feedback/DMA/cancellation checks reran.
The final evidence manifest seals retained records/screenshots; compiled ELF/DTB
binaries remain ignored and reproducible from their exact recorded inputs.

## Remaining limits

Finite reviewed functional profile: Linux x86-64 trusted peers, two active A9s
scheduled by one host TCG vCPU thread, icount shift 0 and RP 1000 ns, fixed 100 MHz
FCLK0 distinct from GCLK. The pinned QEMU rejects MTTCG+icount; it is deliberately
unsupported, with a minimal actual rejection retained. GIC/CPUs explicitly run
without security/virtualization extensions; PSCI replaces an unqualified boot-ROM
or firmware model. No private watchdog/TWD, hotplug or arbitrary SMP board/guest
qualification. BQL protects RP device context, not every guest RAM access.
Functional barriers/shared handoff/DMA do not prove physical A9 caches, ACP/HP,
cycle-accurate execution, deterministic ARM timing or an IRQ latency bound.

Cold restart loses both CPU states and all guest RAM, never replaying pending
commands. One bounded DMA engine, exclusive driver buffer lifetime and existing
DDR aperture remain. No networking, scatter/gather, dynamic clocks, checkpoints,
second PL worker, custom RSP proxy or subsequent milestone was introduced.
No required validation is blocked in the recorded author environment. PR #8
remains unmerged and awaits independent review of its exact current head.
