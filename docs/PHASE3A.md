# Phase 3A — session-owned host UART PTY

Current user instructions and the binding v2.1 amendment take precedence. Base
`7e12833242e72d33d0a18d5548c751e5e9c89db3` merges exact approved PR #8 head
`25022a233ec5e40d3fe33a33e3051f0cef27c2a6`, identical tree/all 209 hashes.
Independent review checked source identities, selected retained evidence and
focused host/script behavior. Full suites/live SMP/GDB/GUI are author evidence;
no tests were rerun merely to merge. Preserve historical evidence and the tag.

## Transport and ownership

`--uart-pty` is an opt-in ARM-family supervisor feature; PL-only does not create a
PTY and rejects this option. One supervisor owns one PTY master, a raw slave
anchor and a generation-scoped alias `/tmp/vzarm-XXXXXX/uart`. The directory is
0700, slave0600. CLI status exposes alias, generation, enabled/closed state and
queue/cumulative loss counters. Clients must use this alias, not persist a
resolved /dev/pts number. It is a local trusted-user byte stream, not a network,
public plugin ABI, login service or message-completion protocol.

Exactly one cooperating terminal/program may read/write the slave at a time.
Multiple same-user clients cannot be made exclusive by this PTY API and are
unsupported: their reads compete and writes interleave. The supervisor's anchor
permits detach/reopen without HUP polling loops; client attachment is not a
liveness signal and no reliable attached-client count is claimed. Configure the
client raw, CS8, no echo, no CR/LF translation or software flow control. The host
slave and qualification guest TTY use these settings. Termios belongs to the
shared slave; clients must not leave canonical/echo settings behind.

Reuse QEMU's real PS UART with stdio chardev. Its stdout remains a private
nonblocking pipe consumed only by the supervisor. Input uses a private bounded
nonblocking socketpair to QEMU stdin, with MSG_NOSIGNAL on host sends. The pinned
Cadence UART retains partial TX writes and installs its writable watch; input
read capacity follows the actual UART FIFO. No forced UART values/host echo.
Before terminal fan-out or eviction, every collected output byte goes through
the existing Linux/SMP incremental verdict parser. Bare-metal firmware-marker
projection is preserved. Sticky Linux first failure, bounded 170-byte
diagnostic, 2048-byte display tails and bounded console evidence remain intact.
PTY readers never compete with that observer. No GUI terminal panel is added.

## Bounded admission and loss policy

Each application-direction FIFO is 4096 bytes. Every event-loop turn performs
bounded nonblocking IO; only pending writable descriptors request POLLOUT.
Guest->terminal preserves FIFO order and drops NEW bytes when the mirror FIFO is
full, independently of observer parsing/logs. Counters expose exact mirror drops;
the first overflow emits a bounded diagnostic. Kernel PTY buffering is also
finite. An absent/slow reader cannot backpressure QEMU or simulation control.
This is a coalescing/lossy terminal mirror, not lossless waveform capture. No
ASCII loss marker is inserted into binary payloads; inspect status counters.

Terminal->guest stops reading master at application capacity. Linux kernel PTY
buffers and the bounded QEMU input socket add finite buffering; partial client
writes/EAGAIN provide backpressure. Admitted input is never silently dropped
while live. On stop/loss, input not yet forwarded is explicitly counted discarded;
forwarded bytes mean accepted by the QEMU socket, not guest consumption. Only a
guest response proves application receipt. Terminal disconnect does not flush
admitted bytes; reconnect in the SAME generation may read queued old output.
No attachment/reconnect resends bytes. Tests cover binary 0..255, fragmented IO,
queue saturation, and specific deliberate data/lifecycle defects.

While process-paused, accept input up to capacity but do not forward it. Resume
preserves order and pending bytes. Previously forwarded data may remain in QEMU.
GDB halts CPU execution independently: QEMU IO may fill RX FIFO even while CPUs
are stopped, then input socket/PTY backpressure applies. Do not promise precise
UART consumption timestamps or that GDB halts device IO. No control waits for
terminal/guest draining. Joint pause still requires confirmed process stop plus
a settled worker boundary. SystemC remains the sole PL time authority; host byte
arrival is not simulated baud timing or a post-edge stimulus timestamp promise.

