# Phase 2B development attempts (author execution)

These are development diagnostics, separate from final source-bound qualification.
The early r0p0 CPU probe failed Linux global-timer revision requirements. Its
attempt.json records the boot artifacts used; it is not a final source inventory.
The selected Linux hardware profile was then explicitly set to A9 r3p0.

The first focused run rejected an invalid negative-control assumption: the old
GPIO-output mutant does not corrupt MMIO readback. The guest correctly passed.
The corrected MMIO control maps an unmapped GP0 page and requires MMIO_BUS plus
an actual decode error. The second focused run read old appended UART logs from
reused destinations (duplicate IRQ events / historical PASS). The harness now
archives previous attempts before starting. The third run passed both corrected
checks. The fourth log is a preliminary complete Linux-only suite.

linux-gui-probe is the first successful actual-display development run, including
real Linux/UIO, SDL controls, GDB hold/pause, paired restart and peer loss. It is
not substituted for final three-profile GUI evidence. No early record is claimed
to certify a later source tree. Final inventories identify the reviewed inputs.
