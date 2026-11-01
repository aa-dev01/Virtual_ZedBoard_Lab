# Phase 2A control hardening — 23 October 2026

The independent review of `79ee54702abc71ce9d503057a0382a8902e00a32`
requested three P2 corrections on PR #4; see the preserved
[review](archive/reviews/Phase2A_79ee547_Review.txt). The previous Phase 2A author evidence
under `docs/validation/arm-pl/final-current/` is unchanged. It did not cover these
failure/order cases and is not approval of the new implementation.

R1: failure outcome delivery resolves the client slot again after loss handling;
no client reference survives an operation that may destroy it. A focused fixture
uses production `handle`, `lose_clients`, `close_peer`, output flushing and
ArmPair pause/resume, real closed SOCK_SEQPACKET sockets and an owned child. Only
private state construction uses a test friend. It checks the disconnected slot,
one loss per pending obligation, confirmed child cleanup and another usable
controller. A separate executable instruments every included project source
with ASan when the compiler/linker support it. This is focused coverage, not
whole-platform ASan or QEMU execution in that fixture.

R2: ARM transitions retain an admission barrier through their worker completion.
Overlapping transitions get explicit EAGAIN before effects; accepted work still
has one completion/loss outcome. This is bounded backpressure, not hidden replay.
The production QEMU/worker test holds the actual owner with SIGSTOP, pipelines
both pause/resume orderings through one and two controllers, observes the actual
QEMU process state, releases the owner, and checks the joint state and publication
boundary before explicitly retrying the rejected operation.
It also checks that disconnect/slot reuse cannot erase an in-flight barrier or
redirect the departed controller's completion to a replacement client.

R3: every partial startup is rolled back before its failure escapes. Both peer
owners clean up on all setup exceptions, including when pidfd setup fails; the
failed new worker mapping is invalidated and released. Real paired tests remove
the worker executable to obtain ENOENT and omit only the real QEMU QMP listener
to fail after real worker spawn/setup. Each injection is repeated three times,
with no children/resources retained after the response and a real firmware PASS
after each repaired retry. The post-spawn test holds the actual failed worker
memfd and checks its invalidation after rollback.
Old client mappings are invalidated before the restart response is sent. The
first full rerun caught a real race in the original response-before-invalidation
ordering; its failed Release record is retained in the first attempt directory.

On Fedora, install `libasan` explicitly if the runtime is absent (the compiler's
linker script alone is insufficient): `sudo dnf install libasan`. This run uses
`libasan-16.2.1-2.fc44.x86_64`. Reconfigure with
`cmake --preset vhdl-debug -U VZLAB_HAS_CONTROL_ASAN -DVZLAB_ARM=ON -DVZLAB_BENCH=ON`
if a previously cached compiler/linker probe ran before runtime installation.
The focused ASan target has no SystemC/QEMU/firmware dependency.

`scripts/validate_control_hardening.py` also builds the exact reviewed controller
sources in a temporary directory and runs the new regressions against them. Only
a friend declaration is added for the R1 fixture. R2/R3 use actual QEMU and the
current worker without changing the reviewed handlers. Rejection must match the
specific UAF, early mode effect or retained-child assertion; unrelated failures
are not accepted as sensitivity evidence.

## Executed results and identity

Executed source: `c2a296ba8a8ec63193770c45a7ea0c96e3265a1f`, following the main
fix commit `e3292d2194b82a5218ce7eb42bb17fe8ff5d1275`. All **131** implementation
hashes match that Git tree. The final evidence/handoff commit changes no listed
implementation bytes; use PR #4's full head in its description for re-review.
Baseline `954f0a06c24150e614d0d9804f65b625a57e1664` and the Phase 1A tag are unchanged.

```bash
python3 scripts/validate_phase2a.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output docs/validation/arm-pl/control-hardening/final
```

This directory now exists; use a fresh output path to reproduce. The runner
refuses overwrite. New results are **author execution**, pending independent
re-review. The independent review's selected component successes do not approve
the new head or establish its full integration/GUI checks.

| Profile | CTest | Reviewed tests retained | Focused ASan | ARM GUI pause / max frame gap |
|---|---:|---:|---:|---:|
| Debug | 130/130 | 124/124 | 2/2 | 32.475 / 43.018 ms |
| Release | 130/130 | 124/124 | 2/2 | 32.168 / 25.367 ms |
| UBSan | 130/130 | 124/124 | 2/2 | 32.165 / 43.189 ms |

