# Virtual ZedBoard — Master Architecture v2.0

Decision owner: primary implementation agent, with Abdullah Al-Ahmad. Date: 20 October 2026.

Status: implementation contract for Phase 1; conditional integration gates for Phase 2. The public device header is delivered and tested independently. The simulation runtime is not implemented by this review.

## Executive peer review

The attached plan has a better device-plugin concept and a more specific waveform strategy than the original. It also contains serious incompatibilities around SystemC time, external combinational settling, DMA visibility and runtime replacement. The original plan left SystemC ownership insufficiently explicit and made the small-event ABI unnecessarily expensive. We fix both plans.

### Adopt immediately

1. Split device plugins into simulation and optional presentation halves, instantiated in different processes and confined to their respective owner threads.
2. Resolve port names into integer pin/driver handles during connect, and cache optional extension tables before execution.
3. Use CLAP-style discoverable extension tables, while defining our own versioning, lifecycle, ownership and thread contract. CLAP is precedent, not a dependency. [S07]
4. Render dense digital traces using custom ImDrawList geometry from multiresolution summaries; reserve ImPlot for numeric metrics and slow analog-style plots.
5. Keep the PL/plugin interface independent of the PS backend, retain headless CI, integrate LED/display duty cycle, and explicitly handle Zynq IRQ/FCLK details.
6. Use libsigrokdecode as an optional decoder sidecar, with its Python/GPL obligations explicit, after the native capture format is stable.
7. Limit the initial product to Linux. Use SDL3 and OpenGL 3.3; no present requirement warrants OpenGL 4.5, Vulkan, Windows COM drivers or JTAG/DAP emulation.

### Reject or repair

- A separate clock wheel cannot replace the SystemC kernel while using existing SystemC AXI transactors. `tlm2axi_bridge` creates SC_THREAD processes and blocks on wait(), FIFOs, clock edges and completion events. [S01]
- One eval() per distinct physical timestamp does not settle feedback crossing between RTL and external device models. Verilator can converge internal logic during eval(); external input changes need additional activations. [S02]
- `icount shift=1` means two virtual nanoseconds per executed guest instruction, not measured 500 MIPS on the host or calibrated 667 MHz Cortex-A9 timing. [S03]
- Posted MMIO writes and "IRQ lateness <= one quantum" require proofs about ordering/transport. They are not default correctness properties.
- Guest RAM must not be writable through unrestricted external raw pointers. That bypasses QEMU bookkeeping and current address decoding. [S04, S05]
- A pure C ABI does not make arbitrary libraries unload-safe. Pending callbacks, TLS destructors, registered SystemC objects, plugin tasks and outstanding leases can outlive dlclose().
- A scalar pin change does not warrant allocating a shared-memory lease. Our new ABI stores small payloads inline.
- `--x-assign fast` is not an acceptable verification policy. It also does not specifically mean "initialize every VHDL U to zero": explicit X replacement and initial-state replacement are separate controls. [S06]
- XDC import binds a supported exported pin mapping. It does not automatically simulate every original Vivado project, encrypted IP or arbitrary Tcl expression.
- "All internal registers match GHDL at every edge" is not a valid general comparison criterion after synthesis/optimization. Compare declared observable projections after delta settling, with an explicit initialization/reset policy.
- QEMU migration plus Verilator save/restore is not sufficient for a coherent whole-platform checkpoint.
- Generic numeric min/max summaries cannot correctly render arbitrary four-state buses or feed protocol decoders.

## Architecture decision records

