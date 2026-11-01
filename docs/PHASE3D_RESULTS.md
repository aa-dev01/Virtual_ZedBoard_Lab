# Phase 3D — author execution and manual-use results

Fresh author qualification **passed** in
[`hardening-attempt3`](validation/launch/hardening-attempt3/final-qualification.json). Debug, Release and
UBSan each passed **283/283**, preserving all 267 previous names. Separate PL-only
passed **112/112** (all 97 previous); optional UP/headless I2C passed **44/44 selected**
(all 29 previous I2C names plus 15 launcher checks). All required live launch,
failure, direct-GDB and display gates passed. PR #12 approved head `d485d9fa77db17e0def94e61b5bc059aed8aaebc`
was merged into `stable` as `89da920509f16d22fd43db0ae709687989c7d3c3` with an exact head-SHA guard.
The pre-hardening qualification at checkpoint `a610254e` (281/281) and reviewed head `58a19528` are preserved
in [`full-attempt4`](validation/launch/full-attempt4/results.json) and [`hardening-attempt1/sensitivity.json`](validation/launch/hardening-attempt1/sensitivity.json).

## Baseline and scope

PR11's approved c39a08be6250f6f3d5517721affb5dd6a4dc69ec was merged with an
exact head guard as 588f1994746fcd8d246ff4af300426ab3f3277fd. The approved/merged
tree is a927a66838ddc03fcbce9763e42965554c7a1c50 and all 272 qualified implementation
hashes match. The Phase 1A tag stays 9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52.
These are source/merge checks, not runtime test reruns. Independent focused
Phase 3C audit remains separate from retained author full execution.

The initial Phase 3D milestone was qualified on `feat/lab-launch-workflow` in
[PR12](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/12) (checkpoint
`a610254ef7ac9ab46c2d4b2ab479d48453c00567` binding 279 inputs) before its
hardening follow-up and final approved merge into `stable` (`89da920509f1`).
Later documentation/evidence commits must leave those inputs identical.
New runtime checks below are author execution, not an independent review.

Dependencies retain the existing [core](../dependencies.lock.json),
[desktop](../desktop-dependencies.lock.json), [ARM](../arm-dependencies.lock.json)
and [Linux](../linux-dependencies.lock.json) pins: SystemC 3.0.2, Verilator 5.052,
GHDL 6.0.0, SDL 3.2.28 and ImGui 1.92.6. Exact QEMU/Remote-Port/DT/toolchain
commits, archive/tree hashes and existing patches are in the copied phase2a–2d
dependency receipts. No pin or patch changed for this slice. Host inventory records
GCC 16.1.1, CMake 4.3.0, Ninja 1.13.2 and runner Python 3.14.6; CMake/CTest's
selected Python 3.11 and exact compiler arguments are retained in each build cache.
The launcher uses Python standard-library facilities and the Linux libc pidfd
operation when that Python omits its wrapper.

The foreground launcher starts the existing bench and supervisor, with a private
session socket, finite startup/control deadlines, explicit build/profile identity,
bounded logs/status and cleanup of only its owned processes. Profiles are pl,
bare, linux, dma, smp, spi and i2c. CLI compiled-path metadata avoids guessing or
mixing optional models/firmware. The bench reports first-frame/progress/close facts
and accepts an explicit operator visibility acknowledgement. Worker, supervisor,
RTL, public C ABI and SystemC ownership/time semantics are unchanged. No new
dependency, patch, simulation coordinator, automatic build or download is added.

## Reproduce

Use the [pinned build setup](BUILD.md), [manual quickstart](MANUAL_QUICKSTART.md),
[diagnostics](DESKTOP_DIAGNOSTICS.md) and [native setup guide](NATIVE_FEDORA.md).
The launcher never performs implicit setup:

```bash
python3 scripts/lab.py --build build/launch-release --profile pl
python3 scripts/lab.py --build build/launch-release --profile i2c
python3 scripts/lab.py doctor --build build/launch-release --backend x11 \
  --probe --output build/new-doctor-evidence
python3 scripts/lab.py status /absolute/path/to/session.json
python3 scripts/validate_launch.py --output build/new-launch-evidence --jobs 4
```

