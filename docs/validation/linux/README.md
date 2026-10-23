# Phase 2B evidence index

All records are author execution, separate from independent review. The final
implementation is `5f7fe838d66df7690b8e6f08c152bb381895a8d9`, based on stable
`75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4`. All 148 implementation hashes match
the executed commit and the final source files. A later evidence/handoff commit
does not change those bytes. Use PR #5's exact current head for review.

- [Results report](../../PHASE2B_RESULTS.md): behavior, commands, limits and sanitizer scope.
- [Top-level result](final/results.json): final status, executed source inventory,
  exact orchestration commands and the separate PL-only 91/91 result.
- [Full profile result](final/full/results.json): 138/138 Debug, Release and UBSan,
  all 130 historical names retained, Linux functional/control cases, three GUI
  modes/profile, and reproducible boot asset identities.
- [Dependency receipt](final/full/linux-dependencies.json),
  [kernel config](final/full/linux-kernel.config),
  [deep verification](final/full/linux-dependency-verification.log): verified
  archive pins, kernel/SDK source aggregates, compiler/header/static library
  identities, source reproduction tag/commit, SDK license/source details and
  actual kernel build environment/commands. Companion configure/clean/build
  logs and [integration receipt](final/full/integration-dependencies.json)
  preserve unchanged QEMU/Remote-Port pins and patches.
- Each `final/full/vhdl-{debug,release,ubsan}/` contains `tests.xml`,
  `tests.log`, `configure.log`, `build.log`, CMake cache and compile commands.
  `linux_generated/receipt.json` binds PID1, initramfs, bootshim, both DTBs and
  the kernel. `linux_receipts/` seals the host executables; `arm_receipts/`
  and `arm_generated/` bind the unchanged RTL and its compiled model inputs.
- The profile's `linux/{boot,broken-mmio,broken-irq,lifecycle,gdb}/` directories
  retain guest UART, QEMU, actual RTL bus/IRQ logs, launch arguments, command
  identities/results/timings and child/resource observations. `linux/controls/`
  holds actual mode-ordering/disconnect/slot-reuse and startup rollback/retry
  results. `arm/`, `gdb-repeats/` and `interrupt-measurements.json` retain newly
  executed historical bare-metal checks, with their original timing limits.
- `gui-linux/` contains actual-display SDL/GDB observations, eight screenshots
  and their hashes/profile. `gui-arm/` and `gui-pl-only/` preserve the other
  executed GUI modes. Example: [Release Linux PASS](final/full/vhdl-release/gui-linux/linux-pass.png).
- [Reviewed negative controls](final/full/reviewed-negative-controls/results.json)
  show the existing R1–R3 regressions still reject the original reviewed
  supervisor's specific defects. The new Linux negative controls require
  MMIO_BUS with decode failure, and IRQ_ROUTE with functioning timer/RTL source.
- [PL-only XML](final/pl-tests.xml), `pl-configure.log`, `pl-build.log`,
  `pl-tests.log`, `pl-CMakeCache.txt` and `pl-compile_commands.json` bind a
  separate Debug build with only SystemC/Verilator prefixes and optional targets OFF.
- [Final integrity audit](final/post-validation-audit.json) verifies 2,223
  previously recorded evidence entries, all 148 source hashes against Git,
  preserved history/tag and unchanged historical evidence. The final
  [tool versions](final/post-validation-tool-versions.log) supplement RPM records.
- [Outer integrity inventory](final/evidence-sha256.json) includes the post-run
  audit and nested full-run inventory. `full/evidence-sha256.json` covers the
  complete three-profile run. Inventories exclude rebuildable GHDL `work/`
  caches. Generated binaries/dependencies are excluded from Git.
- [Development attempts](development/README.md) retain failed probes separately;
  they do not certify the final implementation. Raw UART/QMP CRLF and tool
  whitespace are intentionally preserved.

To repeat, explicitly bootstrap as described in `docs/PHASE2B.md`, then run
`python3 scripts/validate_linux.py --output <new-directory>`. The final runner
refuses an existing output directory; keep both failed and successful attempts.
