# Phase3B R1 — bounded shared bus/pin/error capture

Reviewed PR10 head `d51910a413ba7f7482e730fbc11b9e6ba0da073e`, unchanged base
`2e961a81c1eb71ec639942a3117850ddf17bb417`. The working tree was clean, identities
matched, and the PR was made draft before correction. No merge or Phase3C work.
The v2.1 timing/lifecycle amendment and current instructions govern.

Independent review reproduced unbounded SPI_UNKNOWN growth with the unchanged
evaluate method and controlled inputs:1048576→1230122 bytes after4096 transitions.
That is attributed logging-path evidence, not independent live SystemC/QEMU.

Before production edits, a fresh author regression linked the actual reviewed
production Router/Engine with the real compiled RTL and public device host.
A real resolved MISO net alternated X/Z after retirement of its external device;
4096 failed bytes grew capture to1202458 bytes. The midpoint was1101595 bytes;
65 known-input recovery bytes and a real SystemC pause/resume completed before
the specific quota assertion failed. Below-quota diagnostic/pin/BUS records were
also asserted. This is real SystemC adapter execution, without QEMU; it is distinct
from the independent logging-path reproduction. Raw commands, identities and
observations remain in `docs/validation/spi/r1/reproduction-attempt1/`.

## Corrected policy

One shared helper owns admission for every writer into the session's bus evidence
stream: BUS, SPI pins, SPI_UNKNOWN, IRQ, RESET and DMA rows. A fresh owned stream
has a strict1048576-byte TOTAL cap, including one fixed
`TRACE_TRUNCATED byte_limit=1048576` notice and newline. Space for that notice is
reserved; only complete rows are admitted. The first row that cannot fit is
dropped, the notice is appended once, and that stream retires all later writers.
Retirement is per stream, shared across producers; disabled/closed/bad streams
are inert. Formatting is skipped after retirement. All writes remain owner-thread.

Production streams start empty and are not externally modified or reopened.
An externally prefilled full stream is never grown to append a notice; there may
be no space to insert one. The production fresh-stream guarantee ensures the
terminal notice fits. No log rotation, disk replay or capture expansion is added.
Normal formatting/IO failure does not acknowledge, repair or alter a transaction.
Controller ERROR2, ACK/reset/retry, readback, clocks and control semantics remain
unchanged. stderr reporting is unchanged and separate from the shared evidence
file; existing supervisor diagnostic retention remains independently bounded.

## Regressions and qualification

`spi.capture-quota` performs4096 actual X/Z sample failures,65 successful recovery
bytes, full register/error/count assertions, mid-burst owner pause/resume and
post-saturation recovery. It checks useful below-quota diagnostics, actual quota
crossing, strict final size, one terminal notice and no later growth.
`spi.detect-reviewed-capture` runs the same fixture with the byte-for-byte frozen
reviewed Engine, not an injected stub; it must fail the specific quota assertion.
`spi.capture-policy` checks exact fit, reserved notice, repeated retirement,
independent streams and disabled/closed/already-full streams. Tests have process
timeouts. These new fixtures are fresh project tests, not historical experiments.

Reproduce into fresh directories:

```bash
python3 scripts/validate_spi_r1.py --focused --skip-gui \
  --output docs/validation/spi/r1/new-focused-attempt
python3 scripts/validate_spi_r1.py \
  --output docs/validation/spi/r1/new-full-attempt
```

The full entry preserves all233 reviewed test names and all97 PL-only names,
rebuilds Debug/Release/UBSan and reruns live SPI and existing SMP/DMA/UART/direct
GDB/display paths. Project C/C++, generated models, devices and locally compiled
RP/ImGui are instrumented in UBSan; installed SystemC/QEMU/SDL/graphics, guest
kernel/programs and SDKs are ordinary builds. The completed results below bind exact implementation and artifact identities.
Historical evidence and the baseline tag stay unchanged; no independent re-review
of this correction is claimed.

## Completed fresh author results

Implementation checkpoint `b3de38da99b7611a3693c43fc6534384355ac71b`;250 implementation
inputs. Later handoff/evidence commits have the same implementation bytes.
Commands actually executed, each with a fresh output directory:

