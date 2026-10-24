# Phase 3A author execution evidence

All new test/display execution here is author-run. Independent Phase 2D review
checked source identities, selected retained evidence and focused host/script
behavior; it did not rerun the full suites/live SMP/GDB/GUI. `merge.json` and
`integrity-attempt1/merge-source-check.json` verify exact PR #8 merge/tree/209
hashes. The merge was not represented as a new simulation execution.

Historical Phase 1/2 records remain unchanged. New attempts are separate:

- `build-attempt1`: strict warning failure in the first PTY implementation.
- `build-attempt2`: successful initial transport/guest build.
- `focused-attempt1`: real binary UART traffic exposed raw bytes in a text
  status diagnostic; host capacity assertion also needed to account for Linux
  asynchronous PTY buffering. Burst end-marker recording exhausted a shared
  UART/QEMU diagnostic quota. Failed runs remain failures. Available executed
  guest inputs/receipt are retained; these early attempts are not claimed to
  have a complete final-host artifact seal.
- `focused-attempt2`:16/17 passed; the remaining quota failure confirmed that
  verbose IRQ diagnostics exhausted the combined capture budget. Parsing and
  mirror traffic continued, but this was not counted as successful acceptance.
- `focused-attempt3`:17/17 passed after binary-safe display and independent
  bounded capture quotas. `gui-attempt1` passed actual display/SMP/DMA/two-context
  GDB with a concurrent PTY reader observing both successful cold boots.
- `focused-attempt4`:17/18 passed; the new live128-packet saturation test caught
  a late Linux informational printk interleaving its binary response. UART bytes
  were faithfully transported. The fixture subsequently set console loglevel4,
  retaining kernel errors/panics and leaving ordinary project guests unchanged.
- `focused-attempt5`:18/18 focused gates passed, including4KiB paused input
  capacity,128 ordered packets/34048 queued bytes and post-resume data checks.
  Before full qualification, the original170-byte bare-metal verdict projection
  was restored; the full source-bound run qualifies that compatibility change.
- `full-attempt1`: complete fresh Debug/Release/UBSan, all191 previous names,
  optional PTY in existing Linux/DMA/SMP sessions, real guest/bare-metal UART,
  original DMA/cancellation, actual-display/two-context GDB and separate PL-only.
  Read `results.json` for authoritative status and exact command/coverage scope.
- `integrity-attempt1`: fresh integration/SDK/source verification, actual QEMU
  UART source inspection, tool identities and immutable merge Git-blob checks.

`development-evidence-sha256.json` seals development records, and the full runner
seals its own attempt. The final top-level seal covers the retained new evidence.
Only final qualification is bound to the complete committed implementation and
host/guest/generated-artifact inventories. ELF/DTB files and rebuildable work
libraries are ignored; receipts/commands identify and reproduce them. PNGs and
PTY byte recordings are actual display/transport execution, not mockups. A
terminal output mirror is explicitly lossy under pressure; status/receipts make
that loss visible independently of primary console observation and verdicts.