| ADR | Subsystem | Original plan | Attached plan | Final unified decision |
|---|---|---|---|---|
| 001 | Time owner | `(ps,delta)` scheduler plus SystemC; ownership ambiguous | PL priority queue is master | SystemC owns PL time and delta progression from Phase 1; stamps are observations |
| 002 | External settling | Repeated settling implied | One eval per timestamp | Event-sensitive adapter and net resolver re-activate until quiescent |
| 003 | QEMU timing | icount approximation and safe horizons | shift=1 treated as A9-like speed | Fixed, recorded instruction scale; no microarchitectural accuracy claim |
| 004 | MMIO | Acknowledged first | Posted writes | Acknowledged transaction completion; defer posted mode |
| 005 | IRQ causality | Prevent past events in strict mode | Accept quantum skew while armed | RP timing profile explicitly approximate; measured lateness; strict CPU coupling unavailable until verified |
| 006 | PS | AMD QEMU primary | AMD QEMU, Renode spike | One AMD QEMU baseline; bounded Renode contingency only if it fails |
| 007 | DMA | Transaction route first | Shared guest-RAM dereference | QEMU-managed guest-physical transactions; brokered optimization is later work |
| 008 | VHDL | GHDL reference plus synth-to-Verilator | Same, with naming preferences | GHDL 6.0.0 reference; fast path cross-checked per design; preserve symbol sidecars |
| 009 | Unknowns | Four-state boundary, reference checks | fast X substitution | Seeded fast verification plus native GHDL reset/unknown tests; no implied four-state internals |
| 010 | Bidirectional pins | Resolved external net model | Handles, without concrete Verilator split | Explicit input/output/enable triples; checked `--pins-inout-enables` alternative |
| 011 | Device ABI | Leased payload for every event | Contract only, CLAP-style | Delivered C header: inline union, pin/driver handles, bulk/state extensions |
| 012 | Presentation | Separate UI, no permanent ImGui ABI | Two-halved plugin | Optional UI factory in separate process; no permanent ImGui C++ ABI |
| 013 | Hot replacement | Worker restart for HDL runtimes | dlclose/dlopen at quantum boundary | Device reload under unload-safe contract; HDL replacement restarts worker |
| 014 | Native UI | SDL2/OpenGL/ImGui/ImPlot | SDL3 or GLFW/OpenGL4.5 | SDL3/OpenGL3.3; custom digital waveform layer |
| 015 | IPC | Leased buffers and SPSC queues | Shared pin pages, seqlocks, SPSC | SPSC commands plus owned immutable snapshots; no racy plain-data seqlock |
| 016 | Debug | Direct QEMU GDB; advanced JTAG separate | RSP proxy with program_fpga | Direct GDB plus control CLI; optional proxy deferred |
| 017 | Decoders | Native incremental decoders | libsigrokdecode | Optional isolated sidecar with exact trace/sample adapter |
| 018 | Vendor IP | Explicit models or rejection | Open RTL or TLM replacement | Minimal custom test slave + existing transactor; selected open routing only when needed |
| 019 | Workspace | Layout vs runtime checkpoint separate | Migration + model dump | Coherent barrier + all-participant state; otherwise deterministic reset/replay |
| 020 | Phase-1 scope | Full initial bench | Similar | Counter/debounce plus minimal open-drain and external-combinational semantic fixtures |

## 1. Time authority, kernel ownership and delta cycles

### Final kernel model

One OS thread in plsim owns the Accellera SystemC kernel. Call `sc_set_time_resolution(1, SC_PS)` before creating any SystemC time objects. Use SystemC 3.0.2 as the Phase-1 candidate baseline, built with the same C++20/compiler/ABI as the worker. [S08]

Only the top-level runner enters `sc_start`. Plugins, the GUI, IPC threads and RTL wrappers never enter it recursively. A plugin-deadline priority queue is allowed as an implementation detail: its next deadline schedules a SystemC event, and only the kernel advances physical time. There is no second authoritative clock.

The Verilated model is plain C++ generated with `--cc`. A SystemC adapter is sensitive to connected input and clock changes, updates the model's context time from the kernel, calls eval(), and publishes output/enable changes through the net graph. The adapter can activate multiple times at one timestamp. Verilator's internal convergence and SystemC's inter-model update cycles perform different jobs. GHDL retains its native scheduling in the reference runner. [S01, S02]

Export `(time_ps, local_delta)` for traces, ABI events and debugging. local_delta is an ordinal derived from the kernel's progress at the current physical time, not an alternate event scheduler. Internal deterministic ordering includes actor id and sequence; kernel registration/sensitivity order must not become a hidden model dependency.

### Why one eval fails

Consider a combinational ROM connected to a PL output address:

