# Phase 2C R1 — cancellation at a response boundary

Reviewed head: `329da610c6d8d763f72fae97bd0fc6dd4f942c39`.
Base: `3b2b8d3859e44fc624728bae76fb0f28e7ac995d`.
PR #7 is draft and unmerged during correction. The reviewed commits, historical
evidence and Phase 1A tag remain preserved. This report records author execution;
the independent R1 finding and previous author qualification are separate.

## Reproduction before production edits

All 188 reviewed implementation hashes matched before adding the fixtures.
New fixtures ran against the unchanged native VHDL, frozen compiled DSO and
production SystemC adapter archives. CANCEL committed at **210 ns**; the adapter
then accepted a new destination write at **220 ns**, failing
`ASSERT CANCEL no later-edge transaction`. This is a fresh reproduction of the
same race as the independent 300/310 ns observation, not its historical source.

Native GHDL and compiled RTL (zero, one and 16 recorded random initializations)
also fail that specific assertion. Coincident final-write completion incorrectly
reports DONE rather than CANCELLED. Raw source, wave inputs/outputs, hashes,
commands and original logs are in [reproduction-reviewed](validation/dma/r1/reproduction-reviewed/).
The first fixture attempt used an incorrect second-read data word; both its
outputs and the corrected fixture are retained. That fixture error is separate
from the independently failing later-edge acceptance assertion.

## Correction and regression contract

The RTL decodes the CANCEL committed on the current edge into a local decision;
moving a signal assignment would still observe the old value. Responses use that
decision, and request states withdraw unaccepted work on cancellation. A request
accepted on the CANCEL edge is already issued and drains; no later edge may
accept new work. Successful already-issued writes count in BYTES and remain in
memory. Cancellation before/coincident with the final write produces CANCELLED;
after DONE it cannot change the completed outcome. Errors take precedence.
See [the current contract](PHASE2C.md#cancellation-edge-r1-correction).

The native/compiled oracle covers 15 cases: before/coincident/after read and
nonfinal-write responses, both possibilities for a cancellation-edge request,
read/write request backpressure, and final-write before/coincident/after. It
counts pre-edge handshakes, applies memory only after successful write responses,
checks data/order/guards, exact bytes, one terminal/IRQ and a successful next job.
All observations are expected-known in settled windows; unknowns are failures.
Compiled runs additionally compare all 22 output fields with fresh native GHDL.

Nine production-adapter tests control backend response timing through real
AXI-Lite MMIO, observe the actual CANCEL B response, and check every actual
managed transaction's timestamp. They check complete source/destination memory,
one terminal/IRQ, acknowledgement and two subsequent successful jobs without
reset. Timeouts contain hangs; they never substitute for these assertions.

The final regressions also run against the frozen reviewed model. Their specific
failures are preserved in [final-regression-sensitivity](validation/dma/r1/final-regression-sensitivity/).
No host monitor is disabled or altered to accommodate cancellation.

## Validation status

Focused correction: **11/11** passed in Debug. Full Debug/Release/UBSan, separate
PL-only and genuine-GDB/actual-display reruns are pending. PR #7 remains draft
until those gates and the updated source/artifact inventories pass. Fresh attempts
are under `docs/validation/dma/r1/`; no previous evidence is overwritten.

```sh
VZLAB_DMA_TEST_OUTPUT="$PWD/docs/validation/dma/r1/NEW-FOCUSED" \
  ctest --test-dir build/dma-debug -R '^dma.cancel-' --output-on-failure
python3 scripts/validate_dma.py --output docs/validation/dma/r1/NEW-FULL
```

Installed dependencies and the five integration patches are unchanged. UBSan
scope remains project C/C++, generated models and locally compiled Remote-Port/
ImGui; ordinary SystemC/QEMU/SDL, graphics driver, kernel, guest and SDK are
excluded. The finite DDR/clock/transaction and whole-platform restart limits
remain unchanged. No later milestone is started or approved by these corrections.
