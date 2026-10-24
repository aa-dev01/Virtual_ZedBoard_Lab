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
