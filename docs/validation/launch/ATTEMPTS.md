# Phase 3D attempt attribution

PR11 merge/source checks are in merge.json; no tests were rerun merely to merge.
New runtime execution is author execution, distinct from independent Phase 3C
focused review. The direct human PL visibility reply is separately retained in
manual-visibility.json with frozen preview binary identities.

- Build attempt1 rejected misleading C++ indentation under -Werror; no runtime
  pass. Subsequent build completed with an explicit separate statement.
- Focused attempt1:1/9. CTest's Python3.11 build omitted os.pidfd_open, although
  this kernel/libc support pidfds. The same libc operation now supplies the
  missing Python wrapper; no weaker process identity fallback was introduced.
- Focused attempt2:8/9. Negative session-loss status -32 did not match an unsigned
  parser, so a recoverable lost session was misreported as unavailable status.
  The production parser now retains signed outcomes; live loss/restart passes.
- Focused attempt3:12/12; three actual display probes rendered and a real PL
  launch/cleanup passed. Focused attempt4:14/14 including initial I/O seams.
- First all-profile live attempt reached PL/bare/Linux/DMA PASS, but its SMP GUI
  closed normally before the guest verdict. The run is incomplete, not a pass;
  its cause is not established. The later bench report records close-event reason.
- Focused attempt5:14/14. Live profiles attempt2 passed all seven real profiles,
  window close, actual guest verdicts and dual-context direct GDB. Live failures
  attempt1 passed GUI/supervisor loss, lost-peer restart, stalled-GUI cancellation,
  paired parent-death and partial ARM setup/reaping. These are development checks
  before the final I/O cleanup correction, not substitutes for full gates.
- The unchanged a051cbaa cleanup method was then exercised with a log-open
  failure after a second child existed. KeyError('supervisor') stopped cleanup;
  the specific all-owned-processes-reaped assertion failed, leaving the first
  child unreaped. The focused reproducer explicitly killed/reaped only its own
  remainder. Its source identity and observed output are preserved.
- Full attempt1 was intentionally interrupted for that correction. The first
  correction's focused report-io test still failed because ownership metadata was
  registered too late. The shell command advanced despite that failure; full
  attempt2 was stopped and marked interrupted. Neither is a complete pass.
- Final correction registers ownership before log allocation, tolerates log I/O
  during draining and keeps reaping independent of report writing. The focused
  correction and all 14 checks in focused attempt6 pass, including unread-log
  failure and log-write failure. History and the earlier commits are preserved.
- Full attempt3: Debug281/281 and all seven real launch profiles, six failure
  workflows and three display probes passed. The unchanged legacy I2C GUI smoke
  then timed out at stage4 waiting for button/GPIO, after guest PASS and switch
  GPIO. This is a failed full attempt, not a completed display gate. No root cause
  is established; production code/timeouts/assertions were not changed for it.
- Unchanged gui-i2c-recheck-attempt1 passed all eight screenshots, actual active
  I2C GDB halt, confirmed32.743ms pause, cold reboot, peer loss and shutdown. A
  read-only second status client retained selected observations. This targeted
  recheck does not replace complete source-bound profile qualification.
- Full attempt4 passed 281/281 in Debug, Release and UBSan,111/111 PL-only and
  43/43 selected optional UP/headless I2C. All preserved name sets, seven launches,
  six failure workflows, three rendering probes per profile and all 13 existing
  actual-display/GDB workflows pass. All279 implementation hashes remain frozen.
  This complete run, rather than earlier partial runs, establishes final gates.

Some focused fixtures invoke Run primitives and intentionally leave raw session
records at preflight. Their successful assertions establish process reaping or
protocol rejection, not successful simulation/desktop readiness. Real normal
launch/guest/window records are retained separately. Untrappable SIGKILL can leave
a stale record and empty runtime; parent-death tests remove only their own runtime
after independently confirmed reaping. No unrelated/user/agent sessions are owned.

## PR #12 hardening attempts

- `hardening-attempt1` reproduced both reviewed defects against the frozen
  `58a19528947f3bd69bb704ccacdcc62cc0d03b65` source. The null SDL C-string case
  fails under UBSan; the old launcher fails the specific pidfd ownership
  assertion. After the fixes, focused Debug and UBSan passed 4/4 each.
- `hardening-attempt2` ran full Debug and Release qualification, each 283/283,
  with all 267 old names and its live launch/failure/display/GDB workflows.
  UBSan configured and built. The runner session ended before it recorded the
  remaining steps, so its result is explicitly marked `interrupted-followup`;
  its partial logs are preserved. A ccache symlink in the default `PATH` also
  caused an initial CMake reconfigure failure because a toolchain receipt names
  the real compiler path. Using the same system `PATH` without the ccache
  wrapper allowed verification/build to proceed; dependency receipts were not
  changed.
- The UBSan CTest suite was then run to completion: 283/283 passed in 812.25 s.
  Its JUnit report and CTest `LastTest.log` are retained under
  `hardening-attempt3/ubsan`. CTest resolved the relative JUnit path under the
  build directory; the emitted XML and log were copied into the evidence tree.
- `hardening-attempt3` completed UBSan live checks: all seven profiles, six
  failure/restart workflows, three renderer probes, and I2C, SPI, and the
  two-CPU UART/GDB display workflows passed. The two CPU contexts were inspected
  through the strict direct-GDB gate. PL-only passed 112/112, and optional
  UP/headless I2C passed 44/44. Prior 267 full, 97 PL-only and 29 optional I2C
  names remain. `final-qualification.json` combines these with the Debug/Release
  run records while preserving each attempt's attribution.

All hardening runs are author execution, not independent validation. The old
focused sensitivity results and interrupted attempt are retained, not rewritten
as passes. The full Debug/Release/UBSan and separate headless runs all record
the same 280 implementation-input SHA-256 values, matching the committed fix.
See
`hardening-attempt3/live-results.json`, `headless/results.json`, the UBSan XML
and CTest log for actual commands and artifacts.
