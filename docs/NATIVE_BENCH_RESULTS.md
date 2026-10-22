# Phase 1C observed results — 22 October 2026

Approved PR #2 head `68b06d5e0192c30134520f8aa2c42fc7147e4ada` was verified
against all 60 recorded source hashes and merged with a merge commit and exact
head guard as `4c6b7b018a2486cdd7e492904a81afc4881d0353`. Phase 1C is on
`feat/native-bench-ipc`, PR #3. No history was rewritten; the original
`phase-1a-baseline` tag and earlier validation directories remain unchanged.

## Full validation actually executed

```bash
python3 scripts/validate_phase1c.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output docs/validation/native-bench/final
```

Use a new output directory on future runs to preserve these records.

| Profile | Full CTest | CTest elapsed | Actual-display GUI |
|---|---:|---:|---|
| vhdl-debug | 108/108 | 3.84 s | Passed |
| vhdl-release | 108/108 | 3.73 s | Passed |
| vhdl-ubsan | 108/108 | 4.27 s | Passed |

All 89 original test names remain and pass. The 19 additions cover real
cross-process 20,000-record atomic handoff and wraparound; full command/ack queues
and wakeups; immutable held snapshot slots and overflow; malformed layouts,
descriptor types, values and stale acknowledgements; two-client admission pressure;
worker death/pending outcomes, sticky simulation faults, startup failure/recovery;
simultaneous worker exit and supervisor control; 20 repeated cold restarts,
descriptor/mapping/child cleanup; disconnect churn; native VHDL qualification;
reserved GUI button releases; process link boundaries and compiled provenance.

The saturated functional test admits 32 ordered requests from two clients and
rejects eight with EAGAIN. Alternating press/advance/release sequences produce
exactly eight debounced presses, 96 clock cycles and the expected final LED/input
values. This checks functional transitions, not only queue counters. A deliberately
broken slot writer fails its ownership assertion; an inverted-LED RTL mutant fails
both native comparison and independent expected board results. Potentially hanging
tests have process timeouts; no crash/timeout is counted as a successful mutant.

Native GHDL and the generated VHDL model agree on **20,520 signal comparisons per
profile**, using all-zero/all-one and 16 recorded random initialization seeds.
Every run uses the real supervisor, SystemC worker, public C11 ROM/open-drain DSOs
and shared-memory snapshots. Native observation uses a postponed process, rather
than a guessed number of resolver deltas. Expected-known observations reject
unknowns. SDA input/output/enable roles and legitimate release are explicit.
The supported binary-control/reset fixture and original native clock-edge
restriction remain; this does not certify arbitrary VHDL.

## Measured responsiveness

Each headless responsiveness case measures 20 pause requests during free running.
The worker uses 32-cycle free-running horizons. These are local end-to-end host
measurements, not hard real-time guarantees.

| Profile | Host pause median | Host pause maximum | Worker shutdown ack | GUI pause visible confirmation |
|---|---:|---:|---:|---:|
| Debug | 0.279 ms | 0.489 ms | 0.436 ms | 32.355 ms |
| Release | 0.158 ms | 0.299 ms | 0.075 ms | 32.178 ms |
| UBSan | 0.429 ms | 0.778 ms | 0.692 ms | 32.268 ms |

The GUI measurement includes its frame cadence and pending-to-confirmed display
update. Each final GUI run rendered 63 frames. Maximum observed frame gaps,
including startup/restart/screenshots, were 29.473/23.590/24.594 ms respectively.
Simulation cycles/s and rendering FPS are displayed separately. No new pure
throughput benchmark or capture-performance claim is made; earlier figures are
historical. Production capture is off.

## Actual GUI coverage

All three profiles opened a real **WSLg X11** window. SDL requested an OpenGL 3.3
core context and used GLSL 330; the supplied context was **OpenGL 4.6 Core,
Mesa 26.2.5, D3D12 (AMD Radeon(TM) Graphics)**. Dependencies are pinned SDL
3.2.28 and Dear ImGui 1.92.6. The scenario injected SDL mouse/keyboard events into
the real ImGui/backend event path; this is automated display validation, not a
claim of manual human interaction.

