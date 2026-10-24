# Phase 2D — qualified dual Cortex-A9 functional profile

Baseline merge `1d8cd735fdda483c45a85aeb1bcc7777ae853471` preserves approved
PR #7 head `523c9bdcb93cf1ef42b73245604f98cb33d7b68e`, identical tree and190
implementation hashes. Independent focused re-review and retained author180-test
suites remain separate; no tests were rerun merely for merge. Current user
instructions and v2.1 take precedence. No gate below is presumed passed.

Optional profile: one pinned AMD QEMU with two active Cortex-A9s and the existing
single SystemC worker. First qualify an explicit PSCI SMC CPU_ON secondary release
and two GIC CPU interfaces/timer banks in the actual pinned implementation.
Selected TCG is single-thread round-robin with icount shift0, sleep/align off;
upstream explicitly rejects MTTCG with icount. RP remains1000ns and FCLK0 remains
100MHz, distinct from GCLK. Single kernel owner and admission/settling remain.

Hardware DT constructs two CPU objects, a two-core SCU/GIC/global timer and actual
RP wires. Linux guest DT separately declares both CPUs, PSCI and per-CPU timer
interrupt mask. CPU1 starts powered off; CPU0 boots the ELF shim, initializes real
SLCR/fabric and enters Linux. Linux releases CPU1 via PSCI CPU_ON into its actual
secondary entry. Feasibility now confirms this finite configuration; no
host-forced online flag, shadow SLCR or invented successful register values.

Linux/SDK archives and all integration pins stay unchanged. Build a separate SMP
kernel with NR_CPUS2 and the unchanged DMA driver overlay. Preserve all single
profiles. Guest processes pinned0/1 must verify actual CPU identity, release/acquire
shared-memory data/progress and simultaneous useful RTL-MMIO/DMA activity.
The existing exclusive-open DMA file may be inherited/shared by the two pinned
workers; its device mutex serializes ioctl buffers through response/IRQ/readback.
Verify unique tags/cumulative completions, complete buffers/guards and interrupt
affinity on each CPU via actual per-CPU IRQ counts. No physical cache/ACP or
instruction timing/replay claim follows from functional shared memory.

Pause confirms the existing joint process/owner state for both CPUs and PL.
Direct GDB must inspect both stopped CPU contexts before issuing its receipt.
Pending DMA, peer loss, shutdown and cold restart retain cancellation/terminal,
fresh-generation/no-replay and confirmed process reaping contracts. Restart loses
all guest RAM and both CPU states. No independent second PL worker is introduced.

Add focused tests and a missing-secondary-start defect control with a specific
participation assertion before broad gates. Preserve all180 names (including R1),
then fresh Debug/Release/UBSan, separate PL-only, original single-core workflows
and actual-display two-core/GDB. Bind source/dependency/artifact identities and
retain failed attempts. PR stays draft while incomplete and unmerged for review.

## Feasibility observed — author execution

`feasibility-attempt3` passed actual PSCI CPU_ON, two-CPU shared handoff, real RTL
access and PL interrupt handling on each CPU through the pinned QEMU/RP/SystemC
path. Missing secondary release fails `secondary_participation`; actual MTTCG
with icount is rejected by QEMU. The selected hardware explicitly disables EL3
on both CPUs and GIC security/virtualization extensions. HWDtb otherwise enables
GIC security by legacy default, leaving the PSCI nonsecure secondary's priority
mask ineffective; the first two failed attempts retain GIC traces. This is a
profile configuration, not a dependency source patch or physical boot-ROM claim.
PSCI is QEMU's documented firmware service, used by real Linux secondary startup.

`feasibility-attempt7` passed Linux two online CPUs, actual pin/getcpu on each,
per-CPU timer wakeups and original UIO/RTL checks. Earlier attempts retain an
incorrect online-count method after affinity restriction and an ENOSYS sleep
probe. The new kernel enables COMPAT_32BIT_TIME for the pinned SDK's legacy sleep
syscall; existing single-core kernels are unchanged. SMP-only read-only atomic
DMA counters expose contention, admission/retirement, active ownership and actual
IRQ CPU for qualification. The base DMA ABI and lifetime remain unchanged.

