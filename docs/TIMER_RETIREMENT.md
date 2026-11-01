# PR #2 timer-retirement follow-up

The [review](archive/reviews/Virtual_ZedBoard_PR2_8a56021_Review.txt) applies to
`8a5602127c26611c589498c89725e3f482695da4`. It reported a medium-priority defect
beyond the 86 existing passing tests. This follow-up changes retirement in
`Host::stop`; it does not change the public ABI, scheduler or timer transaction API.
PR #2 remains draft and unmerged for independent re-review. Phase 1C is deferred.

## Defect and change

Stopping A invalidated its generation, so live-timer counts and deadline lookup
correctly ignored its timers. Their storage remained active until `drain_due`,
however. After a direct resume, B's clock callback could run inside `sc_start`
before that scavenging pass. All 64 retired entries still occupied capacity,
causing B's timer request to return `VZLAB_E_CAPACITY` and fault the session.

Stop now frees the instance's active timer slots immediately after invalidating
its generation, before invoking its lifecycle callback. Each retired entry
increments `stale_events()` once. Repeated stop is idempotent; cleanup survives
callback failure. The existing defensive generation check remains in `drain_due`.
Wakeup rearming still cancels retired deadlines. Retirement does not advance time,
settle the kernel, call `sc_stop`, or depend on another owner-side API call.
Surviving callbacks retain ordinary staged admission/commit and insertion ordering.

## Observed reproduction and regressions

The review's standalone C11 DSO and C++ driver are copied verbatim into
[reproduction/](validation/timer-retirement/reproduction/). Before the fix, linking
against the existing Debug, Release and UBSan host libraries reproduced the
specific `dispatch failed status -9 at 5 ps` fault in all three. The explicit-settle
diagnostic control passed at 7 ps. After rebuilding the host, the same reproducer
passes without that settle in all three; its control still passes. Exact compile,
link and timeout commands, outputs and exit codes are retained in the before/after
logs. These are observed local results, separate from the reviewer's independent
86-test runs and compiler environment.

`tests/plugins/timer_pool.c` and its test-only inspection header are fresh fixtures
derived from this contract. Two independently created instances use separate
state and host contexts in a real C11 DSO. A fills all 64 slots during cold start;
the session pauses at 0 ps. Stop A, then call `run_until(8)` directly, with no
settle/pause/step between retirement and resume. B arms work in its 5 ps clock-pin
callback. Three new tests require:

- `plugin.timer-retirement`: one accepted timer delivered at exactly 7 ps.
- `plugin.timer-retirement-zero`: one zero-delay timer delivered at exactly 5 ps.
- `plugin.timer-retirement-full`: all 64 slots reused in one callback, with every
  timer delivered at 7 ps in cookie/insertion order.

All check host and event timestamps, publication ownership, an unfaulted session,
stop idempotence, one destruction, no retired callbacks and 64 stale diagnostics
without double counting. Execution continues past every original deadline to
1064 ps to catch late/duplicate deliveries. Each CTest process has a 15-second
timeout. All three new tests were also compiled against the original host
libraries: all nine profile/case combinations failed with the intended capacity
diagnostic before the fix, rather than passing on a crash or timeout.

## Full validation

Actually executed, including configure, build, verbose CTest, provenance checks
and both headless demos:

```bash
python3 scripts/validate_vhdl.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output docs/validation/timer-retirement --skip-benchmarks
```

Use a fresh `--output` destination on subsequent runs to preserve these records.
To run just the three regressions after configuring/building a profile:

```bash
ctest --preset vhdl-debug --verbose -R '^plugin\.timer-retirement'
```

| Profile | Full CTest | Recorded elapsed |
|---|---:|---:|
| vhdl-debug | 89/89 passed | 3.50 s |
| vhdl-release | 89/89 passed | 3.24 s |
| vhdl-ubsan | 89/89 passed | 3.64 s |

All previous 86 tests remain enabled and pass, including stale generations,
timer ordering/cancellation, transactional failures, faults/cleanup, pause/resume,
open-drain/feedback and the deliberately broken designs. The retained source
inventory has 60 files. Per profile, integrity checks verified all 13 project C
DSO receipts against actual artifacts, 573 qualification artifact hashes across
13 completed attempts, and the retained qualification/receipt copies. The new
fixture sources and strict C11 compile commands are included; its only dynamic
export is `vzlab_plugin_entry_v1`.

[results.json](validation/timer-retirement/results.json) indexes the full run;
[evidence-integrity.json](validation/timer-retirement/evidence-integrity.json)
records the checks. Verbose logs/JUnit, current build receipts, traces and
before/after reproductions are saved separately under
`docs/validation/timer-retirement/`. Earlier Phase 1A, VHDL, hardening and public
plugin evidence, stable history and `phase-1a-baseline` remain intact. The exact
new review commit is the follow-up head identified in PR #2; check its source
hashes against this inventory. The earlier review does not cover later commits.

## Remaining limits

No remaining timer-retirement failure was observed in these finite fixtures.
Dependency versions are unchanged: SystemC 3.0.2, Verilator 5.052, GHDL 6.0.0;
local compiler/tool identities are in the receipts and `host-tools.log`.
The provisional Linux x86-64 ABI, trusted native plugins, fixed board graph,
bounded telemetry, unbounded capture, cold-restart replacement and native VHDL
edge restriction remain as documented in [PLUGINS.md](PLUGINS.md). UBSan covers
project/generated/plugin code, not the dependency builds. No ASan/TSan or new
throughput measurement is claimed. GUI/shared-memory IPC, QEMU, bulk buffers and
checkpoints remain outside this patch; no CI or automatic review was added.
