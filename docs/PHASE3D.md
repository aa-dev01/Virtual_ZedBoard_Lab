# Phase 3D — launch, diagnostics and manual use

Current user instructions and the v2.1 amendment govern. PR11 merged exact
approved c39a08be6250f6f3d5517721affb5dd6a4dc69ec as
588f1994746fcd8d246ff4af300426ab3f3277fd, identical tree/all 272 implementation
hashes. History, evidence and Phase 1A tag remain. Independent focused audit and
author full runtime execution are separately attributed; no merge-time rerun.

## Launch/lifetime contract (before implementation)

One foreground `python3 scripts/lab.py --build DIRECTORY --profile PROFILE`
launches existing pl, bare, linux, dma, smp, spi or i2c profiles. It reuses
vzlabctl serve and vzlab-bench; it is an OS process owner, not another simulation
coordinator. No SystemC, transport, model, device or simulation-time semantics
change. No build/download/install occurs implicitly. --headless uses the same
supervisor without a GUI; --paused leaves startup paused, otherwise exactly one
initial resume is sent. Cold restart remains paused; no old action is replayed.

The chosen controller describes its compiled launch paths/capabilities in JSON.
Preflight checks required files and executability, build selection, selected
optional features, and desktop environment. A missing/old controller requires an
explicit reconfigure/build. The launcher never attaches an existing session.
Each run gets a mode0700 private runtime directory/control socket and a fresh
mode0700 retained report/log directory. No user-supplied existing socket or PID
is accepted for ownership. Status inspection reads the explicit run's manifest;
all control still goes through its existing supervisor/socket.

GUI startup and the first rendered/swapped frame have finite deadlines, then the
supervisor is started and a settled private-session status is awaited with a
finite deadline. A valid resume acknowledgement is required before reporting
running. Guest qualification is a separate observable status, not a silent
assumption from process startup. A first-frame report cannot establish desktop
visibility: only an explicit operator button/F2 records a visibility confirmation.
An unconfirmed window stays explicitly unconfirmed with diagnostics/instructions.
A --duration option bounds a deliberate smoke run; it never makes visibility a
pass. GUI failure or supervisor failure terminates the owned launch with logs.
Peer loss is surfaced as session loss while the GUI remains available for an
explicit F9 cold restart. Closing the GUI or Ctrl+C/SIGTERM cleans up that run.

Only newly spawned child groups are signalled. Linux pidfds and unreaped leader
identities anchor ownership; no killall, name matching or global process cleanup.
A per-process child subreaper reaps orphaned owned peers after supervisor death.
An exec helper sets a parent-death signal so launcher death cannot leave a normal
supervisor/GUI running indefinitely. Graceful existing supervisor stop is tried
first; bounded TERM/CONT/KILL escalation is scoped to owned groups. No process
group is signalled after its identity anchor is reaped. Cleanup failure is reported
as failure; a process timeout is containment, not proof of reaping. Runtime files
are removed only after owned cleanup; retained reports/logs remain.

Functional status uses bounded calls to the existing controller. Logs are drained
without blocking producers and capped with explicit notices and retained tails.
Session JSON is atomically replaced, bounded in size, and records current profile,
run/session generation, stages, commands, PIDs, UART endpoint and cleanup outcome.
UART remains the existing local single-reader/raw PTY; cold restart changes its
endpoint. Capture stays opt-in; --capture explicitly enables existing ARM bus/UART
evidence with existing policies. No new GUI terminal panel or simulator service.

## Desktop diagnosis and evidence boundary

A launched process, initialized GL context, first swapped frame, compositor/window
flags, focused state, and an operator-confirmed usable desktop are distinct facts.
`doctor` collects only selected display variables, platform/WSLg identity, socket
checks and bounded relevant Weston messages. An optional bench-only probe checks
rendering and exits without starting simulation. X11/Wayland and software rendering
are explicit per-child choices, never global changes or a purported transport fix.
No automatic WSL/Windows updates, mounts, compositor restart or WSL restart.

