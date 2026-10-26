# Virtual ZedBoard Lab — headless core and native engineering bench

This is the project entry point for the **new headless implementation**. The four
original handoff/audit documents, including the original `README.md`, are preserved.
The v2.1 amendment in `Virtual_ZedBoard_New_Chat_Prompt.md` governs conflicts.

Start with [build and run instructions](docs/BUILD.md), the
[semantic contracts and test map](docs/PHASE1A.md), and the
[current progress record](docs/PROGRESS.md).

For branch conventions, dependency setup, full validation and reviews pinned to
an exact commit, see [CONTRIBUTING.md](CONTRIBUTING.md).

For everyday use, start with the [manual quickstart](docs/MANUAL_QUICKSTART.md):
`python3 scripts/lab.py --build build/launch-release --profile pl` launches an
owned bench/supervisor session. Select `bare`, `linux`, `dma`, `smp`, `spi` or
`i2c` for the existing ARM demos. Build/setup remains explicit.
[Desktop diagnostics](docs/DESKTOP_DIAGNOSTICS.md) distinguish rendered frames
from an actually usable window; [native Fedora setup](docs/NATIVE_FEDORA.md) is
prepared but remains unverified on a genuine native host.

`vzlab-plsim` runs real compiled SystemVerilog through a private model module, a
SystemC clock/reset source, external combinational ROM, an external clocked flop,
and an open-drain pin. It provides bounded runs, edge stepping, pause/resume,
four-state resolution, canonical raw CSV traces, and passive oscillation detection.

These are **fresh fixtures written from the documented contracts**. None is a copy
or reproduction of Claude's unavailable experiment sources. Historical performance
and ABI claims are not counted as current verification.

The VHDL ingestion and public device plugin slices of Phase 1B are implemented;
see [VHDL build and qualification](docs/VHDL.md), [observed VHDL results](docs/VHDL_RESULTS.md)
and [public C ABI, lifecycle and validation](docs/PLUGINS.md). Reviewed Phase 1B
is merged into `stable`. Phase 1C's native bench, supervised simulation worker
and shared-memory IPC are merged as `954f0a06c24150e614d0d9804f65b625a57e1664`; see
[contracts and launch commands](docs/PHASE1C.md) and
[actual validation results](docs/NATIVE_BENCH_RESULTS.md). Independent review of
`438c3c7` passed 95 tests/profile and 20,520 direct-worker comparisons/profile;
the full 108-test suites and actual-display runs remain retained author evidence.
No tests were rerun merely to merge PR #3. Phase 2A ARM/PL work proceeds separately
under [its entry contract](docs/PHASE2A.md); physical-board fidelity is unqualified.

Phase 2A adds optional `VZLAB_ARM` targets: real AMD QEMU/Remote-Port, the
reset-qualified AXI-Lite bridge, project-owned VHDL peripheral and direct-entry
ARM firmware, plus paired supervision and an ARM/PL bench mode. See
[PHASE2A.md](docs/PHASE2A.md) for isolated setup, firmware/GDB commands,
timing/control semantics and entry gates, and [PHASE2A_RESULTS.md](docs/PHASE2A_RESULTS.md)
for historical executed results and limits. PR #4 merged approved `6839433` as
`75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4`. Independent re-review closed
R1–R3 with selected Debug/control checks; complete suites/GUI remain author
evidence. No tests were rerun merely to merge. The authorized Phase 2B Linux
slice follows [PHASE2B.md](docs/PHASE2B.md) on its own feature branch.
It now boots a pinned UP Linux kernel/initramfs and static musl PID1 through the
real UIO/Remote-Port/VHDL path. [Phase 2B author results](docs/PHASE2B_RESULTS.md)
record 138/138 per full profile, separate PL-only 91/91, real Linux bench/GDB/
lifecycle checks and artifact provenance. PR #5 merged approved `212b6d9` as
`3b2b8d3859e44fc624728bae76fb0f28e7ac995d`; independent re-review closed F1/F2.
No tests were rerun merely to merge; suites/display remain author evidence.
The Phase 2B results do not expand the finite board/HDL or timing claims.
The `5dd65a7` independent audit found two P2 console/debugger qualification
defects beyond its 148 matching hashes and 95 passing selected regressions.
[Phase 2B hardening](docs/PHASE2B_HARDENING.md) supersedes the original Linux
verdict/GDB gate claims with incremental sticky verdicts, verified direct-GDB
receipts, 144/144 per full profile and fresh actual-display checks. All 138
original names, historical records and baseline tags remain preserved.
The independent review of `79ee547` requested three control fixes; their
follow-up, 130-test suites, focused ASan and paired/GUI revalidation are recorded
in [PHASE2A_HARDENING.md](docs/PHASE2A_HARDENING.md). Review the new PR head;
the original source review does not approve later commits.

