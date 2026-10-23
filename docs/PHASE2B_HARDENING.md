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
- `focused-2/`: final focused Debug rerun **7/7**, plus actual-display Linux/GDB;
  source/host hashes, commands and screenshots are retained.
- `final/`: full source-bound run below, including new reviewed-implementation
  sensitivity, all old gates, separate PL-only and actual-display workflows.

Executed implementation commit: `595e7cd2ae5d7f9cd3e94e7f682fca599f811a69`.
All **152** source hashes match this Git tree and the final review implementation.
The evidence/handoff commit changes no listed implementation bytes; use the full
PR head in its description for independent re-review.

| Profile | Full CTest | Reviewed names retained | Linux GUI GDB-held pause confirmation | Max Linux GUI frame gap |
|---|---:|---:|---:|---:|
| vhdl-debug | 144/144 | 138/138 | 32.200 ms | 22.965 ms |
| vhdl-release | 144/144 | 138/138 | 32.161 ms | 30.996 ms |
| vhdl-ubsan | 144/144 | 138/138 | 32.232 ms | 22.999 ms |

All suites have zero failures/skips. The six additions are
`linux.console-{burst,split-markers,sticky,generation-reset}`,
`linux.gdb-unavailable` and `linux.gdb-premature-exit`. Existing `linux.gdb`
keeps its name and now uses the strict receipt. Separate core-prefix PL-only
Debug passes **91/91**, with ARM/Linux/VHDL/desktop OFF.

Actual-display **PL-only, bare-metal ARM and Linux** workflows pass in every
profile on WSLg X11 / Mesa26.2.5 / D3D12 AMD Radeon. Linux exercises real guest
UIO/RTL controls/LEDs/IRQs, conditional stopped-target inspection, owner-confirmed
pause, held-debugger cold restart, peer loss and shutdown. Eight Linux screenshots
per profile and the GDB command files/receipts/cleanup records are retained.
The new receipt proof applies to the Linux gates corrected here; historical
bare-metal checks were rerun without changing their gates. Wayland/high DPI,
other GPUs, source-level guest debugging and hard real-time bounds are unqualified.
The timing columns are wall observations including render/event/confirmation
frames, not an IRQ-latency or synchronization-quantum guarantee.

There are **five successful inspected Linux stops/profile**: two existing GDB
lifecycle stops, two used to test stale receipts after debugger exit, and one
actual-display stop. All 15 carry stopped remote thread, PC/CPSR and instruction
records; their debugger children are reaped. In every profile the unavailable
target exits **1** at stage **attach**, creates no stopped receipt or GUI flag,
and is reaped. Both a saved receipt after exit **0** and one after SIGKILL are
rejected before confirmation. No marker-string-only or exit-code-only success
criterion remains in either Linux gate.

`final/reviewed-pr5-negative-controls/` rechecks F1 specifically against reviewed
production sources compiled in Debug/Release/UBSan; each exits with the new
split-failure assertion. Both exact reviewed GDB stdin sequences produce false
markers after actual attachment/register errors and exit zero; the shared new
negative assertion rejects each. No unrelated timeout counts as sensitivity.
The older R1–R3 reviewed-binary negative controls and all 138 original names also
pass/remain present. No correction qualification attempt failed; expected defect
reproductions/rejections are kept separately from corrected passing runs.

The final audit verifies 152 executed source hashes, the 148 original hashes
against the reviewed Git tree, 2,447 new-run and 2,225 original-run integrity
entries (nested inventories overlap), and all successful receipt/cleanup records.
Original guest/initramfs/bootshim/DTB artifacts and both dependency receipts match
prior Phase 2B evidence exactly. Kernel/SDK/QEMU pins and patches are unchanged.
Host executable/model/build identities live under each profile's receipts; the
new console test executable is explicitly hashed too.

| Console executable | SHA-256 |
|---|---|
| vhdl-debug | `859c855c5235658c867fc5033cf84fae44e9ca10c55f6a8e285609a515e3a70d` |
| vhdl-release | `e210c7ca1a299b37dcb9500cc135c383977f73fa195cd929ececfa49551a1884` |
| vhdl-ubsan | `7fd38cc58d2aaf8d0cb99785ab3cdd3167a4f94d8dae65ada1401365f88197be` |

Actual qualification GDB is `/usr/libexec/gdb`, GNU GDB Fedora **17.2-2.fc44**,
SHA-256 `f65a5802ae79706b3eeff45aaefb53581ccfa0b30d06530ee3831dba235f27a8`.
Its Python support is required by these strict qualification scripts; other GDB
versions/configurations are not claimed qualified. The invocations and script
bytes, nonces, receipt PCs/instructions and exit/cleanup diagnostics are preserved.


Historical `docs/validation/linux/final/`, development attempts and earlier phase
records remain unchanged. The old Linux GDB marker gate is known insufficient;
its historical GUI/GDB claims are superseded by the conditional checks here.

## Reproduce

The final commands actually executed included:

```bash
cmake --preset vhdl-debug -DVZLAB_ARM=ON -DVZLAB_BENCH=ON -DVZLAB_LINUX=ON
cmake --build --preset vhdl-debug
VZLAB_LINUX_TEST_OUTPUT="$PWD/docs/validation/linux/audit-hardening/focused-2/tests" \
  ctest --test-dir build/vhdl-debug -R '^linux\.(console-|gdb)' \
  --output-on-failure -j4 \
  --output-junit "$PWD/docs/validation/linux/audit-hardening/focused-2/tests.xml"
python3 scripts/validate_linux_gui.py --build build/vhdl-debug \
  --output docs/validation/linux/audit-hardening/focused-2/gui
python3 scripts/validate_linux.py --output docs/validation/linux/audit-hardening/final
```

The full runner records every nested command, including reviewed PR #5 sensitivity,
configure/build/CTest per profile, strict Linux and other display checks, retained
R1–R3 sensitivity and separate PL-only configure/build/CTest. It verifies the
complete pinned kernel/SDK source trees; no dependency rebuild/download was needed.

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
GDB/Python/QEMU/SystemC/GHDL/SDL/OpenGL, kernel, bootshim and guest userspace remain outside
project sanitizer coverage. Finite UP/fixed-clock Linux/UIO scope, approximate
Remote-Port timing, cold-state loss and display-platform limits remain unchanged.

No required gate remains blocked. The production stream recognizer retains a
20-byte suffix and at most 170 printable characters of the first failure line;
raw display tails remain 2 KiB and optional logs remain capped. It does not
certify arbitrary console JSON or unread bytes after process loss. A GDB receipt
proves the inspected stop on that process, not ongoing execution or a new
platform generation. Cold restart loses guest RAM/state; no new milestone,
checkpoint/replay, DMA/SMP/networking/dynamic-clock or arbitrary-board support
is introduced. All results above are author execution awaiting independent review.
