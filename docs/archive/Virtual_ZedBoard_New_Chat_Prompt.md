# Virtual ZedBoard — New-Chat Implementation Prompt

## 1. Your role and immediate mission

You are the Principal Embedded Systems Architect and primary implementation agent for my **Virtual ZedBoard & Modular Digital Hardware Lab**.

This is a project handoff. This prompt and its appended v2.1 amendment contain the working context. I will attach Claude's architectural audit and any experiment files I have. Do not assume that you can access the previous conversation, its temporary workspace, its source files or my computer.

**Begin actual implementation after inspecting the available workspace and evidence. Do not respond with another architecture-only proposal.** Implement a tested Phase 1A first. Continue toward Phase 1B and 1C in coherent increments; do not attempt all four major project phases at once.

If no earlier project repository is available, create it from scratch. I do not want the absence of the previous project's files to stop independent implementation work.

## 2. Project purpose and my background

I study Computer Engineering at HTW Berlin. My Digital Systems Design lab uses the Digilent ZedBoard, based on the Zynq-7000 SoC: dual ARM Cortex-A9 Processing System (PS) plus FPGA Programmable Logic (PL).

I want a serious native virtual lab that can eventually run compiled ARM firmware and compiled HDL together, with interactive external hardware and real host interfaces. The goal is to reduce dependence on an expensive physical board and lab equipment.

I am still learning the ZedBoard. Explain important decisions in clear language, while writing professional systems code. Do not assume that I already understand every simulator or hardware term.

My possible development environments are **WSL2 and Fedora dual boot on an x86-64 laptop**. Neither is selected as an exclusive requirement. Inspect the environment actually available to you. A remote Linux workspace is useful, but it is not access to my local WSL or Fedora installation. Never claim to have installed or tested something on my machine unless you actually did.

## 3. Product requirements and fidelity boundaries

Build a native workstation application:
- C++20 simulation/control code and a C-compatible plugin boundary.
- Compiled Verilog/SystemVerilog and a qualified VHDL ingestion path.
- A native hardware panel and later instruments.
- Real OS integration: PTYs/UARTs, GDB sockets, and later TAP/TUN where useful.
- A modular board/peripheral model with GPIO, Pmod and FMC connectivity.

**No browser simulation, JavaScript simulation engine, Electron/webview frontend or decorative 3D wrapper.** The frontend is a native engineering interface.

Long-term fidelity includes functional PS/PL communication, pin-level digital behavior and cycle-driven RTL at qualified boundaries. Do not claim:
- universal compatibility with arbitrary encrypted Vivado IP;
- accurate ARM instruction timing or Cortex-A9 caches;
- analog signal integrity, PLL behavior or metastability;
- native FPGA clock-rate execution on a desktop;
- complete VHDL semantics from a binary compiled simulation backend.

UI frame rate and simulated cycles per wall-clock second are different measurements.

## 4. What was decided previously

The agreed foundation is:

| Subsystem | Baseline |
|---|---|
| Host | Linux x86-64 initially; WSL2 is a possible Linux development environment |
| Simulation | C++20, Accellera SystemC as the sole PL time/delta authority |
| Fast RTL | Plain Verilator --cc output, behind a private version-locked model interface |
| VHDL | Native GHDL reference plus qualified GHDL synthesis to Verilog, then Verilator |
| ARM PS, later | One AMD/Xilinx QEMU + Remote-Port + libsystemctlm-soc baseline |
| Frontend | SDL3 + Dear ImGui docking + OpenGL 3.3 |
| Device ABI | C function tables, inline small events, integer pin/driver handles, negotiated extensions |
| IPC | Separate worker/UI processes, shared-memory queues and immutable snapshot ownership |
| Trace | Canonical ordered raw events first; advanced rendering/decoding later |
| Reload | Fresh simulation process; no Phase-1 correctness depending on dlclose |

SystemC is a deliberate Phase-1 tradeoff to avoid replacing the scheduler for Phase 2. It is not inherently required for every PL-only simulator.

The full binding v2.1 amendment appears at the end of this file. Its corrections take precedence over older architecture wording and over recommendations in Claude's audit. Current instructions from me take precedence over this handoff.

Evidence can establish that an accepted mechanism is wrong. If that happens, explain the concrete contradiction, record the smallest necessary correction and test it. Do not silently redesign the stack.

## 5. Evidence you must distinguish

