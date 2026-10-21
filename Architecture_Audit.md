# Virtual ZedBoard: independent audit of Master_Architecture_v2.md

Date: 20 October 2026. Scope: decisions whose failure would cause substantial rework. This audit is not a new blueprint.
Experiments, sources and raw outputs are in [experiments/](experiments/README.md).

## 0. Evidence boundary

**Available:** only `Master_Architecture_v2.md`.

**Unavailable. Not reconstructed, and their described results not treated as verified:**

- `include/vzlab_plugin_v1.h`
- the C fixture DSO and its test logs (C11/C++20 compile, UBSan, symbol inspection)
- the Phase-1 specification's "remaining runtime semantic tests"
- any runtime code
- the two earlier plans the document reviews

The "Validation performed for this review" section is therefore an **unverified claim** throughout.

**Executed environment:** macOS arm64 with Apple clang 21. This is *not* the Linux target. Linux-specific behavior was established from source or documentation only, never by execution: glibc `dlclose`, memfd seals, and process-shared atomics.

**Evidence labels used below:** **[X]** executed here; **[S]** source/spec read at a pinned revision; **[R]** reasoned inference from stated premises; **[U]** unverified.

## 1. Professional judgment (before findings)

1. **What the document did not adequately ask.**
   - Does the *actual* toolchain path preserve the semantics the architecture depends on? The relevant semantics are tristate enables, VHDL initial values and metavalue comparisons. The document checks header suffixes, not behavior.
   - Do clock and data paths have equal delta latency?
   - What does the pinned Xilinx QEMU/Remote-Port *code* do on sync, IRQ arrival, peer disconnect and SLCR reset? The document reasons from documentation pages.
   - Does the "existing transactor" really provide "reset handling"?
   - Does a direct-ELF boot leave the PL held in reset?
   - What does SystemC-as-time-authority cost on the Phase-1 fixture?
   - Can `dlclose` unload C++ plugins at all?
2. **Least-processed evidence:**
   - the generated artifacts: GHDL netlist text, Verilator-generated C++ and headers;
   - upstream source at an exact commit: bridge, remote-port, SLCR, device tree;
   - the exact binaries' `--help`, warnings and changelog;
   - cycle traces from minimal runs.
3. **Methods, and the question each answers:**
   - A SystemC 3.0.2 + Verilator 5.052 harness, with per-cycle expectations derived from flop semantics plus deliberately broken variants. *Does the ordering contract produce correct, order-independent results, and would a test notice if it didn't?*
   - Native GHDL testbenches compared with GHDL-synth→Verilator runs, using seed sweeps and two comparator rules. *Does ingestion change behavior, and does the comparison detect it?*
   - Reduced Verilog netlists. *Which netlist shape breaks tristate extraction?*
   - The unmodified `tlm2axilite_bridge` with stall/reset injection and a passing control. *Is reset handling safe?*
   - Source reading of remote-port, SLCR and the device tree. *What does the selected fork guarantee?*
4. **Observable, author-independent proof.** A disputed decision is right when the trace matches one of three references: an expectation derived from RTL semantics, a native-GHDL reference trace, or a protocol invariant ("every `b_transport` returns"). The same test must also *fail* on a deliberately broken variant.

## A. Executive verdict

**Can Phase 1 begin as written? Partly.**

The SystemC kernel and adapter work can start now. The HDL-ingestion half of Phase 1 cannot start as written. Two of its mechanisms give wrong answers on the pinned tools, and the comparison rule as written would not reliably catch it:

1. **The tristate path.** A VHDL open-drain pin is converted into a pin that drives low forever.
2. **Initial values.** VHDL's implicit initial values (an FSM's first state, an integer's lowest value) are silently dropped. As a result, the fast simulator and the reference simulator disagree on legal designs.

**Must change first (all wording-level, no new machinery):**

1. Bidirectional pins enter the PL model only as explicit `*_i/*_o/*_oe` triples in Phase 1.
2. Power-up and initial-value semantics, and the comparison rule, are defined precisely, with lints for the cases ingestion breaks.
3. The scheduling contract states *how* order-independence is achieved (deferred update, equal clock latency, a rule for edge-coincident stimulus, a defined "settled" boundary).
4. In-process device hot-reload is removed from Phase 1; reload means worker restart.

**Can remain documented limitations:**

- icount timing is approximate; no IRQ-latency bound; no run-to-run determinism in Phase 2;
- OCM remap unsupported;
- FCLK fixed by the boot profile in Phase 2;
- HP ports see the full CPU map;
- no cache or ACP fidelity;
- posted writes and the GDB RSP proxy deferred.

**Most likely source of rework.** The HDL ingestion contract (GHDL → netlist → Verilator), because the Phase-1 fixtures, the pin and net model, and the cross-check suite all sit on it. Second: the Phase-2 Remote-Port lifecycle. QEMU exits when the PL worker restarts, and a PL reset can wedge the AXI-Lite transactor.

