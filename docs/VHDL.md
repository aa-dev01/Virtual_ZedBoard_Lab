# Phase 1B — VHDL ingestion and qualification

This slice is implemented before public plugins or the GUI. The working Phase 1A
source, dependency lock, results and limitations are preserved in Git commit
`9abeea3`, tagged **`phase-1a-baseline`**. The original four handoff documents and
their historical experiment claims remain unchanged. New evidence is separate in
`docs/validation/vhdl/`; these fixtures are newly written, not reproductions of
Claude's unavailable sources.

The 22 October qualification hardening patch and its new 48-test results are
documented in [HARDENING.md](HARDENING.md), with separate evidence under
`docs/validation/hardening/`. The initial VHDL evidence above remains intact.

## Reproduce

```bash
cd /home/abdullah/projects/Virtual_ZedBoard_Lab
python3 scripts/bootstrap.py --jobs 4
cmake --preset vhdl-debug
cmake --build --preset vhdl-debug
ctest --preset vhdl-debug
```

The bootstrap adds project-local **GHDL 6.0.0**, using the official Linux x86-64
mcode release asset. Its SHA-256 was checked against the official release's asset
metadata and is locked alongside source commit
`e589c698c351369ac5bcfe7abe1f1152ac5d4727` in `dependencies.lock.json`. The observed
version is `6.0.0.r0.ge589c698c`, compiled upstream with GNAT 13.3.0. The native
reference uses GHDL's mcode JIT backend. No Ada compiler was needed on this Fedora
44 WSL2 host. SystemC 3.0.2, Verilator 5.052 and the host compiler remain the
Phase-1A baseline; no dependency is fetched by ordinary CMake configuration.

The release and sanitizer profiles are `vhdl-release` and `vhdl-ubsan`:

```bash
cmake --preset vhdl-release
cmake --build --preset vhdl-release
ctest --preset vhdl-release
cmake --preset vhdl-ubsan
cmake --build --preset vhdl-ubsan
ctest --preset vhdl-ubsan
```

To regenerate all three complete build/test evidence sets, generated netlists,
reference results, demonstration traces and three throughput trials per capture
mode:

```bash
python3 scripts/validate_vhdl.py
```

This writes `docs/validation/vhdl/` and preserves the original Phase-1A evidence.
The sanitizer profile instruments the project, generated models and Verilator
runtime; SystemC and GHDL remain ordinary pinned dependency builds. ASan/TSan
coverage is not claimed.

## End-to-end pipeline

`designs/vhdl/contracts.json` records source hashes, reviewed state policies,
selected generics, input schedules, observation boundaries, independent expected
values and the exact 16 random seeds. The entry point is `tools/vhdl.py`.

1. Require an exact reviewed source identity; run GHDL's semantic frontend to
   produce an XML AST and a project-only audit report.
2. Analyze the VHDL and invoke `ghdl --synth --std=08 --out=verilog` with the
   recorded top and generics. Retain stdout, diagnostics and netlist hashes.
3. Compile that **unmodified** exported Verilog with plain Verilator `--cc`,
   `--x-initial unique`, `--x-assign unique` and one model thread. The existing
   private opaque model adapter, SystemC sources/resolver/ROM/flop, operational
   admission barrier and settled runner execute the real compiled result.
4. Separately analyze the original VHDL and generated native testbench in GHDL.
   This path never reads the synthesized Verilog or fast observations. The native
   testbench independently models the same ROM, flop, pull-up and external drives.
5. Compare declared observations at matching physical times after settling.
   Native GHDL uses a **postponed process** to sample at quiescent timestamps;
   the fast side uses the existing SystemC settled-boundary helper. No fixed
   guessed delta count establishes publication.

Generated files for a model are under
`build/vhdl-debug/vhdl_generated/<model>/`: `model.v`, `frontend.xml`, `audit.json`,
`provenance.json` and tool logs. Provenance records the original source hashes,
tool version/asset lock, complete synthesis commands, top, generics and resulting
netlist hash. These are candidates until actual comparisons succeed.

Qualification now verifies those claims against the current reviewed sources,
contract, top/generics, netlist, AST audit and frontend digest. `build-inputs.json`
records the wrapper/ABI/export policy, generated C++, compiler/Verilator binary
identities, recipe and build settings. Its identity is compiled into each model
and the runner in `build-identity.cpp`. A post-link `build-record.json` connects
that identity, the actual compiler commands and artifact SHA-256. Qualification
checks both records before simulation and again before publication. A mixed or
stale build must be rebuilt; qualification never regenerates a record to bless it.

Each native reference attempt independently checks the locked GHDL executable
SHA-256 and exact version, then records the executable path, bytes, version and
asset lock in `reference-tool.json`. The executable hash in the dependency lock
was extracted from the SHA-256-verified release archive. These are consistency
checks for a trusted local build, not cryptographically signed attestation
against someone controlling the compiler, build process or all records.