The complete entry records every actual configure/build/CTest/display command.
Full configuration enables VHDL/ARM/Linux/DMA/SMP/UART/SPI/I2C/BENCH, with
CMAKE_BUILD_TYPE=Debug or Release and VZLAB_UBSAN=ON only for the UBSan profile.
Separate PL-only uses a core-only dependency prefix with all optional targets OFF.
Optional UP/headless I2C enables VHDL/ARM/Linux/I2C with desktop/SMP/DMA/SPI/UART OFF.
`--focused` and `--skip-gui` are development modes, not completion gates.

## Executed qualification

The actual full command was:

```bash
python3 scripts/validate_launch.py --output docs/validation/launch/full-attempt4 --jobs 4
```

| Configuration | Observed result | Preserved names | CTest wall seconds |
|---|---:|---:|---:|
| Debug, all targets |281/281|267/267|378.40|
| Release, all targets |281/281|267/267|297.47|
| Debug + UBSan, all targets |281/281|267/267|899.00|
| PL-only, core dependency prefix |111/111|97/97|3.97|
| UP/headless I2C, selected I2C/launch cases |43/43|29/29 I2C|103.00|

Every full profile added the same 14 `launch.*` cases: preflight, lifecycle,
supervisor/peer loss, unrelated-session ownership, cancellation, partial startup,
parent death, log limits, foreign first-frame identity, command timeout, display
diagnostics, spawn rollback and report/log I/O failure. Actual child reaping is
asserted. Focused process/pipe seams are labelled and do not manufacture a guest
or simulation success. Potential hangs have process timeouts.

The live addition passed **21 normal profile launches** (all seven per build),
**18 failure workflows** and **nine renderer probes**. Normal launches use the
actual script → controller/supervisor → worker/QEMU/guest path, assert real guest
verdicts, confirmed pause/resume/input/step behavior and owned cleanup. SMP uses
actual direct GDB, checking stopped state, PC/register/instruction data for both
CPU contexts before cleanup. Failure workflows cover GUI loss, supervisor death
with a stopped QEMU, lost-peer cold restart, stopped-GUI control/cancellation,
parent death and partial ARM startup/reaping. Other sessions/sentinels survive.

All **13 existing display workflows** passed: I2C/SPI/UART-SMP-DMA in each profile,
plus Release's original DMA/Linux/bare/PL. They retain **98 screenshots**, actual
GDB receipts and restart/loss/control observations. Across these workflows,
confirmed pause took **31.883–32.455 ms** and the largest observed normal frame gap
was **36.817 ms**. These include GUI polling/rendering and are observations, not
hard platform/interrupt/control bounds. Intentional stopped-GUI cases are separate.
X11 D3D12/AMD, X11 llvmpipe LLVM22.1.8 and Wayland D3D12 each rendered successfully
in every profile. A Wayland probe is not full Wayland/manual qualification.

Development found a log-open failure after creating the second child could
interrupt cleanup with `KeyError('supervisor')`. The unchanged pre-fix method
failed the specific all-owned-processes-reaped assertion. The correction registers
ownership before allocating the log and keeps draining/reaping independent of
log/report I/O. The first incomplete correction and both interrupted full attempts
remain in history/evidence. Final targeted correction and 14/14 focused checks
passed before full qualification. See [attempt attribution](validation/launch/ATTEMPTS.md).

Full-attempt3 passed Debug281/281 and new live launch checks, then the unchanged
legacy I2C GUI smoke hit its stage4 button/GPIO deadline. It remains a failed
attempt. Its cause is unestablished; no deadline/assertion was weakened. A fresh
unchanged targeted rerun passed (including real active-I2C GDB, reboot and loss),
then the complete full-attempt4 passed every gate against the same implementation.
No earlier partial run or saved receipt substitutes for a final live gate.

## Evidence identities

[`qualification-summary.json`](validation/launch/qualification-summary.json)
checks all 279 current implementation hashes, preserved XML name sets, two-context
GDB records and the full runner's original **5,984-entry local evidence seal**.
`full-attempt4/results.json` records exact commands/exit codes/durations and source
checkpoint; profile directories retain compiler/CMake/generated/linked/guest/DT
receipts. Supplementary `optional-build-inputs` retains verified PL/UP receipts,
compiled launch metadata and exact verification commands after the main run.
`gui-observations.json` binds the 13 display result paths and measurements;
`environment.json` retains host versions and optional missing-package observations.

