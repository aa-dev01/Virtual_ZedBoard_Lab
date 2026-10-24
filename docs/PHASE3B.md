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
cancellation accepted on the final falling edge wins over completion. Completed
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
controller/fabric reset; reset discards pending frame and releases MISO. Cold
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
