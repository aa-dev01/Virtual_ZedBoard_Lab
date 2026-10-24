# Phase 2C — managed DDR DMA contract

Baseline: `3b2b8d3859e44fc624728bae76fb0f28e7ac995d`, merge of approved
`212b6d9a8935643625228b9dd703048493b8af3b`. Current user instructions and the
v2.1 amendment govern. Results are recorded separately, not presumed here.
The 152 baseline hashes/ancestry were checked; retained 144-test suites and
Linux/display runs remain author execution. Independent focused checks and
F1/F2 re-review are separate. No tests were rerun merely for PR #5's merge.

## Bounded interface

Optional `VZLAB_DMA` / `vzlabctl --dma` retains the old peripheral at 0x43c00000
and adds project DMA AXI-Lite control at 0x43c10000/4 KiB. Existing PL-only,
bare-metal and Linux/UIO modes remain selectable. One A9, FCLK0 100 MHz, RP
1000 ns / icount shift0, one SystemC kernel owner, existing admission/settling.

`designs/dma/registers.json` is authoritative for C/VHDL register/limit constants.
Little-endian 32-bit addresses/data; aligned 4-byte words; length 4..1024 bytes,
multiple of four; disjoint source/destination; no bursts/SG or overlapping copy.
DDR aperture is [0,0x08000000). Entire ranges use widened arithmetic; OCM, MMIO,
GP/SLCR and overflowing/crossing requests are rejected. The trusted adapter
independently validates each actual complete transaction and its descriptor.
Only full-word MMIO writes are supported by this DMA control block.

Registers: ID00, SRC04, DST08, LENGTH0c, COMMAND10 (START1/CANCEL2), STATUS14
(IDLE0/BUSY1/DONE2/ERROR4/CANCELLED8 plus adapter-active16), BYTES18, TAG1c,
IRQ_ENABLE20, IRQ_ACK24, ERROR28. Reset clears all writable/terminal state and
IRQ enable; ID is fixed. Writes while busy or with an uncleared terminal state
reject START rather than accepting a second job. ACK clears terminal/IRQ only
when no adapter operation is outstanding. Every job has a latched caller tag.

Compiled VHDL owns the source/read/write sequence, data latch, progress and final
completion; host code never copies source to destination. One word read followed
by one word write, one outstanding non-posted managed transaction. Success/IRQ
requires the final successful write response. The independent completion monitor
rejects a premature RTL success. Error stops further issue; completed writes are
not rolled back. IRQ is dedicated level-high, GIC ID62 / DT SPI30, separate from
existing ID61/SPI29. Driver ACK/readback and source rearming are explicit.

## Managed transport and reset/lifetime

RP device channel11 is the project DDR service, alongside existing GP0 ch7,
IRQ ch9 and reset ch10. Source inspection: pinned QEMU remote-port.c rp_process
asserts BQL-held dispatch; remote-port-memory-slave.c calls dma_memory_rw_attr,
which applies the QEMU memory barrier and address_space_rw. The SystemC peer is
pinned remoteport_tlm_memory_slave, with non-posted responses. No guest mmap,
DMI/raw RAM pointers, UI bulk transport or ACP/cache/physical HP fidelity claim.
The exact PL-master path needs its own qualification; GP AXI-Lite tests do not
qualify it. Any required narrow dependency fix must be pinned/recorded separately.

Pause freezes the owner at a settled boundary, preserving an outstanding request
and its payload. GDB/transport stalls may prevent DMA progress; pause/shutdown
acknowledgements must retain their established honest joint-state semantics.
CANCEL stops new issue and drains any already issued operation before reporting
cancellation; an already issued write may complete. Fabric reset invalidates the
RTL epoch; a late response is drained/discarded and cannot enter a new job.
The adapter reports reset cancellation after the old operation is quiescent.
Peer loss terminates the whole generation as session loss. Replacement reaps
both peers, creates fresh RAM/socket/mappings/generation and never replays work.

### Cancellation edge (R1 correction)

CANCEL is accepted when a valid full-word COMMAND write commits and produces
its successful B response, not when an address or data channel merely arrives.
Request acceptance is the private VALID/READY handshake on a rising FCLK0 edge.
A beat handshaking on the CANCEL edge is already issued: it drains exactly once;
a successful write contributes four completed bytes even if cancellation wins.
No new read or write may handshake on any later edge until a fresh START.
An unaccepted private request under backpressure may be withdrawn on cancellation;
this cancellable private request interface is not a full AXI channel.