*For a student:* the plan's big structure is sound. But two tools in the chain quietly change what a VHDL design means, and the plan's tests would not reliably notice.

## B. Six-area evidence matrix

| Area | Claim examined | Evidence / status | Practical consequence | Phase |
|---|---|---|---|---|
| A | Transactors need the SystemC kernel | **[S]** `tlm2axilite-bridge.h:141-147` starts 6 `SC_THREAD`s; `b_transport` calls `wait()`, uses `sc_fifo` and holds `sc_mutex` (`:250-275`). The Remote-Port endpoint is itself an `SC_THREAD` with a quantum keeper (`remote-port-tlm.cc:612-629`). **Confirmed.** | SystemC is mandatory in Phase 2. No Phase-1 fixture needs it, so adopting it in Phase 1 is a **defensible tradeoff** (avoids a scheduler swap), not a necessity. | 1/2 |
| A | One eval per timestamp leaves stale data | **[X]** E1 `oneeval`: `y = ROM[n-1]+1` instead of `ROM[n]+1` through the cycle. Registered capture was still right only because the negedge eval masked it. **Confirmed, with nuance.** | The doc's rejection stands. Every extra combinational hop through a device adds a half-cycle of error. | 1 |
| A | Event-sensitive adapter converges | **[X]** E1 `uniform+hop` and `uniform-dev-first+hop`: all checks pass for 6 cycles, ≤3 deltas per timestamp, independent of construction order. **Confirmed for deferred-update wiring.** | Keep ADR 002. | 1 |
| A | "Registration order must not become a hidden dependency" | **[X]** Device writes the model input immediately (no evaluate/update split): adapter-first gives the correct `c=n-2`; device-first gives the wrong `c=n-1`. Probe confirms SystemC 3.0.2 runs same-event methods in construction order. **Underspecified:** the doc states the goal, not the mechanism. | The net graph must be a deferred-update channel. Any direct C++ call between actors breaks it. | 1 |
| A | Clock vs data delta latency | **[X]** E1 `skew`: one extra resolver hop on the RTL's clock gives shoot-through (`c=n-1`). **Not addressed.** | A uniform "every net goes through the resolver" policy is safe only if clocks get the same latency to every consumer. | 1 |
| A | "Zero-delay drive applied no earlier than next delta" fixes edge races | **[X]** A timer at the exact posedge time is sampled *at that edge* when delivered in the same delta (`s_cap=n`), and *at the next edge* with one extra hop (`s_cap=n-1`). **Underspecified:** the result depends on hop count. | A normative rule for edge-coincident stimulus is needed. | 1 |
| A | `sc_start` endpoints don't prove settledness | **[X]** After `sc_start(25 ns)` with an edge at 25 ns: `sc_pending_activity_at_current_time()==1` and `addr` still old. Four `sc_start(SC_ZERO_TIME)` calls settle it. **Confirmed.** | Define the boundary operationally (§D). | 1 |
| A | Oscillation guard without breaking quiescence | **[X]** A passive `sc_delta_count_at_current_time()` check inside the adapter (API at `sc_simcontext.h:127`) trips at 4097 deltas on a real zero-delay loop. It never trips on quiescent fixtures (max 3–4). A self-rearming watchdog trips on a *quiet* design at t=0. **Confirmed.** **[R]** In Phase 2, the global delta count also includes Remote-Port/TLM `wait(SC_ZERO_TIME)` deltas (`remote-port-tlm.cc:197-207`). | Count net-graph activations per timestamp, not global kernel deltas. | 1/2 |
| A | Cost of SystemC time authority | **[X]** Counter fixture, M1 Max: bare loop 17.3 M cycles/s; SystemC adapter 3.1 M; with 2 device processes 2.1 M. Three runs, ±2%. Narrow measurement. | At 100 MHz, a 1 Hz LED blink takes about 32–47 s of wall time per blink. The doc sets no target. | 1 |
| A | QEMU/SystemC causality | **[S]** QEMU answers SystemC-initiated syncs immediately (`remote-port.c:211-216`, `if (diff <= 0LL \|\| true)`). QEMU blocks only on its own syncs (`:269-295`). IRQ packets are applied on arrival with the timestamp ignored (`remote-port-gpio.c:66-74`). Packets are processed by a main-loop coroutine or a waiting vCPU (`remote-port.c:748ff`). SystemC LT mode relaxes post-sync (`remote-port-tlm.cc:174-182`). Demo default quantum is 10 µs (`zynq_demo.cc:106`). | The doc's "approximate, measured lateness" stance is right. **[R]** The IRQ delivery instruction depends on host scheduling, so there is no run-to-run determinism. This contradicts ADR 019's "deterministic reset/replay" for Phase 2. | 2 |
| B | Inline union, handles, extension negotiation | **[U]** Header unavailable; contract only. Plausible, no defect found in the wording. | Validate once the header is supplied (Gate G6). | 1 |
| B | Device reload under an "unload-safe" capability | **[S]** GCC 15.1 manual, `-fno-gnu-unique`: `STB_GNU_UNIQUE` "causes dlclose to be ignored for affected DSOs". **[R]** A plugin cannot reliably self-declare unload safety; reopening the same path can silently keep old code. | Phase 1: reload = worker restart. Later: host-verified unload (Gate G6). | 1 |
| B | Bulk lease seal/retain/release | **[R]** Retains held by a crashed peer process are never released, so the bounded pool hits `EAGAIN` permanently. "Seal makes bytes immutable" is cooperative unless each buffer is its own memfd with no writable mapping left. **Underspecified.** | Needs per-process lease ownership and supervisor reclamation. Postpone to when the UI process exists. | 1/3 |
| B | Replacement and stale events | **[R]** Generation-tagged discard is specified. What the *net* sees while old drivers are released and new ones attach is unspecified, so the RTL may observe a release glitch. | Specify "drivers frozen across swap" or "visible unplug". | 1+ |
| C | GP windows | **[S]** DTS: `reg = <0x40000000 0x40000000>` and `<0x80000000 0x40000000>` go to remote-port memory masters. **Confirmed.** | The whole 1 GB window reaches SystemC, so SystemC must DECERR unmapped addresses. | 2 |
| C | IRQF2P → GIC numbering | **[S]** DTS `wires_in`: 16 lines → SPI 29–36 and 52–59, level-high. SystemC side exposes 20 (`xilinx-zynq.cc:53`). **Confirmed;** [19:16] unconnected in QEMU. | Keep table; derive adapter mapping from DTS, not arithmetic. | 2 |
| C | "Existing transactor … reset handling" | **[X]** E3: PL reset while a write waits in the W channel: the CPU access never returns, and a later independent read also blocks (`sc_mutex` held). Control (reset during AW): `GENERIC_ERROR`, port recovers. **[S]** cause: `write_data_phase` drops the transaction on reset without `abort()` (`tlm2axilite-bridge.h:462-485`). **Contradicted.** | Any PL reset during GP traffic can hang the guest. | 2 |
| C | AXI3→AXI-Lite boundary | **[X]** The default-on aligner splits 8-byte LDRD/STRD into two beats and an unaligned STRH into two beats with strobes `1000`/`0001`. One outstanding transaction (`m_mutex`). **Confirmed functionally.** **[R]** A split 64-bit store is two independent slave writes; silicon interconnect behavior was not compared. | Document; register maps should avoid 64-bit device accesses. | 2 |
| C | FCLK/reset "tied to QEMU SLCR state" | **[S]** The fork exports 17 FPGA reset GPIOs (`zynq_slcr.c:288-310`, DTS `wires_out`). FPGA*_CLK_CTRL, LVL_SHFTR_EN and OCM_CFG are plain storage (`:579-600`). No clock port in `xilinx-zynq.h`. Reset value `FPGA_RST_CTRL=0x01F33F0F` (`:487`), propagated at reset (`:535`), so FCLK_RESETn is asserted. SLCR is locked at reset (`:446`). **Partly contradicted.** | FCLK tracking needs a QEMU patch. A direct-ELF boot with no ps7_init leaves the PL in reset, so every GP access errors (bridge `b_transport` rejects when `!resetn`). | 2 |
| C | Co-sim device tree | **[S]** QEMU-side hardware DT for Zynq-7000 co-sim is one `zynq-pl-remoteport.dtsi`. The Xilinx Zynq demo is pure TLM: no RTL, FCLK or `ps2pl_rst` use. | Pin-level Zynq/RTL integration has no upstream reference to copy; budget it as new work. | 2 |
| C | Vendor-IP replacement policy | **[R]** Doc's position (no register/timing equivalence claim) is defensible. | Keep. | 2+ |
| D | Baseline DMA = QEMU-managed transaction | **[S]** `remote-port-memory-slave.c:126-140` → `dma_memory_rw_attr` → `physmem.c:3474-3476` (`memmove` + `invalidate_and_set_dirty`, which does TB invalidation and dirty bitmaps, `:3306-3329`). **Confirmed:** the baseline already exists in the fork. | ADR 007 costs little; just use it. | 2 |
| D | Per-master address decoding | **[S]** `afi_*` DTS nodes have no `mr` link, so the address space is system memory (`remote-port-memory-slave.c:184`). Silicon HP ports reach DDR/OCM only (AMD UG1165 and secondary sources; TRM text not retrieved). | PL DMA to peripherals or to the GP window succeeds in QEMU but not on silicon. | 2 |
| D | OCM remap | **[S]** OCM fixed 256 KB at `0xFFFC0000` (`arm_generic_fdt.c:416-425`, `xilinx_zynq.c:238-240`); OCM_CFG is storage only. **Confirmed doc caution.** | State "remap unsupported" as a limitation. | 2 |
| D | Completion/IRQ ordering | **[S]** QEMU performs the write before sending the response. **[R]** The IRQ travels as a separate wire packet, so ordering holds only if the PL DMA raises the IRQ after `b_transport` returns. | Make that a requirement on DMA models. | 2 |
| D | Brokered RAM-lease optimization | **[R]** Underspecified: page-granular dirtying (not reported ranges), concurrent QEMU DMA masters, shared RAM backing, icount time while stopped. | Remove from the contract until measured need. | 3+ |
| E | GHDL synth preserves init semantics | **[X]** Explicit `:= "0101"` is kept as `initial`. Implicit VHDL defaults (enum → first literal, `integer range 0 to 15` → 0) are **dropped**: plain `reg`, no init. **Contradicts** the implicit assumption of ADR 008/009. | Fast model and reference disagree on legal VHDL. | 1 |
| E | Seeded init testing finds such problems | **[X]** `+rand+reset+0` (all zeros) **hides it entirely** (wildcard PASS). Random seeds: FSM stuck in illegal ERR in 8/32; counter offset in 29/32; 2/32 pass even the wildcard comparator. | Seeds find it only if zero and one are excluded from being the only policy. Single-seed CI is unreliable. | 1 |
| E | Comparison criterion | **[X]** Wildcard reading (reference `U` matches anything) passes `q_noinit` despite 4 post-reset cycles of `UUUU`. Strict reading fails every seed. **Underspecified.** | Need declared observation windows plus a strict rule (§D). | 1 |
| E | Metavalue literals survive synthesis safely | **[X]** `sel = "1X"`: GHDL native `y_eq=0` for every binary input. The netlist keeps `sel == 2'b1X`; Verilator gives `y_eq=1` for `sel=10` (seeds 1–4). No warning from GHDL or Verilator `-Wall`. | Silent behavior change; needs a lint. | 1 |
| E | `--pins-inout-enables` alternative | **[X]** GHDL emits `n18 = c ? 0 : z` → `\n0.oport` → `sda`, two wire hops. Verilator 5.052 generates `sda__en = 1U`, so the line is held low forever. Reduced repro `t_two.v`; one hop is fine. No warning. **Contradicted** for the actual path. | Do not rely on inout extraction in Phase 1. | 1 |
| E | Explicit `_i/_o/_oe` triple | **[X]** Matches native GHDL in all cycles except the deliberate contention cycle, where the resolver reports X as specified. **Confirmed.** | Make it the only Phase-1 contract. | 1 |
| E | Where open-drain resolution occurs | **[X]**+**[S]** Generated code reads the external pin (`sda_rd = sda`) even while enabled, so the model sees its own drive only after the host resolves and re-evaluates. **Confirms** host-side resolution and re-activation. | Resolver plus settle loop is mandatory even for one device. | 1 |
| F | Waveform summaries | **[R]** Adequate for drawing. Exact triggers and decoders must use raw events, as the doc says. Sampling loses delta order within one timestamp. | Keep; record `(t, delta)` in raw capture. | 1 |
| F | libsigrokdecode adapter | **[S]** Sample-indexed `srd_session_send` (`libsigrokdecode.h:360-362`); one `GThread` per decoder instance (`instance.c:1227`); GPL-3.0-or-later (README:64-68); master is unreleased 0.6.0 (last commit 2024-10-01). **Confirmed.** | Pin a commit; keep the sidecar deferred. | 3 |
| F | GDB RSP proxy deferral | **[R]** Defensible. **[S]** `remoteport_tlm` defaults to `blocking_socket=true` (`remote-port-tlm.h:158`; `xilinx-zynq.cc:43`), so the SystemC thread blocks in `read()` whenever QEMU is quiet, for example halted at a breakpoint. | GUI/IPC must not be serviced by the kernel thread; or use non-blocking mode. | 2 |
| F | `--trace-threads` deprecated | **[X]** 5.052: "Option '--trace-threads' is deprecated and has no effect." **Confirmed.** | Keep the note. | 1 |