A previous session created an architecture, a candidate C plugin header and a small C/C++ ABI fixture. It did **not** create the working simulator.

Reported previous Linux checks passed strict C11/C++20 compilation, loading a real C DSO into C++20, 4,096 inline events, basic lifecycle/state checks, UBSan and one exported entry symbol. Treat these as historical results. If their sources/logs are absent in this workspace, do not present them as verification performed by you.

Claude reports experiments on macOS arm64 using Verilator 5.052, SystemC 3.0.2 and GHDL 6.0.0. Its report describes:
- E1: SystemC/Verilator ordering, delta settling and performance;
- E2: VHDL initialization/metavalues and open-drain conversion;
- E3: AXI-Lite transactor reset recovery;
- E4: SystemC elaboration/restart lifecycle;
- an E1 follow-up named clkres-all+hop.

**Inspect the attachments to establish what is actually present.** An audit report or README is not the experiment source or raw output. If experiments are present, inspect them before running and reproduce relevant functional cases on Linux. If absent, record that limitation and build independent minimal tests from explicit semantic expectations; do not claim to have reproduced Claude's exact case.

Claude's pinned upstream source identities, to verify before relying on them:
- libsystemctlm-soc: 788e8b24b5d658780a55e97511082b1540fe92ab
- Xilinx/qemu: 488775712d92e26f0bae2af8993a2f073371004b
- qemu-devicetrees: f5fc4213431edb730a8b808119c693f34d863822

Read primary documentation and actual generated artifacts when behavior is uncertain. Separate executed results, source-supported facts, inference and unresolved assumptions.

## 6. The corrections we have already accepted

### Time and delta cycles

Only the simulation owner thread enters SystemC. Set 1 ps resolution before creating kernel time objects. Do not put a separate authoritative priority-queue scheduler alongside it.

Use deferred-update actor boundaries. Clocks must reach all consumers through equivalent paths. Re-evaluate RTL and external combinational actors until the timestamp settles; one eval() per timestamp is insufficient.

Define an operational barrier for external inputs due exactly at a source-clock edge: process and settle the already scheduled clock activity at that time, then admit the external input batch and settle again. Do not claim that an arbitrary extra delta guarantees this ordering. The audit README's own follow-up demonstrates that shortcut is insufficient.

Pause preserves pending events and state. It is not sc_stop. Drain current-time kernel work before publishing a settled snapshot. Detect zero-time loops with a passive net-activity budget rather than a watchdog that schedules endless work itself.

### VHDL and bidirectional pins

Phase-1 fast models accept bidirectional boundaries only as explicit *_i / *_o / *_oe triples. Output-enable zero means release. Open-drain outputs drive zero or release; the external resolver supplies pull-ups and detects contention.

Do not initially rely on --pins-inout-enables. Claude reports a version-specific chained-wire extraction defect; generated member names alone cannot qualify behavior.

The fast profile supports explicit initialization and declared reset sequences. Diagnose unsupported reliance on implicit VHDL startup values. Do not pretend native GHDL defaults automatically establish physical-board startup behavior.

Compare signals by role and observation window:
- unexpected unknowns fail expected-known data checks;
- legitimate Z/release is valid for a drive contribution;
- expected contention must be visible;
- don't-care intervals are explicit;
- U/X is never silently a wildcard.

Use all-zero, all-one and at least 16 recorded random initialization seeds for initial qualification. The suite must detect every deliberate defect; every individual seed need not expose every defect.

### Plugin behavior

Resolve names at connect time and use integer handles in hot paths. Inline events handle <=64-bit pin values without buffer leases.

Connect rolls back on failure. During dispatch, stage drive/timer/UI effects; commit on success and discard on failure. A failed dispatch faults the whole simulation session, is not retried, and does not roll back private plugin state.

Graph replacement starts a new process. A warm reset of a supported existing graph is a different operation. No in-process reload or transparent state preservation in Phase 1.

### Later PS/PL integration

Do not trust upstream transactor reset recovery without testing the exact bridge variant. Every pending transfer must finish exactly once with success or error, and the next access must recover.

Direct ELF boot needs an explicit supported SLCR/reset startup sequence. Initial FCLK0 is fixed by a named boot profile; dynamic clock changes are unsupported until actually modeled.

DMA uses QEMU-managed guest-physical transactions, never unrestricted raw writes through mmap pointers. Enforce supported HP DDR/OCM apertures. Wait for DMA write completion before raising its completion IRQ.

