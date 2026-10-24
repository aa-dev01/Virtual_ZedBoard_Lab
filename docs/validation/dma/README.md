# Phase 2C evidence — author execution

The current R1 correction gate is [r1/full-attempt1/results.json](r1/full-attempt1/results.json):
180/180 per full profile, all 169 reviewed names, 91/91 PL-only and actual
GDB/display. See [the R1 index](r1/README.md) and
[correction report](../../PHASE2C_R1.md). Its 190 implementation hashes supersede
the pre-R1 cancellation coverage claim; historical evidence below is preserved.

The historical pre-R1 author gate is [full-attempt4/results.json](full-attempt4/results.json).
[PHASE2C_RESULTS.md](../../PHASE2C_RESULTS.md) explains results, commands,
artifact identities, sanitizer coverage and finite qualification limits.
These are author observations, not independent review approval.

The final execution source is `34f66d98c21ddb7a9e043c7e0daffe46fe4cb743`.
The final PR head adds documentation/evidence and must match all 188 entries in
`source_sha256`. The baseline is `3b2b8d3859e44fc624728bae76fb0f28e7ac995d`.
Review the full SHA in PR #7, rather than assuming that later commits are covered.

Final evidence includes 169 tests in each Debug/Release/UBSan profile, all 144
previous test names, 91 separate PL-only tests, native GHDL comparisons across
18 initializations/profile, actual QEMU/Linux/RTL data and IRQ observations,
strict direct-GDB receipts, paired lifecycle and actual WSLg display. Release
also runs the original Linux/UIO and PL-only display paths. Per-profile receipts
bind generated HDL, compiler commands, host artifacts and guest ELF/DTB/initramfs.
The supplemental deep source check verifies actual kernel/SDK trees, archives,
source inventory and unchanged baseline tag. `evidence-sha256.json` seals retained
files, excluding itself and disposable `work/` caches.

Historical attempts are preserved without relabelling:

- `development/`, `focused-attempt5/` and `gui-development-attempt*/`: initial
  implementation/fixture failures and successful focused corrections.
- `full-attempt1/`: Debug 167/167; Release 165/167 exposed two incomplete-UART-record
  harness races. `uart-record-hardening/` contains exact pre-fix sensitivity.
- `full-attempt2/`: Debug/Release 168/168; UBSan 167/168 exposed an older test's
  transient controller cleanup observation. `fd-observation-hardening/` retains
  unchanged rerun, stronger observer and deliberate held/leaked resource controls.
- `full-attempt3/`: all three headless 169/169 and Debug/Release display passed;
  extra UBSan display reached its test deadline during a forward-progressing
  second cold boot. Only bounded test-mode budgets changed for final attempt4.

Earlier Phase 1A/1B/1C/2A/2B evidence and independent reviews retain their original
identity and attribution. No new results are attributed to earlier reviews.
No tests were rerun merely for PR #5's merge.
