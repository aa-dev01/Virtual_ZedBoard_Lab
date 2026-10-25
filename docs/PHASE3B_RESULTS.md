# Phase3B author execution

PR9 was merged with an exact-head guard as
`2e961a81c1eb71ec639942a3117850ddf17bb417`, matching the approved tree and all221
implementation hashes; Phase1A tag is unchanged. No tests were rerun merely to
merge. Independent source/selected-evidence/focused-host review of Phase3A stays
separate from retained author full emulator/guest/GDB/GUI execution.

Phase3B implementation checkpoint is
`735bff58e14a8062780441e4f18fabe3f823eab6`, on `feat/spi-device-plugin` in
[PR10](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/10). The fresh full
attempt binds243 implementation inputs. All required gates below completed as author execution. No new independent
review is claimed.

The functional path is actual Linux UIO MMIO, pinned QEMU/Remote-Port, exact
patched AXI-Lite bridge, compiled VHDL SPI shifter, deferred four-state Net
resolution, public C11 DSO callbacks and UART guest verdict. Native GHDL is a
separate fresh semantic reference with role/observation windows. No host-side
successful-register fabrication, private plugin API shortcut or physical-chip
compatibility claim is used. [PHASE3B.md](PHASE3B.md) defines the finite contract.

Development attempts are preserved in [validation/spi](validation/spi/README.md):
strict-C warning/build include fixes, duplicate test-name correction, malformed
new snapshot roles, specific corrupted-header assertion correction and explicitly
interrupted slow-fixture attempt3. Focused-attempt5 passed24/24 and actual-display
gui-attempt1 passed with an active-transfer strict GDB receipt and32.16ms pause.
The final focused run passed18/18 after additional divider/framing assertions.
These development observations remain separate from the final full gates below.

## Final fresh qualification

Command actually executed (new destination, no overwritten earlier attempt):

```bash
python3 scripts/validate_spi.py --output docs/validation/spi/full-attempt1
```

The entry records every configure/build/CTest/GUI/verify command and environment
in [results.json](validation/spi/full-attempt1/results.json), alongside per-profile
CTest XML, exact build commands, source/compiler receipts, guest-image/DT receipts,
GHDL netlists and dependency receipts. No new download, dependency pin or upstream
patch was introduced. It used SystemC3.0.2, Verilator5.052, GHDL6.0.0, the existing
QEMU/libsystemctlm/devicetree pins, Linux6.12.114 and Bootlin2025.08-1 musl SDK.

| Configuration | Full suite | Preserved prior names | SPI GUI pause | GUI frames / max gap |
|---|---:|---:|---:|---:|
| debug |233/233|209/209|32.16ms|2698 / 25.49ms|
| release |233/233|209/209|32.23ms|1975 / 27.62ms|
| ubsan |233/233|209/209|32.23ms|5393 / 27.09ms|

Separate PL-only: **97/97**, preserving all97 baseline names, with ARM/Linux/DMA/
SMP/SPI/UART/VHDL/desktop OFF and only SystemC/Verilator in the dependency prefix.
All24 new full-suite names are retained; no old test was excluded. All tests
carry process timeouts; timeout/crash alone never counts as a successful defect
control. The full entry itself completed without a failed gate. Earlier failed
and interrupted development attempts remain in their original directories.

The fresh seeded SPI qualifier performs733,320 comparisons per variant/profile
across all-zero/all-one plus16 recorded random runs. Normal native GHDL versus
compiled-model outputs match exactly. All18 runs of each edge, corruption and
premature-completion mutant fail their named independent assertions; native
GHDL mutants and real SystemC adapter controls also fail specifically. The public
C11 corruption reaches a real guest's complete-data/guards assertion. Separate
strict-C11 compilation and sole-export loading passed in every profile.

