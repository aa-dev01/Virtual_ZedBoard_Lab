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

The current IPC layout is **version 2** (the early draft checkpoint's layout 1
is rejected). The private compiled-model table is now major 2 to add board
ports; its historical `vzlab_model_entry_v1` bootstrap name is retained, and
major-1 model DSOs are rejected. Rebuild old private models. The public C11
device ABI remains unchanged.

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
Worker completions also carry the snapshot publication serial. Physical time or
the core boundary alone cannot identify a mode/fault publication at unchanged
time. The broker preserves worker serials; readers wait for that serial or newer.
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
exit diagnostics and reconciles pending outcomes. Its control connections remain
usable after worker exit, so queued restart/stop requests survive the same poll
turn. Worker mappings are marked dead before loss outcomes are delivered. A cold restart terminates/reaps
the previous child before creating a new worker, random generation and IPC state.
Old snapshot references/acks/commands are invalid. Cold restart closes old client
connections; the bench reconnects without replaying pending actions. No missed heartbeat alone
allows resource reclamation. Graceful stop has a bounded wait, followed by
termination/reaping of an unresponsive trusted native worker.
Normal cold restart and supervisor stop enqueue an internal worker shutdown when
ack capacity can be reserved, so plugin stop/destroy run on the owner. A saturated
or unresponsive worker is terminated and reaped after the bounded wait; its old
pending requests receive session-loss outcomes rather than being replayed.

The supervisor retains a bounded 2 KiB stderr tail, forwards at most 2 KiB per
worker to its stderr stream and places the last worker error/exit status in the client snapshot.
Each event-loop turn drains at most 2 KiB of child stderr before servicing control.
Store that stream explicitly for a persistent log. A failed callback's ack gives
the actual physical failure time and last committed boundary; fault snapshots
retain the last settled signal values and time, with the fault diagnostic.

## Board wiring

The fresh `native_bench.vhd` wrapper instantiates the existing counter/debounce
design and adds combinational ports. `designs/bench/contracts.json` pins its
reviewed sources, state/reset assumptions and observations. Normal controls are
binary. This is finite fixture qualification, not arbitrary VHDL certification.

| UI component | Actual worker/model signal and behavior |
|---|---|
| SW0..SW7 | `switches(0..7)`, acknowledged full input state |
| BTN0 / Q | `buttons(0)` and legacy `stimulus`, debounced rising presses; five source-clock edges establish a new level |
| BTN1 / W | `buttons(1)`: selects free address counter instead of press count for LEDs |
| BTN2 / E | `buttons(2)`: selects switches instead of press count for the external hexadecimal display |
| BTN3 / R | `buttons(3)`: RTL open-drain enable; output remains zero |
| BTN4 / T | `buttons(4)`: blanks the external display |
| LD0..LD7 | `leds(0..7)`: switches XOR selected counter |
| External two-digit panel | `segments_hi/lo(6..0)`, active high; bit0=A through bit6=G |
| ROM and address readouts | Real C11 ROM feedback on `addr`/`rom_data` |
| SDA and RTL drive readouts | Central resolved input plus `sda_o`/`sda_oe`; release is displayed as Z, separately from resolved pull-up 1 |
| PL clock / time | SystemC 1 ps resolution, 100 MHz source clock, reset asserted at cold setup and released at 2000 ps |

The two-digit seven-segment panel is an **external virtual peripheral**, not an
onboard ZedBoard display. Every segment comes from model outputs; the GUI does
not compute counter values or decode hexadecimal digits. Existing public C11
ROM/open-drain DSOs run in the worker; their four retained publications are
visible in the bench.
The debounce threshold is a short, explicit lab-fixture interval, not a calibrated
mechanical-button duration or physical board timing claim.

The native control FIFO has 64 entries. Held buttons reserve release entries;
new interactions are rejected explicitly when those reservations exhaust space.
No press/release coalescing occurs. One pending request is sent at a time, and
EAGAIN retries remain in the same session. Acks wait for a matching/newer snapshot
publication serial and settled boundary before removing the pending indication. Disconnect discards old pending actions
with explicit session-loss accounting; reconnect never replays them. Focus loss
releases held buttons through the same ordered queue.