```bash
python3 scripts/validate_spi_r1.py --focused --skip-gui \
  --profiles debug release ubsan --output docs/validation/spi/r1/focused-attempt1
python3 scripts/validate_spi_r1.py --output docs/validation/spi/r1/full-attempt1
```

Focused results:20/20 in each profile, including actual capture stress, frozen
reviewed-source sensitivity, exact-boundary policy and related SPI/DMA/ARM checks.
Full results:

| Profile | Tests | Reviewed names retained | Corrected capture | Reviewed-source control | SPI GUI pause |
|---|---:|---:|---:|---:|---:|
| debug |236/236|233/233|1048559 bytes|1202458 bytes; specific failure caught|32.20ms|
| release |236/236|233/233|1048559 bytes|1202458 bytes; specific failure caught|32.24ms|
| ubsan |236/236|233/233|1048559 bytes|1202458 bytes; specific failure caught|32.09ms|

Separate PL-only:97/97 with every baseline name preserved and optional ARM/Linux/
DMA/SMP/SPI/UART/VHDL/desktop OFF. All required commands completed successfully;
no environment-blocked gate is counted as passing. Results retain exact CMake,
build, CTest, dependency verification and GUI commands, per-test logs and XML.

In every full profile the new fixture observed4096 burst failures (plus one
below-quota preflight failure),65 real known-MISO recovery bytes, owner pause/
resume, useful below-quota BUS/SPI/SPI_UNKNOWN output and stable1048559-byte
capture across2048 further failures and final recovery after truncation. Exactly
one terminal notice remained. Controller ERROR2/ACK clearing, count correctness,
CS release, RX=255 recovery and bounded MMIO completion were asserted before
checking file size. The frozen reviewed Engine fails the intended quota assertion
in all profiles, after the same functional checks; a timeout is not a detection.
Exact-fit unit checks reach1048576 bytes including the notice, and show independent
stream budgets, disabled/closed streams and no growth of an externally full file.

Actual display SPI and existing SMP/DMA/UART/PTY/two-context-GDB paths were rerun
in all profiles; Release also reran original DMA/Linux/bare/PL display workflows.
The single-core active-SPI GDB receipt proves a stopped target with inspected
registers/PC and actual worker BUSY. The existing SMP two-context gate is a separate
live execution. GUI capture files passed the new limit and at least two complete
SPI boot/verification sessions per profile operated after truncation, with real
pause/restart/peer-loss controls still working. Raw screenshots, frame/control
measurements, stopped-target receipts and bounded bus logs remain per profile.
Backend: actual X11/WSLg, SDL3.2.28/ImGui1.92.6, OpenGL4.6 Mesa26.2.5 D3D12 AMD
(requested minimum3.3). No manual/Wayland/high-DPI/other-driver validation is claimed.

[Full results](validation/spi/r1/full-attempt1/results.json) bind250 source hashes,
all233 required names,97 PL-only names, dependencies and exact commands.
[Integrity](validation/spi/r1/integrity-attempt1.json) verifies250/250 current
source/Git identities, the reviewed243-file inventory against d51910a4, frozen
Engine identity, guest/model/plugin/test artifacts, bounded production captures,
GUI saturation, unchanged historical evidence and the baseline tag. Prior contract
hashes remain bound to their reviewed commit; current handoff documents contain
this correction. The new evidence manifest inventories retained correction files
without altering old manifests. Rebuilt binaries are untracked; hashes/commands
remain for independent reconstruction. Guest ELF/initramfs and DTBs are identical
across profiles. HDL, public ABI, IPC layout and all dependency pins/patches are
unchanged. No new emulator backend or implementation phase was introduced.

All new execution is author validation, not independent re-review. UBSan covers
project code, generated models, C devices and locally built RP/ImGui; ordinary
installed SystemC/QEMU/SDL/graphics, guest/kernel/firmware and SDKs are excluded.
The reproduction/adapter regression does not claim QEMU execution; live QEMU and
display/GDB checks are separately recorded in the full run.

Remaining limits: one fresh owner-thread stream per session, whole-row loss after
quota, no rotation/reopen/external writer support, and no persistence or arbitrary
SPI-chip/HDL/timing qualification. stdout/stderr and UART observation retain their
separate existing supervisor quotas; no controller diagnostics are conditioned on
capture availability. Independent closure of R1 is pending. PR10 stays unmerged;
Phase3C remains deferred.