For example, rerun the complete counter/debounce qualification directly:

```bash
python3 tools/vhdl.py qualify --case counter-debounce --model debounce \
  --build build/vhdl-debug --output build/vhdl-debug/manual-qualification
```

The stable `<output>/<case>--<model>/result.json` describes the **latest attempt**.
It is replaced atomically with `running`, `failed` or a completed result; a failed
rerun cannot leave a current `fixture-qualified` status. Its `evidence_directory`
selects an immutable `attempts/<id>/` bundle containing `native_tb.vhd`, native and
seeded fast CSVs, schedules, observation contract, logs, verified build records,
`attempt.json` and `result.json`. A successful bundle is published through one
atomic current-manifest replacement after all artifacts and their hashes exist.
Subprocess exits, launch errors, timeouts and comparison failures all record a
failed attempt. Timeouts retain partial output and kill/wait for the child.

Earlier bundles retain their original files and hashes. Flat pre-hardening output
is moved intact into `attempts/legacy-<id>/` on its first new attempt. Concurrent
writers to one case directory are rejected. A forcibly killed qualifier can leave
`running`, never a new success; a subsequent attempt obtains the released OS lock
and records its own state. Full per-seed CSVs stay in `build/`; Git evidence retains
native/representative fast CSVs and every seed's result, diagnostic and hash.

## Runnable example and observable meanings

`counter_debounce.vhd` combines an 8-bit free-running counter with a two-register
button synchronizer and a three-stable-sample debouncer. It counts debounced
presses. The qualification schedule includes bounce on press/release, a second
press, a mid-cycle reset and enough cycles for the free counter to wrap.
Independent assertions require press counts 1, 1 and 2 at 115, 205 and 285 ps,
then zero during the asynchronous reset at 313 ps.

The existing private fixture port layout is deliberately reused:

| Observable | Counter/debounce meaning |
|---|---|
| `addr` | Free-running 8-bit counter |
| `sync_count` | Debounced press counter |
| `stim_capture` | Debounced button level |
| `rom_data` / `comb` | External ROM feedback and its dependent combinational output |
| `captured` | ROM value captured on the preceding address |
| `external_ff` / `cross_capture` | Cross-boundary two-flop chain |
| `sda_o`, `sda_oe`, `drive` | Model's open-drain value, enable and effective contribution |
| `sda` / `sda_read` | Centrally resolved pin and model readback |

To run one seeded example and export both settled samples and raw transitions,
after the qualification command above:

```bash
VZLAB_EVIDENCE=$(python3 -c 'import json; from pathlib import Path; p=Path("build/vhdl-debug/manual-qualification/counter-debounce--debounce/result.json"); print(p.parent / json.loads(p.read_text())["evidence_directory"])')
./build/vhdl-debug/vzlab-vhdl-runner \
  --model build/vhdl-debug/vzlab_vhdl_debounce.so \
  --scenario "$VZLAB_EVIDENCE/scenario.csv" \
  --output build/vhdl-debug/vhdl-demo.csv \
  --trace build/vhdl-debug/vhdl-demo-trace.csv --init one --seed 1
```

Current recorded examples are `docs/validation/vhdl/counter-debounce-demo.csv`
and `counter-debounce-trace.csv`. The demo uses short test-clock units to make
edge cases readable; the performance workload uses a 100 MHz source clock.

## Qualification rules

Each signal has a width, declared role and explicit observation windows. Time
zero is an unpublished setup window, explicitly marked don't-care. Observations
start at 1 ps, after the actual startup reset assertion has settled. The initial
reset releases at 2 ps and the first source rising edge is at 5 ps.

- Expected-known data rejects native `U/X/W/Z/-` and unexpected fast unknowns.
  Reference metavalues never become implicit wildcards.
- A drive contribution is compared together with `sda_o/sda_oe`; legitimate
  `Z` release is required when OE is zero. OE one requires the declared value.
- `L/H` normalization is allowed **only** for the resolved pull-policy bus and
  its readback. The native weak pull-up produces `H`, equivalent to resolved 1
  under this declared strength policy. Control/data enables do not inherit it.
- Contention is a dedicated safety observation: native resolution must produce
  `X`, and the fast model must fault on its binary input before publishing that
  boundary. It must not coerce the conflict into ordinary data.
- Every supported scenario runs with all-zero, all-one and at least 16 distinct
  recorded random initialization seeds, in fresh worker processes. Initialization
  is set **before** constructing the Verilated model. A second actor construction
  order is compared byte for byte for each supported case.
- A missing-initializer control additionally verifies that modes really produce
  zero, all ones and multiple distinct random startup values. Merely looping over
  different seed labels cannot satisfy this check.

