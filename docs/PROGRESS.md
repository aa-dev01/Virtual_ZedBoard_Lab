# Project progress — 25 October 2026

**Current:** Phase3D is implemented and qualified on `feat/lab-launch-workflow`
in [PR12](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/12), left unmerged
for independent review. Fresh author Debug/Release/UBSan pass **281/281** each,
preserving all267 prior names; separate PL-only **111/111** preserves97, optional
UP/headless I2C **43/43 selected** preserves29. All seven real launches per profile,
six failure workflows per profile, three renderer probes per profile and13
existing display/GDB workflows pass. The279 implementation inputs at checkpoint
`a610254ef7ac9ab46c2d4b2ab479d48453c00567` are unchanged by handoff/evidence commits.
The user separately confirmed the frozen PL/X11 preview was visible/usable and
pressed F2; native Fedora remains unverified. Failed/interrupted attempts remain.
[Contract](PHASE3D.md), [author results](PHASE3D_RESULTS.md),
[quickstart](MANUAL_QUICKSTART.md), [evidence](validation/launch/README.md).

PR11 merged exact approved `c39a08be6250f6f3d5517721affb5dd6a4dc69ec` as
`588f1994746fcd8d246ff4af300426ab3f3277fd`, identical tree/all272 implementation
hashes. Tag/history/older evidence remain preserved. Independent focused audit
and author full execution remain separate; no tests rerun merely to merge.
Earlier handoffs below retain their then-current status. No later phase started.

**Previous Phase3C handoff:** Phase3C is implemented on `feat/i2c-device-plugin` in [PR11](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/11), ready and unmerged for independent review.
Fresh author Debug/Release/UBSan pass267/267 each (all236 prior names); separate
PL-only97/97 and optional UP/headless I2C29/29. All13 actual-display workflows pass,
including active-I2C and genuine two-context GDB, SPI/UART/SMP/DMA preservation.
Checkpoint `afb4d6063b519c9b876f131385b4ccd7d5e1aebc` binds272 implementation inputs.
See [author results](PHASE3C_RESULTS.md) and [evidence](validation/i2c/README.md).
PR10 merged exact approved48043e1 as `fca5cef9042fdb0af5b79a8970933a9d3717dd7d`,
identical tree/all250 hashes and unchanged tag/history/evidence. Independent
source/focused-host/selected-evidence checks remain separate from author full
execution; no tests rerun merely to merge. See [PHASE3C.md](PHASE3C.md).

**Previous Phase3B R1 handoff:** PR10 R1 capture correction is implemented on `feat/spi-device-plugin`,
ready and unmerged for independent re-review. Checkpoint
`b3de38da99b7611a3693c43fc6534384355ac71b` binds250 implementation inputs.
Fresh focused Debug/Release/UBSan pass20/20 each; full suites pass236/236 each,
preserving all233 reviewed names, with97/97 separate PL-only. Live SPI and existing
SMP/DMA/UART/two-context-GDB/display gates pass in all profiles. The real adapter
stabilizes at1048559 bytes through4096 X/Z failures,65 recovery bytes and pause/
resume; the frozen reviewed Engine specifically fails at1202458 bytes. See
[PHASE3B_R1.md](PHASE3B_R1.md) and [evidence](validation/spi/r1/README.md).
The shared strict1MiB TOTAL cap includes one reserved notice for every writer.
History, reviewed head d51910a4, older evidence and the Phase1A tag are preserved.
All new execution is author qualification; independent R1 closure remains pending.
PR10 is unmerged and Phase3C is deferred.

