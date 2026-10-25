# Phase 3B — project SPI EEPROM

Current instructions and the v2.1 amendment govern. Base is PR9 merge
`2e961a81c1eb71ec639942a3117850ddf17bb417`. This is a finite project-defined
EEPROM-style device, not a claim of physical-chip compatibility.

## Register and wire contract (written before implementation)

One controller at GP0 0x43c20000, 4096-byte decode; aligned full 32-bit accesses
only. `designs/spi/registers.json` generates the C/VHDL constants. Offsets:
ID0, COMMAND4, TX8, RX12, STATUS16, DIVIDER20, COUNT24, ERROR28.
ID=0x56535031. COMMAND values SELECT1, DESELECT2, START3, CANCEL4, RESET5,
ACK6. TX/RX low8 bits; writes with high bits or unsupported offsets/commands,
partial strobes, misalignment or invalid divider return AXI error. TX/DIVIDER
changes require idle. Divider1..65535 gives one SPI half-period per N FCLK0
edges (fixed100MHz, distinct from GCLK). Reset divider2. No new SPI IRQ; guest
polls sticky byte-terminal status. STATUS BUSY1, DONE2, FAILED4, CANCELLED8,
SELECTED16. ERROR0 normal,1 illegal sequencing,2 unknown/released active MISO.
COUNT counts completed bytes, reset0; RX updates only on a complete byte.
START requires selected/idle and clears previous byte terminal/error. ACK clears
idle terminal/error. SELECT/DESELECT require idle. CANCEL while busy terminates
once, drops CS, sets CANCELLED, never completes that byte. RESET aborts, drops CS,
returns reset register values. Fabric reset does the same asynchronously. A
cancellation accepted on the final falling edge wins over controller completion.
If all eight rising samples of the final payload byte already occurred, CS
release can commit a complete EEPROM write even when the controller reports
CANCELLED; those wire effects are not rolled back. Before that eighth sample,
the incomplete frame is discarded. Completed
prior bytes are retained in COUNT; reset clears it. Subsequent transactions work.

Mode0, MSB first, eight rising sample edges and eight falling drive edges per
byte. Idle SCLK0, CS_n1, MOSI0. SELECT asserts CS with SCLK0. START establishes
bit7 before the first rising edge. Each rising edge samples resolved MISO;
falling edges advance MOSI. DONE is published only after the eighth falling
edge, with SCLK0. No automatic CS pulse between bytes. Full-duplex RX includes
header bytes, which return0. RTL implements shifting and all pin transitions.

Public C11 plugin resolves reset_n, CS_n, SCLK and MOSI read/subscribe handles,
and binds one push-pull MISO driver with explicit Z release. It samples MOSI on
rising SCLK and changes MISO on falling SCLK or CS assertion/release. No device
wall-clock deadline. Central Net resolution and deferred updates feed the next
RTL sample; MISO value/known are explicit adapter inputs. Legitimate deselected
Z is accepted. Active sample X/Z produces FAILED/error2 and a timestamped
resolver diagnostic, never silently converts to a successful binary read.

## EEPROM framing and lifecycle

256 bytes initialized on cold create to `(address*29+7)&255`. READ03 or WRITE02,
then8-bit start address, then length1..16, then exactly length data/dummy bytes.
No wrap: address+length<=256. READ returns bytes during dummy clocks; WRITE
returns0. Write payload is staged privately and committed only on CS rising
with an exact complete valid frame. Extra bytes, short/partial frames, unsupported
command/range discard the complete staged write. Device memory survives
controller/fabric reset. Fabric reset discards the pending frame without commit
and releases MISO. Controller RESET and CANCEL end CS framing: a physically
complete valid write may commit; an incomplete one is discarded. Cold
paired restart creates a new plugin/process and deterministic memory, no disk
persistence. Invalid protocol returns0; controller cannot certify device framing.
Guest verifies complete results and unchanged surrounding bytes.

Public ABI remains provisional v1; no SystemC/C++ objects cross it. Reuse host
connect rollback, validated handles, committed reads, staged drives and session
fault on callback failure. No callback retry/private-state rollback. Graph
replacement requires a fresh worker. The controller is optional (`VZLAB_SPI`),
selected with `--spi` and compatible with the existing --smp/--uart-pty profiles.
No host register emulation or memory-copy shortcut.

Pause holds the established joint process/settled-worker boundary, including
mid-byte shift state and private device frame. GDB halts CPUs independently;
PL may progress to an RP horizon before the existing cooperative transport wait.
Controls do not promise a byte stays active just because CPU stopped. Peer loss
invalidates pending operations; paired cold restart reaps both, creates fresh
state/generation, and never replays MMIO or old plugin events. UART observation,
DMA/SMP and existing input admission rules remain unchanged. Host arrival and
Remote-Port scheduling do not establish physical SPI or Cortex-A9 timing.

## Qualification obligations

Retain209 full and97 PL-only names. Fresh native GHDL and generated Verilator
comparisons use declared expected-known/release roles, zero/one and16 recorded
random seeds. Independent pin decoder and device expectations check first/last
bit, edge/CS order, byte completion, full data/guards, reset/cancel and recovery.
Wrong-edge, corruption and premature completion controls must fail specific
assertions. Real Linux UIO guest checks the production MMIO/pins/public plugin
path; live pause/GDB, peer-loss/restart, display, UART/DMA/two-CPU gates remain
required. No mocks or previous receipts count as fresh execution. Results and
sanitizer boundaries will be recorded separately before marking the PR ready.