## C. Highest-impact findings

### C1 (Phase-1 blocker): the inout path ruins open-drain pins without warning

- **Claim:** ADR 010 says "checked `--pins-inout-enables` alternative". §5 says to test "the actual adapter against the pinned generated header".
- **Status:** contradicted for GHDL 6.0.0 → Verilator 5.052.
- **Mechanism:**
  - `ghdl --synth --out=verilog` routes the tristate driver through two wire assignments (`assign n18 = pull_low ? 1'b0 : 1'bz; assign \n0.oport = n18; assign sda = \n0.oport;`).
  - Verilator's top-level enable extraction does not follow that chain. It generates the constant `sda__en = 1U`, `sda__out = 0U`, so the pin is permanently strong-0.
  - Checking the header cannot catch this: `sda__en` and `sda__out` exist and look right.
- **Evidence:**
  - **[X]** `e2_output.txt`: the raw netlist reads the line as 0 in every cycle and falsely sets `ext_seen` at cycle 2.
  - A hand-collapsed netlist matches native GHDL.
  - Reduced repro: one intermediate wire works; two do not (`tri/t_one.v` vs `tri/t_two.v`).
- **Limits:**
  - One pinned version pair.
  - Not yet reported upstream.
  - Unknown which other GHDL output shapes trigger it.
  - Yosys was not tested.
