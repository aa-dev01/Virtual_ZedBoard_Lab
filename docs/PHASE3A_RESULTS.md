# Phase 3A author results — 24 October 2026

PR #9: <https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/9>, branch
`feat/host-uart-pty`, unmerged for independent review.
Base and PR #8 merge: `7e12833242e72d33d0a18d5548c751e5e9c89db3`.
Approved Phase 2D parent: `25022a233ec5e40d3fe33a33e3051f0cef27c2a6`;
previous stable: `1d8cd735fdda483c45a85aeb1bcc7777ae853471`.
The exact-head-guarded merge has the approved tree and all **209 reviewed
implementation hashes**; the unchanged baseline tag remains
`9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`. See
[merge record](validation/uart/merge.json) and the fresh Git-blob check.
Independent Phase 2D review checked source identities, selected retained evidence
and focused host/script behavior. Its full suites/live SMP/GDB/GUI remain author
execution. No simulation test was rerun merely to merge.

New complete qualification binds **221 implementation inputs** at
`df20c0b0d92d778316f4edea5c6935aa1e1f3798`. The final handoff/evidence commit
changes documentation/evidence only; its implementation Git blobs must match
this inventory. These results are author execution, not an independent review or
an automated CI service. The [contract](PHASE3A.md) and
[evidence index](validation/uart/README.md) retain scope and failed attempts.

## Fresh execution

| Profile | Full suite | Deliberate no-reader mirror drops | GUI joint pause | Maximum render gap | Maximum UART lifecycle control call |
| --- | --- | --- | --- | --- | --- |
| Debug | 209/209 | 8274 | 32.091 ms | 74.070 ms | 39.819 ms |
| Release | 209/209 | 8273 | 32.243 ms | 29.191 ms | 47.717 ms |
| Ubsan | 209/209 | 8274 | 32.485 ms | 90.351 ms | 39.180 ms |

Every **191 previous test name** remains, including real VHDL/native reference,
DMA cancellation sensitivity, managed DDR, joint lifecycle and dual-context GDB.
Eighteen new checks cover host binary/capacity/lifecycle/display boundaries,
corrupt/stale controls, real Linux/single/SMP/bare UART, no-reader output pressure,
live input saturation, peer loss/restarts, GDB, startup rollback, disabled mode
and provenance. Separate PL-only passes **97/97**: the original91 plus 6 host PTY
checks, with only the SystemC/Verilator dependency prefix and all integration,
VHDL, desktop and UART qualification-guest options disabled.

Actual host clients opened raw session PTYs and exchanged all byte values,
fragmented packets, empty payloads and reconnect traffic through QEMU's actual
PS UART. The guest validates sequence/FNV and computes a transformed response;
this is not host echo or a shadow UART. Both Linux TTY and bare-metal FIFO paths
pass. Linux/SMP streaming verdict parsing occurs before lossy fan-out. Binary
text status is escaped while terminal/log bytes remain original. Bare-metal
retains its original firmware-marker diagnostic projection.

The live input saturation check holds a confirmed process pause, fills the 4096
byte application queue and obtains real host EAGAIN/partial-write backpressure.
After resume it checks **128 ordered 256-byte packets /34,048 request bytes**,
all transformed data/checksums, no input discard and no mirror drop. A subsequent
packet proves continued operation. The client and QEMU kernel buffers are finite
but distinct from this application queue; forwarded is not consumed.

The no-reader test sends real UART PASS, split first FAIL, 32768 padding bytes,
second FAIL, panic, later PASS and end marker. Each profile reaches the real
end marker, reports bounded mirror overflow and retains `uart_first_failure`
after tail eviction/later output. A pause/resume during the burst remains
serviceable. Drops in the table are expected policy observations, not failing
functional commands. Independent 1 MiB UART/QEMU diagnostic capture budgets are
explicitly bounded/warned; primary parsing continues after capture fills.

Actual guest corruption changes a returned byte and is caught by the specific
`UART bidirectional transformed binary data` assertion. A host defect control
injects stale bytes into a fresh backend and is caught by `stale input not
replayed`; neither is accepted because of an unrelated timeout. The real
lifecycle checks reject writes on hung-up old descriptors, use new aliases/epochs,
check fresh sequence state, and verify no FD growth. Each UART lifecycle case
confirms reaping of 8 peer PIDs across 4 generations and tests queued input during
both peer-loss paths and shutdown. Existing paired/DMA/SMP cleanup tests also
reran. IO is nonblocking/bounded; no control operation waits for terminal draining.

Genuine direct GDB stops the real guest, inspects register/PC/instruction state
and two contexts in SMP, queues UART input during confirmed pause, then verifies
its exact response and subsequent traffic after release. The existing pending-
DMA two-context debugger gate remains required. The GUI runs actual WSLg/X11,
SDL3/OpenGL/D3D12 AMD Radeon/Mesa26.2.5, not a synthetic screenshot renderer.
Each profile retains 7 PNG stages and 3 PTY-generation recordings: initial pending
DMA, successful cold restart and successful recovery after peer loss. Both
completed boots' PASS records appear independently in the PTY and supervisor.
Release also reran original single-core DMA, UIO, bare-metal and PL display
workflows; ARM-family paths enabled the PTY. No terminal panel was added.
Measurements above are host observations, not latency bounds or UART/hardware
bandwidth claims. No required author gate was environment-blocked.