## Lifecycle and acceptance

Cold restart confirms/reaps QEMU and worker, closes master/input/anchor, unlinks
old alias and creates a new generation/PTY. Already-open old slave descriptors
are hung up; they can never reach the replacement. Old queued bytes are not
replayed. Startup rollback, either peer dying, shutdown and supervisor exit use
the same cleanup. Final closed status retains counters but exposes no live alias.
Repeated cleanup checks include descriptors, aliases, both children and old FDs.

Qualify with a project-owned bounded UART packet fixture in Linux using the real
TTY driver, both single-core and --smp, plus direct bare-metal MMIO UART RX/TX.
The fixture validates packet sequence/data/checksum and returns transformed data,
not a blind loopback. Stress output emits split verdicts through the actual UART.
Retain191 existing names, fresh Debug/Release/UBSan, separate PL-only and live
actual-display/genuine two-context GDB/DMA gates. No mocks/saved receipts replace
live integration. Record exact sources/artifacts/commands, failures and coverage.

Implementation and required author qualification are complete: 209/209 in
Debug/Release/UBSan,97/97 PL-only and actual-display/genuine-GDB checks.
[Results](PHASE3A_RESULTS.md) bind 221 implementation inputs and retained attempts.
PR #9 merged exact approved `a941cdd18e04df905fc90b40cdbe00500b89eb4b` as
`2e961a81c1eb71ec639942a3117850ddf17bb417` with an exact-head guard, identical tree and all221 hashes.
Independent focused review and author full execution remain separate; no tests
were rerun merely to merge. Phase3B proceeds on `feat/spi-device-plugin`.

## Setup and practical use

No new dependency or QEMU/Remote-Port patch is needed. The host implementation
uses Linux libc PTY/termios/socket primitives. Existing lockfiles, SDKs, SystemC
3.0.2, Verilator 5.052, GHDL 6.0.0 and optional desktop/integration pins remain.
`VZLAB_UART=ON` builds the optional qualification guests; it requires ARM/Linux.
The runtime `--uart-pty` option works with existing ARM-family modes regardless
of whether those additional fixtures are built. PL-only needs no QEMU/ARM SDK.

```bash
# After the existing pinned core, desktop and phase2a/b/c/d bootstrap commands:
cmake -S . -B build/uart-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON -DVZLAB_ARM=ON -DVZLAB_LINUX=ON \
  -DVZLAB_DMA=ON -DVZLAB_SMP=ON -DVZLAB_UART=ON
cmake --build build/uart-debug -j8
build/uart-debug/vzlabctl --linux --uart-pty serve
build/uart-debug/vzlabctl status
build/uart-debug/vzlabctl resume
# In another terminal, copy the current `endpoint=` from status:
socat STDIO,raw,echo=0 FILE:/tmp/vzarm-XXXXXX/uart,raw,echo=0
# Exit socat by closing its terminal, then restore local terminal if necessary:
stty sane
```

`picocom --flow n --baud 115200 <endpoint>` is another conventional client;
its local escape keys are handled by picocom, not UART data. These command
examples are practical usage guidance; qualification uses the committed Python
client and real PTYs, without requiring either optional terminal utility.
Run clients inside WSL/Linux; this endpoint is not a Windows COM-port relay.
Host PTY baud settings do not impose emulated UART timing. Client raw mode with
TCSANOW avoids flushing pending mirror output on reopen. Existing minimal guests
produce boot/qualification console output; they are not a login shell and do not
start a getty. To exchange challenge packets with the supplied real UART fixture:

```bash
build/uart-debug/vzlabctl --linux --uart-pty \
  --initramfs build/uart-debug/uart_generated/initramfs.cpio.gz \
  --guest-dtb build/uart-debug/uart_generated/single.dtb serve
build/uart-debug/vzlabctl resume
python3 tools/uart_client.py /tmp/vzarm-XXXXXX/uart --hex 00010a0d0311137f80ff
# For --smp use the matching uart_generated/smp.dtb, with the SMP kernel.
# For bare metal:
build/uart-debug/vzlabctl --arm --uart-pty \
  --firmware build/uart-debug/uart_generated/firmware.elf serve
```