- **Smallest correction:**
  - Phase 1 accepts external bidirectional pins only as explicit `*_i/*_o/*_oe` ports.
  - Ingestion rejects a top-level `inout` or `'Z'` driver with a diagnostic.
  - Optional later: re-admit inout after a netlist normalization step passes Gate G2.
- **Acceptance test:** the `e2_od` fixture through the production ingestion path. The released line reads 1 via the pull-up, `oe` follows `pull_low`, and `ext_seen` sets only after the external low. The test must fail on `e2_od_synth.v` as-is (it does today).

### C2 (Phase-1 blocker): initial values and unknowns change before Verilator sees the design, and the cross-check is too vague to notice reliably

- **Claim:**
  - ADR 008: "fast path cross-checked per design".
  - ADR 009: "Seeded fast verification plus native GHDL reset/unknown tests".
  - Executive review: "compare declared observable projections after delta settling, with an explicit initialization/reset policy".
- **Status:**
  - The policy is underspecified.
  - The assumed fidelity of the netlist is contradicted.
- **Mechanism:**
  - VHDL gives every signal an implicit initial value: an enum's first literal, an integer range's left bound. GHDL's simulator honors these.
  - GHDL synthesis keeps only *explicit* initializers. Executed result: `st` and `cnt` become uninitialized `reg`s.
  - Verilator then randomizes them under `--x-initial unique`. A legal FSM can start in an absorbing illegal state.
  - Separately, a comparison against a metavalue literal (`= "1X"`), which is false for all binary inputs in VHDL, survives as `== 2'b1X`. Verilator binarizes it to true for one input value.