## Exact reproduction and artifacts

Commands actually executed include:

```bash
cmake -S . -B build/uart-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DVZLAB_ARM=ON -DVZLAB_LINUX=ON -DVZLAB_DMA=ON -DVZLAB_SMP=ON \
  -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON -DVZLAB_UART=ON
cmake --build build/uart-debug -j8
ctest --test-dir build/uart-debug -R '^uart\.' -j3 --output-on-failure
python3 scripts/validate_uart_gui.py --build build/uart-debug \
  --output docs/validation/uart/gui-attempt1
python3 scripts/validate_uart.py --output docs/validation/uart/full-attempt1
python3 scripts/bootstrap_arm.py --verify-only
python3 scripts/bootstrap_linux.py --verify-only --verify-sources
```

Use a **fresh** output directory when reproducing. The
[full manifest](validation/uart/full-attempt1/results.json) records exact profile
configure/build/CTest and GUI commands, previous-name Git identity, source hashes
and sanitizer scope. Per-test records include actual QEMU/GDB/client commands,
control timings, terminal epochs, data counts and cleanup. Generated receipts
bind toolchain commands, guest sources, firmware ELF, hardware/guest DTs and
netlists. Launch, terminal/client, lifecycle and troubleshooting commands are in
PHASE3A.md; normal configure/build never fetches dependencies.

All existing pins and five integration patches are unchanged: SystemC 3.0.2,
Verilator 5.052, GHDL 6.0.0, SDL3 3.2.28, ImGui 1.92.6; QEMU
`488775712d92e26f0bae2af8993a2f073371004b`, libsystemctlm-soc
`788e8b24b5d658780a55e97511082b1540fe92ab`, devicetrees
`f5fc4213431edb730a8b808119c693f34d863822`, Linux 6.12.114 and
Bootlin 2025.08-1/GCC 14.3.0/musl 1.2.5. No new dependency or dependency patch.
Host GCC 16.1.1, firmware GCC 15.2.0, GDB 17.2, CMake 4.3.0, Ninja 1.13.2 and DTC 1.8.1
identities plus actual pinned UART source inspection are retained under
`validation/uart/integrity-attempt1/`. The Linux fixture alone sets loglevel 4
while owning a binary protocol, preserving kernel errors/panics; ordinary project
guests and kernel artifacts remain unchanged. An informational printk that
interleaved an earlier packet remains a recorded failed attempt, not repaired
or silently filtered by the host.

UBSan covers project C/C++, the new PTY host implementation, generated Verilator
models and locally compiled RP/ImGui sources. Installed SystemC/QEMU/SDL3,
graphics driver, Linux/guest/firmware and toolchain are ordinary builds. Existing
focused ASan control fixtures retain their separate scope. Passing project UBSan
does not imply sanitized QEMU or guest execution.

Guest artifacts are identical across profiles. Principal SHA-256 identities:

| Artifact | SHA-256 |
| --- | --- |
| init | `4c748d91aac97cf75ebd9f11ebc83e2bf7b725cb34d363db7b1db25eb909da1b` |
| init-corrupt | `25e6821fc669cb0b683eac2feefc051d0f581f09614c2f0d725e2d773a8d8e3b` |
| initramfs.cpio.gz | `52347bf844d6fa205dd1ad113a6b5bf5135fa19f1340f7aa9867621c333ec728` |
| initramfs-corrupt.cpio.gz | `b85a54a553be64ca1c0a50d47f8db4c91144bfa9a5a9197c5e38bc4d4dc5a425` |
| single.dtb | `355eaeb7d758d5c36f45f63a1599044ac1ca80d0cfc7bc331c1c402d76c8baa2` |
| smp.dtb | `213e6e411e9ea171279333e87630fe771bb9ee1f9a12027687cce28a54cb9d78` |
| firmware.elf | `834d7b1fcb8a2b3eb7f35efbc733d16e4c512a5a2eb6f353869111b3cf78bd31` |

`uart_receipts/record.json` seals host binaries, compile commands and guest
artifacts, alongside existing ARM/Linux/DMA/SMP receipts. The top-level evidence
seal covers retained new records. Failed attempts remain separately indexed;
early development records are not claimed to have the final complete host seal.
ELF/DTB binaries/work caches remain ignored and reproducible from exact inputs.

## Remaining limits

Linux x86-64 trusted user, one cooperating PTY client, raw termios, finite buffers.
Multiple clients compete; there is no exclusive-attachment broker or modem/baud
ioctl forwarding. Terminal output is lossy under pressure with explicit counters;
use the independent observer/protocol for checks. Stream writes are not guest
consumption acknowledgements. GDB may allow QEMU IO/RX buffering while CPUs halt;
process pause holds forwarding. Cold restart loses pending streams and guest
state; no replay. Only normal supervised lifecycle can unlink aliases; after
uncatchable supervisor SIGKILL, stale runtime cleanup/live-epoch verification is
manual. The endpoint is inside WSL/Linux, not a Windows COM relay. Terminal utility
commands are documented examples; actual qualification uses the Python client.
No manual, Wayland/high-DPI/other graphics-driver qualification, GUI terminal,
networking, framebuffer, SPI/I2C, waveform system, checkpoint or RSP proxy.
SystemC remains sole PL time authority; host arrival is not a simulated UART
baud/edge guarantee. PR #9 remains unmerged for independent review; no later
milestone has started.