Phase 2C is the optional managed-DDR DMA slice on `feat/managed-pl-dma`, from
`3b2b8d3859e44fc624728bae76fb0f28e7ac995d`, in PR #7. Compiled project VHDL
owns each read/data-latch/write sequence; the trusted adapter bounds complete
DDR ranges and uses the pinned non-posted Remote-Port memory service. A built-in
Linux DMA-API driver owns coherent buffers through completion and readback.
[PHASE2C.md](docs/PHASE2C.md) defines reset, ordering, pause, peer loss, direct
GDB and cold restart, plus exact build/control commands. Fresh full
Debug/Release/UBSan pass **169/169** each, preserving all 144 previous names; separate PL-only passes 91/91. Actual DMA display/direct-GDB passes in
each profile. [Phase 2C author results](docs/PHASE2C_RESULTS.md) bind 188
implementation hashes, artifacts, measured rates and retained attempts. These
results do not add HP/AXI/cache or ARM timing fidelity claims. At that original handoff PR #7 remained unmerged; its later merge is recorded below.

Independent PR #7 R1 review found a cancellation race at response boundaries.
[PHASE2C_R1.md](docs/PHASE2C_R1.md) records the unchanged production reproduction,
same-edge RTL correction, request withdrawal and new boundary tests. The previous
169-test author result does not qualify this previously untested cancellation
case. Fresh correction suites pass **180/180** in Debug/Release/UBSan, retaining
all 169 reviewed names; PL-only passes 91/91, and genuine-GDB/actual-display
workflows pass in all three DMA profiles. The 190 implementation hashes and
artifact identities are in the R1 report. At that correction handoff the PR remained unmerged for independent re-review;
the later approved merge is recorded below.

PR #7 merged approved `523c9bdcb93cf1ef42b73245604f98cb33d7b68e` as
`1d8cd735fdda483c45a85aeb1bcc7777ae853471`, identical tree, all 190 reviewed hashes
and preserved tag. No tests were rerun merely for merge. Independent focused
approval remains separate from author full suites and display execution.

[Phase 2D](docs/PHASE2D.md) adds optional `--smp` / `VZLAB_SMP=ON`: two active
Cortex-A9s in one pinned QEMU, explicit PSCI secondary boot and one SystemC worker.
Real pinned Linux workers verify shared data/progress, concurrent RTL MMIO,
serialized DMA buffers/jobs and IRQ affinity on each CPU. Strict direct GDB
inspects both stopped contexts; pending-DMA pause/shutdown, both peer losses and
paired cold restarts preserve existing generation/reaping/terminal contracts.
Fresh author Debug/Release/UBSan pass **191/191** each (all 180 prior names),
PL-only **91/91**, and actual two-core WSLg/GDB in all profiles. Release also
reruns original single-core and PL display workflows. [Results](docs/PHASE2D_RESULTS.md)
bind 209 implementation inputs, unchanged integration pins, the separate SMP
kernel/overlay and actual artifacts/commands. PR #8 stays unmerged for independent
review. Functional STTCG/icount/shared-memory results do not establish physical
cache/ACP fidelity or deterministic ARM timing. Historical evidence is unchanged.


PR #8 subsequently merged the exact reviewed Phase 2D head as
`7e12833242e72d33d0a18d5548c751e5e9c89db3`, preserving the approved tree/all 209
hashes and baseline tag. Independent source/selected-evidence/focused host-script
review remains distinct from author full/live execution; no merge-time test rerun.