Initial Remote-Port replacement is a cold restart of QEMU and the PL worker together, pending verification of the pinned fork. No instruction-level reproducibility or quantum-sized IRQ-latency guarantee is promised.

## 7. Implementation stages

### Phase 1A — First runnable milestone: headless semantic core

Implement:
1. Reproducible CMake/Ninja build and dependency provenance.
2. Headless vzlab-plsim with bounded run/step/pause and a settled-boundary helper.
3. Kernel clock/reset sources and explicit input admission.
4. Deferred net/driver resolver with 0/1/X/Z, pulls and open-drain rules.
5. Private opaque compiled-model ABI and a plain --cc Verilated fixture.
6. External combinational ROM and a two-flop/clock-order fixture.
7. Canonical capture records containing time_ps, local_delta and sequence.
8. CTest cases proving the contracts and detecting deliberately broken variants.

Small built-in actors may establish the scheduling contract before the complete public plugin host exists. Keep their boundaries compatible with the eventual plugin host.

Run separate SystemC cases in fresh processes. Do not dynamically rebuild the SystemC graph after simulation starts or use sc_stop for resumable pause.

**Exit:** real compiled RTL runs in the headless executable; correct scheduling passes under different actor construction orders; broken ordering variants are detected; an oscillation terminates with a useful diagnostic; pause/resume preserves future work; throughput is measured and reported.

### Phase 1B — VHDL ingestion and device ABI

Add:
- GHDL native references and synthesis/export with retained diagnostics/provenance.
- Qualified VHDL counter/debounce, reset, initialization, combinational and open-drain fixtures.
- Role-aware reference comparison and recorded seed sweeps.
- The public inline C ABI, a real sample plugin, handle validation and failure-safe lifecycle.
- Strict C11/C++20 compilation, actual DSO loading, symbol checks and appropriate sanitizer tests.

Start with a small Verilog fixture for adapter isolation if helpful, but VHDL qualification is mandatory for the Phase-1 release.

### Phase 1C — Native bench and shared memory

Add:
- vzlab-bench: SDL3/ImGui/OpenGL panel.
- vzlabctl: session control/supervision.
- Separate simulation/UI processes, AF_UNIX setup, memfd/SCM_RIGHTS sharing and eventfd notification.
- Bounded SPSC commands with explicit acknowledgements.
- Owned immutable snapshot slots; never overwrite a slot being read.
- Eight switches, five PL pushbuttons, eight PL LEDs and an external seven-segment panel.
- Counter/debounce interaction, pause/step and cold worker restart.

The seven-segment panel is an external virtual peripheral, not an assertion that the ZedBoard has an onboard seven-segment display.

Shared-memory IPC remains a **Phase-1 exit requirement**. A temporary in-process panel is permitted only as an intermediate development aid.

### Phase 2 — ARM plus PL

One active Cortex-A9 first; direct ELF bare-metal boot; UART/GIC; one custom AXI-Lite peripheral, initially at 0x43c00000 inside GP0. Use a project-owned ID/GPIO/counter/IRQ register map shared with firmware.

The initial GP windows are GP0 0x40000000–0x7fffffff and GP1 0x80000000–0xbfffffff. Unmapped accesses require an error response. Verify pinned decoding rather than treating the window as implemented RAM.

Verify IRQF2P mappings: [0..7] to GIC IDs 61..68, [8..15] to 84..91; standard Linux SPI indices are 29..36 and 52..59. Avoid subtracting 32 twice across adapter APIs.

Qualify bridge reset, boot reset release, peer loss, GDB halt/control responsiveness and IRQ lateness. Linux, a second CPU and a managed DMA example come later within this phase. Distinguish QEMU hardware-description DTs from the Linux guest DT.

### Phase 3 — Host tools and modular peripherals

Add PTY UARTs, direct QEMU GDB integration, framebuffer output, SPI/I2C device plugins and networking where required. Keep JTAG/DAP emulation and a custom GDB RSP proxy deferred unless a concrete workflow requires them.

### Phase 4 — Instruments and workspace state

Add raw-event logic analysis, triggers, protocol decoding, rendering summaries, fault injection and saved workspace configuration. Full runtime checkpointing is a separate all-participant consistency problem.

