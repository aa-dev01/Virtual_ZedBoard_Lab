# Phase3C author qualification — 25 October 2026

PR10 merged exact approved `48043e1061a80bf813c30f08d28f85ea64012462` as
`fca5cef9042fdb0af5b79a8970933a9d3717dd7d`, from expected stable
`2e961a81c1eb71ec639942a3117850ddf17bb417`. The merged tree is identical and
all250 implementation hashes match; the Phase1A tag/history/old evidence remain.
No tests were rerun merely for merge. Independent Phase3B source, focused-host
and selected-evidence review is distinct from retained author full execution.

Phase3C is on `feat/i2c-device-plugin` in [PR11](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/11),
left unmerged for independent review. The tested implementation checkpoint is
`afb4d6063b519c9b876f131385b4ccd7d5e1aebc`; subsequent evidence/docs commits
preserve all272 implementation hashes. Obtain the exact current review head
with `git rev-parse HEAD` or PR metadata, and verify the source inventory.
This report is new **author execution**, not a new independent review.

## Demonstrated implementation

The real path is guest Linux/UIO → existing QEMU/Remote-Port and reset-qualified
AXI-Lite bridge → generated VHDL controller → central resolved SCL/SDA → a strict
public C11 register device → controller RX → independently checked guest bytes.
No host-side register-response/data shortcut is used. The guest verifies the
entire32-register bank, read-only guards, three rounds of16 writable bytes,
sequential ACK continuation/final NACK, last-register/no-wrap behavior, rejection
and exact completed-byte counts. Both single-core and SMP kernels execute it.

[PHASE3C.md](PHASE3C.md) defines the bounded byte command/register map at
0x43c30000, seven-bit device0x52, START/repeated START/STOP/ACK/NACK,500ns simulated
ACK-slot stretching, whole-command timeout, X/contention diagnostics, and reset/
cancel recovery. Both lines have explicit input/output/enable; output is always0,
enable pulls low, and actual resolved high admits sampling. Reset/cancel uses an
explicit project RTL device-reset sideband to discard incomplete frames/timers,
preserving acknowledged bank writes. Cold restart initializes fresh state.

The unchanged public ABI and host validate C11 plugin handles/rights and stage
callback effects. The bench shows status/count/resolved four-state SCL/SDA. IPC8
keeps the same layout sizes and requires matching peers. New capture rows use the
corrected shared strict1MiB budget including its one reserved notice. Existing
SPI/UART/DMA/SMP profiles and PL-only operation remain intact.

## Actual results

| Configuration | Result | Preserved previous names |
|---|---:|---:|
| Debug, all optional targets |267/267|236/236|
| Release, all optional targets |267/267|236/236|
| UBSan, all optional targets |267/267|236/236|
| Separate PL-only, core dependency prefix |97/97|97/97|
| Optional UP/headless I2C, SMP/DMA/SPI/UART/desktop OFF |29/29|SMP cases correctly absent|

[Full attempt2](validation/i2c/full-attempt2/results.json) binds exact commands,
272 source hashes, installed dependency receipts, guest/model/binary inputs and
artifacts. XML preserves every prior name. Each profile compares **2,389,896**
normal I2C fields (zero, one and16 recorded random initialization seeds) with native
GHDL: zero mismatches. Four native and compiled defect variants hit their specific
wrong-edge, illegal-high, ignored-stretch and premature-completion assertions;
production adapter controls independently detect those and corrupted plugin data.
The actual guest corruption control fails `i2c_complete_data_and_guards`.
Unknown reference values are never wildcards; the declared post-reset19-field
observation window requires known outputs. The native scripted peer and real C11
feedback/guest checks are deliberately distinct fixtures.

Actual active-transfer GDB checks inspect stopped registers/PC and both contexts
with SMP, assert BUSY, confirm stable joint pause, then verify completion after
resume. Lifecycle checks cover either peer's death, five boot generations,
startup rollback, repeated restart, old-state rejection, reaping and descriptor/
runtime-directory cleanup. Adapter tests also preserve an actually armed stretch
timer across pause, cancel it without stale work, and check partial writes/guards.
Timeouts contain potential hangs; successful recovery assertions establish reuse.