Native/compiled assertions cover mode0 launch/capture, first/last MSB bits,
CS framing, back-to-back bytes, divider1/2 and final-edge cancellation/counts.
Actual resolved/public-plugin tests cover complete256-byte reads, bounded writes
at both ends, guards, zero/oversize/crossing/unsupported/incomplete/extra frames,
reset memory retention, distinct cancelled payloads, active X/Z/contention and
release/recovery. Accepted CANCEL before/coincident with the last falling edge
prevents byte completion; a cancellation after completed byte is rejected. A
physically complete final write may commit on CS release, as documented; fabric
reset discards its pending frame. Tests distinguish these outcomes explicitly.

Live Linux single/SMP guests, active-SPI GDB/pause/resume/shutdown, both peer-loss
paths, repeated cold restarts, initial-memory rechecks and exact FD/socket/child
cleanup passed. Stopped-target receipts plus worker BUSY prove the gate held an
actual transfer; input and MMIO actions are never replayed into replacement
sessions. Existing DMA cancellation/recovery, Linux/UIO, bare-metal UART, binary
PTY pressure/observer and genuine two-context GDB checks passed in the full suites.

Actual X11/WSLg display checks ran SPI and the existing SMP/DMA/PTY workflows in
all three profiles. Release additionally ran original single-core DMA/Linux,
bare-metal and PL display workflows. SDL3.2.28/ImGui1.92.6 requested OpenGL3.3;
the actual renderer reported OpenGL4.6 Mesa26.2.5 D3D12 AMD Radeon. Screenshots,
frame/pause observations, fresh stopped-target receipts and concurrent PTY-reader
records are retained per profile. A screenshot was visually inspected: real A5
LEDs, SPI BUSY/selected/count and project external-EEPROM text are present. No
manual/Wayland/high-DPI or other graphics-driver qualification is claimed.

UBSan instruments project C/C++, generated Verilator models, C11 devices,
locally compiled Remote-Port and ImGui sources. Installed SystemC, QEMU, SDL3,
graphics driver, guest kernel/programs, firmware and SDK/toolchain are ordinary
builds. Existing focused ASan control fixtures retain their separate scope.
No full-emulator/guest sanitizer coverage is implied.

## Identities and limits

[Integrity](validation/spi/integrity-attempt1.json) checks **243/243** source/Git
identities against the qualified checkpoint, **221/221** hashes in the exact
merged Phase3A tree, all required names, guest/model/plugin artifacts and unchanged
historical evidence/tag. The final review head adds evidence/documentation only;
its implementation bytes match the qualified checkpoint. Review the exact PR
head, not a moving branch name. Per-profile `spi_receipts/record.json` and
`spi_generated/*/provenance.json` bind native netlists, compile commands and DSOs.
The guest ELF/initramfs and both DTBs are byte-identical across all three profiles:

- `init`: `131f99466e71f078df1061cd9dac9d683044e82945cacfb21f22acd12e418add`
- `initramfs.cpio.gz`: `4c68c91227ce6d46184991e8a859cd94ffb785709282c556042fa83aa8dad63e`
- `single.dtb`: `5e486db5a1e55749f30b762013f0b99d00a30309bd4fe4ee17a0c59807cfac22`
- `smp.dtb`: `e0823fc669ed2ba8097aebb94897999d439c986e64385285041c0b4896490db7`

This qualifies one project-defined mode0/eight-bit device and polling controller,
not arbitrary SPI chips/HDL/plugins or a Linux SPI framework driver. There is no
program delay/wear model or persistence: cold restart initializes memory; fabric
reset preserves committed memory and discards its frame. IRQ is unchanged (SPI
completion is polled). QEMU timing stays approximate; SPI functional edges do not
establish physical setup/hold, Cortex-A9 timing, cache/ACP fidelity or real-time
throughput. Capture is opt-in and bounded; the raw SPI `rx` field is an AXI RDATA
projection, with actual received bytes identified by RX-register BUS reads.
No networking, I2C, framebuffer, checkpoint, broad device framework, general
waveform tool or subsequent milestone was started. PR10 stays unmerged for
independent review.

The active-SPI debugger/display gate uses the single-core SPI profile. SPI guest
compatibility with --smp and the original SMP two-context DMA/GDB/display gates
are separate fresh executions; this is not a claim of an active-SPI breakpoint
on both CPUs at once. SPI has no new IRQ or kernel SPI-framework driver.