1. RTL changes address at t.
2. eval() exposes that address.
3. ROM plugin computes and schedules new data at the next delta of t.
4. Net resolver changes the RTL's data input.
5. Another RTL activation computes a dependent combinational result.

Advancing to the next physical timestamp after step 2 leaves stale data. Conversely, an unregistered inverter loop may never settle; do not "fix" it by arbitrarily advancing time. Report oscillation with the involved nets.

For SPI, delta settling does not permit retroactive sampling. MISO must be prepared on the protocol's launch edge and sampled on its capture edge. A slave responding after a capture edge cannot change what the master already sampled.

### Scheduling and resolution contract

- A zero-delay host drive or timer is applied no earlier than the next delta.
- Clock edges use rational periods and a phase accumulator. GCLK and FCLK are distinct named sources.
- Apply synchronous input stimulus sufficiently before its sampling edge. GUI actions get a recorded, deterministic safe-boundary timestamp.
- Net resolution is central. A net has per-actor driver handles and a resolved read handle; inputs cannot acquire drive rights.
- Start with digital push-pull and open-drain, plus net pull policies. Open-drain allows only strong 0 or release; all released plus pull-up resolves 1; conflicting strong 0/1 resolves X and reports contention.
- Default unknown input policy at a binary RTL boundary is fail-with-diagnostic. A seeded coercion mode is an explicitly approximate profile.
- Detect no-time-advance oscillation with a configurable delta budget (initially 4096), instrumenting kernel stages/adapter activity without creating a self-sustaining zero-delay watchdog. Test the guard in a child process with a wall timeout as a final containment measure.
- A publish/checkpoint barrier requires no pending work at the current physical time, no executing callback and consistent model/driver state. `sc_start` duration endpoints alone do not prove this.
- A HOST PAUSE preserves pending timers and drives. It is not the plugin's stop lifecycle method, which prepares teardown and cancels its work.

### QEMU/SystemC synchronization

SystemC owns the PL event graph, while QEMU retains its own virtual clock. Remote-Port coordinates these domains; adopting SystemC does not solve every cross-process causality issue.

The Phase-2 initial profile is explicitly RP-temporally-decoupled and functionally timed. Start experiments with a 1000 ns maximum sync quantum and a recorded icount shift. These values are not certified interrupt-latency bounds. Use the same configured quantum units on both sides. Test PL IRQs while the CPU computes in RAM, polls MMIO and sleeps in WFI. Record source and delivery timestamps.

A future strict CPU-coupled profile is disabled until the PS adapter can enforce safe progress horizons, including autonomous interrupts and clock/reset events. A horizon says what cannot happen before a time; simply knowing the next scheduled clock edge is insufficient. In strict mode any past-timestamp delivery is an error. In the approximate RP profile, expose measured lateness rather than claiming it is always <= Q.

Keep initial MMIO writes acknowledged through transaction completion. Bound RTL waits in simulated time, preserve read-after-write ordering and do not advertise posted transport receipt as device acceptance.

`icount shift=1` maps guest instruction count to 2 ns/instruction. It does not provide actual host throughput, core-cycle timing or calibrated instruction timing. Single-threaded TCG remains necessary with icount. [S03]

## 2. Plugin ABI and hot-path ergonomics

The original header forced every event through an arena reference. Even a 1-bit transition then required lease bookkeeping, validation, indirection and reclamation. That is unnecessary. The attached handles/extensions/split model is the better starting point.

`include/vzlab_plugin_v1.h` is the normative public device ABI. It provides:

- Fixed-width status codes and ABI headers; one exported symbol `vzlab_plugin_entry_v1`.
- Connect-time integer resolved-pin handles and actor-owned driver handles.
- A 32-byte inline value union: logic64 (bits/X/Z masks/width), u64, i64, f64, four words, or a bulk descriptor.
- An 80-byte timestamped event, batch dispatch and explicit stride for future appended records. No heap allocation or lease is needed for a normal pin event.
- A 48-byte typed sim/UI message. UI intent never calls a sim drive directly.
- Optional bulk and state extensions, discovered by stable names and cached cold.
- Independent simulation and optional UI factories. The latter runs only in the bench process, consumes messages and uses negotiated native rendering services.
- Cold create/connect/reset/start/stop/destroy; bounded owner-thread event dispatch; timer cookies rather than executable callback pointers in queues.
- Explicit C11/C++20 and 64-bit little-endian host layout checks. This is a local native ABI, not a network or persistence encoding.

