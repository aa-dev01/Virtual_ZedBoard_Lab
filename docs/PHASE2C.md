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

Preserve all 144 existing names; new Debug/Release/UBSan, PL-only and actual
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