IPC version7 preserves native record sizes; optional ARM signal14/15 are paired
32-bit SPI STATUS/COUNT roles. Both must be absent or present; PL-only role
widths remain unchanged. Old version6 peers are rejected during handshake.

## Reproduce and operate

No dependency pin, installation or upstream patch changes. Existing core,
ARM/Linux, DMA/SMP and optional desktop bootstrap steps apply. Configure never
fetches dependencies; SPI requires ARM/Linux and the existing GHDL pipeline.

```bash
cmake -S . -B build/spi-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DVZLAB_VHDL=ON -DVZLAB_ARM=ON -DVZLAB_LINUX=ON -DVZLAB_DMA=ON \
  -DVZLAB_SMP=ON -DVZLAB_UART=ON -DVZLAB_SPI=ON -DVZLAB_BENCH=ON
cmake --build build/spi-debug -j8
ctest --test-dir build/spi-debug -R '^spi\.' -j3 --output-on-failure
build/spi-debug/vzlabctl --spi --uart-pty --arm-evidence build/new-spi-session serve
build/spi-debug/vzlab-bench
build/spi-debug/vzlabctl resume
# --spi --smp selects two active CPUs with the same SPI guest/real DMA hardware.
build/spi-debug/vzlabctl status
build/spi-debug/vzlabctl pause
build/spi-debug/vzlabctl restart
build/spi-debug/vzlabctl shutdown
build/spi-debug/vzlabctl stop
python3 scripts/validate_spi.py --output docs/validation/spi/new-full-attempt
```

Use a fresh evidence destination. `--spi-model` and `--spi-device` are explicit
trusted qualification overrides for the fixed graph, not a discovery/configuration
framework. They require --spi. Disable VZLAB_SPI before Linux/ARM in reused
caches. PL-only builds require neither these integration SDKs nor desktop deps.
The bench displays controller status/count and identifies the external project
EEPROM; there is no SPI editor, waveform viewer or terminal panel. Status signal14
is SPI STATUS and15 COUNT when their paired width is32. Main GPIO/IRQ and DMA
roles remain intact. UART PTY usage/overflow rules are unchanged from Phase3A.

The ordinary guest maps the named UIO device, verifies all256 cold bytes, writes
four bounded frames including address240/last byte255, compares the complete
memory after each, and verifies unchanged memory after incomplete/crossing frames.
It then reports `VZLAB PASS LINUX-UIO` and repeatedly starts slow bytes while
monitoring real GPIO inputs. `vzlab_spi_active` is a real guest symbol immediately
after its START MMIO barrier. Direct GDB uses `spi_generated/linux/init` symbols
and the supervisor's current `gdb=` UNIX socket; a conditional stopped-target
receipt plus SPI BUSY observation proves the active-transfer gate. With --smp,
use the existing two-context GDB qualification for both CPUs. No custom RSP proxy.

A valid firmware frame must send opcode/address/length before payload/dummy data.
Header reads return0; invalid device framing has no independent error wire and
returns0, so applications must verify their readback. Illegal controller writes
return AXI errors and ERROR1; active MISO X/Z returns FAILED/ERROR2, releases CS
and emits a timestamped diagnostic. Check CS framing, byte order, divider, named
UIO mapping, current session generation and UART first-failure before retrying.
ACK clears an idle terminal; START clears byte-terminal/error while selected.
No simulated EEPROM program delay, write-enable latch, wear, physical clock/baud,
cache, analog setup/hold or hardware throughput fidelity is claimed.

Bus/pin evidence is opt-in via `--arm-evidence`. It uses the existing1MiB
per-generation quota and explicit truncation marker. SPI rows record physical ps,
CS/SCLK/MOSI, resolved MISO, status and completed count; their legacy `rx` label
projects current AXI RDATA (which may be another register), not a separate shift
register trace. Use BUS reads at RX offset0x0c to identify actual received bytes.
Independent native/compiled pin assertions and full guest comparisons establish
data correctness without relying on that diagnostic label or on capture retention.

Implementation and required author gates completed:233/233 per full profile,
97/97 PL-only and actual SPI/SMP/UART/DMA/direct-GDB display qualification.
[Results](PHASE3B_RESULTS.md) record243 bound inputs, exact commands/artifacts,
retained attempts and sanitizer limits. PR10 is ready and stays unmerged for
independent review. No new independent validation is claimed.


Independent R1 review found that SPI_UNKNOWN bypassed the capture quota at
`d51910a413ba7f7482e730fbc11b9e6ba0da073e`. R1 is corrected and awaiting independent re-review;
[PHASE3B_R1.md](PHASE3B_R1.md) supersedes the earlier quota claim. The corrected
policy caps the whole stream at1048576 bytes including one reserved terminal
notice, shared by BUS/SPI/error/IRQ/reset/DMA rows. Capture saturation never
clears or changes the controller's error, completion or acknowledgement state.

R1 fresh author qualification passed236/236 in Debug/Release/UBSan and97/97
PL-only, preserving all reviewed names, with real capture growth/recovery,
reviewed-source sensitivity and live display/GDB gates. See the correction report
for exact commands/hashes. PR10 remains unmerged; Phase3C is deferred.