All tables/descriptors have major/minor/size headers. Hot immutable value records use fixed layouts without redundant version headers on every mask. A negative dispatch result faults the session; the host must not retry a partially consumed batch. A failed restore requires a fresh instance unless transactional restore is guaranteed. A newer minor is usable only when required prefixes and callbacks are present. Do not read past struct_bytes. Extension absence is normal. The core ABI does not expose ImGui, Qt, GL object ownership, STL, exceptions, RTTI or SystemC objects. Core v1 ports are digital and at most 64 bits; wider vectors, analog channels and mixed-strength resolution require explicit extensions or the reference engine. An experimental renderer-specific extension must match exact renderer build identity.

### Bulk lease contract

Preallocate frame/trace pools cold. `acquire` is a bounded pool operation, not malloc. Map with checked rights; unmap before sealing; seal makes bytes immutable. A publish call retains a queue-owned reference on success; the caller still owns and releases its own reference. Failure adds no reference. Receivers borrow through callback return and explicitly retain for longer lifetimes. Buffers cannot recycle until every lease and mapping is released. Validate generation, span, overflow and actor rights. A bulk lease grants no access to guest RAM.

Use SPSC commands with lossless-or-EAGAIN semantics, separate telemetry policy, cache-line-separated counters and qualified process-shared acquire/release operations. Do not overwrite a GUI-read buffer. Avoid a plain-data seqlock that relies on retrying after concurrent non-atomic C++ reads/writes; retrying does not remove a data race. Use ownership, immutable snapshot slots and atomic cursor handoff.

### Hot reload

Device modules with an unload-safe capability can be reloaded after a host pause and state save, then stop/cancel, release drivers/leases, destroy and unload. Check UI instances in the other process as well; callbacks and rendering resources must be finished. Use new instance/handle generations and discard old events deliberately. Default to worker restart if unload safety is unavailable.

PL engine DSOs are a separate, private version-locked model interface. They are not arbitrary public device plugins. "Program FPGA" in the initial product restarts the worker, rebuilds the kernel graph and reapplies a declared reset/reconfiguration policy. Preserving PS execution across reconfiguration is later work, requiring drained AXI transactions, IRQ isolation and explicit device-driver expectations.

## 3. Zynq silicon contract and Phase-2 baseline

### Addressing and interrupts

The PS native ports use AXI3; the first lab IP exposes an AXI4-Lite slave. TLM transactions represent PS-originating accesses and the existing transactor drives the chosen PL interface. This does not reproduce every native AXI3 signal phase. [S09]

The GP master decode windows are GP0 at 0x40000000..0x7fffffff and GP1 at 0x80000000..0xbfffffff. A window is not a real implemented peripheral. Our first slave is a generated 64 KB window at 0x43c00000 within GP0. [S10]

| PL input | GIC interrupt ID | Linux GIC SPI specifier number |
|---|---:|---:|
| IRQF2P[0..7] | 61..68 | 29..36 |
| IRQF2P[8..15] | 84..91 | 52..59 |

Thus IRQF2P[0] is GIC ID 61 and uses `<0 29 4>` for a high-level SPI in a matching standard GIC binding. Do not subtract 32 twice: QEMU's internal GIC wiring APIs may already take external-line indices. Derive the adapter's conversion from its pinned implementation. The additional IRQF2P[19:16] direct nFIQ/nIRQ paths are outside the first baseline. [S11]

### What Phase 2 actually integrates