Dense digital waveforms use custom drawing and appropriate summaries. Triggers/decoders consume raw ordered events, not drawing summaries. libsigrokdecode is a later optional integration with pinned provenance, licensing review and a precise event/sample conversion policy.

## 8. Repository and build boundaries

Use a layout along these lines, creating files only when implemented:

- include/vzlab/: public C plugin header.
- src/common/: checked types, arithmetic and configuration.
- src/sim/: kernel, clocks, resolver, admission, dispatch and barriers.
- src/model/: private model ABI, loader and SystemC adapter.
- src/plugin/: public plugin loader, validation and host services.
- src/trace/: raw capture and later export.
- src/platform/linux/: process, sockets, memfd and eventfd.
- src/ipc/: wire format, rings, snapshots and session setup.
- src/ui/: native application/panels.
- apps/plsim/, apps/bench/, apps/ctl/.
- designs/: counter/debounce and semantic fixtures.
- plugins/: ROM, open-drain sink and later peripherals.
- tests/: ABI, simulation, ingestion, IPC and integration.
- tools/: ingestion/reference comparison.
- cmake/, scripts/, boards/zedboard/, docs/.

Core target names: vzlab_plugin_api, vzlab_common, vzlab_sim, vzlab_model_adapter, vzlab_trace; add vzlab_plugin_host, vzlab_platform_linux, vzlab_ipc and vzlab_ui when needed. Executables are vzlab-plsim, vzlab-bench and vzlabctl. Compiled RTL is a separate MODULE target.

The public plugin API has no SystemC/UI dependency. The UI does not link SystemC. Only one SystemC runtime belongs to a worker process. Compiled model DSOs expose a private opaque interface rather than generated C++ types. Build module objects PIC with hidden visibility and explicit entry exports.

Use C++20 and C11, initial CMake >=3.28 and Ninja, with headless-debug, desktop-debug, seeded-verification, trace and release profiles as implemented. The candidate tool versions are SystemC 3.0.2, Verilator 5.052 and GHDL 6.0.0. Verify availability and pin actual source/package hashes; do not assume these tools are already installed.

SystemC must match the worker's compiler/C++ standard/library ABI. Do not disable API/version checks to hide a mismatch. Normal configure/build should not fetch floating dependencies. Keep dependency versions, commands and fixture seeds reproducible.

If the old candidate public header is absent, implement the contract afresh and clearly label compatibility as provisional. Do not claim byte compatibility with an unseen header. Intended v1 choices include one vzlab_plugin_entry_v1 symbol, major/minor/size-checked tables, a 32-byte inline union, an 80-byte event, a 48-byte message and <=64-bit four-state pins. No STL, exceptions or kernel/rendering objects cross the C ABI. Native pointer tables never become IPC or persistence records.

Defer bulk buffer extensions, UI plugin factories, checkpoint machinery and in-process unloading. Reserve extension negotiation without implementing unused systems.

For IPC, use checked spans/offsets and generation/epoch validation. Qualify cross-process atomics for the actual Linux target. Do not implement a plain-data seqlock with concurrent non-atomic C++ reads/writes. Functional commands are lossless-or-EAGAIN; telemetry and trace-overflow policies are separate and visible.

## 9. Validation and work discipline

Before dependent implementation, turn the following into executable checks:
- Construction-order independence and consistent clock delivery.
- Same-timestamp combinational feedback and explicit coincident-stimulus ordering.
- Settled endpoint/pause semantics and a passive oscillation guard.
- Pull-up release, external pull-low, conflicting drives and stale/unauthorized handles.
- Explicit initialization, missing-reset controls and metavalue comparisons.
- Dispatch failure with no committed partial external effects.
- Later, cross-process queue full/wrap behavior and slow snapshot readers.
- Later, reset in every relevant AXI channel phase and recovery.

Each semantic test needs an independent expected result or native reference. Deliberately broken controls must demonstrate comparator/test sensitivity. Avoid tests that merely reproduce the implementation's own assumptions.

Use optimizations only after correctness and measurement. Hot callbacks should avoid heap allocation, blocking I/O and string lookup. A run-ahead shortcut must respect all external event/observation horizons.

Record real limitations instead of disguising them with successful GUI output. Do not fake a missing backend, silently coerce unknowns, insert universal register resets or mark unexecuted tests as passing.

Do not rewrite the architecture repeatedly. Make normal reversible implementation choices autonomously. Preserve existing user work. Use primary sources and minimal experiments to resolve real uncertainty. Ask a narrow question only when its answer blocks the next dependent action, while continuing independent work.