Exercised paths: mouse SW0; keyboard switch combinations; mouse BTN0 hold/release
with six-cycle advancement and real debounce count; keyboard BTN2 selection and
external A5 segments; resume/pause, edge step, intentional SIGKILL of the active
worker, retained exit status, cold restart with cleared controls/new generation,
explicit SDA-X fault with disabled normal controls, restart after that fault and
worker/supervisor shutdown. All five button mappings and all eight switch bits
are additionally checked through the headless production path. Every widget was
not individually mouse-clicked; Wayland, high-DPI/multi-monitor and other graphics
drivers were not exercised.

The eight PNGs per profile are actual `glReadPixels` captures, with recorded hashes.
For example, [Release external panel](validation/native-bench/final/vhdl-release/gui/external-panel.png),
[UBSan fault](validation/native-bench/final/vhdl-ubsan/gui/faulted.png), and
[Debug cold restart](validation/native-bench/final/vhdl-debug/gui/restarted.png).
UBSan covers project/worker/generated model/C11 plugin/ImGui code. The installed
SDL, SystemC, GHDL and Mesa/graphics dependencies were not sanitizer builds.
No ASan or TSan claim is made. There is no blocked required GUI validation here.

## Evidence and reproducibility

[results.json](validation/native-bench/final/results.json) records all **88**
implementation/build/test source hashes; [phase1c-results.json](validation/native-bench/final/phase1c-results.json)
indexes all three suites and actual GUI results. Per profile there are five
Phase 1C compiled-identity receipts and thirteen public C DSO receipts. Records
bind current sources/contracts, native tool identities, generated netlists/C++,
compiler/settings, actual compile commands, SDK hashes and linked artifact bytes.
Old Phase 1B evidence is preserved separately rather than relabelled as current.
The [integrity record](validation/native-bench/final/evidence-integrity.json)
verifies the committed source bytes, retained copies, model/application/DSO
artifacts and all 24 screenshot hashes. The implementation checkpoint is
`0e15a23a02b0d4dd3e8f4f8ee7f3a831ef87c0f9`; the final evidence-only commit has
the same 88 source hashes and is the new review head identified in PR #3.

A separate Debug build used a dependency prefix containing only SystemC and
Verilator, with VHDL and the desktop target explicitly disabled: **87/87** tests
passed in 0.35 s. Its configure/build/test logs are retained under
`final/core-only/`, and its exact configuration command/prefix inventory are in
the integrity record. This confirms the headless target graph does not require
the desktop SDK; it is not a claim that graphics packages were uninstalled.

The first headless checkpoint's 11-test results remain under
`docs/validation/native-bench/checkpoint-headless/`. Development also exposed and
fixed supervisor exit/control ordering and the need for an acknowledgement to
identify a snapshot serial at unchanged physical time. Release stress caught an
undrained-notification bug in the slow-reader checker; the corrected checker waits
for real publication instead of spinning on an old eventfd count. Final results
above come from the corrected implementation/checkers, not those earlier runs.

Exact setup, launch/control and complete validation commands are in
[PHASE1C.md](PHASE1C.md). Headless configure/build remains independent of desktop
dependencies. Core pins remain SystemC 3.0.2, Verilator 5.052 and GHDL 6.0.0;
desktop archive commits/hashes are in `desktop-dependencies.lock.json`. Compiler,
host packages and renderer identities are retained with the evidence.

## Remaining limitations

The IPC ABI is qualified on this Linux x86-64 little-endian GCC host using
lock-free aligned process-shared builtins. Peers/plugins are trusted; writable
memfd mappings and ownership conventions are not a security sandbox. The board
graph is fixed; private model ABI major 2 requires rebuilding old DSOs. Public
plugin compatibility remains provisional. Reset/initialization and short debounce
intervals are explicit fixture contracts, not physical-board fidelity.

Snapshots coalesce/skip under pressure; they are not a lossless waveform stream.
Telemetry is bounded retained data, capture is opt-in only in the existing
standalone development workflow, and the bench exposes no live capture. Cold
restart loses simulation state and pending commands receive session-loss outcomes;
there is no warm reset or in-process replacement. No real-time latency guarantee,
universal HDL certification, hostile-plugin containment or general board ingestion
is claimed. QEMU/ARM, bulk buffers, checkpoints and advanced waveforms remain
deferred. CI and automatic Codex review are not configured. PR #3 is left unmerged
for independent review.