[Phase 3A](docs/PHASE3A.md) adds optional `--uart-pty` on ARM-family sessions:
a bounded, session-owned raw PTY with independent primary console observation,
loss-reporting output mirror, input backpressure and fresh cold-restart epochs.
Real Linux TTY and bare FIFO fixtures validate bidirectional binary packets;
SMP, genuine direct GDB, peer loss, queue pressure and cleanup are exercised.
Fresh author Debug/Release/UBSan pass 209/209 (all 191 previous names), PL-only 97/97
and actual WSLg/SMP/DMA/GDB with an independent PTY observer pass in every profile.
[Results](docs/PHASE3A_RESULTS.md) bind 221 inputs at the tested checkpoint,
artifacts/commands and retained failures. No dependency pins or integration
patches changed. PR #9 merged exact approved `a941cdd18e04df905fc90b40cdbe00500b89eb4b` as
`2e961a81c1eb71ec639942a3117850ddf17bb417` with an exact-head guard, identical tree and all221 hashes.
Independent focused review and author full execution remain separate; no tests
were rerun merely to merge. Phase3B proceeds on `feat/spi-device-plugin`. The local trusted
single-client/raw/lossy-mirror limits are explicit; no terminal GUI or later
milestone was added. Earlier reports retain their historical attribution.


[Phase3B](docs/PHASE3B.md) adds optional `VZLAB_SPI=ON` / `--spi`: real guest
MMIO to a compiled VHDL mode0 SPI master, centrally resolved pins and a public
C11 project EEPROM. The guest verifies full256-byte contents and bounded framed
writes. Cold memory/reset/cancellation outcomes and active X/Z handling are
explicit. Source checkpoint735bff58 binds243 inputs; fresh author full suites
pass233/233 each and PL-only97/97, with live active-SPI and existing SMP/UART/DMA
GDB/display checks. [Results](docs/PHASE3B_RESULTS.md) preserve commands, source/
artifact identities, failed attempts and limits. PR10 stays unmerged for review;
no subsequent milestone has started.


PR10 R1 corrected SPI_UNKNOWN capture growth with a shared strict1MiB total
stream quota, including one reserved terminal notice across BUS/SPI/error/IRQ/
reset/DMA writers. [PHASE3B_R1.md](docs/PHASE3B_R1.md) records pre-fix production
reproduction, frozen-reviewed-source sensitivity and fresh author20/20 focused,
236/236 full per profile,97/97 PL-only plus live GDB/display checks.250 source
identities match qualification. Existing233 names/history/evidence/tag remain;
PR10 is unmerged for re-review and Phase3C is deferred.


PR10 merged approved `48043e1061a80bf813c30f08d28f85ea64012462` as
`fca5cef9042fdb0af5b79a8970933a9d3717dd7d`, identical tree/all250 source hashes
and preserved Phase1A tag. Independent source/focused-host/selected-evidence
re-review closed R1; full execution remains separately attributed. No tests were
rerun merely to merge. The statements above retain their earlier handoff context.

[Phase3C](docs/PHASE3C.md) implements optional `VZLAB_I2C=ON` / `--i2c`: actual
Linux/UIO/QEMU/Remote-Port/compiled-VHDL → resolved open-drain SCL/SDA → unchanged
public-C11 register-device API → guest-verified data. Repeated START/STOP, ACK/NACK,
bounded stretching, timeout, cancellation/reset and cold-generation outcomes are
explicit. New author suites pass267/267 per full profile (all236 previous names),
PL-only97/97, optional UP/headless29/29 and13 actual-display/GDB workflows.
[Results](docs/PHASE3C_RESULTS.md) bind272 source inputs, actual artifacts and
retained attempts. PR11 remains unmerged for independent review; no later phase
is started. See the contract for build/launch/GDB commands and functional limits.


PR11 merged exact approved `c39a08be6250f6f3d5517721affb5dd6a4dc69ec` as
`588f1994746fcd8d246ff4af300426ab3f3277fd`, identical tree/all272 implementation
hashes. Independent focused audit and author full execution remain separate; no
tests were rerun merely to merge. Earlier handoff paragraphs retain their original
status. [Phase3D](docs/PHASE3D.md) adds the optional foreground launch/diagnostics
workflow on `feat/lab-launch-workflow` in [PR12](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/12),
which remains unmerged. Existing simulation ownership/time contracts are unchanged.
