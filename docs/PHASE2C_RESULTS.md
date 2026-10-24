# Phase 2C author qualification — 24 October 2026

Phase 2C is complete for this finite profile and is submitted in [PR #7](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/pull/7), **unmerged** for independent review. All results below are author execution. No independent Phase 2C approval is claimed. Earlier independent Phase 1C/2A/2B findings and author evidence retain their original attribution.

Baseline: `3b2b8d3859e44fc624728bae76fb0f28e7ac995d`. Qualification source commit: `34f66d98c21ddb7a9e043c7e0daffe46fe4cb743`. The final PR head adds evidence/documentation; its implementation must match the **188** SHA-256 entries in [the final inventory](validation/dma/full-attempt4/results.json). The unchanged Phase 1A tag is `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`. No tests were rerun merely to merge PR #5.

## Working path

Linux DMA-API coherent buffers → project VHDL AXI-Lite control at `0x43c10000` → compiled VHDL read/latch/write engine → trusted SystemC adapter → non-posted Remote-Port channel 11 → QEMU `dma_memory_rw_attr`/`address_space_rw` → actual guest DDR → dedicated IRQF2P1/GIC62 (DT SPI30) → Linux driver → complete userspace readback. The host does not perform the copy. The original `0x43c00000` peripheral and PL-only/bare-metal/Linux/UIO modes remain operational.

One A9; fixed FCLK0 100 MHz, distinct from GCLK; 1000 ns synchronization quantum and icount shift 0. Aligned little-endian words, lengths 4..1024 (multiple of 4), disjoint ranges, one outstanding beat. DDR aperture `[0,0x08000000)` is checked for complete ranges and widened arithmetic before forwarding even the first read. No OCM/MMIO/GP access, raw RAM pointers, DMI or UI bulk transport. Register constants come from `designs/dma/registers.json`.

## Final gates

| Profile | Tests | Prior names retained | Native/compiled comparisons | Actual DMA GUI pause |
|---|---:|---:|---:|---:|
| debug | 169/169 | 144/144 | 621,720 | 32.210 ms |
| release | 169/169 | 144/144 | 621,720 | 32.434 ms |
| ubsan | 169/169 | 144/144 | 621,720 | 32.153 ms |

**PL-only: 91/91**, built with a prefix containing only SystemC and Verilator; VHDL/ARM/Linux/DMA/desktop targets disabled. Full Debug/Release/UBSan retain all 144 previous test names. New tests use process timeouts. Each native comparison exercises all-zero, all-one and 16 recorded random initialization seeds; every expected-known observation must match, and unknowns never act as wildcards. Independent beat/address/register assertions accompany native comparison.

Each real Linux example completes 15 jobs: three repetitions of 4,16,64,256,1024 bytes. It compares 61,440 destination bytes plus 61,440 source bytes, including surrounding sentinels; exercises exclusive buffer ownership and six invalid ioctl descriptions; and verifies one IRQ per job. All 2,046 managed read/write beats correlate, with matching data. Fifteen RTL successful terminals follow their final successful writes; QEMU records 15 assertions and 15 deassertions on line 1. The success/IRQ ordering assertion uses the PL timestamp carried with the QEMU IRQ receipt, not a claim that CPU and PL clocks are identical.

Focused checks cover complete aperture boundaries/final allowed word, alignment, zero/oversize/overflow/overlap, GP/MMIO exclusion, delayed responses, read/write errors, partial write failure, cancel, reset during pending read/write, exact terminal counts, and subsequent recovery. A real negative hardware DT leaves DDR `0x07000000..0x07001000` unmapped; real firmware observes a QEMU read-decode error, recovers, accesses the final DDR word and repeats fabric-reset/copy recovery. Delayed write errors and partial-transfer behavior are exercised at the exact adapter boundary; they are not presented as injected QEMU write-fault results.

Deliberate early-DONE/IRQ and corrupted-data VHDL variants fail specific independent assertions, across native/compiled seeds. The early-IRQ worker faults the production session; real Linux rejects corrupted data through `DMA_whole_result_and_sentinels`. A separate guard-bypass executable fails `ASSERT forbidden request reached backend`, before any forbidden production MMIO access. The guard has no production bypass option.

## Lifecycle, debugger and display

Actual pending-DMA snapshots have status 17 (BUSY plus adapter-active), bytes 0, with the real CPU stopped by direct GDB at the named post-START NOP. Attachment, stopped thread, PC/CPSR and instruction inspection are conditional prerequisites for its per-process receipt. Unavailable-target and premature-exit regressions remain passing. No unconditional marker is accepted as halt proof.

Pause preserves pending work at a committed boundary; repeated observations confirm unchanged time/progress after acknowledgement. Reset drains/discards an old response before fresh admission, recording one reset cancellation; already completed writes are not rolled back. Both peer deaths reconcile pending actions as generation/session loss. Cold restart confirms/reaps both old PIDs before fresh mappings/generation/RAM, with no input/DMA replay. Repeated restart/shutdown tests enforce quiescent descriptor budgets and absent old sockets/children. A held controller and deliberately leaked persistent FD are rejected by the new observer; the allowance was tightened, not expanded.

Actual WSLg X11 display/SDL input/OpenGL on D3D12 AMD Radeon was exercised in **all three DMA profiles**, with seven screenshots/profile. It covers a genuinely pending DMA under strict GDB, confirmed pause, cold restart, Linux full-buffer/IRQ acceptance, control-to-HDL-to-GPIO, QEMU loss, recovery and shutdown. Release additionally exercises the original Linux/UIO and PL-only display workflows. GUI frame gaps and headless control timings are retained separately; rendering responsiveness alone is not used as worker-control proof.

| Profile | Headless GDB pause maximum | GUI frame-gap maximum | Observed DMA-phase payload rate |
|---|---:|---:|---:|
| debug | 5.762 ms | 157.065 ms | 644.7–646.8 B/s |
| release | 5.985 ms | 55.186 ms | 1188.0–1195.3 B/s |
| ubsan | 6.758 ms | 26.081 ms | 168.2–168.3 B/s |

Rates cover 4,092 payload bytes, driver/ioctl/buffer setup and bounded bus/UART capture, while the headless suite runs up to three tests concurrently. The interval accounts for 10 ms console polling. Boot-inclusive rates and approximate guest monotonic durations are retained separately in each `dma/linux/results.json`. These are observed co-simulation rates, not hardware bandwidth, cycle-accurate A9 timing or IRQ-latency bounds derived from the quantum.

## Dependencies, commands and provenance

Core pins remain SystemC 3.0.2, Verilator 5.052, GHDL 6.0.0; SDL 3.2.28 / ImGui 1.92.6 for the optional desktop. Integration pins remain libsystemctlm-soc `788e8b24b5d658780a55e97511082b1540fe92ab`, Xilinx QEMU 10.2.4 `488775712d92e26f0bae2af8993a2f073371004b`, qemu-devicetrees `f5fc4213431edb730a8b808119c693f34d863822`. Existing five Phase 2A patches remain; no new dependency patch is needed. The new master is the exact `remoteport_tlm_memory_slave`/QEMU memory-slave path, not an inference from GP0 bridge qualification. Pinned QEMU dispatch asserts the BQL before managed memory access.

Linux 6.12.114 and the existing Bootlin ARMv7 musl 2025.08-1 SDK/GCC 14.3 are reused; the optional driver is overlaid into a separate kernel build. Bare-metal probe/bootshim use arm-none-eabi GCC 15.2.0. Actual qualification GDB is Fedora 17.2 (`/usr/libexec/gdb`). Archive hashes, build commands, environment, generated inputs and receipt identities are in `full-attempt4/phase2*-dependencies.json`; all per-profile compiled/artifact identities are in `dma_receipts/record.json`. The kernel retains the base `-vzlab2b` localversion string; identify this distinct DMA image by its receipt/hash and driver probe, not that label.

Project C/C++, generated Verilator models and locally compiled Remote-Port/ImGui receive UBSan in that profile. Installed SystemC/QEMU/SDL3, the graphics driver, kernel and guest are ordinary builds. Retained focused control fixtures separately exercise ASan. No sanitizer coverage of the entire platform is claimed.

Commands actually executed include three explicit DMA-kernel bootstrap attempts (first failed on the removed `no_llseek` API; later builds succeeded), pinned dependency verification, focused adapter/native/QEMU/Linux/GDB/display runs, and the full entry point:

```sh
python3 scripts/bootstrap_dma.py --jobs 8
python3 scripts/validate_dma.py --output docs/validation/dma/full-attempt4
```

All **188/188** implementation hashes match both working-tree files and committed Git blobs. The supplemental [deep check](validation/dma/full-attempt4/deep-source-check.json) verified the actual 86,703-file DMA kernel tree, base kernel/SDK trees, archive and baseline ancestry/tag. [The evidence seal](validation/dma/full-attempt4/evidence-sha256.json) covers 1,517 retained files.

Every actual configure/build/CTest/display command and duration is in the final JSON. [PHASE2C.md](PHASE2C.md) gives standalone bootstrap, build, launch, control and direct-GDB commands. Normal CMake never downloads dependencies. No QEMU/kernel/toolchain/desktop installation is required for PL-only builds.

| Produced artifact (Release unless noted) | SHA-256 |
|---|---|
| QEMU reused | `64cfb0b80e9a05906097be1e6dfe1ec5bebf990f96a8f7535984732527dfd0ef` |
| DMA kernel Image | `9a5ec4e05646252bec5101546d6f5647b701f63aae54d8c3a7c0e091edff8b53` |
| DMA kernel vmlinux | `b00d4bf765e20ab32298e6cd94c5212a2e7d45ebcf9443fb11520863ff27b99f` |
| Production boot ELF | `5d27696ddc0a7b9a571f8339dcc9b6c774ee0c960d3993a87b81763654045024` |
| Hardware DTB | `1e3def109c9b0efc41ffaee15f07a7d6b31fd7f056e829e61c3403f4fdea7c25` |
| Guest DTB | `5ff3e409e13810d558e5d1d2fe347d4e42fc02cd701c96ad07d9147c0433c84d` |
| initramfs | `69ee065bd3b0134e7556aebf0cc5713a00fe5a66f8812c135584d19b324b1ab9` |
| Compiled DMA model | `4973a85b820081e54a001a7a771ea2104d707f368a1a1d2ce0dfafd959837bd0` |
| Managed-error/reset probe ELF | `c5fe506f58df7b64f12d219ba6e367575c8b65b3e43313b99e10e6b0743e0b19` |

## Retained attempts and limits

Historical evidence is unchanged. `development/`, the development GUI attempts, `focused-attempt5/`, `full-attempt1/`, `full-attempt2/`, `uart-record-hardening/` and `fd-observation-hardening/` retain unsuccessful runs and their corrections. Attempt1: Debug 167/167, Release 165/167, no UBSan; incomplete UART records fooled two test harnesses. The complete-record regression specifically rejects the pre-fix harness. Attempt2: Debug/Release 168/168, UBSan 167/168; an older resource test sampled a disconnected client before cleanup. Its unchanged standalone rerun and the stricter observer/control results are preserved. Attempt3 passed 169/169 in all three headless profiles plus Debug/Release display, but the extra UBSan display gate reached its 210-second test deadline during the second of three cold Linux boots. Its UART showed continued boot progress and its real pending-DMA GDB pause had passed. Only smoke containment budgets changed to 540/600/660 seconds for the fresh final run; normal control deadlines and success assertions are unchanged. These attempts are not relabelled as successful final qualification.

Limits: fixed trusted Linux x86-64 process-shared host ABI and native peers; one fixed VHDL fixture; DDR-only, word-aligned disjoint buffers ≤1024 bytes; one outstanding operation; no OCM, scatter/gather, SMP, networking, checkpoints, arbitrary HDL/boards, physical HP/full-AXI/ACP/cache timing or deterministic CPU replay. Native reference stimuli use declared settled windows and avoid edge-coincident changes. Cold restart loses Linux/RAM/PL state. Capture remains bounded/opt-in; snapshots coalesce. Driver buffers have fixed built-in lifetime; its defensive timeout/quarantine branch is not claimed as a forced guest-timeout result while QEMU is halted. Recovery from halted/stalled/lost peers is the tested whole-platform cold path. Wayland/high-DPI and other graphics drivers remain unqualified.

All required final gates passed; the PR is left unmerged for independent review. Do not carry this result forward to a changed implementation without checking its source inventory and rerunning the affected qualification.