The current edge's decoded CANCEL participates directly in response decisions.
A successful read response coincident with cancellation cannot create a new write;
a successful nonfinal write response cannot create a new read. Successful writes
already issued are retained and counted. Cancellation before or coincident with
the final successful write response produces CANCELLED, possibly with BYTES equal
to LENGTH. Cancellation after DONE is a no-op and cannot reclassify that terminal
outcome. A transport error response has priority over cancellation and produces
ERROR. Each admitted job still has one terminal outcome and one enabled level IRQ,
held until acknowledgement. ACK and a new START rearm without a reset.

The independent R1 review of `329da610` found later-edge issue despite the older
author gates. Those results remain historical; see [PHASE2C_R1.md](PHASE2C_R1.md)
for fresh reproduction, exact failing-before/passing-after assertions and reruns.

The Linux built-in platform/misc driver uses dma_set_mask_and_coherent and
retained dma_alloc_coherent buffers, DMA barriers and normal readl/writel. A
narrow synchronous ioctl only submits offsets/length and supplied buffer contents;
it never accepts arbitrary physical addresses or exposes /dev/mem. One opener/
operation owns the buffers through final response, IRQ and CPU readback. Timeout
requests cancellation; nonquiescent failure quarantines the buffers/device until
cold restart, never frees/reuses them while old writes may exist. Buffer guards
and whole-result comparisons remain independent userspace assertions.

## Gates and sequence

Implement exact RTL/adapter tests first (delays, responses/errors, reset/cancel,
full range checks and independent defective controls), then real RP/QEMU, Linux
coherent allocation/IRQ/copy verification, paired lifecycle/GDB and display.
Native GHDL vs compiled RTL uses expected-known settled observation windows,
zero/one and 16 recorded random initialization seeds. Bad early IRQ/data/range
controls must fail specific assertions; timeouts only contain hangs.

Preserve all 169 reviewed existing names (including the earlier 144); new Debug/Release/UBSan, PL-only and actual
WSLg/direct-GDB runs have fresh evidence bound to source/build/ELF/DTB/netlists/
dependencies. Capture remains bounded/opt-in. Throughput is end-to-end observed
simulation throughput, not hardware bandwidth. No new SMP, networking, vendor
DMA clone, SG, dynamic clock, checkpoint or general interconnect framework.

## Driver and observation details

