# Phase 2A control hardening — 23 October 2026

The independent review of `79ee54702abc71ce9d503057a0382a8902e00a32`
requested three P2 corrections on PR #4; see the preserved
[review](reviews/Phase2A_79ee547_Review.txt). The previous Phase 2A author evidence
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

Executed results and the new source/evidence identity will be recorded here
after validation. PR #4 remains unmerged; no later milestone is started.
