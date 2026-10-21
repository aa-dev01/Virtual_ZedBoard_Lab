# Phase 1A contracts and evidence

## Scope and provenance

This implementation starts from the four supplied documents, not prior code. The
original public header, ABI fixtures, Phase-1 specification, and Claude's E1–E4
sources/generated outputs are unavailable. All RTL, C++ actors, test oracles and
broken controls here are newly written. No historical experiment is claimed as
reproduced. `docs/validation/` records current WSL observations only.

Targets: `vzlab_common`, `vzlab_trace`, `vzlab_model_adapter`, `vzlab_sim`,
`vzlab_semantic_model` (a MODULE), `vzlab-plsim`, and `vzlab-semantic-tests`.
The public device plugin API is deliberately absent until Phase 1B.

## Time, channels and initialization

Only the owner thread enters SystemC. Each executable sets 1 ps resolution before
constructing kernel time objects. SystemC alone advances physical time. The
external command map stores admission horizons; it does not execute callbacks or
advance a second timebase.

Net writes stage driver contributions for `sc_prim_channel::update`. A change in
the resolved value schedules a zero-time notification. Actors never read another
actor's private partially updated state. Normal RTL and external flop consumers
observe the identical source clock net through equivalent paths.

Initialization is one unpublished t=0 setup barrier. Connect all actors and initial
external drives, establish clock low and reset inactive, settle once, explicitly
assert reset, settle, then enable future clock progression. The inactive-to-active
transition is necessary: the pinned Verilator's first eval is not itself an
asynchronous reset edge. The backend deliberately initializes uninitialized storage
to **all ones** (`randReset(1)`, recorded seed 1) so default zero filling cannot make
a missing reset appear correct. The synchronous counter alone has an explicit RTL
initializer. No host code assigns guessed values to user registers. The first
published snapshot has asserted reset and fully settled outputs; all priming/reset
transitions remain in the raw trace.

Physical source clocks and the initial reset-release timer are SystemC threads and
timed waits. Source progression starts after the initial barrier. The standard
semantic tests use a 10 ps period and release reset at 2 ps, independently of the
CLI's 100 MHz period.

## Operational admission barrier

For each external batch due at T:

1. Advance SystemC to T.
2. Drain all current-time work using `sc_pending_activity_at_current_time()` and
   zero-time kernel entries, including an edge left pending at the run endpoint.
3. Stage the complete external batch.
4. Drain again at T, then allow settled publication.

The pre-existing edge captures old input, even when the input command has that
same physical timestamp. This is an explicit operational barrier, not a guessed
number of delta hops. An external batch can cause its own asynchronous reset at
T; it cannot retroactively change what a synchronous register sampled at T.
Commands scheduled at or before an already published boundary are rejected by
this synchronous API. Same-batch writes retain submission order; the last drive
to a given driver wins. Phase 1C must timestamp asynchronous arrivals explicitly.

`run_until(T)` includes activity at T, returns a settled snapshot by value, and
leaves pending future kernel waits/commands intact. `pause()` never calls
`sc_stop`. `step_edge()` processes the next source-clock transition and any earlier
admission horizons. An evaluation fault is sticky: the session cannot advance or
accept further inputs; restart its process.

## Resolution and model boundary

Values have width 1..64 and canonical value/X/Z masks. Strong 0/1 conflict resolves
to X with a retained contention diagnostic. X dominates known drives. Pull-up/down
applies only to undriven bits. Open-drain drivers accept only 0 or release.
Handles validate net, slot, generation and owning actor; bindings are elaboration-only.
Reads see committed values, never newly staged writes.

The compiled fixture's bidirectional boundary is explicitly `sda_i/sda_o/sda_oe`.
OE zero releases the model contribution; the resolver supplies the readback.
X or Z reaching a binary RTL input faults with the net name, value and physical
time. Contention can be inspected in a resolver-only test; a model consuming the
contended pin must fault. There is no silent coercion, automatic inout extraction,
strength lattice beyond strong drives/pulls, or four-state internal RTL claim.