The driver follows the [Linux 6.12 DMA API](https://docs.kernel.org/6.12/core-api/dma-api-howto.html):
27-bit coherent DMA mask, `dma_alloc_coherent`, `dma_wmb` before START and
`dma_rmb` after the terminal response. It is built in, with binding suppression;
there is no hot unbind. Buffers are allocated once and retained until platform
loss. The ioctl accepts complete 4096-byte buffers, checked offsets/length/tag;
returns complete buffers/status/progress/error/cumulative IRQ count. No mmap,
user pointer or arbitrary DMA address is accepted. Invalid ioctl fields reject
before any buffer/register mutation. Close follows the synchronous terminal path.
A named one-NOP driver observation point after a 1024-byte START supports a real
GDB breakpoint; it does not provide a delay, memory copy or completion shortcut.

IPC layout version4 adds mode2 for ARM/PL DMA, retaining the fixed layout size.
Modes0/1 keep their old meanings. DMA snapshot19 is status bits0..4 plus IRQ bit5;
snapshot20 is completed bytes. Old clients reject the new version. The bench
shows these committed observations; all buffer operations remain in Linux.
The kernel IRQ number printed at probe is a Linux virtual IRQ, not GIC ID62.

The negative managed-transport hardware DT deliberately leaves DDR
0x07000000..0x07001000 unmapped; separate bare-metal test firmware checks the
actual QEMU decode error, recovery, last allowed word and fabric reset while
DMA is pending. It is a qualification fixture, not the Linux hardware DT.

## Exact path and limits

ID is `0x56444d31` (interface1). The new path is the pinned SystemC
`remoteport_tlm_memory_slave` target socket and QEMU `remote-port-memory-slave`.
It is not the GP0 TLM-to-AXI-Lite bridge. The adapter accepts only an aligned,
non-posted, four-byte transaction with no byte enables, bursts, ATS or DMI.
The selected QEMU handler runs under its asserted BQL context and finishes
`dma_memory_rw_attr` before sending its response. Ordinary RAM success and an
actual unmapped-memory decode error are exercised. Other QEMU memory targets,
combined MemTxResult flags, OCM, IOMMUs and cache/ACP behavior are outside this
finite profile; no general Remote-Port qualification is claimed. No new QEMU
or libsystemctlm-soc patch is needed; the five pinned Phase 2A patches remain.
The host decode and trusted range check use the generated register constants.

A successful write response is counted independently before the RTL consumes it.
A premature DONE (including DONE while BUSY), incomplete byte count or omitted
successful responses faults the worker; the monitor does not repair bad RTL.
The VHDL corrupt-data variant is additionally rejected by real Linux's whole
buffer assertion. Aperture bypass exists only in a separate negative-control
executable: its independent backend assertion catches a forbidden request.
The production guard has no run-time bypass flag.

Reset clears the RTL descriptor and IRQ. A host ledger records each accepted
job's success/error/cancellation exactly once, including reset between beats.
If an issued transport is still outstanding, reset cancellation waits for its
response before the adapter can accept fresh work. Tests distinguish the exact
adapter's delayed-response/reset cases from the actual QEMU DDR-hole/reset
firmware run. Cold restart, peer loss and shutdown discard the whole guest
platform; they do not promise rollback of completed writes or RAM preservation.
No warm-reset button is added to the bench. Paused external inputs retain their
existing explicit next-ps admission rule; pause otherwise preserves pending DMA.

## Reproduction

All commands below run from `/home/abdullah/projects/Virtual_ZedBoard_Lab`.
Reuse the pinned core/desktop/ARM/Linux setup documented in CONTRIBUTING and
Phase 2A/2B. The new explicit optional build is:

```sh
python3 scripts/bootstrap_dma.py --jobs 8
cmake -S . -B build/dma-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DVZLAB_VHDL=ON -DVZLAB_ARM=ON -DVZLAB_LINUX=ON -DVZLAB_DMA=ON -DVZLAB_BENCH=ON
cmake --build build/dma-debug -j8
ctest --test-dir build/dma-debug -R '^dma\.' --output-on-failure
python3 scripts/validate_dma.py --output docs/validation/dma/NEW-ATTEMPT
```

The validation entry point refuses an existing output directory; full execution
builds Debug, Release and UBSan, checks preservation of all 169 reviewed names,
then runs the separate dependency-limited PL-only build. It exercises the DMA
GUI/GDB flow in each profile and Linux/UIO plus PL-only display in Release.
`--focused` is a development subset; `--skip-gui` never records milestone success.

```sh
build/dma-debug/vzlabctl --socket /tmp/vzlab-dma.sock --dma \
  --arm-evidence build/dma-console serve
build/dma-debug/vzlab-bench --socket /tmp/vzlab-dma.sock
build/dma-debug/vzlabctl --socket /tmp/vzlab-dma.sock resume
build/dma-debug/vzlabctl --socket /tmp/vzlab-dma.sock status
build/dma-debug/vzlabctl --socket /tmp/vzlab-dma.sock pause
build/dma-debug/vzlabctl --socket /tmp/vzlab-dma.sock restart
build/dma-debug/vzlabctl --socket /tmp/vzlab-dma.sock shutdown
build/dma-debug/vzlabctl --socket /tmp/vzlab-dma.sock stop
python3 tests/dma/lifecycle.py --build build/dma-debug --case gdb
python3 scripts/validate_dma_gui.py --build build/dma-debug \
  --output docs/validation/dma/NEW-DISPLAY-ATTEMPT
```

`serve` stays in its own terminal. The supervisor prints the direct GDB socket;
after resume, ordinary GDB can attach to it using the `vmlinux` path in
`.deps/phase2c/receipt.json`, then `target remote PATH`, `info registers pc cpsr`
and `x/i $pc`. The reproducible pending-DMA gate additionally breaks at
`*lab_dma_started`, checks that exact PC, stopped thread, registers and decoded
instruction, and keeps GDB alive while controlling the pair. An unconditional
printf or exit code is never a halt receipt. Failed-attach and premature-exit
regressions remain part of the full suite.

Project code, generated Verilator models, locally compiled Remote-Port and
ImGui sources receive UBSan in the UBSan profile. Installed SystemC, QEMU, SDL3,
the graphics driver, kernel and guest are ordinary builds. Existing focused
control fixtures retain their separate ASan checks. Evidence identifies these
components separately; this is not sanitizer coverage of the complete platform.