Eight LEDs and the segment panel use green/black for 1/0, amber for X and blue
for Z. Requested and confirmed inputs, queue outcomes, session state, time and
boundary are separate. Rendering FPS is distinct from measured simulation
cycles/s. Capture is off; the bench exposes no unbounded live trace feature.

## Build and launch

Core dependencies remain pinned in `dependencies.lock.json`. Desktop dependencies
are separate: SDL **3.2.28** (`7f3ae3d57459e59943a4ecfefc8f6277ec6bf540`) and
Dear ImGui **1.92.6** (`6ded5230d043aa32c755e65c910c2af5002fb9f9`) in
`desktop-dependencies.lock.json`, with archive SHA-256 values. Bootstrap validates
archive contents and records actual SDK source/header/library hashes. Normal
configure verifies that inventory, performs no download and requires OpenGL 3.3.
The actual provided context/version is recorded by GUI validation.

Fedora desktop prerequisites used here (exact installed RPM versions are retained
with validation evidence):

```bash
sudo dnf install -y mesa-libGL-devel mesa-dri-drivers libX11-devel \
  libXcursor-devel libXi-devel libXfixes-devel libXrandr-devel \
  libXScrnSaver-devel libxkbcommon-devel wayland-devel wayland-protocols-devel \
  python3-pillow
python3 scripts/bootstrap.py --jobs 4
python3 scripts/bootstrap_desktop.py --jobs 4
cmake --preset vhdl-debug -DVZLAB_BENCH=ON
cmake --build --preset vhdl-debug
ctest --preset vhdl-debug
```

Run the supervisor in one terminal, then the bench in another:

```bash
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock serve
./build/vhdl-debug/vzlab-bench --socket /tmp/vzlab-lab.sock
```

Independent CLI clients use the same broker and functional queue:

```bash
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock inputs 165 0
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock advance 6
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock resume
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock pause
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock step
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock restart
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock shutdown
./build/vhdl-debug/vzlabctl --socket /tmp/vzlab-lab.sock stop
```

`shutdown` stops only the worker; `stop` also ends the supervisor and removes its
socket. Existing paths are never unlinked on startup; choose another socket or
remove an abandoned owned path after confirming its supervisor is gone.
`sda-drive 0|1|X|Z` is an explicit bus diagnostic; unexpected X/contention faults
the session. Cold restart is required after a fault. No warm reset is exposed.
`VZLAB_INIT_MODE=0|1|2` and `VZLAB_INIT_SEED=<recorded seed>` select the explicit
worker qualification profile before construction; defaults are all-one/seed 1.

Headless core builds need no desktop SDK, display or OpenGL development package:

```bash
cmake --preset headless-debug -DVZLAB_BENCH=OFF
cmake --build --preset headless-debug
ctest --preset headless-debug
```

Use `vhdl-debug` with `VZLAB_BENCH=OFF` for headless VHDL/IPC qualification. SDL,
ImGui and the renderer are optional build targets; neither UI nor controller links
SystemC. Private model table major 2 requires a coherent rebuild of old DSOs.

## Validation commands

```bash
python3 scripts/validate_phase1c.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output build/new-phase1c-evidence
```

This configures/builds the desktop and headless targets, runs every CTest, checks
that all 89 previous tests remain, verifies compiled provenance, then exercises
the real GUI in each profile. The GUI smoke path injects SDL mouse/keyboard
events into an actual display window. It verifies widget-to-IPC-to-HDL behavior,
pause/step, worker death, cold restart, session fault and shutdown. It saves actual
OpenGL screenshots, not mockups. Missing display access fails GUI validation;
`--skip-gui` explicitly records incomplete validation rather than a GUI pass.

Provenance includes source/contract hashes, GHDL/netlist/generated C++ inputs,
actual compile commands, SDK hashes and compiled/linked identities for worker,
controller, native models and bench. These are consistency checks for trusted
local builds, not signed security attestations. Source inventories and all final
results are retained separately from the Phase 1A/1B records.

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
