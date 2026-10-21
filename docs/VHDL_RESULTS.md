# Observed VHDL ingestion results

Final evidence timestamp: **2026-10-21T16:22:15.496219+02:00** (Europe/Berlin).
Baseline preserved: **`9abeea3`**, tag **`phase-1a-baseline`**.

The new VHDL slice is complete for the closed fixture profile described in
[VHDL.md](VHDL.md). No mismatch remains in its declared observation windows.
Public plugin loading, the native GUI and shared-memory IPC were not added.

| Build | CTest passed | Seeded signal comparisons | Elapsed CTest time |
|---|---:|---:|---:|
| vhdl-debug | 45/45 | 431,424 | 0.99 sec |
| vhdl-release | 45/45 | 431,424 | 0.91 sec |
| vhdl-ubsan | 45/45 | 431,424 | 1.11 sec |

Every build runs all 30 original Phase-1A regressions plus 15 VHDL checks. The
five supported scenarios each pass zero, one and 16 recorded random startup
runs, giving 90 ordinary fast-model runs per build. Each also passes a second
construction order. Those extra order checks add 23,968 signal comparisons per
build, beyond the seeded comparison count above.

The seven deliberately broken models are detected in all 18 startup runs each
(126 rejected mutant runs per build), for the expected diagnostic. This observed
sensitivity does not assert that every future defect must fail every seed.
Native U is rejected under expected-known observations. Legitimate release is
accepted. Actual native open-drain contention resolves X; the fast binary boundary
faults before publishing that sample. Comparator rules, GHDL AST diagnostics and
fresh native startup/metavalue probes pass their controls. Crashes/timeouts cannot
count as successful defect detection.

The original headless-only `headless-debug` preset was additionally rebuilt and
its 30 original regressions passed; see
[phase1a-preset-preservation.log](validation/vhdl/phase1a-preset-preservation.log).
The original Phase-1A evidence and four handoff documents remain unchanged.

## VHDL counter/debounce throughput

Host: Fedora 44 WSL2, x86-64, AMD Ryzen AI 7 350, 16 logical CPUs exposed to WSL.
GCC/G++ 16.1.1, glibc 2.43, CMake 4.3.0, Ninja 1.13.2; SystemC 3.0.2, Verilator
5.052 and GHDL 6.0.0 (mcode JIT, upstream GNAT 13.3.0).

Three Release trials per mode, 100,000 source-clock cycles each, with repeated
button transitions and the existing external ROM/flop. At 100 MHz, each trial
represents 1 ms of simulated time.

| Raw capture | Cycles/s range | Median cycles/s | Simulated seconds/wall second |
|---|---:|---:|---:|
| Disabled | 1,069,543–1,088,208 | 1,087,562 | 0.010876 |
| Enabled | 309,103–350,016 | 316,079 | 0.003161 |

Timing includes simulation and capture/canonicalization where enabled, and
excludes process/model startup and CSV disk export. Capture is an unbounded
in-memory recorder of boundary-net transitions. These measurements do not imply
real-time 100 MHz execution, arbitrary-design performance or internal VHDL trace
coverage. Each benchmark log retains its exact command and measured wall time.

## Evidence index

- [results.json](validation/vhdl/results.json): source hashes, dependency lock,
  per-profile comparison totals, defect counts and all benchmark trials.
- [host-toolchain.json](validation/vhdl/host-toolchain.json): actual host toolchain
  and complete observed GHDL version.
- `validation/vhdl/<profile>/tests.log` and `tests.xml`: complete CTest output/JUnit.
- `validation/vhdl/<profile>/generated/<model>/`: unmodified synthesized netlist,
  source/command/tool provenance, typed AST audit and GHDL diagnostics.
- `validation/vhdl/<profile>/qualification/<case>--<model>/`: native reference CSV,
  representative fast CSV, observation contract, stimulus/reset schedule, generated
  native testbench, native logs and every seed's actual result/diagnostic/hash.
- [counter-debounce-demo.csv](validation/vhdl/counter-debounce-demo.csv): settled
  fast observations; [counter-debounce-trace.csv](validation/vhdl/counter-debounce-trace.csv):
  canonical raw boundary-net events.

Full per-seed CSVs and frontend XML trees remain in each `build/<profile>/`
qualification/generated directory and can be reproduced with
`python3 scripts/validate_vhdl.py`. Their identities are recorded in the retained
results. Original external experiment sources were not available or reproduced.

## Scope limits

Qualification applies only to the reviewed source hashes, selected generics,
fixed wrapper shape, declared outputs/windows and recorded stimuli. Source review
plus typed AST checks is not a proof of arbitrary VHDL reset coverage. Native
implicit startup behavior and metavalue comparisons are diagnosed and excluded;
no initializers/resets are inserted. A physical-board/Vivado startup profile
remains unverified.

The native reference harness rejects edge-coincident external input schedules;
it samples exact source-clock edges correctly, but does not claim to reproduce
SystemC's separate post-edge admission batch in native VHDL. The existing SystemC
post-edge policy remains covered by Phase-1A tests. Derived/gated clocks,
automatic inout extraction, full nine-state internal fidelity and arbitrary user
HDL ingestion remain outside this slice. No unresolved difference is hidden by
wildcard comparison or a successful GUI demonstration.
