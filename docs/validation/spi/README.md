# Phase3B author evidence

`merge.json` records the exact guarded PR9 merge, identical tree/all221 hashes
and unchanged Phase1A tag. No test rerun is attributed to the merge. Independent
review of Phase3A and all author execution remain distinct.

Development configure/build attempts and focused-attempt1..5 are preserved,
including failures and an explicitly interrupted slow-fixture attempt3. These
are not substituted for final qualification. Each fresh attempt has separate
logs and, where run, XML/receipts/raw pins/reference/results. Binary DSOs, guest
ELFs/DTBs and installed dependency/build trees remain ignored; hashes and commands
bind reproducible artifacts. `work/` holds local GHDL analysis state and is ignored.

The required full entry is `scripts/validate_spi.py --output <new-directory>`.
It binds implementation hashes before execution and rejects source changes
throughout; records exact commands, existing209 names/PL-only97 names, dependency
receipts, compiled/generated/source identities and separate actual-display
results. UBSan coverage is project/compiled models/C11 devices and locally built
integration/ImGui sources, not installed SystemC/QEMU/SDL/driver or guest/kernel/SDK.

## Completed final gates

`full-attempt1/results.json` records a completed fresh author run:233/233 in
Debug, Release and UBSan, preserving all209 names, plus97/97 separate PL-only
with all97 prior names. SPI actual-display/active-GDB and existing SMP/DMA/PTY
actual-display/two-context-GDB pass in all profiles; original Release display
paths also pass. `integrity-attempt1.json` verifies243 source/Git identities,
221 merged baseline hashes, produced guest/model/plugin artifacts and preserved
historical evidence/tag. `PHASE3B_RESULTS.md` outside this directory provides the
contract, commands, results and remaining limits. No new independent review is
claimed. The PR stays unmerged.

The root `evidence-sha256.json` inventories retained evidence and related contract
hashes. The full-run inventory also records locally produced artifacts: standalone
C11 DSOs are intentionally untracked, with source/compiler/recipe and SHA-256
preserved for rebuilding. GHDL work caches and produced ELF/DTB/DSO binaries are
not committed. A hash receipt for an unretained binary is an artifact identity,
not a claim that those bytes are included in the repository.
