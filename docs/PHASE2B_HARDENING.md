# Phase 2B audit corrections — 23 October 2026

PR #5 reviewed head: `5dd65a739520a4941d07fde2a1e6dd30a1eff8e9`.
Base: `75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4`.
Independent audit verified all 148 implementation hashes and passed 95 selected
headless regressions, while requesting two P2 corrections. Those independent
results are separate from the fresh author executions reported here. PR #5 was
returned to draft before correction and remains unmerged. Additive commits retain
the reviewed revision, original evidence and unchanged Phase 1A baseline tag.

F1: production `ArmPair::collect()` previously trimmed the display tail before
its batch-level verdict search. The supplied split FAIL + 2,048-byte burst
reproduces retained PASS using unchanged reviewed production code and a real
nonblocking pipe. Incremental parsing now precedes eviction; bounded recognition
state spans reads/batches, first failure remains sticky and preserves its first
line, and cold generation startup clears both partial and completed state.
Focused regressions cover every split position, 512/1,024/2,048-byte boundaries,
256 KiB of later output, PASS→FAIL/panic, bounded diagnostics and real QEMU
startup/reaping for generation reset. This focused stream fixture does not claim
firmware or SystemC execution.

F2: the exact reviewed headless/GUI GDB stdin sequences both print their halt
marker with status zero after a nonexistent-target attachment error and missing
registers. The new shared direct-GDB gate only acknowledges after successful
attach, connected remote/stopped-thread checks, PC/CPSR reads and instruction
inspection. GDB publishes a fresh nonce-bound receipt; the parent also requires
a live debugger. Command errors fail with a stage diagnostic. Negative controls
use the actual qualification GDB: missing target must fail at attach without a
receipt/GUI flag, and saved receipts must fail after zero exit or SIGKILL. All
such children are reaped. Actual positive headless and display workflows inspect
a real Linux target; no RSP proxy or SystemC helper-thread entry is introduced.

`validate_linux_hardening.py` compiles the new pipe regression against the exact
reviewed production files in Debug, Release and UBSan variants; all must reject
with `ASSERT split failure survives eviction`. A fixture-only access macro changes
private access, without editing any reviewed file. It also extracts each exact
reviewed GDB stdin f-string via AST, executes it with actual GDB/unavailable
socket, and verifies the new confirmation assertion rejects both false successes.

## Executed validation

Fresh evidence is under `docs/validation/linux/audit-hardening/`:

- `reviewed-reproduction/`: both findings reproduced before production edits,
  with exact reviewed source hashes, commands, raw diagnostics and pipe fixture.
- `focused-1/`: initial seven focused Debug tests and actual-display Linux/GDB
  pass; reviewed-implementation sensitivity also passes. These precede the final
  fixture refinements and are not substituted for the final source-bound run.
- `focused-2/`: final focused rerun (status recorded by its logs/XML).
- Full Debug/Release/UBSan, separate PL-only, GUI/GDB, artifact identities and
  final source hashes will be recorded below after completion.

Historical `docs/validation/linux/final/`, development attempts and earlier phase
records remain unchanged. The old Linux GDB marker gate is known insufficient;
its historical GUI/GDB claims are superseded by the conditional checks here.

## Reproduce

Use a new output destination for every attempt:

```bash
python3 scripts/validate_linux_hardening.py --build build/vhdl-debug \
  --output build/new-pr5-sensitivity
cmake --preset vhdl-debug -DVZLAB_ARM=ON -DVZLAB_BENCH=ON -DVZLAB_LINUX=ON
cmake --build --preset vhdl-debug
VZLAB_LINUX_TEST_OUTPUT="$PWD/build/new-focused-linux" \
  ctest --test-dir build/vhdl-debug -R '^linux\.(console-|gdb)' \
  --output-on-failure -j4 --output-junit build/new-focused.xml
python3 scripts/validate_linux_gui.py --build build/vhdl-debug \
  --output build/new-focused-gui
python3 scripts/validate_linux.py --output build/new-linux-hardening-full
```

No dependency pin, guest/kernel/RTL, public plugin ABI, IPC layout or simulated
time contract changes. UBSan covers rebuilt project host code/generated models,
C11 devices and project-built Remote-Port/bridge sources, including the new
console executable. The retained focused ASan tests exercise R1 control failure
paths; they are not new whole-console/platform ASan qualification. Ordinary
QEMU/SystemC/GHDL/SDL/OpenGL, kernel, bootshim and guest userspace remain outside
project sanitizer coverage. Finite UP/fixed-clock Linux/UIO scope, approximate
Remote-Port timing, cold-state loss and display-platform limits remain unchanged.