- **Evidence:**
  - **[X]** All-zero init passes, which hides the defect.
  - 8/32 random seeds stick in ERR; 29/32 shift the counter.
  - A wildcard comparator passes a reference output that is `UUUU` for 4 post-reset cycles; a strict one fails every seed.
- **Limits:** not established is what the *physical board* does for implicit VHDL initial values after Vivado synthesis [U]. That decides which simulator is "right" for a ZedBoard lab.
- **Smallest correction:**
  1. Declare the power-up policy as a named profile ("declared or VHDL-implicit init; else unknown") and make ingestion either *emit* VHDL-implicit initial values into the netlist or *diagnose* every register lacking both an initializer and a reset.
  2. Lint the netlist for comparisons against `x`/`z` constants.
  3. Define the comparator strictly (§D).
- **Acceptance test (Gate G3/G4):**
  - A corpus with an enum FSM without reset, `integer range 5 to 10`, `std_logic` without init, explicit init, and sync/async reset.
  - It passes only if each register's netlist init matches the policy or produces a diagnostic.
  - The comparator must fail each deliberately broken variant under {all-0, all-1, ≥16 random seeds}.

### C3 (Phase-1 blocker, specification-level): the scheduling contract states goals, not the mechanisms that make them true

- **Claim:** §1 "Scheduling and resolution contract", ADR 001/002, and "kernel registration/sensitivity order must not become a hidden model dependency".
- **Status:** underspecified. The chosen design (SystemC kernel plus event-sensitive adapter) is **confirmed workable** when wired as below.
- **Mechanisms, all executed in E1:**
  - immediate (non-deferred) actor-to-model writes give construction-order-dependent results;
  - one extra delta on the RTL clock path gives shoot-through across the boundary;
  - stimulus at a clock-edge timestamp is sampled at that edge or the next depending only on hop count;
  - `sc_start(T)` returns with activity at T still pending.
- **Evidence limits:** one RTL fixture, two device kinds, Accellera kernel only. Other IEEE-1666 kernels may order processes differently, which only strengthens the need for a deferred-update rule.
- **Smallest correction:** the five normative rules in §D-1.
- **Acceptance test (Gate G5):** the E1 modes become a regression suite. The correct wiring passes in both construction orders. The `oneeval`, `skew` and `immediate-dev-first` variants **must fail**, which proves the suite is sensitive.