1. One pinned AMD QEMU + libsystemctlm-soc build and SystemC worker. Renode is a bounded contingency experiment, not a parallel maintained backend. Upstream QOM bridging is an implementation project, not a free fallback.
2. Single active Cortex-A9, direct ELF startup, known DDR layout, UART, GIC and one GP0-mapped custom AXI-Lite slave. The application register map is shared with physical-board firmware.
3. Existing TLM-to-AXI-Lite transactor with 32-bit data, WSTRB, acknowledged operations, reset handling and a documented outstanding limit.
4. A minimal open lab peripheral owned by this project, with ID, GPIO, counter, IRQ status/ack and reset registers. No generic third-party AXI GPIO register-compatibility claim.
5. FCLK0 and fabric-reset adapter tied to the real QEMU-side clock-control state. Source PLL frequencies are declared in the supported boot profile. Observed divisor/gate/reset writes schedule timestamped SystemC clock/reset changes. Add a narrowly scoped QEMU adapter hook if the chosen fork does not export these changes. Do not maintain an independent shadow SLCR in plsim.
6. Direct-entry startup bypasses general ps7_init. Keep normal real-board startup separate. We do not fake universal PLL lock or claim full DDR training/PLL sequencing. A later ps7_init-capable profile must pass the exact initialization code and status-poll tests against supported SLCR behavior.
7. Later in Phase 2, minimal Linux, guest DT, simple driver/UIO where suitable, second CPU, and one transaction-based PL DMA test. HP access may share the functional memory path; ACP cache-snoop fidelity is explicitly absent.

The ZedBoard's external 100 MHz GCLK exists independently of PS-generated FCLKs. FCLK must not be hardcoded from GCLK in PS-aware mode. Clock changes are committed with specified phase/gating behavior; no analog PLL/jitter claims are made. [S12]

AMD's documented co-sim flow distinguishes QEMU hardware description from the Linux guest DT and says Zynq-7000 co-sim DTBs are generated via PetaLinux. Budget that integration. Preserve generated DTS/DTB and build provenance as inputs so day-to-day execution does not require rebuilding all PetaLinux. Do not assume that the same requirement is intrinsic to every custom board/DT implementation. [S13]

### Vendor IP replacement policy

A TLM address router may replace modeled interconnect for software integration, but then cannot establish timing/ordering equivalence to the replaced Vivado interconnect. A software-compatible substitute needs matching registers, reset values, IRQ behavior, error responses and documented limitations; "open AXI IP" alone is not drop-in equivalence.

The first slave needs no external AXI fabric dependency. When multiple slaves are needed, either route separate modeled regions transactionally or explicitly include a selected RTL interconnect when testing fabric behavior. Reuse audited open modules with recorded licenses and pinning.

The attached recommendation to begin with Alex Forencich's verilog-axi needs updating: that repository is deprecated in favor of Taxi. Taxi has a different default license (CERN-OHL-S-2.0/commercial), so it is not a silent like-for-like dependency upgrade. ZipCPU wb2axip offers useful bridges/monitors; it still needs interface-specific validation. No blanket vendor-IP substitution is approved. [S14, S15]

## 4. Guest RAM DMA safety contract

The UI backplane does not contain an unrestricted guest-RAM mapping. Peripherals submit typed guest-physical DMA operations to the PS adapter.

### Baseline transaction contract

A request includes source/master identity, guest physical address, length, direction, byte-enable/transaction semantics, timestamp and transaction id. The QEMU-side bridge executes through its managed memory access route, using the relevant AddressSpace and transaction attributes, and returns status/completion. Preserve burst/beat behavior at tested RTL boundaries; batch transport only when semantics permit. [S04]

QEMU-side code must execute under the correct thread/locking contract for that pinned version. Never call emulator internals from an arbitrary transport thread. Check errors and decode boundaries; complete the write before publishing a DMA completion or IRQ.

### What raw mmap writes break