Microsoft explains COPY MODE as RAIL copy transport rather than VAIL shared
transport, independent of Mesa/3D acceleration:
https://github.com/microsoft/wslg/discussions/312 . The current primary issue
reports invisible mapped windows under both D3D12 and llvmpipe:
https://github.com/microsoft/wslg/issues/1456 . These are external reports, not
proof of this desktop's root cause. `enable_copy_warning_title=1` merely enables
a warning; it does not prove a failed allocation. Actual use_gfxredir/allocation
messages and manual visibility must be reported separately. Retain failures and
separate rendering evidence from user/Windows-desktop confirmation.

A reproducible native Fedora setup/launch guide is supplied, with dependencies
pinned as before. This WSL Fedora environment is not a native Fedora host: native
qualification is explicitly unverified unless independently executed there.

## Exit qualification

Preserve 267 existing full names,97 PL-only and the optional UP/headless I2C
configuration. Add meaningful process-boundary tests for preflight, partial
startup, GUI/supervisor failure, peer loss, cancellation, private ownership and
unrelated-process survival; require real cleanup/reaping assertions. Exercise
real launches of all seven profiles and the available display backends. Keep
first-frame rendering and actual desktop visibility separate. Run fresh Debug,
Release, UBSan, separate PL-only and optional I2C gates, binding source/artifacts
and exact commands. Ordinary dependencies/guest code are not UBSan-instrumented.
This slice adds no networking, framebuffer, broad workspace configuration,
waveform tooling, checkpoints or subsequent milestone. New PR remains unmerged.

Implementation decisions: status codes are signed, including session-loss -32;
a lost peer remains inspectable instead of being mistaken for unavailable status.
GUI reports include a one-second wall-time frame-progress observation, which can
be stale/occluded and never establishes visibility. Stalled progress is warned;
control/cancellation remains independent. Poll-command history retains128 entries
with total/dropped counters, recent guest failures retain16 generations, and child
logs retain1MiB plus bounded tails. Report I/O failure cannot bypass process
cleanup. A pidfd-open failure rolls back the partially created owned child. Python
builds without os.pidfd_open use the same libc/kernel operation, without changing
the lifetime guarantee. Parent-death exec ignores SIGPIPE so closed owner log
pipes cannot interrupt supervisor peer cleanup. SIGKILL can leave an empty runtime
and stale record; it cannot run launcher filesystem cleanup. Status detects stale
launcher PID/start identity and never adopts it.

## Completed author qualification

See [results](PHASE3D_RESULTS.md): fresh281/281 per full profile,111/111 PL-only
and 43/43 selected optional UP/headless I2C, all preserved names and required live
launch/failure/display/GDB gates. The separate direct user PL/X11 preview
visibility acknowledgement is retained with its own artifact identities. Native
Fedora remains unverified. PR12 stays unmerged for independent review.

## PR #12 hardening follow-up

The Phase 3D launch changes received a hardening pass on the same branch, still
against `588f1994746fcd8d246ff4af300426ab3f3277fd` and still unmerged. It fixes
null SDL C strings in JSON reporting and closes owned pidfds even when descendant
reaping reports an error. New focused regressions cover both findings. The
original 281-test report above is retained as historical qualification; the
current implementation adds two full-suite checks.

The updated author qualification passed **283/283** in Debug, Release and UBSan,
preserving all 267 previous full-suite names. Separate PL-only passed **112/112**
(97 previous names preserved); optional UP/headless I2C passed **44/44** (29
previous I2C names preserved). Live profile, failure/restart, display and direct
GDB checks passed in all three build profiles. Exact attempts, output hashes,
command records and sanitizer limits are in
[`hardening-attempt3/final-qualification.json`](validation/launch/hardening-attempt3/final-qualification.json)
and [attempt attribution](validation/launch/ATTEMPTS.md). These are author runs;
they are not an independent re-review. The PR remains unmerged and requires
independent review of its new head.