The private version-locked C model table contains only opaque instance pointers,
fixed-size fixture input/output records and C function pointers. It is not the
public plugin ABI. The model catches exceptions before returning through its C
entry points. Generated C++ and Verilator symbols are hidden with visibility flags
and an ELF export map; exactly one entry symbol is exported. One SystemC runtime
is linked into the worker; the model module does not link another. `dlclose` is
teardown only; graph replacement requires a fresh process.

## Capture and oscillation

CSV columns: `time_ps,local_delta,sequence,net,width,value,bits,x_mask,z_mask`.
Every resolved transition is retained, including startup, contention and delta
glitches. Stable net IDs order independent transitions within the same delta;
sequence is global and monotonic. At t=0, ordinal 0 identifies SystemC's initial
channel update, and subsequent delta ordinals are the kernel-local count plus 1.
This distinguishes its pre-evaluation update from its first evaluation/update,
which otherwise both report kernel count 0. At later physical times the native
kernel-local count is used directly. These are observations, never scheduler keys.

A passive per-timestamp net-transition budget (default 4096) records recent net
names and throws a useful diagnostic on exhaustion. It schedules no work. This
bounds supported net-graph feedback, not arbitrary third-party code spinning
without yielding or changing nets. All tests have wall-clock containment as well.
Very large legitimate graphs may need a larger configured activity budget.

Capture is an in-memory, unbounded development recorder with explicit CSV export.
Long captures consume memory; streaming, overflow policies and instruments remain
later work. Disabled capture avoids storing transitions.

## Independent oracles and sensitivity

`designs/semantic_top.sv` increments an 8-bit address at each non-reset rising edge.
The external ROM is `R(a)=(13*a+7) mod 256`. After n non-reset edges:

- address and synchronous count are n mod 256;
- ROM is R(n), and combinational output is R(n) XOR 0xa5;
- registered capture is R(n-1), because the flop samples the pre-edge address;
- the external flop samples `(n-1) & 1`;
- RTL's cross-boundary second flop samples the prior external flop, `(n-2) & 1`
  for n>=2 (initially zero).

These expectations follow from the fixture specification, not generated model
outputs or Claude's historical logs. Feedback tests cover 300 edges, including
8-bit wrap. Scalar resolution uses a separately written complete four-state truth
table, with all pull policies and width/mask edge cases.

| Check | Independent evidence |
|---|---|
| ROM feedback, two-flop latency | Analytic expectations at every edge in both construction orders |
| Canonical capture and construction order | Byte-identical raw CSV traces in both orders; monotonic stamps, unique net/delta labels, real reset transition |
| Coincident clock/input | Scheduled values alternate at exact rising edges; old value captured, new value visible after admission |
| Settled endpoint and stepping | Exact edge endpoint includes output/feedback, no current pending work, repeated endpoint does not evaluate again |
| Reset | Initial explicit assertion, asynchronous mid-cycle reset, synchronous next-edge reset, recovery and coincident post-edge reset |
| Pause | Real wall-time pause preserves model state, future clock/reset waits and future external drives |
| Open-drain | Model OE release/pull-low and external pull-low/release reach model readback |
| Resolver and handles | Truth table, deferred visibility, contention, driver rights, stale/wrong-net handles |
| Unknown input | Separate clean failures for X, floating Z and actual contention |
| Fault and owner thread | Fault prevents subsequent progress; non-owner command admission rejected |
| Quiet/oscillating graphs | Quiet graph advances without watchdog activity; inverter loop trips passive guard |
| Broken controls | One-eval fails ROM settling; clock skew fails two-flop latency; pre-edge admission fails stimulus expectation; suppressed asynchronous reset fails reset assertion |

Negative controls require exit status 1 and the specific expected diagnostic.
Timeouts/signals/unrelated errors cannot pass. SystemC's uncaught-process-exception
report is accepted only when it contains the expected semantic diagnostic.

## Deferred work

Phase 1B owns GHDL/VHDL qualification, seed sweeps/reference comparison, public C
plugin loading and transactional plugin lifecycle. Phase 1C owns native UI,
supervision/restart control and shared-memory IPC. The present private fixture ABI
is intentionally not a general arbitrary-design ingestion format. Derived/gated
clocks, arbitrary user RTL, full board initialization, performance acceptance for
a representative lab design, and PS/PL timing fidelity are not qualified here.
