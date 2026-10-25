# Phase3C — resolved open-drain I2C

Current instructions and the binding v2.1 amendment govern. Base is exact PR10
merge fca5cef9042fdb0af5b79a8970933a9d3717dd7d, approved48043e1; identical tree
and all250 implementation hashes. Independent source/focused-host/selected-evidence
checks remain separate from author full emulator/guest/GDB/GUI runs. No tests
were rerun merely to merge. Preserve historical evidence and Phase1A tag.

## Controller contract (recorded before implementation)

One master, seven-bit address, polling byte operations at GP0 0x43c30000/4096.
`designs/i2c/registers.json` generates C/VHDL constants. Full aligned32-bit MMIO
only. ID0=0x56493231; COMMAND4; TX8/RX12 low8; STATUS16; DIVIDER20; COUNT24;
ERROR28; TIMEOUT32. Divider2..65535 FCLK0 cycles per low/high hold; default4.
Fixed FCLK0=100MHz, distinct from external GCLK. TIMEOUT16..65535 (default4096)
is a per-command total cycle budget, including stretching and stuck-bus waits.

COMMAND: START1 (also repeated START), STOP2, WRITE3, READ_ACK4, READ_NACK5,
CANCEL6, RESET7, ACK8. STATUS: BUSY1, DONE2, FAILED4, CANCELLED8, ACTIVE16.
Each accepted command produces exactly one terminal state. START requires an
idle or active bus, WRITE/READ/STOP require ACTIVE. Commands while BUSY are
rejected except CANCEL/RESET. START/WRITE/READ/STOP clear prior terminal/error.
ACK clears idle terminal/error. Failed command releases master SCL/SDA and clears
ACTIVE, with ERROR: NACK1, unknown/contention/inconsistent-write2, timeout3, sequence4 for rejected
MMIO. RX changes only on complete successful READ; COUNT counts successful byte
reads/writes (modulo32bit), not START/STOP, reset0. NACKed WRITE is failed/not
counted. READ_ACK pulls SDA low for clock9; READ_NACK releases it. CANCEL aborts
current command, releases both contributions, returns CANCELLED and clears ACTIVE.
RESET/fabric reset release both and restore register defaults; an in-flight
operation is reset-cancelled and its prior partial RX is discarded. RESET is a
separate explicit barrier, not a successful byte completion. Subsequent START
requires resolved idle levels; timeout/retry never fabricates a clear bus.

Both ports have explicit `*_i`, `*_o`, `*_oe`, and input-known flags. Output values
are always0; oe1 pulls low, oe0 releases. Central pull-ups/Net resolution determine
observed SCL/SDA. SDA changes only after observing SCL low during data phases.
Releasing SCL is a request, NOT an observed high. High-hold timing and sampling
start only after resolved SCL is known high. START is SDA falling while SCL high;
repeated START releases SDA while SCL low, waits for resolved high, then asserts
SDA. STOP first establishes SDA low with SCL low, releases SCL and waits for high,
then releases SDA and checks resolved idle. Data is MSB-first,8 bits plus ACK.
The whole-command timeout bounds all waits, including SCL held low and SDA stuck
at START/STOP. Unknown active levels fail with ERROR2, without false data or ACK.
No multi-master arbitration or automatic nine-clock bus clear; external faults
must be removed, then RESET/START is the documented recovery path.

## Project register peripheral

