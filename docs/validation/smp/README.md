# Phase 2D author evidence

This directory records author execution on Fedora WSL, not independent review.
PR #7's focused independent approval applies to its named head only; no new
independent approval is implied by this work. `merge.json` and
`integrity-attempt1/merged-source-inventory.json` establish the exact merge tree
and 190 reviewed hashes without representing a simulation rerun for the merge.
Historical evidence elsewhere remains unchanged.

- `feasibility-attempt1/` and `feasibility-attempt2/`: failed CPU1 IRQ probe,
  including the GIC priority/security trace; never counted as passes.
- `feasibility-attempt3/`: explicit PSCI/real-RTL/shared-memory/GIC probe,
  omitted-release assertion and actual MTTCG+icount rejection.
- `feasibility-attempt4/`: unsuitable libc online-count check after affinity.
- `feasibility-attempt5/` and `feasibility-attempt6/`: timer/sleep probe failed;
  ENOSYS diagnosed and retained before enabling legacy time ABI in the new kernel.
- `feasibility-attempt7/`: actual two-online Linux, pin/getcpu, timer and UIO path.
- `concurrent-attempt1/`: strict compiler warning failed the image build.
- `concurrent-attempt2/`: direct real worker/QEMU concurrent Linux experiment;
  its executed helper, images receipt, UART and bus records are retained.
- `production-attempt1/`: initial integration build logs, including provenance
  guard rejection during active input edits. `production-attempt2/` records the
  first successful production supervisor boot/status and its actual guest UART.
- `focused-attempt1/`: mixed development attempt, including stale-input seal
  rejection, signed CPSR rejection and a GDB connection attempted while QEMU was
  process-paused. Failed runs remain failures. Diagnostic rerun is separate.
- `focused-attempt2/`: 10/10 focused tests after corrections; target count rejects
  a real single-CPU QEMU. `focused-attempt3/`: 11/11 including pending shutdown.
- `gui-attempt1/`: incomplete display smoke stopped before guest start because
  the test argument did not select mode3. `gui-attempt2/`: seven successful actual
  display stages with strict two-context GDB and pending DMA.
- `full-attempt1/`: final source-bound complete qualification entry point. Read
  `results.json` for status, commands, attribution, counts, scope and 209 inputs;
  each profile retains JUnit, separate old/new test output, image/netlist receipts,
  compile commands, GDB scripts/receipts/cleanup and actual-display PNG/logs.
- `integrity-attempt1/`: integration source inspection, full original Linux/SDK
  source verification, full single/SMP driver-overlay kernel source trees, tool
  identities and merge Git-blob identity checks. The harmless SDK wrapper version
  probe correction is documented separately; production invocation was unchanged.

`development-evidence-sha256.json` seals the earlier development set.
The full runner seals its own attempt; final `evidence-sha256.json` seals the
complete retained Phase 2D set. ELF/DTB binaries and native work caches are not
committed; receipts identify them and exact commands reproduce them. PNGs are
actual WSLg/X11/D3D12 execution evidence, not generated mockups. Timing numbers
are host observations and approximate co-simulation measurements, not hardware
latency, bandwidth or physical cache-coherency qualification.