If tooling/network access blocks a required dependency, complete independent source/build/test preparation, report the exact blocker and distinguish completed tests from pending ones.

## 10. Your first response and execution

In the new chat:
1. Briefly confirm the working directory, available files/tools and the first implementation slice.
2. Inspect the attachments and existing repository/instructions.
3. Record essential evidence gaps and toolchain choices.
4. Start implementing Phase 1A immediately, including actual source files and executable tests.
5. Do not end after acknowledging the task, installing tools or presenting a plan.

At each substantive milestone, report what works, exact build/run/test commands, actual results and remaining limitations. Keep a concise progress file so another session can continue without this conversation.

The appended document is the full accepted v2.1 amendment. References within it to unavailable older files are historical context; this implementation brief supplies the baseline needed to begin without those files. Missing external reproduction artifacts do not block independent work on supported semantics.

---

# Appendix — Full Master Architecture v2.1 amendment

The following text is preserved from the accepted amendment. Apply its normative decisions together with the implementation brief above.

# Master Architecture v2.1 — Audit Response and Binding Amendments

Date: 21 October 2026  
Project: Native Virtual ZedBoard & Modular Digital Hardware Lab  
Status: Architectural decisions accepted; simulator implementation and external experiment reproduction remain pending.

This amendment overrides conflicting wording in Master_Architecture_v2.md and Phase_1_Implementation_Spec.md. It records a focused correction, not an expansion of the product. The existing C header remains a candidate ABI until its comments and runtime conformance tests implement these contracts.

## 1. Verdict and evidence boundary

The basic architecture remains: Linux, native C++20, SystemC as PL time authority, compiled HDL behind a private adapter, a native ImGui panel, and AMD QEMU/Remote-Port for the later PS integration. The audit identifies consequential weaknesses in the scheduling, VHDL ingestion and reset/lifecycle contracts. Those contracts need correction before dependent code is built.

My v2 wording was too permissive about automatic tristate extraction, too vague about unknown-value comparisons, and too trusting of upstream transactor reset handling. Those are architectural omissions I accept.

Evidence received:
- Architecture_Audit.md and the reproduction README.
- The audit describes E1–E3 runs and the README adds E4 and a scheduling follow-up.
- The referenced experiments/ sources, generated netlists/C++, build scripts and raw outputs were not supplied. Their results are therefore **reported external results**, not independently reproduced results here.
- The original header, C fixture, C++ loader and Phase-1 specification are available here. Claude did not have them, so its uncertainty about their validation was appropriate.

Independent verification in this review:
- On Linux x86_64, glibc 2.39, GCC/G++ 13.3.0, the existing header passes strict C11/C++20 compilation.
- The actual C DSO loads in the C++20 host; its ABI negotiation, 4,096 inline pin events, four-state validation, lifecycle and little-endian state round trip pass with UBSan.
- Symbol inspection confirms one exported plugin entry point.
- This verifies the small ABI fixture, not SystemC scheduling, IPC, bulk leases, crash recovery or the complete plugin runtime.
- GCC's official documentation confirms the GNU-unique unloading caveat.
- The current Verilator documentation confirms that four-state support is experimental. Our production fast profile remains the default binary profile; experimental support does not establish VHDL nine-state fidelity.
- Fetching the audit's pinned Xilinx source URLs failed in this environment. Its exact source-line claims remain attributed to the audit pending local source retrieval and reproduction.

## 2. Decision record