Public unchanged provisional C ABIv1, named reset_n/SCL/SDA read/subscribe handles
and two OPEN_DRAIN driver rights. Seven-bit address0x52. On a write address ACK,
first byte selects register0..31. Registers0 ID=0xA7 and1 version=1 are read-only;
2..15 read deterministic `(index*17+3)&255`;16..31 are writable, cold0. Reads
increment a bounded pointer; writing data increments it. Out-of-range pointer,
read-only data write, unknown address and bytes beyond the bank NACK. Reads
beyond31 return0xFF (no address wrap); guest must bound accesses. At most16 data
bytes per addressed segment; extras NACK/return0xFF. A repeated START resets
address/segment decoding and retains the pointer. Master ACK continues a read;
master NACK ends device transmission until START/STOP. Each complete acknowledged
data byte commits immediately; completed writes are not rolled back by abort.
Incomplete bytes are discarded. Fabric reset clears decoder/pointer and releases
drives while preserving committed register bank; cold worker restart initializes
all state freshly. A project-specific reset_n sideband is driven by RTL (one FCLK low pulse on
controller RESET/CANCEL, held low by fabric reset). It cancels the device's frame
and timers and resets its pointer, preserving committed bank bytes. This is an
explicit lab wire, not an I2C standard feature or host-side transaction repair.
It permits recovery after a partial read that left the slave pulling SDA low.
External stuck-low sources still have to be removed before reset/START succeeds.

The normal device stretches each address/data-ACK low period once for500000ps
using a replaceable host timer cookie. It starts stretching only while resolved
SCL is low, and releases on its simulation deadline. Stale cookies are cancelled
on reset/START/STOP; expired cookies are ignored unless still armed. Pause retains
pending timers/drives. Timer callbacks use committed reads and staged effects;
failures fault the whole session without retry. Only the owner calls SystemC.

## Integration and limits

Optional VZLAB_I2C and --i2c use existing ARM/Linux/UIO, with --smp compatibility.
No new dependency/patch/public ABI/guest-kernel driver. A fresh worker owns the
fixed graph; replacement/cold restart reaps the pair and resets generation/state,
never replays commands. Genuine GDB stops CPUs independently; existing bounded
Remote-Port/owner-control behavior and honest joint pause apply to active I2C.
The corrected1MiB TOTAL shared capture budget includes its one notice and covers
new I2C rows. Existing SPI/UART/DMA/PL-only profiles remain. No physical chip,
analog rise time, arbitration, ten-bit address, networking, framebuffer, broad
configuration, waveform tooling or checkpoint support is claimed.

Required evidence: retain236 full and97 PL-only names; native GHDL/compiled
comparison zero/one plus16 recorded seeds; independent edge/ACK/START/STOP/read
assertions, real C11 device/guest including SMP, stretch/stuck/X/contention/reset/
cancel/recovery/pause/GDB/peer loss. Wrong-edge, illegal high-drive, ignored-stretch
and premature-completion controls must fail specific assertions. Fresh full
Debug/Release/UBSan, separate PL-only and affected live display checks are required.
Source/artifact identities, all attempts and sanitizer scope remain separate from
independent review. PR stays draft until gates complete, then ready/unmerged.

## Reproduce setup and launch

No new downloads or patch: reuse the explicit pinned bootstrap commands in
BUILD/PHASE2A/PHASE2B/PHASE2C/PHASE2D. Normal CMake never fetches dependencies.

```bash
cmake -S . -B build/i2c-qualified-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DVZLAB_VHDL=ON -DVZLAB_ARM=ON -DVZLAB_LINUX=ON -DVZLAB_DMA=ON \
  -DVZLAB_SMP=ON -DVZLAB_UART=ON -DVZLAB_SPI=ON -DVZLAB_I2C=ON -DVZLAB_BENCH=ON
cmake --build build/i2c-qualified-debug -j8
build/i2c-qualified-debug/vzlabctl --socket /tmp/vzlab-i2c.sock --i2c --uart-pty serve
# In another terminal (add --smp to serve for two active CPUs):
build/i2c-qualified-debug/vzlab-bench --socket /tmp/vzlab-i2c.sock
build/i2c-qualified-debug/vzlabctl --socket /tmp/vzlab-i2c.sock status
python3 scripts/validate_i2c.py --output build/new-i2c-evidence
```

The I2C guest and SPI guest are finite alternate demo profiles; select one of
`--i2c`/`--spi` per session. All targets can coexist in a build; prior bare-metal,
Linux, DMA, SMP and UART profiles remain. Headless requires no SDL/ImGui:
set VZLAB_BENCH=OFF. PL-only fresh configuration needs no I2C/QEMU/Linux SDK.

