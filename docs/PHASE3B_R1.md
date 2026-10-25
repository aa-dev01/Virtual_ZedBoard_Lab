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
kernel/programs and SDKs are ordinary builds. Results will be recorded after run.
Historical evidence and the baseline tag stay unchanged; no independent re-review
of this correction is claimed.