- **TCG translation:** an already translated guest instruction block may still contain old code when another process overwrites the bytes. An external alias write does not traverse QEMU's software MMU or code-invalidation path. Merely sending a doorbell or marking migration dirty is insufficient. [S05]
- **Dirty logging:** externally changed pages may be absent from migration/incremental checkpoint dirty sets. Host page-cache coherence does not update QEMU's bitmap clients. [S04]
- **Address decoding:** an address is not simply `ram_base + guest_phys`. The four OCM 64 KB banks can be assigned between the low 0x00000000..0x0003ffff range and the high 0xfffc0000..0xffffffff range by OCM_CFG.RAM_HI. At low addresses that changes which memory is visible relative to DDR. Use current QEMU decoding; do not assume every QEMU machine fully implements the silicon remap. Unsupported remap must be reported or implemented before claiming fidelity. [S16]
- **Ordering and concurrency:** CPU reads, descriptors and DMA IRQs can observe incomplete stores without a coordinated commit boundary. Plain pointer races do not model bus arbitration or cache coherence.

### Future brokered optimization

Only after measurements justify it, allow a private QEMU-aware DMA broker to grant a bounded, translation-epoch-tagged RAM lease. Initial optimized use would stop vCPUs while writable leases exist, reject OCM/MMIO/ROM/alias/remappable areas, and keep all snapshotting paused. Before resuming, the broker must notify the exact written ranges, dirty all required clients, invalidate affected translated code through supported internal paths, release mappings and acknowledge commit. Revoke on reset, remap or migration. Live writable sharing with vCPUs is a different, harder feature and remains disabled.

This optimization cannot be built from the public frame-buffer lease API. Native guest cache-maintenance/DMA APIs remain required; coherent host RAM does not validate ACP snoops or physical cache-maintenance correctness.

## 5. VHDL, tristates and reset semantics

### Ingest

Use GHDL 6.0.0 for native reference execution and synthesis export. Use Verilator 5.052 as the initial fast-engine candidate. Record exact tool/build hashes during the dependency/bootstrap step before performance or compatibility claims. The current environment used for this review has compilers, but lacks GHDL, Verilator, SystemC and CMake; no integrated HDL build is claimed. [S06, S17]

Prefer direct `ghdl --synth --std=08 --out=verilog` initially because it minimizes transformations. Introduce Yosys when its transformations are needed and pass the same semantic comparison suite. Neither pipeline guarantees all original register names or records survive. Preserve original/flattened/debug-probe mappings, and state which original signals have no surviving representation. "Unoptimized netlists do not matter for simulation" is unjustified: model structure and code/cache size affect throughput.

### Build profiles

Verification fast path:

```bash
verilator --cc --assert --threads 1 --pins-inout-enables \
  --x-assign unique --x-initial unique \
  --top-module vzlab_top --prefix VzLab \
  -CFLAGS "-O2 -fPIC -fvisibility=hidden" build/vzlab_top.v
```

Record `+verilator+rand+reset+2` and `+verilator+seed+N` in the model context. Verify explicit known reset values and sample only after the reference settles. Keep a trace-enabled build profile using `--trace-fst`, rather than tracing every signal on every normal run.

A release throughput build may choose faster substitutions after validation, but the UI must identify its initialization/fidelity profile. `-O3` for Verilator's generated-model optimization and `-CFLAGS -O3` for the host compiler affect different stages. Current docs mark `--trace-threads` deprecated/no-effect; do not use it as a performance promise. [S06]

### U/X correction

`--x-assign fast` selects an efficient binary substitution for explicit Xs. It is not specifically the flag controlling every uninitialized variable; `--x-initial` does that. VHDL U is first subject to the synthesis/export transformation, which can already discard information. Seeded randomization finds some reset bugs but restores neither four-state Verilog nor nine-state std_logic semantics.

The reference test suite therefore includes a deliberate missing-reset design, native GHDL unknown-state checks, explicit declaration initializations, reset-at-time-zero, mid-cycle assertion and synchronized deassertion cases. Do not introduce a reset that silently initializes every user register. Treat board reset, plugin power-on initialization and student RTL reset as separate operations.

### Open-drain/tri-state boundary

Preferred generated wrapper contract:

```verilog
input  wire sda_i;
output wire sda_o;
output wire sda_oe;
```

For open drain `sda_o` is 0, and `sda_oe` indicates pull-low; release is `oe=0`. Each end contributes a driver to the host resolver, and the resolved known 0/1 feeds sda_i. SCL is modeled the same way when clock stretching is supported.