Stop an existing supervisor before launching a different one on the same socket,
or give each session its own `--socket`. The client example expects the fixture's
next sequence to be1; reconnecting clients must continue its sequence or perform
a whole-platform cold restart explicitly. The Python `Client` class demonstrates
partial nonblocking writes, bounded waits, binary input/output and checked guest
response framing. It verifies the entire transformed response/checksum. Bad guest
responses are not repaired by the host.

Fixture request: A6/opcode/u16LE length/u16LE sequence/payload/u32LE FNV-1a.
Maximum payload256, initial sequence1. Opcode1 returns B7/op/length/sequence with
payload byte `input[i] XOR ((0x5a+sequence+i)&255)` and its checksum. Opcode2 emits
PASS, split failure,32768 padding bytes, a second failure, panic, later PASS and
an end marker. The first failure must remain sticky through eviction/overflow.
The Linux test guest requests4Mbit/s via the real driver to contain stress-test
execution time; it is not a timing-accuracy or measured-baud qualification.
The bare-metal fixture polls real UART FIFO registers, not host register shadowing.
The Linux binary fixture sets console loglevel4 after startup: late informational
printk notices cannot interleave payloads; kernel errors and panics remain visible
and would fail the protocol comparison. Ordinary UIO/DMA/SMP guests are unchanged.

IPC layout version6 carries fixed-width UART counters/state/epoch and a bounded
96-byte alias. No pointer or function table crosses IPC. CLI uses `availability`
and `epoch` labels to distinguish UART metadata from existing snapshot state and
generation. Text status escapes binary/control bytes as hex; PTY and `uart.log`
retain original bytes. UART and QEMU diagnostic evidence have **independent 1 MiB
per-generation quotas**, with an explicit quota warning; parsing continues after
capture fills. This prevents IRQ tracing from exhausting the UART log budget.

`availability=0`: disabled; 1: live endpoint; 2: closed. Counters describe bytes
accepted from the PTY master, forwarded into QEMU's socket, pending in application
queues or discarded on close; mirror counters describe observed, forwarded,
pending and dropped-new output. They do not count unread kernel-buffered bytes as
client/guest consumption. Closed/session-loss invalidates all remaining raw
stream data, including kernel-buffered bytes; there is no replay or byte-delivery
acknowledgement across generations. IO errors close the endpoint, report errno
and preserve UART observation; status shows the closed endpoint. Same-epoch
admitted input survives ordinary detach/reopen. Do not use two readers at once.

If no output appears, check current epoch/availability, process pause/GDB state,
guest program behavior and raw/flow settings. If `output_dropped` is nonzero the
terminal mirror is incomplete; consult independent bounded UART evidence and
sticky verdict. A host write success means kernel acceptance, not guest receipt.
Use the guest protocol for end-to-end confirmation. Only normal supervised
lifecycle can unlink aliases; after uncatchable supervisor SIGKILL, manually
remove its stale runtime directory and verify a live CLI epoch before attaching.
A saved /dev/pts number or stale alias is never a valid reconnect identity.

## Qualification entry

```bash
ctest --test-dir build/uart-debug -R '^uart\.' -j3 --output-on-failure
python3 scripts/validate_uart_gui.py --build build/uart-debug \
  --output docs/validation/uart/new-gui-attempt
python3 scripts/validate_uart.py --output docs/validation/uart/new-full-attempt
```

Use fresh directories. The full entry preserves every191 prior test name,
rebuilds Debug/Release/UBSan with optional fixtures, enables PTYs for the existing
Linux/DMA/SMP sessions, reruns actual display/two-context GDB/DMA, and builds a
separate PL-only configuration. Project instrumentation does not cover ordinary
QEMU, installed SystemC/SDL/graphics, guest kernel/firmware or toolchain builds.