**Previous Phase3B handoff:** Phase3B is implemented on `feat/spi-device-plugin` in
[PR10](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/10), ready and unmerged
for independent review. Source checkpoint `735bff58e14a8062780441e4f18fabe3f823eab6`
is bound by all243 implementation hashes. Fresh author Debug/Release/UBSan pass
**233/233** each, preserving all209 prior names; separate PL-only passes97/97.
Actual SPI active-transfer GDB/WSLg and the existing UART/SMP/DMA/two-context-GDB
workflows pass in all profiles. Specific native/compiled/adapter defects fail
named assertions, with zero/one and16 random seeds. See [contract](PHASE3B.md),
[author results](PHASE3B_RESULTS.md) and [evidence](validation/spi/README.md).
No new independent review is claimed; the new PR remains unmerged.

PR9 merged exact approved `a941cdd18e04df905fc90b40cdbe00500b89eb4b` as
`2e961a81c1eb71ec639942a3117850ddf17bb417`, identical tree/all221 hashes and
unchanged baseline tag/history/evidence. Independent source/selected-evidence/
focused-host review stays separate from retained and new author full execution.
No tests were rerun merely to merge. No subsequent milestone has started.

**Previous Phase3A handoff:** Phase 3A is implemented on `feat/host-uart-pty` in
[PR #9](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/9), unmerged for
independent review. Fresh author Debug/Release/UBSan pass **209/209** each,
preserving all 191 prior names; separate PL-only passes **97/97** (all 91 previous
plus 6 host checks). Live Linux/single/SMP/bare UART packet clients, binary and
fragmented data,128-packet paused capacity/resume, slow/absent readers, sticky
failure, reconnect/old endpoints, queued input/GDB/peer loss/startup/shutdown and
cleanup pass. Actual WSLg/SMP/DMA/two-context GDB with a concurrent PTY reader
passes in all profiles; Release also passes original display workflows.
[PHASE3A.md](PHASE3A.md), [author results](PHASE3A_RESULTS.md) and
[fresh evidence](validation/uart/README.md) record 221 implementation inputs,
commands/artifacts, failed attempts and explicit stream/timing/sanitizer limits.

PR #8 merged exact approved `25022a233ec5e40d3fe33a33e3051f0cef27c2a6` as
`7e12833242e72d33d0a18d5548c751e5e9c89db3`, identical tree/all 209 reviewed
hashes and preserved tag/history/evidence. Independent source identities,
selected retained evidence and focused host/script checks remain distinct from
author full/live SMP/GDB/GUI. No tests were rerun merely to merge. Historical
handoffs below retain their then-current status. No next milestone has started.

**Previous Phase 2D handoff:** Phase 2D is implemented on `feat/dual-core-bringup` in
[PR #8](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/8), left unmerged
for independent review. Fresh author Debug/Release/UBSan pass **191/191** each,
preserving all 180 prior names, with **91/91** separate PL-only. Actual two-core
WSLg/direct-GDB workflows pass in all three profiles; Release also reran original
single-core DMA/UIO/bare-metal and PL display paths. The 209-input implementation
at `143d22ebe23002c792e4ee82efb54b52d1f2bfb1` proves real PSCI secondary boot,
both CPU-pinned shared work, 20 serialized RTL/managed-DDR DMA jobs, IRQ affinity
on each CPU and joint pending-DMA pause/shutdown/peer-loss/restart. Specific
missing-secondary, corrupt-handoff and wrong-context GDB controls are detected.
[PHASE2D.md](PHASE2D.md), [author results](PHASE2D_RESULTS.md) and
[fresh evidence](validation/smp/README.md) document exact pins, artifacts,
commands, retained failed attempts and functional timing/cache limits.

Baseline PR #7 merged exact approved `523c9bdcb93cf1ef42b73245604f98cb33d7b68e`
as `1d8cd735fdda483c45a85aeb1bcc7777ae853471`, identical tree and all 190 reviewed
hashes. Independent focused re-review and retained author 180-test/profile/display
results remain separate. No tests were rerun merely for merge; the baseline tag
is unchanged. Historical handoffs below retain their original attribution and
then-current PR status. No subsequent milestone has started.

**Previous Phase 2C correction:** PR #7 R1 cancellation is corrected and requalified on
`feat/managed-pl-dma`, with additive commits after reviewed `329da610` and
unchanged base `3b2b8d3`. The unchanged production adapter reproduced CANCEL
at 210ns and a forbidden write at 220ns before production edits. Fresh full
Debug/Release/UBSan pass **180/180** each, preserving all 169 reviewed names;
separate PL-only passes **91/91**. Genuine pending-DMA GDB and actual WSLg DMA
workflows pass in all three profiles; Release also passes original Linux/UIO
and PL display. All 190 implementation hashes bind qualification source
`7081d82c8a686d02f691bc760d2055aea2646466`. Native/compiled and actual-adapter
regressions specifically fail against the frozen reviewed design and pass after
correction. The current contract classifies a cancellation-edge handshake as
already issued, with no later-edge admission. See [PHASE2C_R1.md](PHASE2C_R1.md)
and [fresh evidence](validation/dma/r1/README.md). PR #7 remains unmerged for
independent re-review. Earlier author results and the independent R1 finding
retain distinct attribution; no subsequent milestone is started.

**Previous Phase 2C author handoff:** Phase 2C managed DDR DMA is implemented on `feat/managed-pl-dma`,
from merge `3b2b8d3859e44fc624728bae76fb0f28e7ac995d`, in
[PR #7](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/7), unmerged for
independent review. Fresh final author Debug, Release and UBSan pass **169/169**
each, retaining all 144 previous names; the separate PL-only build passes
**91/91**. Actual WSLg DMA/direct-GDB workflows pass in all three profiles;
Release also passes original Linux/UIO and PL-only display. All 188 implementation
hashes bind the final qualification source; all failed attempts remain preserved.
See [PHASE2C.md](PHASE2C.md), [author results](PHASE2C_RESULTS.md) and
[final evidence](validation/dma/full-attempt4/results.json). No independent
Phase 2C approval is claimed.

PR #5 merged approved `212b6d9` as the baseline above; independent re-review
closed F1/F2 without new blocking findings. Its baseline 152 source hashes were
checked before editing. Historical author full suites/Linux/display and independent
focused checks retain their original attribution. No tests were rerun merely
for that merge. The following records describe their named historical attempts;
the current status above supersedes their earlier draft/unmerged descriptions.

**Historical Phase 2B correction run:** PR #5's audit corrections are complete on the existing
`feat/linux-pl-bringup` branch, with additive commits and PR unmerged for re-review.
Both P2 findings reproduce at reviewed `5dd65a7`: eviction of a split FAIL behind
PASS, and failed GDB attachment falsely confirmed by an unconditional marker.
Incremental bounded/sticky verdict parsing and conditional direct-GDB receipts
correct them. Debug/Release/UBSan pass **144/144** each, retaining all 138 names;
PL-only passes **91/91**. Strict Linux headless and actual-display GDB, negative
attachment/exit controls, reviewed-code sensitivity and all three GUI modes/profile
pass. All **152** source hashes match executed `595e7cd2ae5d7f9cd3e94e7f682fca599f811a69`.
The independent audit's 148 hashes / 95 selected passing tests are separate from
these author results. See [PHASE2B_HARDENING.md](PHASE2B_HARDENING.md) and
[fresh evidence](validation/linux/audit-hardening/README.md). Original evidence,
reviewed ancestry, dependency/guest artifacts and the Phase 1A tag are unchanged.

**Original Phase 2B author run:** minimal single-core Linux is implemented on `feat/linux-pl-bringup`,
from stable merge `75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4`. PR #4 merged
approved head `6839433` unchanged. Independent re-review closed R1–R3, passed
95 selected Debug checks and focused ASan/control probes; full 130-test suites,
91 PL-only and real QEMU/GDB/GUI are retained author evidence. No tests were
rerun merely to merge. PR #5 remains unmerged for independent review. Fresh author
Debug/Release/UBSan pass **138/138** each, preserving all 130 historical checks;
separate PL-only passes **91/91**. Real Linux/UIO/RTL, eight repeated IRQs,
SDL controls/LEDs, paired lifecycle/startup rollback and direct GDB pass. Actual
display GUI passes in PL-only, bare-metal ARM and Linux modes in every profile.
All 148 source hashes match executed `5f7fe838d66df7690b8e6f08c152bb381895a8d9`;
boot assets match across profiles. See [PHASE2B.md](PHASE2B.md),
[PHASE2B_RESULTS.md](PHASE2B_RESULTS.md) and
[the fresh evidence index](validation/linux/README.md). Historical reports below
retain their original status/source identity.

**Historical Phase 2A review follow-up:** independent review of PR #4 head `79ee547` requested
three P2 control fixes. Client failure delivery, joint ARM mode admission and
transactional pair startup have been corrected with focused ASan and actual
paired-process regressions. Debug/Release/UBSan pass **130/130** each, preserving
all 124 reviewed tests; focused ASan, actual-display ARM/PL and PL-only GUI,
paired lifecycle/GDB, exact reviewed negative controls and a separate PL-only
**91/91** build pass. Executed source `c2a296b` is bound by 131 hashes. A failed
first rerun exposed an additional response/invalidation race; both its evidence
and the corrected final run are preserved. PR #4 remains unmerged for independent
re-review. See [PHASE2A_HARDENING.md](PHASE2A_HARDENING.md). No next milestone has
started. The original author results below remain historical evidence, not
independent approval or coverage of the newly reported paths.

**Original Phase 2A author run:** implemented on `feat/arm-pl-bringup`, from Phase 1C merge
`954f0a06c24150e614d0d9804f65b625a57e1664`. PR #4 is left unmerged for independent
review. Fresh Debug/Release/UBSan each pass **124/124**, retaining all 108 prior
checks. Real ARM-to-RTL firmware/IRQ, paired lifecycle/direct GDB and actual WSLg
GUI paths pass. Full ELF/DTB identities match across profiles; 127 source hashes
bind the results. Separate PL-only Debug passes **87/87**. See
[PHASE2A.md](PHASE2A.md), [PHASE2A_RESULTS.md](PHASE2A_RESULTS.md) and the fresh
`docs/validation/arm-pl/final-current/` records. These are author results awaiting review.
PR #3 merged approved head `438c3c7b64217fa3d53e1e0331e467a4c36a41e5` unchanged.
Independent review passed 95 tests/profile and 20,520 direct-worker comparisons/
profile; 12 supervisor checks were blocked by review-host permissions. Full 108
tests/profile and actual-display GUI runs are retained author evidence. No tests
were rerun merely to merge. Historical reports below retain their original scope.

**Completed Phase 1C:** implemented on `feat/native-bench-ipc`, from approved PR
#2 merge `4c6b7b018a2486cdd7e492904a81afc4881d0353`. Debug, Release and UBSan
each pass **108/108** tests, preserving all 89 prior regressions. Actual WSLg
native GUI checks pass in all three builds. See [PHASE1C.md](PHASE1C.md),
[NATIVE_BENCH_RESULTS.md](NATIVE_BENCH_RESULTS.md) and the separate
`docs/validation/native-bench/final/` evidence. PR #3 is now merged as above.
Bulk buffers, checkpoints and advanced waveform systems remain deferred.

The following milestone records are historical; PR #2's merge supersedes its
earlier held/draft status below. Earlier source hashes and evidence are preserved.

**Current:** Phase 1B's public C device interface and transactional host are
implemented on `feat/public-device-plugins`, based on reviewed PR #1 merge
`7629b16766941c55e89aaab6cc56760a8d909fdc`. The PR #2 review of `8a56021`
found a timer-retirement capacity defect beyond its 86 passing tests. The follow-up
reclaims slots during stop and adds three two-device regressions. Debug, Release
and UBSan each pass **89/89** tests (48 previous checks plus 41 public-boundary
checks). See [TIMER_RETIREMENT.md](TIMER_RETIREMENT.md) and the separate
`docs/validation/timer-retirement/` evidence; the original 86-test evidence remains
in `docs/validation/public-plugins/`. PR #2 is held as a draft for re-review and
is not merged. GUI/shared-memory IPC remain
Phase 1C; QEMU, bulk buffers and checkpoints remain later work.

The qualification hardening patch for all three `edd3c32` review
findings is complete: isolated attempt evidence/atomic publication, verified
build provenance and native GHDL identity, and both-polarity clock-edge rejection.
Debug, Release and UBSan each pass **48/48** tests. See [HARDENING.md](HARDENING.md)
and `docs/validation/hardening/` for the new results and remaining limits.
The original baseline tag and earlier evidence are preserved.

Phase 1B's VHDL ingestion/qualification slice is complete. See
[VHDL.md](VHDL.md) for contracts/commands and [VHDL_RESULTS.md](VHDL_RESULTS.md)
for executed results. Public plugin loading remains future Phase 1B work; GUI
and shared-memory IPC remain Phase 1C. The Phase-1A milestone record below is
historical and is preserved in Git tag `phase-1a-baseline` (`9abeea3`). Its raw
evidence remains unchanged; the initial VHDL evidence is in `docs/validation/vhdl/`.

## Current milestone

**Phase 1A is implemented and tested in the user's Fedora 44 WSL2 installation.**
Project: `/home/abdullah/projects/Virtual_ZedBoard_Lab`.
The v2.1 amendment in `Virtual_ZedBoard_New_Chat_Prompt.md` takes precedence over
the older architecture and audit. Original documents remain unchanged.

Implemented: real Verilator-generated RTL behind a private opaque model module;
SystemC time ownership and kernel clock/reset sources; deferred four-state
resolution; external combinational ROM and clocked flop; repeated settling;
explicit post-edge external admission; settled snapshots; bounded run/edge step/
pause/resume; open-drain triples; unknown/contention diagnostics; passive loop
guard; canonical timestamped CSV; batch and interactive headless CLI.

The startup profile explicitly establishes reset inactive, asserts it at time zero,
settles, then enables future clock progression. Inspection of the actual generated
Verilator code showed that its first eval initializes reset-edge history to the
present input, so merely starting with reset low could let default-zero storage
hide a missing reset. Backend storage is intentionally all-one at power-up; the
new tests prove actual reset and explicit initialization establish valid state.
This is a declared fixture reset sequence, not host initialization of RTL registers.

Another observed kernel detail: the initial SystemC channel update and its first
evaluation/update share native delta count zero. Capture reserves a distinct
initialization ordinal so raw startup transitions retain their ordering.
Construction-order traces now match byte for byte.

## Executed verification

Final evidence run: **2026-10-21 15:34 Europe/Berlin**.

| Profile | CTest result | Observed elapsed test time |
|---|---|---|
| headless-debug | 30/30 passed | 0.21 s |
| release | 30/30 passed | 0.21 s |
| ubsan | 30/30 passed | 0.23 s |

This is 90 successful test invocations across three builds. The suite includes
19 positive semantic cases/order variants, four deliberate semantic defects,
four safety rejections (oscillation, X, Z, contention), and three integration
checks (canonical trace/order, single model export, interactive console).
Every potentially hanging case has both CTest containment and, where applicable,
an independent child timeout. UBSan instruments project/generated/runtime code;
the SystemC dependency is an ordinary release build. No ASan/TSan claim is made.

Raw logs, JUnit reports, source SHA-256 manifest, host package versions, a demo
trace, and benchmark trials are in `docs/validation/`. `results.json` is the
machine-readable result index. Logs retain exact assertion diagnostics from
deliberately broken controls. The JUnit aggregate time field rounds to zero;
the elapsed values above are from CTest's actual console summaries.

All experiments and expected results are newly authored from contracts. Claude's
E1–E4, original plugin ABI tests and prior performance figures remain historical
reports; none is presented as reproduced here.

## Measured throughput

Host: AMD Ryzen AI 7 350, 16 logical CPUs exposed to WSL2, Linux
6.6.114.1-microsoft-standard-WSL2, x86-64. One owner simulation thread; no
run-ahead batching. Release build; 100,000 clock cycles per trial, three trials.

| Capture | Cycles/s range | Median cycles/s | Simulated seconds/wall second at 100 MHz |
|---|---:|---:|---:|
| Disabled | 579,343–629,130 | 580,167 | 0.005802 |
| Raw capture enabled | 211,111–216,770 | 213,051 | 0.002131 |

The 100,000 simulated cycles represent 1 ms of simulated time. Median simulation
wall time is approximately 0.172 s without capture and 0.469 s with it. Capture
measurement includes storing/canonicalizing transitions but excludes CSV disk
export and worker startup. These are narrow fresh semantic-fixture measurements,
not a universal benchmark or real-time 100 MHz execution. A representative
counter/debounce lab workload remains part of the eventual Phase-1 release.

## Dependency identities

- SystemC 3.0.2 (CMake version 3.0.2.20251031), source commit
  `70b0fc8e4a74acc677b0fc73cea08f940c2115d5`, C++20 shared build.
- Verilator 5.052, source commit `ea338be98e1e838d3518809ce8899f85a009963c`.
- GCC/G++ 16.1.1, glibc 2.43, CMake 4.3.0, Ninja 1.13.2.
- Full source archive hashes/URLs: `dependencies.lock.json`.
- Exact Fedora host prerequisite/runtime package revisions:
  `docs/validation/host-packages.log`. The installed sanitizer runtime is
  libubsan 16.2.1-2.fc44; GCC itself remains 16.1.1-2.fc44.

SystemC/Verilator install locally under `.deps/`. Only missing host build tools,
small Perl modules and the sanitizer runtime were installed through Fedora's
package manager. Setup/build logs remain in `.deps/logs/`. No GHDL, frontend,
QEMU, public plugin implementation, or shared-memory IPC was added.

## Reproduce

```bash
cd /home/abdullah/projects/Virtual_ZedBoard_Lab
python3 scripts/bootstrap.py --jobs 4
cmake --preset headless-debug
cmake --build --preset headless-debug
ctest --preset headless-debug
./build/headless-debug/vzlab-plsim --cycles 8 --trace build/headless-debug/demo.csv
```

To regenerate all three build/test evidence sets and benchmark trials:

```bash
python3 scripts/validate.py
```

Full prerequisite, release, sanitizer, stepping and interactive commands are in
`docs/BUILD.md`; semantic details and limitations are in `docs/PHASE1A.md`.

## Remaining boundaries and next milestone

The production headless path qualifies this fresh explicit-reset fixture and its
external actors. Its private model table is fixture-specific, not a general HDL
ingestion tool or public plugin API. Binary RTL internals do not preserve X/Z.
Derived/gated clocks, arbitrary user designs and physical-board initialization
are unqualified. Raw capture remains an unbounded in-memory development recorder.
Full shared-memory snapshot ownership/epochs are not implemented in Phase 1A.

**Next is Phase 1B:** GHDL native references and qualified VHDL ingestion, role-aware
comparison and recorded seed sweeps, public C plugin loading, and failure-safe
plugin lifecycle staging. **Phase 1C retains the native bench and shared-memory
IPC exit requirement.** ARM/QEMU integration remains Phase 2. No unresolved blocker
prevents continuing from the completed Phase 1A core.

Phase 2C implementation checkpoint (author execution, 23 October 2026): real
Linux coherent-buffer -> compiled VHDL -> RP channel11 -> QEMU-managed DDR passed
15 jobs / 2,046 data beats, whole buffers/guards and IRQ rearming. The 13 initial
RTL/adapter/native-reference checks passed, including three specific defective
controls and 18 initialization runs. A later 19-check focused attempt passed
18; its lifecycle stimulus raced a short transfer and is being replaced with a
verified real-GDB post-START breakpoint. Direct pending-DMA GDB/pause/cold-restart
passed separately. Full profiles, refreshed lifecycle and display gates remain
pending; PR #7 stays draft. Development failures and first results are retained
under `docs/validation/dma/development/`. This is author execution; no independent
Phase 2C review has taken place.

Phase 2C qualification update (author execution, 24 October 2026): the fresh
focused attempt5 passed all 20 headless checks, including real pending DMA across
pause/resume, both peer losses, repeated restart and strict direct GDB. Its GUI
attempt exited early because the new smoke helper used the wrong completion
return convention; the failure is retained. After correction, the actual WSLg
X11 DMA workflow passed (`gui-development-attempt3`), retaining seven screenshots
and a 32.158 ms displayed pause confirmation. The cross-process simultaneous
read/write socket-backpressure check also passed. Final full-profile qualification
and the production defect controls are next; PR #7 remains draft.

Full Phase 2C attempt1 (24 October, author): Debug **167/167** and DMA display
passed; Release **165/167**. Both Release failures were qualification harness
races on incomplete UART records (a truncated PASS in the managed probe and a
partial expected corruption FAIL). The complete attempt is preserved under
`docs/validation/dma/full-attempt1/`; UBSan was not reached in that attempt.
The harnesses now wait for newline-terminated records. A fresh regression using
the actual `Session.boot` implementation covers partial PASS, split FAIL and a
delayed newline, and specifically detects the pre-fix source. These results are
in `docs/validation/dma/uart-record-hardening/`. Full revalidation follows in a
new directory; no RTL, DMA adapter, driver or dependency bytes changed for this fix.

Full Phase 2C attempt2: Debug and Release **168/168** plus their required display
runs passed. UBSan **167/168** passed; the older `arm.paired-lifecycle` observer
sampled 19 FDs versus baseline15 immediately after a CLI exited. A standalone
unchanged rerun passed. The four additional resources match one transient Peer
(socket plus Shared); C++ destroys Shared before closing that accepted socket.
The observer now waits for actual accepted-controller socket closure and stable
`/proc` observations, then checks persistent FD counts with **no +2 allowance**.
A real process/socket regression rejects a held controller, waits for a delayed
close and detects a deliberately leaked persistent descriptor. The fixed actual
UBSan paired lifecycle rerun passed 134 commands. Evidence and original failure
are preserved in `full-attempt2/` and `fd-observation-hardening/`. Only test
observation changed; production DMA/worker/supervisor/kernel bytes are unchanged.
Full validation restarts in a fresh directory with the stronger observer.

Full Phase 2C attempt3: **169/169** in Debug, Release and UBSan, with all 144
prior names preserved. Debug/Release display passed. The extra UBSan DMA GUI
run reached its 210-second smoke deadline during the second of three cold boots;
the retained UART shows forward boot progress, and actual pending-DMA GDB pause
had already confirmed in 32.722 ms. The DMA smoke containment budget is now540s,
parent runner600s and outer process660s to accommodate three instrumented boots.
This changes only test-mode deadlines, never simulation time, startup sequencing,
normal command deadlines or success assertions. The incomplete attempt remains
preserved; a new source-bound full run follows before review readiness.

Final Phase 2C attempt4 (24 October, author): Debug/Release/UBSan **169/169**
each, all 144 prior names, native GHDL 18 initialization runs / 621,720 signal
comparisons per profile, real managed DDR/Linux/IRQ/lifecycle/GDB and actual
WSLg display all pass. Release original Linux/UIO and PL display pass; separate
PL-only **91/91** requires no integration or desktop dependencies. Final source,
artifact, dependency-tree and archive identities are sealed in fresh evidence;
[PHASE2C_RESULTS.md](PHASE2C_RESULTS.md) records measured rates/responsiveness
and exact limits. PR #7 remains unmerged for independent review; no later
milestone starts under this authorization.