For a preserved top-level Verilog inout, `--pins-inout-enables` requests `__en`/`__out` signals for the model's drive contribution. Generate and test the actual adapter against the pinned generated header; never guess suffix handling blindly. This flag cannot recover a tristate discarded by upstream synthesis or create general four-state internal simulation. [S06]

Use native GHDL for full std_logic resolution. At the adapter boundary U/W/don't-care project to X, L/H to 0/1 and Z to release under a documented observation policy. Normal released I2C with pull-ups is binary-compatible. Floating/contended X reaching binary RTL is a diagnostic by default. Do not resolve using the model's previous resolved input as if it were another output driver.

## 6. Debugging, waveform rendering and decoders

### GDB

Keep QEMU gdbstub directly exposed to the debugger, and provide `vzlabctl` over the supervisor control socket for pause/reset/model-restart operations. Integrate an IDE task or GDB user command for that CLI.

The proposed RSP proxy is possible, but not a cheap byte relay. Intercepting monitor commands requires qRcmd hex parsing, packet framing/checksums, acknowledgment/no-ack negotiation, console O packets and correct handling of asynchronous stop/Ctrl-C and binary escaped packets. A proxy must also preserve negotiated features and multicore state. Defer it until a concrete IDE workflow requires it. [S18]

`monitor program_fpga` cannot legitimize unsafe dlclose. The same coordinator reconfiguration policy applies whether invoked by GUI, CLI or a future monitor command. Initial restart/reprogramming resets the PL, and PS-preserving reconfiguration is not supported until its isolation protocol is implemented.

### Waveforms

Draw digital waveforms using ImDrawList and only the visible signal/time range. Raw events remain the source of truth. A scalar digital summary includes first/last state, state-seen mask (0/1/X/Z), transition count, narrow-pulse evidence and gap information. Combine summaries into a pyramid. Dense transitions render an activity band; zooming exposes ordered raw transitions. Numeric min/max alone cannot represent a 0->1->0 glitch, X/Z, or a multibit bus's sequence correctly. Bus summaries use transition/activity metadata and show precise values only at sufficient zoom.

Geometry work should scale with visible pixels/signals plus visible detailed events, not all stored transitions. Preserve UI ownership of graphics resources. ImPlot remains appropriate for cycle-rate graphs, latency histograms and numeric channels.

### libsigrokdecode

Adopt an optional decoder sidecar rather than embedding Python/GIL/library state inside the sim thread or ImGui callbacks. Serialize library/session operations on one externally owned decoder thread; the pinned library may use internal worker behavior, so this is not a claim that it is thread-safe. The sidecar owns interpreter initialization/shutdown, bounded queues and decoded annotations. [S19]

Its input API uses samples/sample indexes; our capture is timestamped transitions. Define an exact supported sample lattice or explicit resampling policy and sample-index-to-time mapping. Include transitions at clock changes and capture gaps. Reset/mark a decoder at gaps; never feed UI mipmap summaries to a protocol decoder. High-frequency tick lattices can be too expensive, so bound rate, chunk sizes and selected channels, or add native edge-based decoders for unsupported/expensive captures.

libsigrokdecode and its integrated decoder collection are GPL-3.0-or-later. Keep that license/provenance with the decoder component; a separate process is an isolation/performance choice, not an automatic licensing exemption. A permissively licensed-only distribution leaves the sidecar disabled and must decide redistribution terms before shipping it. No license selection is imposed on the user's project by this review. [S19]

## Process view

```mermaid
flowchart TD
    GUI["Bench: SDL3 / ImGui / OpenGL"] <-->|"Intent / immutable snapshots"| IPC["Owned shared-memory IPC"]
    IPC <-->|"Commands / inline events / bulk leases"| KERNEL["plsim: SystemC time authority"]
    KERNEL <-->|"Repeated delta activation"| RTL["Private Verilated model DSO"]
    KERNEL <-->|"Pin handles / timers"| DEV["Device simulation halves"]
    GUI <-->|"Native rendering extension"| VIEW["Optional device UI halves"]
    KERNEL <-->|"Remote-Port / TLM"| QEMU["QEMU PS and guest-physical DMA"]
    IPC --> DECODE["Optional decoder sidecar"]
    KERNEL --> RECORD["Raw capture / replay recorder"]
```