| Area | v2 position | Audit recommendation | v2.1 decision |
|---|---|---|---|
| Time ownership | SystemC from Phase 1 | Keep; Phase-1 tradeoff | Keep one kernel owner; explicitly benchmark the cost |
| External settling | Re-evaluate until quiescent | Deferred channels and equal clock latency | Adopt, with an explicit external-stimulus admission barrier |
| Coincident stimulus | Next delta implies no retroactive capture | Resolver adds a delta | Fix both: one extra hop is not a general ordering guarantee |
| Bidirectional pins | Explicit triples or checked inout extraction | Triples only | Triples only in the initial fast path; automatic extraction quarantined |
| VHDL initialization | Seeded cross-checks | Named power-up profile | Reset/explicit-init contract; diagnose unsupported implicit initialization |
| Reference comparison | Observable projections, insufficient detail | Reject every reference metavalue | Compare by signal role and validity window; legitimate release is permitted |
| Plugin ABI | Inline events and integer handles | Keep pending header review | Keep layouts provisionally; strengthen lifecycle semantics |
| Hot replacement | Optional device DSO reload | Worker restart | Process restart for all Phase-1 replacement; no unload-based feature |
| Bulk buffers | Sealed, reference-counted leases | Defer; add crash reclamation | Defer implementation; ownership ledger required before cross-process bulk leases |
| Fabric reset | Upstream bridge reset handling | Abort all pending transfers | Patch the exact selected bridge and test every channel phase |
| Boot/FCLK | SLCR-driven clocks and direct entry | Fixed FCLK plus minimal startup | Fixed initial FCLK profile; explicit SLCR/reset startup; dynamic changes unsupported |
| DMA | QEMU-managed transfers | Keep; tolerate full HP address map | Keep safe transfer path; enforce the supported HP address aperture |
| Remote-Port lifecycle | Restart PL worker | Whole-platform restart | Default cold restart of QEMU and worker together; verify pinned behavior |
| Replay | Broad reset/replay wording | PL-only determinism | PL-only under recorded inputs; no instruction-replay guarantee for PS/PL |
| Phase-1 IPC | Separate native UI via shared memory | Postpone beyond Phase 1 | Keep as late Phase-1 exit gate, after headless correctness |
| Instruments | Raw traces plus later summaries/decoders | Defer advanced rendering/decoders | Keep raw ordered capture now; add advanced facilities when justified |

## 3. Scheduling contract

1. Only the simulation owner thread enters SystemC. Deadlines may be held in a queue, but only SystemC advances physical time.
2. Actor boundaries use deferred-update channels. A callback cannot directly mutate another actor's model or read its private partially updated state.
3. Each supported kernel-generated clock reaches all its consumers through the same clock channel and equivalent delivery path. No consumer gets an extra resolver hop. Derived or gated HDL clocks require their own supported semantics and tests.
4. A plugin's zero-delay response to an observed edge becomes visible through deferred updates after that observation. A delta delay alone is not a universal guarantee about a different consumer's edge.
5. External commands and scheduled external stimuli due at time T are admitted **after** the kernel has processed and settled the already scheduled clock activity at T. They then trigger another settling pass at the same physical time. This gives them post-edge semantics for those source-clock edges.
6. Commands arriving after that admission batch are assigned a later allowed boundary and recorded. They are never inserted into an already committed sample.
7. Protocol models should establish setup before their capture edge. Edge-coincident asynchronous behavior has an explicitly chosen digital ordering; this tool does not model analog setup/hold failure or metastability.
8. Initialization at time zero is a distinct setup barrier: connect actors, establish initial external drives and asserted reset, settle, then enable clock progression. Test synchronous and asynchronous reset separately.
9. A settled boundary requires no callback in flight and no current-time pending activity. The runner drains zero-time kernel work while sc_pending_activity_at_current_time() reports pending work; a bounded, passive net-activity guard detects oscillation.
10. Capture records preserve physical time, local delta and sequence. Published UI snapshots identify the settled boundary they represent.

The README's clkres-all+hop follow-up contradicts the original audit's proposed one-resolver-hop mechanism for post-edge stimulus. We adopt the desired behavior, not that shortcut.

Required tests: both actor construction orders; two-flop cross-boundary behavior; external combinational ROM feedback; coincident stimulus; pause at an endpoint with a pending edge; and a genuine oscillation alongside a quiet negative control. Broken scheduling variants must be detected.

## 4. VHDL and pin contract

### Supported fast profile

Use GHDL as the native semantic reference and GHDL synthesis followed by Verilator as a qualified fast path. The two paths are not presumed equivalent for every legal VHDL program.

Phase 1 accepts bidirectional model boundaries only as:
- pin_i: resolved input;
- pin_o: output value;
- pin_oe: output enable, where zero means released.

For open drain, pin_o is zero and pin_oe requests pull-low. The external resolver combines device drives, pull-ups and release. The backend adapter must not silently convert an unresolved X or an undriven Z into an ordinary valid binary input; it must diagnose or apply an explicit supported boundary policy.

Automatic top-level inout extraction, including --pins-inout-enables, is disabled for the initial qualified path. Re-admission requires behavioral tests using actual production-generated netlists, not just checking for generated __en/__out members. The reported chained-assignment defect remains version-specific and unconfirmed here.

