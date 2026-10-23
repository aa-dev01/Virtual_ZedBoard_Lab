# PR #5 audit hardening evidence

See [the correction report](../../../PHASE2B_HARDENING.md) and
[the governing contract](../../../PHASE2B.md). These are fresh author executions;
independent review's 148 matching hashes / 95 selected passing tests are separate.
The unchanged original Phase 2B evidence remains in `../final/`.

`reviewed-reproduction/` contains the first reproductions at exact reviewed
`5dd65a739520a4941d07fde2a1e6dd30a1eff8e9`, before production edits. F1 executes
unchanged reviewed `collect()` with a real nonblocking pipe; only fixture header
access uses a macro. F2 executes the same original stdin commands with real GDB,
recording attachment/register errors followed by a falsely accepted marker and
zero exit status. These are expected defect observations, not corrected passes.

`focused-1/` and `focused-2/` preserve separate focused attempts and actual-display
Linux/GDB runs. Each new GDB run retains `probe.gdb`, executable hash/version,
conditional `stopped.json` (only on successful inspection), raw `gdb.log` and
`cleanup.json`. Missing-target runs require stage `attach` failure and no receipt
or GUI confirmation. Premature-exit runs retain old receipts and prove they are
rejected after both status-zero exit and SIGKILL.

`final/results.json` binds executed `595e7cd2ae5d7f9cd3e94e7f682fca599f811a69`
with 152 source hashes and separate PL-only **91/91**. `final/full/results.json`
records **144/144** each Debug/Release/UBSan, all 138 reviewed names retained,
and actual-display PL-only, bare-metal and Linux workflows in every profile.
Each profile contains XML/commands/build receipts, guest UART/bus evidence,
`linux/gdb*/` and `gui-linux/debugger/` stopped receipts and cleanup records.
`linux/gdb-unavailable/` must contain an attach-stage failure and no stopped
receipt; `linux/gdb-premature-exit/` records rejection after zero exit and kill.

`final/reviewed-pr5-negative-controls/` retains exact reviewed-source identities
and specific F1/F2 sensitivity in all required variants. The historical R1–R3
sensitivity rerun is in `final/full/reviewed-negative-controls/`.
`final/post-validation-audit.json` verifies both current and original evidence,
152 current/148 reviewed source hashes, 15 inspected Linux stops with cleanup,
unchanged guest/dependency artifacts, reviewed ancestry and baseline tag.
The new console executable's three hashes and the actual GDB binary identity
are explicit. `final/post-validation-tools.log` supplements the host package and
dependency records. Inventories cover raw observations, scripts and screenshots.
The root inventory also covers the initial reproductions and focused attempts.
No dependencies, executable binaries or DTBs belong here.
