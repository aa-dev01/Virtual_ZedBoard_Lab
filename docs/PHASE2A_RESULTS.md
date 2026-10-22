# Phase 2A author results — 22 October 2026

Phase 2A is implemented on `feat/arm-pl-bringup`, PR
[#4](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/4), left unmerged for
independent review. Baseline: `954f0a06c24150e614d0d9804f65b625a57e1664`.
Final executed implementation source: `63c2782d25ccab395e1204b9739b59e98cf08ab9`;
all **127** inventory hashes match it and the review branch. The subsequent
evidence/handoff commit does not change those implementation bytes. Review the
exact full PR head supplied in its description; later commits require review.

The Phase 1A tag remains `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`.
History and previous validation directories are unchanged. Phase 1C's independent
review passed 95 tests/profile and 20,520 direct-worker comparisons/profile;
its full 108-test suites and GUI runs remain retained author evidence. No tests
were rerun merely to merge PR #3. These Phase 2A results are new author execution,
not independent approval of PR #4.

## What works

Real compiled ARM ELF boots a single Cortex-A9 in the pinned AMD QEMU. Firmware
unlocks the actual SLCR, establishes the declared clock/level-shifter profile,
releases its actual active-low reset wire, reads the RTL ID/reset state, checks
GPIO and a byte write, runs the counter, and receives/acknowledges three PL
interrupts through GIC ID61. It prints:

```text
VZLAB PASS ARM-RP-AXIL-RTL GPIO COUNTER IRQ compute poll WFI
```

Every GP0 success traverses Remote-Port, the exact
`tlm2axilite_bridge<32,32>` with aligner disabled, and the GHDL-exported/
Verilator-compiled project VHDL. The host router rejects unsupported operations;
it does not emulate successful registers. Native comparisons and independent
register/pin assertions qualify the finite fixture. The hardware DTB is for
QEMU device construction, not a Linux guest DT. See [PHASE2A.md](PHASE2A.md)
for the full boot, register, timing, ownership and control contract.

## Executed final validation

```bash
python3 scripts/validate_phase2a.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output docs/validation/arm-pl/final-current
```

That destination now exists and is immutable evidence; choose a new directory
when reproducing. The earlier complete `qualification/` and `final/` runs are preserved at their
own source identities. It exposed random temporary object names in ELF symbol
metadata; an explicit assembly file identity fixed reproducibility without
changing executable firmware code. `checkpoint-entry/` and `checkpoint-control/`
retain earlier development observations, not final qualification claims.

| Final profile | CTest | Prior tests retained | CTest wall time | ARM GUI pause confirmation | ARM frames / max gap |
|---|---:|---:|---:|---:|---:|
| Debug | 124/124 | 108/108 | 5.385 s | 32.164 ms | 49 / 24.037 ms |
| Release | 124/124 | 108/108 | 4.531 s | 32.148 ms | 50 / 25.153 ms |
| UBSan | 124/124 | 108/108 | 5.182 s | 32.081 ms | 52 / 25.868 ms |

No failures/timeouts are counted as passes except the explicit expected rejection
assertions in deliberate defect checks. All potentially hanging tests have process
timeouts. The exact command list, logs and JUnit XML are in
[final-current/results.json](validation/arm-pl/final-current/results.json).

Each profile additionally executes two repeated direct GDB scenarios beyond its
CTest GDB case, and both actual-display GUI scenarios. Native GHDL versus the new
compiled peripheral checks **100,656 signal comparisons/profile**, over zero,
one and 16 recorded random initialization seeds, plus **363 independent
assertions/run**. Expected-known reference unknowns fail; none is a wildcard.
The inverted GPIO mutant is rejected by both native comparison and an independent
output assertion. Original VHDL/open-drain/plugin/IPC regressions remain present.

A separate fresh PL-only Debug build uses a prefix containing only SystemC and
Verilator, with ARM, VHDL and bench targets disabled: **87/87** tests pass.
Its commands, target inventory and exact source identity are in
[pl-only/](validation/arm-pl/pl-only/identity.json). Host ARM/desktop tools remain
installed; this establishes configuration independence, not their uninstallation.

## Bridge, boot and control recovery

The unmodified selected bridge fails the specific W-reset completion/recovery
assertion in a bounded 2000 ns simulation. This is a fresh reproduction, not
Claude's unavailable E3 sources. The one-line ownership fix completes the local W
transaction that reset's FIFO drain cannot see. Patched AW/W/B/AR/R injection
cases each complete once with an error, then finish a new write/read with correct
data and no stale response or held mutex. Independently delayed address/data and
held B/R responses are also checked through the real RTL. Byte lanes, zero masks,
TLM enables, unsupported sizes/alignment/streaming, RO and unmapped errors pass.
Holding SLCR fabric reset makes the real ID access fail explicitly; a wrong clock
control exits QEMU with the named unsupported-control diagnostic. Neither is
hidden by a delay, shadow SLCR or forced readback.

Source inspection and fresh host backtraces also found a QEMU virtual-timer/BQL
lock inversion affecting GDB/QMP stop. The narrow deferred-AioContext wakeup patch
fixes it; the original backtrace and old binary identity are retained in
`checkpoint-control/`. All five patches and locked inputs are reviewable under
`patches/phase2a/` and `arm-dependencies.lock.json`.

Each final lifecycle test performs **15 paired cold restarts**, checking new
generations/PIDs, old-child reaping, bounded descriptors, exactly two children,
fresh inputs and runtime socket-directory removal. Existing cross-process mapping
and snapshot-ownership tests also pass. Before each peer-loss probe, the actual
worker is stopped so accepted actions are provably pending: **30 accepted actions
receive 30 session-loss outcomes**, for each of QEMU loss and worker loss, in each
profile. Two rejected requests remain separate outcomes. No old action is replayed.
A stopped transport peer is also exercised. Shutdown is followed by confirmed
reaping of both processes within the test's three-second deadline.

Measured maximum host pause command times were 3.535/3.249/3.995 ms in Debug/
Release/UBSan; the largest measured lifecycle command was 42.289 ms. These are
local observations, not scheduling guarantees. Actual GDB stops the QEMU CPU and
reads PC/CPSR; owner-side pause acknowledgements remain serviceable and simulation
time remains fixed afterward. Cold restart replaces the held debugger connection.
Pause confirms a QEMU OS stop and a settled PL boundary. Shutdown's completion
acknowledges owner acceptance; the later exited snapshot confirms paired death.
Restart/stop acknowledge after old children are reaped. Resume does not override
an independent GDB halt.

## Interrupt observations and limits

Three paired boots/profile measure each mode, giving nine observations/profile.
Raw records are in each profile's `interrupt-measurements.json` and its paired
firmware session bus/QEMU/UART logs.

| CPU workload | Signed QEMU receipt minus physical PL assertion, all profiles | Later ISR PL observation after assertion |
|---|---:|---:|
| Computes in RAM | +1556 ns | 156 FCLK ticks |
| Polls MMIO | −2179 ns | 1 FCLK tick |
| Sleeps in WFI | +254 to +1254 ns | 26–126 FCLK ticks |

All recorded QEMU IRQ exception-entry hooks share the receipt's raw QEMU timestamp
(0 ns difference at this instrumentation resolution). This does **not** establish
zero hardware/C-ISR latency. The entry hook precedes the vector branch; firmware's
TIME_LO read occurs later and includes handler instructions and MMIO transport.
RP packet timestamps use quantum-keeper local time and can differ from the actual
SystemC pin transition. Negative cross-domain values are recorded explicitly.
The profile is approximate, uses icount shift 0 and a 1000 ns quantum on both
sides, and has neither strict cross-domain causality nor an IRQ bound of one
quantum. Some repeated observations agree and others differ; neither outcome
establishes instruction replay or cycle-accurate ARM execution.

## Artifact identity, GUI and sanitizer scope

The complete firmware ELF is byte-identical across all three builds:
`153ec2977dd10718ed6d3be22f0854a445d0af3c28873e9a0c724c99c8d6cf5e`.
Hardware DTB:
`030e8f9e29b6f1d450291549f0de4ccfb2c3b41168fbef92f2d110d49a6904f4`.
The pinned patched QEMU binary used here:
`64cfb0b80e9a05906097be1e6dfe1ec5bebf990f96a8f7535984732527dfd0ef`.
Actual compiler commands, ELF/DTB/model hashes, generated netlists, dependency
receipt and all 127 source hashes are retained. Installed dependencies and compiled
binaries are excluded from Git; reproduce them using the recorded commands.

Versions: QEMU 10.2.4 at the requested commit; SystemC 3.0.2; Verilator 5.052;
GHDL 6.0.0; ARM GCC 15.2.0 / binutils 2.45; GDB 17.2; host GCC 16.1.1,
CMake 4.3.0, Ninja 1.13.2 and Meson 1.11.2. Archive hashes, candidate commits,
subproject pins, patch hashes and exact RPM identities are in the evidence/locks.
No candidate integration pin or core dependency was silently replaced.

Each final GUI run opened a real WSLg **X11** window, requesting OpenGL 3.3 and
receiving OpenGL 4.6 Core, Mesa 26.2.5 / D3D12 AMD Radeon. SDL 3.2.28 and ImGui
1.92.6 remain pinned. ARM GUI coverage uses SDL mouse/keyboard events, firmware
UART/RTL LEDs, real switch admission, QEMU kill and whole-platform loss, cold
restart, a live external GDB halt, visible pause and restart while held, and
paired shutdown. Six ARM and eight PL-only screenshots/profile are real
`glReadPixels` captures with SHA-256 records. This is automated display execution,
not manual human interaction or a mock. Wayland, high-DPI and other drivers
remain unqualified.

UBSan covers project/generated RTL/bridge/Remote-Port code and ImGui. QEMU,
firmware, SystemC, GHDL, installed SDL and graphics dependencies are ordinary
builds. No ASan/TSan claim is made. The finite binary-control VHDL profile, fixed
FCLK0, trusted Linux x86-64 peers and cold state loss remain explicit limits.
Linux guests, another active CPU, DMA, networking, arbitrary board/HDL ingestion,
bulk buffers, checkpoints, advanced debugging and dynamic clock trees remain
deferred. There is no blocked required validation in this implementation host.
