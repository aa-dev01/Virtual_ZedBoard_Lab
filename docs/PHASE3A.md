# Phase 3A — session-owned host UART PTY

Current user instructions and the binding v2.1 amendment take precedence. Base
`7e12833242e72d33d0a18d5548c751e5e9c89db3` merges exact approved PR #8 head
`25022a233ec5e40d3fe33a33e3051f0cef27c2a6`, identical tree/all209 hashes.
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
the existing incremental verdict parser. Sticky first failure, bounded170-byte
diagnostic,2048-byte display tails and bounded console evidence remain intact.
PTY readers never compete with that observer. No GUI terminal panel is added.

## Bounded admission and loss policy

Each application-direction FIFO is4096 bytes. Every event-loop turn performs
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
No attachment/reconnect resends bytes. Tests cover binary0..255, fragmented IO,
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

Implementation and qualification remain in progress; the new PR stays draft
until required gates pass and remains unmerged for independent review.