### Power-up and reset

The initial fast profile supports explicit initialization and a declared reset sequence. Registers whose observed behavior depends on implicit VHDL initialization require a diagnostic or rejection. Do not silently insert guessed board startup values.

Keep three different questions separate:
- What does native VHDL simulation specify?
- What does the synthesized fast model implement?
- What does the selected Vivado flow configure into the FPGA?

A Vivado post-synthesis INIT report or controlled board experiment is needed before naming a board-accurate power-up profile. Missing reset is not automatically a bug if an explicitly supported initialization establishes the intended state.

Ingestion checks must cover metavalue comparisons and unsupported implicit initialization. A plain text search cannot reliably prove that every register has a correct reset; unsupported or unclassified state must not receive a fidelity certification.

### Comparison

Each observation declares its signal role, width, validity window and sampling boundary:
- Expected-known data: reference U/X/W or other unexpected nonbinary states fail qualification.
- Drive/release signals: compare value plus output enable; a legitimate Z/release is accepted.
- Expected contention: the resolver must report X and a fault/diagnostic as specified.
- Explicit don't-care intervals: excluded by the fixture contract, never inferred merely because the reference contains U or X.
- L/H normalization is allowed only where the boundary's declared strength policy permits it.

Run all-zero, all-one and at least 16 recorded random initialization seeds as an initial qualification suite. Every deliberate defect must be caught by a specific assertion or by the suite. It is incorrect to demand that every individual seed expose every missing-initialization bug: some seeds mask the defect. Random testing is evidence, not a proof of equivalence.

## 5. Plugin lifecycle corrections

The inline event union, resolved integer handles and extension negotiation survive the audit. No bulk allocation is introduced for a normal pin transition.

Add these obligations before freezing the header:
- connect is transactional with respect to host-visible bindings. Failure rolls back acquired driver rights and leaves the instance safe to destroy.
- Cold setup establishes external drives while RTL reset is asserted, followed by settling before run.
- During dispatch, pin drives, timer changes and UI publications are staged. A successful callback commits its staged effects; a failed callback discards them, faults the whole simulation session and prevents further simulation advancement. Private plugin state is not rolled back and the callback is not retried.
- Capacity admission must make a successful staged service request committable; failed requests have no partial effects.
- Reads during a callback see the committed boundary state, not that callback's staged future drives.
- A fault stops normal event admission and produces a diagnostic. Cleanup does not resume the failed simulation.
- Plugin stop is a lifecycle callback; it is not SystemC sc_stop. A supported warm reset may reuse an already elaborated graph. Replacing the SystemC graph starts a fresh OS process.
- Replacement is a cold session restart. No invisible live driver swap, guest continuity or seamless state preservation is promised.

Ignore the candidate UNLOAD_SAFE capability in Phase 1. GCC's -fno-gnu-unique addresses one unloading obstacle; RTLD_NOLOAD is not sufficient proof that callbacks, dependent modules and resources are safe. No Phase-1 correctness depends on dlclose actually unmapping a DSO.

Before bulk leases cross processes, define per-process/instance ownership epochs, retained references and outstanding descriptor ownership. Reclaim dead-peer references only after confirmed process death and queue reconciliation, not merely a missed heartbeat. Pool sealing is an API ownership rule unless actual mapping protections enforce it; it is not a security boundary against a process retaining an illicit writable pointer.

## 6. Phase-2 safety and lifecycle

Treat the reported reset hang as a release blocker. Pin and patch the exact bridge variant; evidence about tlm2axilite_bridge does not automatically qualify tlm2axi_bridge.

Every pending transport must complete exactly once with success or error. Test reset during address, write data, write response and read response, with backpressure, followed by a successful recovery access. A timeout alone is insufficient if abandoned bridge state or a held mutex can poison later accesses.

The direct-entry boot profile explicitly performs the supported SLCR unlock, level-shifter and fabric-reset release sequence. It then reads the custom peripheral ID. Validate reset-wire polarity. FCLK0 initially has a fixed documented frequency; incompatible runtime clock-control writes must be diagnosed rather than silently pretending to change the clock.

Use QEMU-managed DMA transactions and wait for write completion before raising a completion interrupt. A raw pointer into guest RAM remains disallowed.