A supervisor/CLI owns worker lifetimes and committed control transactions. One SystemC runtime is linked into plsim. Device modules do not link their own SystemC kernels. Verilator model runtime symbols are hidden within the private DSO; no global cross-module symbol interposition is allowed. New SystemC topology is elaborated at worker startup, not dynamically inserted after simulation begins.

## Validation performed for this review

- Public header compiles as strict C11 and C++20 with GCC/G++.
- A real C fixture DSO is loaded by a C++20 executable through the public entry symbol.
- Major rejection, prefix-size validation, forward-minor acceptance and unknown-extension behavior are exercised.
- 4096 inline pin events dispatch without a bulk-memory host extension.
- Four-state masks/width edge cases, lifecycle checks and explicit little-endian state serialization round-trip pass.
- UBSan reports no failure; dynamic symbol inspection finds exactly the intended public entry symbol.

These are ABI/conformance fixtures, not the SystemC kernel, IPC allocator or FPGA runtime. The Phase-1 spec enumerates the remaining runtime semantic tests.

## Primary evidence

- [S01: tlm2axi-bridge implementation, SC_THREAD and b_transport waits](https://github.com/Xilinx/libsystemctlm-soc/blob/master/tlm-bridges/tlm2axi-bridge.h)
- [S02: Verilator model evaluation and contexts](https://verilator.org/guide/latest/connecting.html)
- [S03: QEMU instruction counting](https://www.qemu.org/docs/master/devel/tcg-icount.html)
- [S04: QEMU memory API, address spaces and dirty clients](https://www.qemu.org/docs/master/devel/memory.html)
- [S05: QEMU translated-code invalidation](https://www.qemu.org/docs/master/devel/tcg.html)
- [S06: Verilator flags, inout enables, X initialization and trace threads](https://verilator.org/guide/latest/exe_verilator.html)
- [S07: CLAP lifecycle and extension interface](https://github.com/free-audio/clap/blob/main/include/clap/plugin.h)
- [S08: Accellera SystemC releases](https://www.accellera.org/downloads/standards/systemc)
- [S09: AMD AXI reference, including Zynq-7000 AXI3 boundary](https://china.xilinx.com/support/documents/ip_documentation/axi_ref_guide/latest/ug1037-vivado-axi-reference-guide.pdf)
- [S10: AMD embedded methodology GP address map](https://docs.amd.com/api/khub/documents/7KECH4F2hgvQrFavb20mVg/content)
- [S11: Zynq-7000 IRQF2P mappings](https://docs.amd.com/r/en-US/ug585-zynq-7000-SoC-TRM/Interrupt-Signals)
- [S12: Zynq-7000 PL clocks](https://docs.amd.com/r/en-US/ug585-zynq-7000-SoC-TRM/PL-Clocks)
- [S13: AMD co-simulation and hardware DT caveats](https://xilinx-wiki.atlassian.net/wiki/spaces/A/pages/862421112/Co-simulation)
- [S14: verilog-axi deprecation notice](https://github.com/alexforencich/verilog-axi)
- [S15: Taxi successor and licensing](https://github.com/fpganinja/taxi)
- [S16: OCM_CFG bank mapping](https://docs.amd.com/r/en-US/ug585-zynq-7000-SoC-TRM/Register-OCM_CFG-Details)
- [S17: GHDL 6.0.0 release](https://github.com/ghdl/ghdl/releases/tag/v6.0.0)
- [S18: GDB qRcmd and packet negotiation](https://sourceware.org/gdb/current/onlinedocs/gdb.html/General-Query-Packets.html)
- [S19: libsigrokdecode README, Python and GPL-3.0-or-later](https://github.com/sigrokproject/libsigrokdecode)

Reviewed inputs: original Virtual_ZedBoard_Architecture.md from 19 October; attached Virtual ZedBoard architecture blueprint.md from 20 October. The attached artifact is preserved unchanged. This document supersedes both as the implementation decision record.
