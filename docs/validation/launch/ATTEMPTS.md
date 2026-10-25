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