Full concurrent workload, production SMP supervisor/status/GDB/GUI and180-test
preservation gates remain pending. Sources/commands/results are retained under
`docs/validation/smp/`. A successful feasibility probe is not milestone completion.

## Selected startup and private-peripheral contract

`--smp` / `VZLAB_SMP=ON` is optional and requires the existing ARM/Linux/DMA
options. It creates exactly one QEMU process, two A9 CPU objects and one worker;
QMP `query-cpus-fast` checks the two-object inventory during startup before the
session is advertised. This is configured capacity, not proof of guest online
participation. The guest separately requires `/sys/devices/system/cpu/online`
=`0-1`, actual `sched_getcpu()` after pinning, per-CPU timer wakeups and useful work.
IPC layout version5 adds mode3 (dual Linux DMA), retaining the fixed layout size;
old-layout peers are rejected. Status/bench report the configured CPU count.

Both CPUs use MIDR0x413fc090, CBAR0xf8f00000 and EL3 disabled. CPU1 is initially
powered off. The hardware DT sets PSCI SMC conduit1; the guest DT independently
selects `arm,psci-0.2`/SMC on both CPUs. CPU0 directly enters the original ELF boot
shim, performs the existing real SLCR unlock/level-shifter/fabric-reset release,
then enters Linux at0x8000 with the guest DT at0x6000000. Linux issues CPU_ON with
the physical `secondary_startup` address/context; QEMU validates target power
state, resets CPU1 to nonsecure EL1/SVC and starts that entry. It does not run the
CPU0 shim again. Initramfs0x4000000 and reserved shim0x7f00000 remain disjoint in
128MiB DDR. No boot ROM, arbitrary firmware or SMP bare-metal ABI is claimed;
the separate explicit PSCI probe is a qualification fixture.

Hardware DT constructs SCU(num-cpu2), GIC(num-cpu2,num-irq96) and two banked global
timer interfaces at0xf8f00200/100MHz. GIC distributor0xf8f01000 and CPU interface
0xf8f00100 expose per-CPU banked state. Security and virtualization extensions
are disabled; only IRQ outputs0/1 connect to CPU0/1. This finite profile does not
expose private watchdog/TWD or qualify TrustZone/virtualization. Guest global
timer PPI11 (GIC ID27) mask0x304 covers both CPUs; hardware mask0x104/0x204 wires
separate banks. Existing UIO IRQF2P0 is GIC ID61 / SPI29; DMA IRQF2P1 is ID62 /
SPI30. UART is ID59 / SPI27. GIC IDs are not subtracted twice. Affinity changes
occur between acknowledged jobs, and actual `/proc/interrupts` column deltas
prove delivery/rearm on each CPU rather than merely checking requested masks.

## Scheduling, memory and serialization

One host vCPU thread round-robins the two guest CPUs with icount shift0;
`align=off,sleep=off`, RP quantum1000ns and PL FCLK0=100MHz remain unchanged.
MTTCG+icount is explicitly unsupported by this pinned QEMU. A shared instruction
budget and concurrent guest processes do not imply simultaneous host execution,
cycle accuracy, deterministic instruction counts or a quantum-derived IRQ bound.
SystemC alone advances PL physical time on its existing owner thread. Socket
helpers enqueue; no new kernel caller or second PL clock authority was added.

The pinned `hw/core/remote-port.c::rp_process` asserts BQL ownership, dispatching
channel11 to `remote-port-memory-slave.c`; its `dma_memory_rw_attr` uses QEMU's
managed address-space path. The existing trusted DDR aperture/range guard remains
at the PL transaction boundary. The selected round-robin TCG execution releases
BQL while executing translated code and reacquires it for device work. BQL is a
device-state requirement, not an assertion that it serializes every guest RAM
load/store. No raw host RAM mapping or shared-memory IPC buffer is introduced.
QEMU's managed memory and the existing DMA driver `dma_alloc_coherent`, DMA
barriers, MMIO ordering, completion and mutex protocol define this functional
profile. They do not qualify physical A9 caches, ACP, HP timing or MTTCG races.