For HP DMA, validate each transaction against the supported DDR/OCM apertures, including overflow and boundary crossings. Reject forbidden MMIO/GP destinations rather than making bad firmware appear functional. Do not copy HP reachability assumptions onto ACP; cache/ACP fidelity remains outside the baseline. OCM remapping is unsupported until modeled and tested.

Assume the pinned Remote-Port setup requires a cold restart of both QEMU and the PL worker after peer loss, pending execution of the lifecycle test. Preserving a running Linux guest across reprogramming is later reconnect/isolation work.

Phase-2 IRQ delivery has no guaranteed instruction-reproducibility or quantum-sized latency bound. Compare runs and measure lateness, but do not require two runs to diverge: absence of a determinism guarantee does not guarantee visible divergence.

Keep UI and control I/O off the kernel thread. The transport must also permit bounded cancellation/disconnect handling while QEMU is halted. GUI responsiveness alone does not prove that pause, stop or shutdown can be serviced safely. Worker threads enqueue requests; they do not call SystemC kernel APIs arbitrarily.

## 7. Phase-1 execution order

| Milestone | Build | Exit evidence |
|---|---|---|
| 1A: semantic core | Headless SystemC runner, deferred resolver, private Verilated adapter, explicit clock/reset admission, raw capture | Scheduling controls and broken variants; zero-time loop containment |
| 1B: ingestion and ABI | Supported VHDL fixtures, native reference comparator, inline plugin host and lifecycle staging | Release/contention behavior; init diagnostics; comparator sensitivity; failure cleanup |
| 1C: native bench | SDL3/ImGui panel, separate worker, shared-memory commands/snapshots, supervisor restart | Switch/LED interaction; acknowledged commands; saturation behavior; worker-failure recovery; responsive pause |
| Phase-1 release | Counter, debounce, combinational feedback and open-drain fixtures through the production path | Reproducible functional logs and documented throughput on a pinned Linux host |

An in-process development panel is permitted as an intermediate convenience. It does not replace the shared-memory Phase-1 exit gate originally requested.

Defer bulk frame leasing, optional UI plugin instances, full runtime checkpoints, in-process replacement, waveform summary pyramids and libsigrokdecode until their corresponding workloads exist. Keep interfaces capable of carrying immutable snapshots without implementing every future extension now.

Measure wall-time throughput with and without tracing, including a representative lab design. Report simulated cycles per second and the ratio of simulated time to wall time. Claude's 17.3M/3.1M/2.1M cycles/s figures are narrow macOS measurements, not our Linux acceptance numbers. At that reported throughput a 100 MHz divider can run far below real time. A high UI frame rate does not change this fact.

If representative throughput is inadequate, investigate profiling and safe batching before changing the time owner. Any run-ahead optimization must respect all external event horizons, output observations and scheduled inputs.

## 8. Immediate evidence needed

Upload the complete experiments/ folder as a ZIP, including E1–E4, the follow-up modes, generated netlists/C++, commands and raw outputs. It should be possible to run it without reconstructing missing fixtures from prose.

Then:
1. Reproduce functional tests on a pinned Linux image; investigate differences.
2. Turn qualified fixtures into project regressions and retain broken controls.
3. Freeze the corrected runtime/header contract.
4. Implement Phase 1A, then 1B and 1C.

A board or Vivado result is needed only to resolve the board power-up profile. It does not block implementing the explicitly reset/initialized subset.

## References

Supplied evidence:
- Architecture_Audit.md, dated 20 October 2026.
- README.md: reproduction notes, including E4 and clkres-all+hop follow-up.
- Existing project header, Phase-1 specification and C/C++ ABI fixtures.

Primary documentation checked in this review:
- [GCC 15.1 code-generation options: -fno-gnu-unique](https://gcc.gnu.org/onlinedocs/gcc-15.1.0/gcc/Code-Gen-Options.html).
- [Verilator arguments: --pins-inout-enables and experimental --fourstate](https://verilator.org/guide/latest/exe_verilator.html).
- [QEMU memory API: device address spaces and managed memory](https://www.qemu.org/docs/master/devel/memory.html).

Audit-pinned source identities, not independently retrieved here:
- libsystemctlm-soc: 788e8b24b5d658780a55e97511082b1540fe92ab
- Xilinx/qemu: 488775712d92e26f0bae2af8993a2f073371004b
- qemu-devicetrees: f5fc4213431edb730a8b808119c693f34d863822


