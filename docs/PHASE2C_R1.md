# Phase 2C R1 — cancellation at a response boundary

Reviewed head: `329da610c6d8d763f72fae97bd0fc6dd4f942c39`.
Base: `3b2b8d3859e44fc624728bae76fb0f28e7ac995d`.
PR #7 is draft and unmerged during correction. The reviewed commits, historical
evidence and Phase 1A tag remain preserved. This report records author execution;
the independent R1 finding and previous author qualification are separate.

## Reproduction before production edits

All 188 reviewed implementation hashes matched before adding the fixtures.
New fixtures ran against the unchanged native VHDL, frozen compiled DSO and
production SystemC adapter archives with a controlled TLM memory backend. CANCEL committed at **210 ns**; the adapter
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

Nine production-adapter tests use a controlled TLM memory target, not QEMU DDR,
and control backend response timing through real
AXI-Lite MMIO, observe the actual CANCEL B response, and check every actual
managed transaction's timestamp. They check complete source/destination memory,
one terminal/IRQ, acknowledgement and two subsequent successful jobs without
reset. Timeouts contain hangs; they never substitute for these assertions.

The final regressions also run against the frozen reviewed model. Their specific
failures are preserved in [final-regression-sensitivity](validation/dma/r1/final-regression-sensitivity/).
No host monitor is disabled or altered to accommodate cancellation.

## Final qualification — author execution, 24 October 2026

Qualified source commit: `7081d82c8a686d02f691bc760d2055aea2646466`. The final PR head adds only documentation/evidence and must match all **190/190 implementation hashes** in [the final inventory](validation/dma/r1/full-attempt1/results.json). The reviewed head and base above remain ancestors; the Phase 1A tag remains `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`. All new results are author execution, not independent re-review approval.

| Profile | Tests | Reviewed names retained | New cancellation comparisons | Headless GDB pause max | DMA GUI pause |
|---|---:|---:|---:|---:|---:|
| debug | 180/180 | 169/169 | 1,199,088 | 3.459 ms | 32.053 ms |
| release | 180/180 | 169/169 | 1,199,088 | 3.165 ms | 32.357 ms |
| ubsan | 180/180 | 169/169 | 1,199,088 | 3.876 ms | 31.523 ms |

Separate dependency-limited **PL-only 91/91** passed with ARM/Linux/DMA/VHDL/desktop disabled. All 169 names are checked against the exact reviewed Git blob, including all older 144. The original native/reference DMA qualification still passes 621,720 comparisons/profile; the new cancellation matrix adds 1,199,088 full-field comparisons/profile across zero/one/16 recorded seeds. Native independently checks 15 scenarios; compiled checks 270 case/initialization pairs. All expected-known outputs must be binary and equal. Each production-adapter case independently checks two subsequent transfers, destination/source guards, exact bytes and 3 accepted/terminal/IRQ counts.

Actual QEMU/Linux/RTL DMA, error/reset recovery, strict direct-GDB halt, both peer-loss paths, repeated paired restart/resource cleanup and all original regressions pass. WSLg X11/SDL/OpenGL DMA display passes in all three profiles, retaining seven screenshots/profile; Release also passes original Linux/UIO and PL-only display. GUI pause is distinct from the actual headless control acknowledgements. No measurement is a guaranteed latency bound.

No host completion/range monitor or driver is modified. The only production behavior change is in `designs/dma/lab_dma.vhd`; other implementation changes are focused fixtures, CMake test registration and validation-inventory enforcement. Integration dependencies, five patches, kernel and guest sources are unchanged.

## Commands and retained identities

Commands actually executed include the recorded pre-edit native/compiled/adapter reproduction, final old-model sensitivity, three fresh focused attempts, pinned dependency verification and the full entry point:

```sh
VZLAB_DMA_TEST_OUTPUT="$PWD/docs/validation/dma/r1/focused-attempt3" \
  ctest --test-dir build/dma-debug -R '^dma.cancel-' --output-on-failure \
  --output-junit "$PWD/docs/validation/dma/r1/focused-attempt3/tests.xml"
python3 scripts/validate_dma.py --output docs/validation/dma/r1/full-attempt1
```

The full entry records actual configure/build/CTest/display commands and durations, then the separate PL-only build. Each rerun needs a fresh output directory. [PHASE2C.md](PHASE2C.md) retains explicit bootstrap, standalone build, launch/control and genuine direct-GDB commands. Source, compiler, netlist, firmware ELF, kernel, hardware/guest DTB and initramfs identities are retained per profile in `dma_receipts/record.json` and generated receipts. The supplemental deep check verifies actual dependency trees/archives and ancestry/tag; evidence seals cover retained files. All 190 implementation hashes match committed Git blobs and the working tree; the full-attempt seal covers 2,511 files and the complete R1 seal covers 4,482. Historical evidence data is unchanged.

| Input/artifact (Release unless noted) | SHA-256 |
|---|---|
| Corrected VHDL | `677aa039a481f7114f60837a796b02982cf7ee39cf777a7f09cc17e83b2ed0b9` |
| Compiled DMA model | `9a6274899cc9c7dbdeb46f04899b94883cfba3844db854c5e9846dadc21fa421` |
| DMA kernel Image | `9a5ec4e05646252bec5101546d6f5647b701f63aae54d8c3a7c0e091edff8b53` |
| DMA kernel vmlinux | `b00d4bf765e20ab32298e6cd94c5212a2e7d45ebcf9443fb11520863ff27b99f` |
| Hardware DTB | `1e3def109c9b0efc41ffaee15f07a7d6b31fd7f056e829e61c3403f4fdea7c25` |
| Guest DTB | `5ff3e409e13810d558e5d1d2fe347d4e42fc02cd701c96ad07d9147c0433c84d` |
| Boot ELF | `5d27696ddc0a7b9a571f8339dcc9b6c774ee0c960d3993a87b81763654045024` |
| initramfs | `69ee065bd3b0134e7556aebf0cc5713a00fe5a66f8812c135584d19b324b1ab9` |

## Limits and attribution

The initial pre-edit sensitivity, its first fixture-data correction, focused attempts and all earlier Phase 2C failed/full/GUI evidence remain preserved separately. The independent finding identified R1; these reproductions and correction results are author execution. Earlier 169-test author results did not establish cancellation-edge correctness and are not retroactively relabelled. No tests were rerun merely for a baseline merge.

UBSan covers project C/C++, generated Verilator models and locally compiled Remote-Port/ImGui. Installed SystemC, QEMU, SDL, graphics driver, kernel, guest and SDK remain ordinary builds. Existing focused ASan checks retain their separate scope. No new dependency patches or sanitizer coverage of ordinary peers are claimed.

Unchanged finite limits: Linux x86-64 trusted native peers; one A9/fixed clocks/RP timing; DDR-only aligned disjoint buffers 4..1024 bytes; one outstanding beat; no physical HP/full-AXI/ACP/cache/CPU timing fidelity. Cancel may drain an already accepted write and cannot roll back completed writes. Actual QEMU read-decode recovery is distinct from adapter-injected write/partial errors; guest timeout/quarantine is not forced. Cold restart loses RAM/platform state. Wayland/high-DPI and other drivers remain unqualified. No later milestone starts.

All required correction gates passed. PR #7 is submitted for independent re-review and remains **unmerged**.