Two pinned guest workers inherit one exclusive-open DMA file. The existing mutex
owns both coherent buffers through MMIO admission, RTL completion, IRQ, readback,
full-buffer comparison and acknowledgement. A second independent open is EBUSY.
The SMP-only kernel overlay adds read-only atomic qualification counters: queued
contention, admissions/retirements, active/max ownership, submit CPU and IRQ CPU.
It does not change the RUN ioctl, copy the payload in place of RTL, or bypass
range checks. STATS fields are individually atomic; the acceptance workload reads
exact totals after joining workers/quiescing DMA, not as a transactional live
snapshot. File references retain buffers until all inherited descriptors close.

32 rounds hand off64 independently checked words in each direction using C11
release/acquire ownership; each CPU proves32 progress steps. Then both submit
8 DMA jobs (1024,4,16,64,256,4,16,1024 bytes) with distinct tags/patterns while
reading real RTL ID/time. Four later16-byte jobs move IRQ affinity between CPUs.
Exactly20 admissions/retirements, max_active1, positive queued contention,
10 submissions/CPU,20 unique IRQ outcomes,4880 payload bytes and2440 managed
read/write beats are required. Every job compares both entire4096-byte buffers
and guards. Four further UIO interrupts verify affinity/rearm independently.
A missing CPU_ON probe, Linux `maxcpus=1` and deliberately corrupt shared handoff
must fail specific participation/data assertions, never merely time out.

## Joint control and debugger contract

Pause stops the entire QEMU process and confirms its kernel stopped state, then
requires the existing worker's settled safe boundary. Both CPU contexts are
covered by the process stop; an accepted pause is not merely a responsive GUI.
Pending RTL DMA remains pending with completed-byte count and PL time frozen.
Resume preserves it. GDB is a separate all-stop mechanism: the gate requires a
connected remote inferior, exactly two distinct stopped contexts,32-bit PC/CPSR
reads and successful instruction inspection for both; only then is the nonce
receipt emitted. Signed GDB register presentation is explicitly converted after
checking width. The old one-CPU gate is retained for existing profiles. A real
one-CPU target deliberately fails the two-context gate without a `gdb-halted`
file. Releasing a process pause does not override an independently held GDB stop.

At a real `lab_dma_started` breakpoint the tests require BUSY with less than1024
completed bytes before testing pause, debugger stall, peer loss and restart.
Shutdown/restart retain bounded owner cleanup and process termination fallback.
Either peer dying loses the whole platform, retires pending control outcomes and
requires cold restart; no CPU, guest RAM or accepted old command is replayed.
Confirmed reaping of both processes precedes new mappings/generation/socket state.
Fresh guest DMA counters and input/RTL reset state must start at zero. Existing
R1 cancel-edge classification and all native/compiled/adapter sensitivity checks
are unchanged and remain required tests.

## Reproduction

After the pinned core/desktop/ARM/Linux/DMA bootstraps from preceding contracts:

```bash
python3 scripts/bootstrap_smp.py --jobs 8
cmake -S . -B build/smp-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON -DVZLAB_ARM=ON \
  -DVZLAB_LINUX=ON -DVZLAB_DMA=ON -DVZLAB_SMP=ON
cmake --build build/smp-debug -j8
ctest --test-dir build/smp-debug -R '^smp\.' --output-on-failure
python3 scripts/validate_smp.py --output docs/validation/smp/new-unique-attempt
build/smp-debug/vzlabctl --smp --arm-evidence build/my-smp-session serve
# Separate terminals, using the same default socket:
build/smp-debug/vzlab-bench
build/smp-debug/vzlabctl resume
build/smp-debug/vzlabctl status
build/smp-debug/vzlabctl pause
build/smp-debug/vzlabctl restart
build/smp-debug/vzlabctl shutdown
build/smp-debug/vzlabctl stop
```

The supervisor prints the current direct GDB Unix endpoint. Use actual GDB:
`gdb <vmlinux-from-.deps/phase2d/receipt.json>`, `target remote <printed-endpoint>`,
`info threads`, `thread1`, `info registers pc cpsr`, `x/i $pc`, then repeat for
thread2. Thread numbers must come from `info threads`; the scripted gate checks
actual contexts rather than assuming a banner. Use `continue`/`detach` normally.
The two-core profile's kernel/DTs cannot be mixed with the single-core fixtures.
All old `--arm`, `--linux`, `--dma` and PL-only commands preserve their old assets.
No normal configure/build fetches dependencies. SMP bootstrap reuses verified
Linux/SDK archives and installs a separate kernel under ignored `.deps/phase2d`.
