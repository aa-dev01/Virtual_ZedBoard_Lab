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