The ordinary reference scenarios keep external drives away from source-clock
edge timestamps: both rising (5, 15, 25, ...) and falling (10, 20, 30, ...) ps.
The guard rejects positive multiples of the 5 ps half-period. Observation points
may still be exactly on either edge. This is an **enforced qualification restriction**, not a silent
retiming. Native VHDL simultaneous-driver ordering is not used as proof of the
SystemC admission policy. The original Phase-1A exact-edge post-admission and
coincident-reset regressions remain enabled and passing. Extending the native
reference harness to qualify edge-coincident external admission is future work.

## Supported fixtures and deliberate defects

Five accepted scenarios cover counter/debounce, explicit initialization without
reset, synchronous/asynchronous reset edges and recovery, external combinational
feedback/two-flop ordering, and open-drain pull-low/release/readback.

Seven negative models exercise counter step 2, corrupted combinational feedback,
stuck open-drain enable, synchronous substitution for an asynchronous reset,
debouncer bypass, omitted initializer and a real native `U` observation. The first
six compare an explicitly marked mutant against the correct native design; source
and generic differences are recorded. The last runs a broken design through both
paths and rejects its native unknown under an expected-known observation.

Every control must fail for its **specific** expected comparison diagnostic in
at least one startup run. Unexpected process failures, malformed output, crashes
and timeouts are test failures. All selected controls happened to be caught in all
18 startup runs in this evidence set; that is not a requirement for arbitrary
future defects. Comparison unit controls also exercise explicit don't-care
windows and legitimate release/contention so that strictness does not mean
rejecting every nonbinary reference value indiscriminately.

## HDL restrictions and unresolved fidelity

This is a closed, reviewed fixture profile, not automatic ingestion/certification
of arbitrary VHDL. It accepts the recorded VHDL-2008 `std_logic`/`numeric_std`
designs with the fixed private wrapper port shape, known binary inputs, one common
source clock, supported explicit initialization and a declared reset sequence.
Only the declared observable projection/windows are qualified, not every internal
register or all legal programs in the language.

The GHDL AST check confirms declarations, explicit initializers, inout modes and
literal metavalue comparisons. The recorded reset/state classification is a
**manual review tied to exact source hashes**, not an algorithm that proves reset
coverage. New/changed source, unclassified state or a mismatched AST inventory
requires review and new semantic tests before qualification. Text searches do
not establish correctness. Negative-only artifacts cannot acquire a positive
qualification result even if a particular stimulus masks their defect.

Fresh native probes show an implicit integer range `5 to 10` starting at 5, an
enum starting at its first literal, and uninitialized `std_logic` retaining `U`.
Another probe shows `sel = "1X"` false for each binary selector. Their typed AST
diagnostics and unqualified synthesized netlists are retained. The fast profile
rejects reliance on these assumptions; it neither inserts initializers/resets
nor silently interprets metavalues as binary. These probes do not claim to
reproduce the external audit's exact tool bug or establish Vivado/board startup.

Top-level `inout`, automatic tristate extraction, arbitrary derived/gated clocks,
delayed RTL, encrypted/vendor IP, general resolved strengths and complete VHDL
nine-state semantics are outside qualification. Use explicit `*_i/*_o/*_oe`
triples, with open drain driving zero or release. No `--pins-inout-enables` path
is used. The private model ABI only adds a size-checked optional seeded factory;
no public device plugin loader or UI was added.

## Throughput measurement

```bash
./build/vhdl-release/vzlab-vhdl-runner \
  --model build/vhdl-release/vzlab_vhdl_debounce.so --cycles 100000 --init one --seed 1
./build/vhdl-release/vzlab-vhdl-runner \
  --model build/vhdl-release/vzlab_vhdl_debounce.so --cycles 100000 --init one --seed 1 \
  --trace build/vhdl-release/vhdl-benchmark.csv
```

The workload exercises the counter, ROM feedback, external flop and repeated
button transitions. Metrics include simulation and raw capture/canonicalization,
but exclude setup/elaboration and CSV disk export. Capture stores boundary-net
events in memory; it is unbounded and does not capture every internal VHDL signal.
The configured 100 MHz clock does not imply real-time 100 MHz execution. See
`docs/VHDL_RESULTS.md` for actual host measurements and comparison totals.

Primary tooling references: [GHDL 6.0.0 release](https://github.com/ghdl/ghdl/releases/tag/v6.0.0),
[GHDL synthesis workflow](https://ghdl.github.io/ghdl/using/Synthesis.html), and
[native analysis/elaboration/simulation](https://ghdl.github.io/ghdl/quick_start/simulation/index.html).
Current semantic claims above are supported by the retained executed fixtures,
not by assuming every feature in the rolling documentation is qualified.
