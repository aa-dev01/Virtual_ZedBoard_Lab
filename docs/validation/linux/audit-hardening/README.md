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

Final full-run identity, source manifests and results are added after required
validation completes. No dependencies, executable binaries or DTBs belong here.