The root [`retained-sha256.json`](validation/launch/retained-sha256.json) seals
published text/image/log records, excluding itself. Compiled binaries/ELF/DTB and
work caches remain ignored and are reproducible from retained inputs/hashes. The
main local seal may include such observed rebuildable files; the retained seal
identifies what was actually published. Historical evidence outside `launch/`
is unchanged. Source/merge integrity is in `source-integrity.json` and `merge.json`.

## Desktop and sanitizer limits

The direct user reply **"Visible and usable; pressed F2"** is recorded separately
in `validation/launch/manual-visibility.json`, with matching report and frozen
`build/launch-dev` preview identities. This establishes current PL/X11 manual
usability, not manual use of every final binary/profile. Final profile rendering,
control, screenshots and GDB have separate author-run records.

The available host is Fedora 44 in WSL2, not native Fedora. Rendering/probe and
window flags are not desktop visibility proof. No global WSL/Windows change,
compositor restart or universal COPY MODE repair is claimed. The earlier symptom's
root cause remains unestablished. A Windows inspection-helper URI failure is
retained separately; no successful Windows tool observation is claimed. Native
Fedora is prepared and explicitly unverified; Wayland/high-DPI/other GPU manual
qualification remains outside demonstrated coverage.

UBSan instruments project C/C++, generated models and locally compiled
Remote-Port/ImGui sources in that profile. Installed SystemC/QEMU/SDL 3, graphics
stack, guest kernel/programs and toolchain are ordinary builds. Python launcher
and harnesses are not sanitizer-instrumented. Existing focused ASan fixtures are
separately identified; this is not full ASan/TSan qualification.

Cold restart loses guest/device state and does not replay old actions. The PTY
remains the existing local single-reader endpoint with its declared bounded loss
policy. SIGKILL cannot perform filesystem cleanup and may leave a stale report /
empty private runtime; parent-death cleanup and stale identity detection do not
turn that into a recoverable live session. A stale GUI frame counter warns and
keeps control independent; it does not prove a hang or force-kill an occluded GUI.
Timing measurements are observed wall durations, not physical or hard latency
bounds. No later milestone is included.

## PR #12 hardening follow-up — current author results

The reviewed PR #12 head `58a19528947f3bd69bb704ccacdcc62cc0d03b65` exposed two
issues. F1 was undefined behavior when SDL returned a null C string for a driver
or window name passed to JSON quoting. F2 leaked an owned pidfd when cleanup
threw after waiting for a child. The corrections add a null-safe C-string
overload and scoped, checked report-file handling, make pidfd close idempotent,
and close every owned child's descriptor in cleanup's `finally` path.

Both fixes have focused regressions, and both regressions were run against the
frozen reviewed implementation: UBSan rejected the null-pointer-to-string-view
call, and the pidfd test failed specifically because ownership remained open.
The corrected focused Debug and UBSan checks passed 4/4 each. See
[`hardening-attempt1/sensitivity.json`](validation/launch/hardening-attempt1/sensitivity.json)
and its frozen reviewed-code fixtures for the before-fix evidence.

Fresh full suites passed **283/283** in Debug, Release and UBSan; all 267 names
from the prior full-suite inventory remain. Separate PL-only passed **112/112**,
including the previous 97 names. Optional UP/headless I2C passed **44/44**,
including the previous 29 I2C names. Debug, Release and UBSan live profile,
failure/restart and display runs passed; this includes real guest execution and
the direct GDB gate. Release's additional DMA, Linux, bare-metal and PL display
workflows passed. The separate PL/UP configurations and actual command records
are in [`hardening-attempt3`](validation/launch/hardening-attempt3/).

Attribution remains author execution. UBSan instruments project C/C++, generated
Verilator models, and locally compiled Remote-Port/ImGui sources. Installed
SystemC, QEMU, SDL3, the graphics stack, guest kernel/programs, Python launcher
and tests, and host toolchain are not UBSan-instrumented. Focused ASan fixtures
are separate; no full ASan/TSan claim is made. WSL X11 D3D12 display workflows
ran, but this does not constitute a new user confirmation that every corrected
profile is visible and usable on the desktop. Native Fedora remains unverified.
PR #12 was approved at head `d485d9fa77db17e0def94e61b5bc059aed8aaebc` and merged into
`stable` as `89da920509f16d22fd43db0ae709687989c7d3c3` (280 bound source inputs at
`6452c7e6275c2cc5043a465e87628028f2366e02`).