### C4 (Phase-2 blocker): fabric reset can hang the CPU through the chosen transactor, and a direct boot leaves the PL in reset

- **Claim:**
  - Phase-2 item 3: "Existing TLM-to-AXI-Lite transactor with … reset handling".
  - Item 5: "fabric-reset adapter tied to the real QEMU-side clock-control state".
  - Item 6: "Direct-entry startup bypasses general ps7_init".
- **Status:** contradicted (transactor) and internally inconsistent (boot).
- **Mechanism:**
  - The bridge's `write_data_phase` discards an in-flight transaction when `resetn` falls, without completing it. `b_transport` then waits forever while holding `m_mutex`, so the CPU store never completes and every later GP access blocks. QEMU's vCPU waits on the Remote-Port response.
  - Independently, the fork's SLCR resets `FPGA_RST_CTRL` to an asserted state with the SLCR locked. With no ps7_init, nothing releases the PL, so the bridge rejects every access (`!resetn` → `GENERIC_ERROR`).
- **Evidence:**
  - **[X]** E3: probe hangs; control recovers; a later read also hangs.
  - **[S]** `tlm2axilite-bridge.h:250-275,462-485`; `zynq_slcr.c:446,487,535`.
- **Limits:** QEMU was not executed. That a blocked response hangs the guest is inferred from `rp_wait_resp` looping until disconnect (`remote-port.c:162-172`).
- **Smallest correction:**
  - Wrap or patch the bridge so that reset aborts *every* outstanding transaction (or reject resets while transactions are outstanding, and diagnose).
  - The Phase-2 boot profile performs SLCR unlock, `FPGA_RST_CTRL` deassert and `LVL_SHFTR_EN` writes before entry. Its effect on the Remote-Port reset wires is asserted.
  - FCLK is fixed by the boot profile in Phase 2. Drop the SLCR-tracking QEMU patch until a lab needs runtime FCLK changes.
- **Acceptance test (Gate G7a/b):**
  - E3 `reset-during-W` returns an error within N clocks, and a following access succeeds.
  - A direct-ELF boot reads the lab-peripheral ID register successfully on the first try.

### C5 (Phase-2 decision change): Remote-Port lifecycle and causality facts invalidate three ADR phrasings

- **Claim:**
  - ADR 013/§2: "HDL replacement restarts worker".
  - §2: "Program FPGA … restarts the worker".
  - ADR 019: "otherwise deterministic reset/replay".
  - ADR 005: "measured lateness".
- **Status:** ADR 005 is correct. ADR 013 and ADR 019 are contradicted for the Phase-2 profile.
- **Mechanism:**
  - QEMU calls `exit()` when the Remote-Port peer disconnects (`remote-port.c:154,171,882`). Restarting plsim therefore terminates the PS: the guest reboots.
  - IRQ wire packets are applied when the main loop processes them, with the timestamp ignored. SystemC-initiated syncs are answered immediately. The instruction at which an IRQ lands therefore depends on host scheduling, and replay is not reproducible.
  - The default blocking socket parks the SystemC thread in `read()` whenever QEMU is silent.
- **Evidence:** **[S]** as cited; **[R]** non-determinism; QEMU not executed.
- **Smallest correction:** the §D-5 replacement wording.
- **Acceptance test (Gate G7c–e):**
  - Killing plsim makes QEMU exit, and the supervisor restarts both cleanly.
  - Two identical runs report IRQ delivery instruction counts. Divergence is expected and documented.
  - The GUI stays responsive while GDB holds QEMU at a breakpoint.

*Also reported, not critical:*

- **C6 (Phase 1, remove scope):** in-process device hot-reload. GCC's documented `STB_GNU_UNIQUE` behavior means `dlclose` can be ignored. The cheapest correct Phase-1 answer is worker restart. A pre-written state extension makes restart nearly free.

## D. Minimal architecture amendments (replacement wording only)

### D-1. §1 "Scheduling and resolution contract": replace the first and sixth bullets; add three

- *All values exchanged between actors (RTL adapter, devices, resolver, clock sources) pass through deferred-update channels: written in one evaluation phase, visible in the next delta. No actor reads or writes another actor's state directly. The regression suite runs every fixture under two process construction orders and must produce identical traces.*
- *Clock nets are delivered to every consumer with the same delta latency from the source update. A clock is either never routed through a resolver process, or every consumer, including the RTL, receives the resolved clock. Data launched by an edge reaches any sampler at least one delta after that sampler observed the edge.*
- *Stimulus timestamped exactly at a clock edge has post-edge semantics: it is sampled by the next edge. Implementation: stimulus enters through the resolver, one delta after source updates. GUI actions are stamped to a non-edge time.*
- *A publish/checkpoint boundary at time T exists when, after `sc_start` returns, `sc_pending_activity_at_current_time()` is false (iterate `sc_start(SC_ZERO_TIME)`), no actor callback is executing, and all channels are updated. The boundary is labelled "T, settled".*
- *The oscillation guard is passive. It counts net-graph activations at the current timestamp inside already-activated adapter/resolver processes. It never schedules its own zero-time activity. It reports the nets changed in the last K activations.*
- *Performance acceptance: the Phase-1 counter fixture must reach a recorded cycles/s floor on the reference Linux host. Adapter-internal clock run-ahead is permitted while no other actor is sensitive to the clock or the adapter's outputs.*

