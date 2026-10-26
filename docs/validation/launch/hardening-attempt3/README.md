# PR #12 hardening — final qualification record

This record combines independent attempts because the original orchestration
process ended before its final steps. It does not recast an interrupted run as a
single successful run.

- `../hardening-attempt2/results.json`: full Debug and Release each passed
  283/283 and completed profile/failure/display/GDB workflows. The same run's
  UBSan configure/build completed, but the orchestration stopped before recording
  its suite. The attempt is retained as `interrupted-followup`.
- `ubsan/ctest-result.json`, `tests.xml`, and `LastTest.log`: a separate full
  UBSan CTest run passed 283/283 in 812.25 seconds.
- `live-results.json`: fresh UBSan live checks passed across all seven launcher
  profiles, six failure/restart workflows, three renderer probes and the I2C,
  SPI and two-CPU UART/GDB display workflows. GDB inspected both stopped CPU
  contexts.
- `headless/results.json`: the separate PL-only profile passed 112/112; optional
  UP/headless I2C passed 44/44.
- `../hardening-attempt1/sensitivity.json`: the null SDL string and pidfd leak
  regressions both failed specifically against the frozen reviewed source.

The previous inventories remain intact: 267 full-suite names, 97 PL-only names,
and 29 optional I2C names. Every full and headless run records the same 280
implementation-input hashes, which match the implementation commit listed in
`final-qualification.json`. `build-artifacts.json` binds executable/model,
firmware/device-tree receipts and build-provenance artifacts. Per-attempt and
root SHA-256 manifests cover the retained logs, XML, result JSON and screenshots.

All new execution here is author-run evidence, separate from independent review.
The WSL X11 display workflows and strict direct-GDB gate were run. UBSan covers
project C/C++, generated Verilator models and locally compiled Remote-Port/ImGui
sources; installed SystemC/QEMU/SDL3, graphics drivers, guest code, Python and
host tools are not instrumented. Native Fedora remains unverified. PR #12 stays
unmerged for independent re-review.
