# Phase3C attempt attribution

All execution in this directory is author execution, separate from the independent
review of Phase3B. `merge.json` records the guarded PR10 merge/tree/all250 hashes;
no tests were rerun merely to merge. Historical evidence elsewhere is preserved.

- Synthesis attempt1: initial fresh GHDL synthesis succeeded; later RTL inputs
  changed and are bound separately by each qualified build's receipts.
- Configure attempt1: execution disappeared; log ends abruptly/NUL padding.
  Attempt2 rejected a malformed generated GHDL work library. Neither is a build
  or test pass. Attempt3 used a fresh ignored build directory and succeeded.
- Adapter attempt1:10/11; cancellation test delay1000ns outlasted the default
  short byte. The fixture now uses divider16 to establish active cancellation.
  No production cancellation result was weakened.
- Development live1: actual single-core QEMU/Linux/MMIO/VHDL/resolver/public-C11
  device readback passed against the then-current build. This predates the final
  inventory and does not replace complete qualification.
- Focused attempt1:29/30; actual single/SMP guest, GDB, lifecycle, corruption,
  adapter and mutant checks passed. Native baseline comparison found16 fields
  different in row0 of the all-one model, before a real reset assertion event.
  The probe now establishes inactive reset before asserting it, matching the
  production cold setup. No observation was masked/wildcarded.
- Focused attempt2:24/24 adapter/native/compiled/public-boundary/provenance checks.
  All19 observed outputs compare after explicit reset, with zero/one/16 seeds;
  all four native and compiled timing/output mutants hit their intended checks.
- Full attempt1: interrupted build, not a completed suite. The runner was absent
  after an observed new WSL kernel boot; its NUL-padded abrupt log is retained
  verbatim. The cause of the restart is not established. `interruption.json`
  records the observation. No interrupted check is counted as passing.
- Full attempt2: fresh directory and build after the SMP-only test registration
  gate correction, reduced build concurrency. Consult its `results.json` and XML
  for final outcomes; running/incomplete/failed status is not a pass.

The new CMake gate changes no RTL/plugin implementation; it avoids registering a
--smp debugger test when the optional SMP target is disabled. Full qualification
uses an unchanged source inventory throughout each accepted attempt.

- Optional UP/headless attempt1: rejected configuration because ARM requires
  VZLAB_VHDL=ON; this was an incorrect validation command, not a build defect.
  Attempt2 enabled the required path with desktop/SMP/DMA/SPI/UART disabled;
  build and all29 applicable I2C tests passed, including real guest/GDB/lifecycle.
  Its name inventory proves that the two SMP cases are absent.