No tests are disabled or skipped. The 108 Phase 1C tests remain included. The six
new tests are two focused disconnect cases, their two ASan executions and two
real paired-control integration cases. CTest command wall durations were
10.097/10.045/15.470 s. A separate ARM/VHDL/bench-disabled Debug build passes
**91/91**, preserving its previous 87 names and using a dependency prefix with
only SystemC and Verilator. Host ARM/desktop tools remain installed.

In each full profile, R2 checks both mode orderings with one/two clients and
client-slot reuse. R3 executes six failed-restart/repaired-retry scenarios;
every repaired retry produces real firmware UART PASS. The pre-existing paired
suite again checks 15 cold restarts, worker/QEMU loss with accepted pending
actions, stopped transport and confirmed child/resource cleanup. The real GDB
CTest case plus two repeats/profile pass. Native peripheral qualification again
passes 100,656 signal comparisons/profile over all 18 initialization runs and
rejects the GPIO mutant. All five reset phases and the upstream bridge control
still pass their expected assertions.

The negative-control runner builds the exact nine recorded reviewed source/
header blobs. Both R1 modes produce the specific ASan heap-use-after-free; R2
fails the overlapping-transition-before-effects assertion; R3 fails the
zero-surviving-child assertion. These are fresh sensitivity controls, not the
independent reviewer's unavailable harness. A process timeout is not counted as
detecting a defect. Logs/commands/source hashes are under
[final/reviewed-negative-controls/](validation/arm-pl/control-hardening/final/reviewed-negative-controls/results.json).

Actual-display ARM **and PL-only** SDL/OpenGL checks pass in all three profiles,
including live firmware/RTL, peer death, cold restart and an external GDB halt.
The backend remains WSLg X11 / Mesa 26.2.5 / D3D12 AMD Radeon; SDL-injected input
and real framebuffer captures, not manual human testing. Maximum measured host
pause commands were 3.499/3.962/4.354 ms. These observations are not response-time
guarantees. Wayland, high-DPI and other graphics drivers remain unqualified.

Interrupt receipt minus physical PL assertion remains a signed cross-domain
observation: RAM +556/+1556 ns, MMIO -2179 ns, WFI +242 to +1254 ns. Later ISR
TIME_LO observations remain distinct from QEMU exception entry. The timing
profile remains approximate; there is no one-quantum latency, replay or cycle
accuracy claim. Raw per-run records are retained rather than substituting the
previous report's measurements.

## Evidence, artifacts and remaining scope

The [final result index](validation/arm-pl/control-hardening/final/results.json)
records exact commands, 131 source hashes, focused test binary hashes and full
compiler/dependency/model/firmware receipts. Its immutable inventory checks
**772** evidence files, including XML, native traces and actual-display images.
`qualification/` preserves the first attempt at `e3292d2`: Debug passed 130/130,
Release passed 129/130 and the runner stopped; UBSan was not run in that attempt.
That failed run exposed the old-mapping response race and is not counted as a
successful qualification. `pl-only/` holds the separate 91-test result. The
parent inventory also seals these records and the ASan installation log.

Firmware ELF, hardware DTB and patched QEMU are unchanged from reviewed PR #4
head `79ee547`; the ELF/DTB are identical across all three final builds:

- ELF SHA-256: `153ec2977dd10718ed6d3be22f0854a445d0af3c28873e9a0c724c99c8d6cf5e`
- Hardware DTB SHA-256: `030e8f9e29b6f1d450291549f0de4ccfb2c3b41168fbef92f2d110d49a6904f4`
- QEMU SHA-256: `64cfb0b80e9a05906097be1e6dfe1ec5bebf990f96a8f7535984732527dfd0ef`

Core/desktop/integration dependency locks, public device ABI, register map, RTL
and firmware sources are unchanged. UBSan covers project/generated RTL/bridge/
Remote-Port/ImGui as previously documented. The focused ASan executable covers
its included supervisor/control/IPC sources (and also UBSan in that profile).
QEMU, firmware, SystemC, GHDL, installed SDL and graphics libraries are ordinary
builds; there is no whole-platform ASan/TSan claim.

AF_UNIX/pidfd permissions and Linux x86-64 shared atomics remain prerequisites.
Trusted native peers, finite reviewed HDL, fixed FCLK0, approximate ARM timing
and complete firmware/RAM loss on cold restart remain limits. Linux guests,
DMA, a second active CPU, networking, arbitrary HDL/boards and later milestones
remain deferred. No required validation is blocked on this host. PR #4 remains
unmerged and is presented for independent re-review.
