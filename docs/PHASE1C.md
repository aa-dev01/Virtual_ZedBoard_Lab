# Phase 1C native bench and process contract

The v2.1 amendment governs this phase. Approved PR #2 head
`68b06d5e0192c30134520f8aa2c42fc7147e4ada` was merged with an exact head guard as
`4c6b7b018a2486cdd7e492904a81afc4881d0353`. Historical evidence and
`phase-1a-baseline` are preserved. Implementation is on `feat/native-bench-ipc`;
this document records decisions, not an assertion that unfinished checks passed.

## Ownership and transport

`vzlabctl serve` supervises one exec'd `vzlab-plsim` worker and brokers up to eight
AF_UNIX SOCK_SEQPACKET clients. It owns the listener, pid/wait status, diagnostics
and the single producer of the worker's bounded SPSC command ring. Only the
worker's main simulation owner enters SystemC; control processes never do.
`vzlab-bench` links SDL3/ImGui/OpenGL, IPC and client code, with no SystemC link.
Existing standalone `vzlab-plsim` commands remain available.

The supervisor creates sealed-size memfds and passes descriptors using SCM_RIGHTS.
Eventfds signal command/acknowledgement and snapshot availability. Poll waits are
used while idle. Free-running work uses bounded 32-cycle horizons, checking
commands between horizons. Functional requests never run an unbounded kernel call.
Explicit bounded advance is limited to 256 cycles; longer runs use resume/pause.

Wire records contain fixed-width integers and inline data, never pointers or
plugin tables. Layout version, magic, exact sizes/offsets/alignment, descriptor
type/size/seals and a nonzero random session generation are validated before use.
The supported process-shared atomic platform is Linux x86-64, little endian,
GCC/Clang lock-free aligned 32/64-bit `__atomic` builtins. Other platforms are
rejected. Payload publication is release/acquire; slot ownership uses atomic CAS.
There is no concurrently accessed plain-data seqlock.

## Outcomes and pressure

The broker assigns monotonically increasing session-local command IDs, retaining
the client's request ID. Admission reserves pending/acknowledgement capacity
before enqueuing. Full queues return EAGAIN without effects. FIFO order is
preserved; no input transition is coalesced or silently replayed. A completed ack
contains generation, command ID, status, settled boundary and assigned ps time.
Acceptance means the supervisor owns an outcome obligation until completion or
explicit session loss, including pending commands when a worker exits.

Command and ack rings hold 32 records each; per-client pending/output quotas and
eight client slots bound broker memory. A non-reading client eventually receives
backpressure, not an unbounded backlog. Connection loss ends its outstanding
outcome channel; admitted commands may already have committed. Clients must show
uncertain/session-lost status rather than retrying them in another generation.

Each client has its own three-slot snapshot pool. A reader claims READY to READING
with CAS, copies immutable payload, then releases FREE. The writer claims only
FREE or unread READY slots; it can never overwrite READING. Unread snapshots may
be replaced and publications may be skipped if every slot is held. Dropped
snapshot counts are explicit. Slow readers do not block functional commands.
Client disconnect closes the broker's references; kernel memfd lifetime preserves
any surviving mappings. A new session always gets new mappings and generation.

Plugin telemetry remains bounded by the existing host limits. Snapshot transport
reports bounded counters/latest status, not an unbounded live event stream.
Capture is off in the production worker; live waveform capture is not exposed.
Existing opt-in standalone capture remains a development workflow.

## Admission and restart

An input request is assigned `last committed physical time + 1 ps`, even while
paused, then applied through Session's existing post-edge schedule/settle path.
Paused means no free-running advancement; acknowledged input may advance that
single ps to a new committed boundary. Commands cannot edit an earlier sample.
Step advances one source-clock edge and settles. No warm-reset control is exposed.

The supervisor observes confirmed worker exit with pidfd/poll and waitpid, retains
exit diagnostics and reconciles pending outcomes. A cold restart terminates/reaps
the previous child before creating a new worker, random generation and IPC state.
Old snapshot references/acks/commands are invalid. Clients reconnect explicitly;
the bench reconnects without replaying pending actions. No missed heartbeat alone
allows resource reclamation. Graceful stop has a bounded wait, followed by
termination/reaping of an unresponsive trusted native worker.

## Fixture and verification work

Extend the private compiled-model boundary and board nets for eight switches,
five buttons, eight LEDs and two external seven-segment digits. Preserve original
fixture behavior and qualify the new VHDL wrapper against native GHDL and explicit
expected outcomes. Existing C11 ROM/open-drain devices run in the actual worker.
Every UI control/indicator must be mapped here before phase completion.

Headless cross-process tests precede GUI integration. They must cover queue/ack
pressure, wraparound, owned/slow snapshots, malformed/stale records, disconnects,
worker death, pending outcomes, responsive controls and repeated cold restarts.
Retain all 89 existing tests. Run Debug/Release/UBSan and actual available-display
GUI checks, with separate evidence and exact tested source hashes. Keep the PR
draft if essential GUI validation is blocked. QEMU, bulk buffers, checkpoints,
advanced waveforms and in-process replacement remain deferred.

## First implementation checkpoint

The supervised worker/control path passes 11 new cross-process Debug checks using
`cmake --preset headless-debug`, `cmake --build --preset headless-debug`, and
`ctest --preset headless-debug -R '^ipc\.' --verbose`. Separate checkpoint logs
are in `docs/validation/native-bench/checkpoint-headless/`. This checkpoint still
uses the original semantic fixture; multi-bit board wiring and GUI are subsequent
work. The test run exercised 20,000 cross-process records, full command/ack pools,
20 cold restarts, confirmed worker death/pending outcomes, stale generations,
malformed setup, disconnect churn and immutable slow-reader slots. A deliberately
broken ownership control is rejected by the required assertion. Measured pause
latencies in this initial Debug run were 0.202–0.454 ms (median 0.348 ms), with
0.501 ms shutdown; these are local observations, not a real-time guarantee.