### D-2. ADR 009 and §5 "U/X correction": replace the final decision text

*The ingestion path does not preserve VHDL's implicit initial values or metavalue comparisons. Each build declares a power-up profile:*

- **`declared-only`** (*explicit initializers and resets only; others unknown*);
- **`vhdl-implicit`** (*ingestion materializes 'left initial values*);
- **`board`** (*to be fixed after Gate G3 establishes Vivado/board behavior*).

*Ingestion emits a diagnostic for every register with neither an initializer nor a reset, and for every comparison against an `x`/`z` constant in the netlist. Cross-checks run each fixture under all-zero, all-one and ≥16 random initializations.*

### D-3. Comparison criterion: replace "Compare declared observable projections after delta settling…"

*Each fixture declares compared outputs and, per output, an observation window starting at a stated event (reset release + N cycles, or a valid strobe). Samples are taken at "edge time, settled". Inside a window:*

- *a reference `U/X/W/-/Z` is a failure;*
- *`0/L` requires 0 and `1/H` requires 1.*

*Outside windows nothing is compared. A metavalue is never a wildcard unless the output is declared don't-care for that window.*

### D-4. ADR 010 and §5 open-drain: replace "Explicit input/output/enable triples; checked `--pins-inout-enables` alternative"

*Phase 1: external bidirectional pins only as explicit `_i/_o/_oe` ports at the user-design boundary. Top-level `inout` or `'Z'` drivers are rejected with a diagnostic. `--pins-inout-enables` is re-admitted only after a behavioral release/contention test passes on the production netlist shape. The current GHDL 6.0.0 → Verilator 5.052 shape fails it.*

### D-5. ADR 013, §2 hot reload, ADR 019: replace

- *Phase 1: device and HDL replacement both restart the plsim worker, with optional state carried by the state extension. In-process `dlclose` reload is not offered. A later in-process reload requires host verification: the module was built with `-fno-gnu-unique`, and `dlopen(path, RTLD_NOLOAD)` returns NULL after `dlclose`; otherwise the worker restarts.*
- *Phase 2: with the pinned QEMU fork, a plsim restart terminates QEMU (peer disconnect). "Program FPGA" therefore restarts the whole platform. Phase-2 co-simulation runs are not reproducible at instruction granularity: IRQ delivery depends on host scheduling. Deterministic reset/replay is a PL-only (Phase-1) property.*

### D-6. Phase-2 integration list, items 3, 5 and 6: replace the relevant phrases

- *3. … transactor wrapped so that a PL reset completes every outstanding transaction with an error response. Outstanding limit is 1 (bridge-internal mutex).*
- *5. FCLK0 frequency is fixed by the boot profile. The pinned fork exports FPGA reset lines but not FCLK settings. The 17 Remote-Port reset wires drive PL reset, with polarity as in `zynq_slcr.c` (bits 0–3 inverted, active-low).*
- *6. The direct-entry boot profile unlocks the SLCR, deasserts the required `FPGA_RST_CTRL` bits and sets `LVL_SHFTR_EN` before entry. Without this the PL stays in reset.*

### D-7. §4 DMA: add a limitation; remove "Future brokered optimization" from the contract

*HP/ACP accesses use QEMU's system address space. Unlike silicon, PL masters can reach PS peripherals and the GP windows. DMA models must raise completion IRQs only after the write transaction has returned.*

Move the brokered-lease paragraph to a "deferred ideas" note with its open obligations listed.

### D-8. ADR 020 Phase-1 scope: append

*Postponed without rewrite risk:*

- *the separate bench process and shared-memory IPC. Phase 1 uses the same message and snapshot types in-process, and the bench consumes only immutable snapshots;*
- *UI plugin halves;*
- *the bulk-lease extension;*
- *checkpoint/restore;*
- *in-process reload;*
- *the summary pyramid (until traces exceed a stated size);*
- *libsigrokdecode.*

*Kept: inline-event ABI and handles, net resolver, SystemC kernel and adapter, raw `(t, delta)` capture format.*

Justified decisions to **keep unchanged**: ADR 003, 004, 006, 007 baseline, 011 inline union (pending header review), 012, 014, 016, 017, 018; the icount wording; the DMA raw-pointer rejection; the libsigrokdecode GPL note.

## B-trace. Plugin lifecycle walk-through (documented contract only; header unavailable)

1. **Create** (simulation factory, plsim). Cold.
2. **Connect:** names → resolved-pin and driver handles; extension tables cached. *Gap:* what happens to handles if connect fails half-way. Must be all-or-nothing, with partially acquired drivers released.
3. **Reset / start.** *Gap:* the order relative to RTL reset and to the first kernel delta is unstated. It decides whether a device's power-on drive is visible at t=0 delta 0 or delta 1 (see C3).
4. **Event dispatch:** batches on the owner thread. A negative result "faults the session". *Gap:* "session" is undefined (one device or the whole simulation?), and so is whether drives issued earlier in the failed batch are committed. Proposal: the whole simulation halts at the next boundary, and drives from the failing call are discarded.
5. **Bulk publish:**
   - acquire → map → write → unmap → seal → publish (queue gains a reference) → caller releases its own reference;
   - the receiver borrows, then optionally retains → release → recycle when the count reaches zero.
   - *Gaps:* reclamation when the retaining process crashes; "immutable" is only cooperative across processes; the generation check on handle reuse must cover both the buffer and the actor.
6. **Pause:** timers and drives preserved. **Stop:** cancels work before destroy. Distinct and well stated.
7. **Restore failure:** a fresh instance is required. *Gap:* for multi-participant checkpoints, restore must be all-or-nothing across participants.
8. **Replacement:** generation bump; stale queued events discarded at dequeue. *Gap:* net values during the swap (see matrix).

## E. Implementation gates (ordered; each with an observable pass/fail)

1. **G1. Reproduce on the target.** Build the pinned tools in Linux CI and rerun E1–E3. *Pass:* identical functional outputs to `experiments/*_output.txt`. *If different:* treat as platform-dependent behavior and investigate before coding further.
2. **G2. Bidirectional pins.** `e2_od` (plus `when-else`, process-`if`, vector and generate variants) through the production ingestion path. *Pass:* the release, external-low and contention rows match native GHDL. *Today:* the triple passes and the inout fails. *Decision:* keep triple-only unless a netlist normalization step makes every variant pass. File the `t_two.v` reproducer upstream.
3. **G3. Power-up truth.** Run the G3 corpus once through Vivado (post-synthesis INIT) or on a board. *Pass:* a recorded table of each register's power-up value. *Decision:* choose the `board` profile from it; until then ship `declared-only` with diagnostics.
4. **G4. Comparator sensitivity.** *Pass:* the comparator fails every deliberately broken variant (missing reset on an observed output, FSM without init, metavalue literal, raw inout netlist) under {0, 1, ≥16 seeds}, and passes the corrected designs. *If it cannot fail them:* the comparison rule is wrong, so fix it before trusting any cross-check.
5. **G5. Scheduling regression.** E1 suite as tests. *Pass:* correct wiring is identical under both construction orders; the `oneeval`, `skew` and `immediate-dev-first` variants fail; the guard trips on the loop fixture only; the boundary helper returns only with no pending activity; the counter fixture meets the recorded cycles/s floor. *If the floor is unreachable even with adapter run-ahead:* revisit SystemC-in-Phase-1 (the measured multiplier is ≈5.5× on this fixture).
6. **G6. Plugin lifecycle** (requires the header). Child-process ASan/TSan run of create→…→destroy, with an injected dispatch failure and a restore failure. *Pass:* no leaks or races; a stale event is rejected by generation; the reload path either proves unload with `RTLD_NOLOAD` or restarts the worker.
7. **G7. Phase-2 entry.**
   - (a) The wrapped transactor passes E3 `reset-during-W`.
   - (b) A direct-ELF boot reads the lab ID register.
   - (c) Killing plsim makes QEMU exit, and the supervisor restarts both.
   - (d) IRQ lateness is measured for CPU-busy, MMIO-poll and WFI, and two identical runs are compared.
   - (e) The GUI stays responsive with QEMU halted in GDB.
   - *Pass:* each observable holds. *If (d) shows unbounded lateness at the chosen quantum:* reduce the quantum or document it per lab.

### Artifacts that would resolve the remaining consequential uncertainty

1. `include/vzlab_plugin_v1.h` with the fixture sources and their raw test logs. Needed to validate layout, the C/C++ boundary and lifecycle (G6).
2. The Phase-1 spec's list of runtime semantic tests. Needed to check that it includes the E1/E2 broken variants.
3. One Vivado post-synthesis netlist, or a board measurement, for the G3 corpus. This settles which simulator's power-up behavior is "correct".
4. The target Linux CI image definition (compiler, glibc). Needed for G1 and for the `dlclose` behavior.
5. A product decision: must Phase-2 "Program FPGA" preserve a running Linux guest? If yes, Remote-Port reconnect becomes a hard requirement, given that QEMU exits on disconnect today.