All **13 actual-display workflows** passed on WSLg X11 / D3D12 AMD graphics /
OpenGL4.6 Mesa26.2.5 (3.3 requested): I2C, SPI and UART/SMP/DMA in every profile,
plus original DMA/Linux/bare-metal/PL display paths in Release. I2C GUI confirmed
pause measured32.380ms Debug,32.177ms Release and32.175ms UBSan. These are observed
host measurements, not bounds. Eight I2C screenshots/profile and raw GDB/control
logs are retained; the paused image shows BUSY and actual resolved line states.
No manual, Wayland, high-DPI or other-driver validation is claimed.
[Summary](validation/i2c/summary.json) retains all measured controls, capture sizes
and workflow results. Capture filled during real guest qualification; one notice
was retained within budget and subsequent guest/control verification completed.

## Commands and identities

Actual complete entry:

```bash
python3 scripts/validate_i2c.py \
  --output docs/validation/i2c/full-attempt2 --jobs 4
```

Use a **fresh** output directory to reproduce. The entry records actual CMake,
CTest, bootstrap verification and GUI commands, rather than claiming saved
receipts as live tests. Build/launch/direct-GDB commands and optional dependencies
are in [the contract](PHASE3C.md). No dependency pin or integration patch changed.
Core versions are SystemC3.0.2, Verilator5.052, GHDL6.0.0; SDL3.2.28,
Dear ImGui1.92.6; pinned AMD QEMU10.2.4 and existing patched Remote-Port; Linux
6.12.114 and the existing Bootlin armv7 musl2025.08-1 SDK. Exact upstream commits,
archive/patch hashes, commands and compiler identity remain in the copied locked
receipts. Real qualification GDB is Fedora17.2-2.fc44.

[Artifact identities](validation/i2c/artifacts.json) verify actual host/DSO bytes,
public-header identity, equal cross-profile guest ELF/initramfs/DTBs and native
netlist hashes. Generated text HDL, DT sources, receipts and compile commands are
retained. Installed dependencies and compiled binaries stay ignored/rebuildable.
[Integrity](validation/i2c/integrity.json) records exact merge/tree/tag checks.
The root retained-file manifest lists only retained evidence; runner observed-file
manifests may also identify ignored rebuildable DSOs. Neither is a signed hostile-
peer attestation or a promise of binary reproducibility on other hosts.

## Scope and retained attempts

UBSan instruments project C/C++, generated model C++, public C11 plugins, locally
compiled Remote-Port and ImGui sources. Installed SystemC/QEMU/SDL, native GHDL,
graphics drivers, guest kernel/programs and toolchain remain ordinary builds.
Existing focused control fixtures separately use ASan. Actual GUI execution is
recorded for every project sanitizer configuration, without extending coverage to
ordinary dependencies or guest code.

[Attempt attribution](validation/i2c/ATTEMPTS.md) preserves the malformed generated
work library, initial cancellation-fixture timing failure, first-evaluation/reset
probe mismatch, interrupted WSL build and corrected optional-config command.
They are not counted as passes. Full attempt2 is the complete unchanged-source
qualification; the optional UP attempt2 is separate. Historical evidence is intact.

This remains one trusted local Linux x86-64 fixed graph and project-defined
peripheral, with provisional existing public ABI compatibility. No named-chip,
analog timing, physical bus-rate, multi-master/arbitration, ten-bit, arbitrary-HDL,
network/framebuffer, broad configuration, advanced waveform or checkpoint claim.
External stuck sources must be removed; RESET does not force the bus high. Cold
restart loses guest/device state; topology replacement starts fresh processes.
SystemC remains PL time authority; ARM timing and interrupt bounds are unchanged.
The milestone stops here, with PR11 unmerged for independent review.