ARM snapshot roles8/9 are I2C STATUS/COUNT32; roles10/11 are resolved SCL/SDA1,
including X/Z masks. The entire group is present or absent. IPC version8 retains
layout sizes and rejects mismatched peers; public device ABI and PL-only roles
are unchanged. Bench labels this external project register device separately.

For direct GDB use the session-owned socket shown in supervisor.log, with the
generated `i2c_generated/linux/init` ELF and `break vzlab_i2c_active`. The strict
qualification helper verifies stopped registers/PC and both contexts with SMP;
an unconditional printed marker is not attachment proof. Pause first stops QEMU,
then the owner reaches the documented stable boundary. Resume preserves the
active command and simulation timer. Peer loss/cold restart discards all state.

A NACK reports FAILED/ERROR1: ACK clears the terminal, then a new START is allowed
if resolved idle. X/contention reports ERROR2; stuck low reports ERROR3 before the
whole-command budget expires. Remove the external fault, RESET, then START.
RESET cannot force an externally held line high. Captures use the existing strict
shared1MiB budget, including the one notice; full capture does not stop protocol
recovery/control. Capture stays opt-in in the normal bench.

Qualification uses a fresh scripted wired peer for native GHDL/compiled pin
comparison, and the actual C11 device separately in the production adapter/guest.
Each backend closes its own output-enable feedback against recorded external
low/release stimuli. Comparison begins at an explicit reset assertion following
inactive-reset setup, matching production. All19 outputs are expected-known in
that window; reference unknowns fail rather than becoming wildcards. Zero/one
and16 named random seeds are recorded, without arbitrary-HDL certification.

## Qualification map and coverage boundaries

The full profile adds31 names to the previous236. Twelve adapter cases cover
complete bank/guard/count checks; ACK/NACK and bounds; actual X and contention
on either wire; external stuck low and recovery; fabric reset; cancellation at
multiple byte phases and during an armed stretch; discarded partial writes with
completed writes retained; and real pause preserving a pending timer/drive.
Five production-adapter controls select wrong edge, illegal high output, ignored
stretching, premature completion and corrupted C11 device data. Five native/
compiled cases compare the normal and four defective RTL variants. The other
nine checks cover strict external C11/sole exports, build provenance and seven
real guest/supervisor cases (single, SMP, single/two-context active GDB, lifecycle,
startup rollback, corrupted-device assertion). All potentially hanging processes
have CTest or subprocess deadlines; those deadlines alone are not recovery proof.

`tests/i2c/peripheral.py` records the scripted external stimuli and382 independent
register/handshake checks, then compares19 outputs over6988 settled half-cycles
for each initialization run. That is2,389,896 compared fields per variant/profile.
The native fixture is a fresh deterministic peer, not the C11 implementation;
actual public device feedback is tested separately by `adapter.cpp`, independent
C11 compilation and `integration.py`. A reference mismatch fails even when its
independent register assertions happen to pass. Deliberate variants must hit the
named protocol assertion; an unrelated process timeout does not satisfy them.

`tests/i2c/integration.py` verifies real guest data/guards/byte counts, actual active
BUSY at the strict direct-GDB breakpoint, stable acknowledged pause, advancement
of the pending byte after resume, both peer-loss paths, cold-generation state and
reaping/resource invariants. SMP GDB inspects both CPU contexts. The same guest
full-bank initialization expectations run after every restart, detecting stale
memory or replay. Existing SPI/UART/DMA/SMP fixtures remain separate and are rerun.
The actual-display entry extends the existing SDL Linux smoke path with the I2C
ELF/active breakpoint and asserts the BUSY snapshot before accepting its gate.

The fixed digital pin graph and register protocol are qualified fixtures, not
arbitrary VHDL, a named chip, physical I2C rate/rise-time fidelity, or multi-master
behavior. Data changes are permitted at the declared low phases. The divider is
a hold count, with extra FSM/observed-level cycles; it is not a promised wire
frequency. Choose divider/whole-command budget consistently; a command exceeding
its budget terminates with TIMEOUT. Removing a physical fault is outside RESET.
