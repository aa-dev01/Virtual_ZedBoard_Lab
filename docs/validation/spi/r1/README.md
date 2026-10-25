# PR10 R1 correction evidence — 25 October 2026

The independent logging-path finding is attributed in `docs/PHASE3B_R1.md`.
`reproduction-attempt1` is fresh author SystemC production-adapter execution at
reviewed d51910a4 before production edits. It uses real Router/Engine/compiled
VHDL, resolved X/Z and public-host retirement, not an evaluate stub or QEMU.
The specific quota assertion failed at1202458 bytes, after4096 failed bytes,
65 recovery bytes and owner pause/resume. Commands and source/library/model/
executable identities accompany the raw capture and diagnostic logs.

`focused-attempt1` uses the corrected code and a byte-for-byte frozen reviewed
Engine sensitivity target, with exact-fit/independent-stream unit cases and
related SPI/DMA/ARM regressions in all three profiles. Full results are separate.

Historical `docs/validation/spi/full-attempt1` and all previous evidence remain
unchanged. Fresh attempts are never overwritten. Binaries/dependencies/build
caches are ignored; reproducible recipes and artifact SHA-256 identities remain.
All new execution is author validation, not independent re-review. Ordinary
installed SystemC/QEMU/SDL/graphics, guest code/kernel and SDKs are not instrumented
by project UBSan. Locally built project C/C++/models/devices/RP/ImGui are covered.

## Completed correction qualification

`full-attempt1/results.json` completed all required gates:236/236 in Debug,
Release and UBSan with all233 reviewed names retained, and97/97 separate PL-only
with all97 prior names retained. Actual SPI and existing SMP/DMA/UART/PTY/direct-
GDB/display workflows pass in each profile; original Release display paths also
pass. No saved receipt substitutes for those live executions.

`integrity-attempt1.json` verifies250 current source/Git identities, the reviewed
243-file inventory against d51910a4, frozen-source/test/model/plugin/guest artifacts,
strict capture limits including saturated live-GUI logs, historical evidence and
unchanged baseline tag. Corrected stress capture is1048559 bytes in each profile,
with one terminal notice and no later growth; reviewed control is1202458 bytes
and specifically fails. `docs/PHASE3B_R1.md` has exact commands, results, coverage
and limitations. No independent re-review of the correction is claimed.

The correction's `evidence-sha256.json` inventories retained files and current
contract hashes. Earlier manifests remain unchanged and refer to their own
reviewed commits. Ignored produced binaries have separate artifact identities;
their presence in a build receipt is not a claim that those bytes are committed.
PR10 remains unmerged; Phase3C is deferred pending independent closure of R1.
