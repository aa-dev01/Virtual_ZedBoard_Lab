# Qualification hardening — 22 October 2026

This patch addresses the three findings in [`Virtual_ZedBoard_edd3c32_Review.md`](archive/reviews/Virtual_ZedBoard_edd3c32_Review.md)
against parent commit `edd3c32`. The Phase-1A tag `phase-1a-baseline` remains at
`9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`. The original Phase-1A and VHDL evidence,
HDL fixtures, simulation scheduler, C++ wrapper/runner and historical handoff
documents are unchanged. Public plugins and GUI work have not started.

## Failed reruns and publication

Every qualification or contention check uses a new `attempts/<id>/` directory.
`attempt.json` records running/failed/completed state. The stable case-level
`result.json` is atomically replaced when an attempt starts, fails or completes;
it never leaves an earlier success as the current result of a failed rerun.
Successful publication happens only after the bundle, results and artifact hashes
are complete. Earlier attempts are not rewritten. Old flat-layout evidence is
moved intact into a separate legacy attempt on first use.

Native analyze/elaborate/run failures, fast simulator failures, launch errors,
comparison failures and timeouts follow the same failure path. Process timeouts
kill/wait for the child and retain partial stdout/stderr. An OS file lock prevents
two writers from racing to publish the same case. Python interruptions record
failure; SIGKILL or host shutdown can leave running state, which does not certify
anything. Filesystem publication is atomic for readers, not a claim of a fully
power-loss-durable multi-file database. Evidence remains unbounded on disk.

## Verified build connection

Before simulation and again before publication, qualification checks:

- Exact reviewed source content, contract hash, selected top/generics, model and
  candidate/negative-only status, and complete generation commands.
- Current netlist, AST audit and frontend digests, reviewed state policies and
  source inventory.
- Build inputs covering the wrapper, private ABI, exports policy, generated C++,
  project recipes, compiler/Verilator executable identities and build settings.
- A build identity compiled in a separate private translation unit into both the
  model DSO and runner. A post-link record connects it to the actual artifact
  SHA-256 and compiler commands. Editing checksums alone cannot change that
  compiled identity. Qualification does not seal or repair inconsistent builds.
- The actual native GHDL executable and version on **each** reference attempt,
  independently of preparation. `reference-tool.json` records the observed
  identity and asset lock. The added executable SHA-256 was extracted from the
  already SHA-256-verified GHDL release archive. Bootstrap checks it and migrates
  the older matching installation stamp without changing dependency versions.

These checks diagnose stale/mixed local builds. They are not signed attestation
against a hostile compiler, build process or coordinated modification of all
records and binaries. Rebuilding is required after changing bound sources,
settings or tools. The generated receipt/record retains absolute build paths;
moving a checkout or build calls for a coherent reconfigure/rebuild.

## Clock restriction

External drives in native qualification must avoid both rising edges at
5/15/25/... ps and falling edges at 10/20/30/... ps. Positive multiples of the
5 ps half-period are rejected. Observation points can lie on either edge.
Native/fast comparison still does not qualify SystemC's edge-coincident external
admission end to end; the existing Phase-1A post-edge tests cover that scheduler
contract separately.

## Regression controls and reproduction

The three new CTest groups cover failed reruns, provenance and timing. Lifecycle
controls execute the real pinned native reference and Verilator/SystemC runner,
then inject trace corruption or real failing/timed-out child processes at named
boundaries. These are newly authored orchestration controls, not extra claims
about historical experiments or HDL defects. They check unchanged earlier
success bytes, running/failed current state, successful retry, legacy import,
concurrent-writer exclusion and interruptions. A real swapped `bad_step` DSO is
also rejected on rerun before simulation.

Provenance controls use private byte overlays so they cannot modify a real build
or race another CTest. They independently alter metadata fields, source/contract,
netlist/audit/frontend, wrapper/ABI/export policy, generated C++, compiler commands,
receipts, and real binaries from other targets. They also test mutually updated
metadata/checksums and independent native executable/version checks. Rejections
must have the intended diagnostic and must occur before reference simulation.
Timing controls reject six edge timestamps and accept eleven adjacent off-edge
timestamps and every existing fixture schedule. All potentially hanging controls
have child timeouts and CTest process containment.

Reproduce setup and the full Debug, Release and UBSan evidence run:

```bash
cd /home/abdullah/projects/Virtual_ZedBoard_Lab
python3 scripts/bootstrap.py --jobs 4
python3 scripts/validate_vhdl.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output docs/validation/hardening --skip-benchmarks
```

For an individual profile, substitute `vhdl-release` or `vhdl-ubsan` as needed:

```bash
cmake --preset vhdl-debug
cmake --build --preset vhdl-debug
ctest --preset vhdl-debug
ctest --preset vhdl-debug --verbose -R 'vhdl.hardening'
```

New results, full logs/JUnit, bound source hashes, generated records and retained
qualification traces are in [validation/hardening/](validation/hardening/).
Full per-seed CSVs and frontend XML remain in the matching build directories,
with their digests in each completed manifest. Original performance numbers in
[VHDL_RESULTS.md](VHDL_RESULTS.md) remain historical measurements; this patch's
validation deliberately skips throughput benchmarks.

## Observed results

The complete evidence run on 22 October 2026 passed:

| Profile | CTest | Elapsed CTest time | Standard seeded signal comparisons |
|---|---:|---:|---:|
| vhdl-debug | 48/48 | 6.25 s | 431,424 |
| vhdl-release | 48/48 | 6.34 s | 431,424 |
| vhdl-ubsan | 48/48 | 6.10 s | 431,424 |

Each profile includes all 30 Phase-1A regressions, all 15 previous VHDL checks and
the three hardening groups. Each provenance group rejected 31 independent
metadata/artifact mutations with the intended diagnostic, plus standalone native
executable/version failures. Lifecycle controls detected eight injected failure
paths plus a real DSO swap, retained the earlier success bytes and passed a clean
retry. Six prohibited edge timestamps and eleven off-edge timestamps were tested.
The seven existing broken HDL controls were detected in all 18 startup runs each
(126 rejected mutant runs per profile). Five accepted cases retained their 90
seeded startup runs and five construction-order checks; the latter add 23,968
signal comparisons per profile beyond the table. Extra lifecycle-control
comparisons are not included in those standard fixture totals.

The evidence integrity check matched all 40 bound source-file hashes, every
current/attempt result pair, 573 live artifact hashes and 168 retained attempt
files per profile. See [evidence-integrity.json](validation/hardening/evidence-integrity.json)
and [results.json](validation/hardening/results.json). Dependencies remain SystemC
3.0.2, Verilator 5.052 and GHDL 6.0.0/e589c698c; host GCC 16.1.1, CMake 4.3.0 and
Ninja 1.13.2. [host-toolchain.json](validation/hardening/host-toolchain.json) records
the actual versions and compiler identity. No dependency version was upgraded.

## Remaining scope

The same closed reviewed VHDL fixture profile applies. Arbitrary HDL ingestion,
full internal nine-state semantics, derived clocks, board/Vivado startup and
native edge-coincident admission remain unqualified. Capture is still unbounded
in memory. The sanitizer covers project/generated/runtime code; SystemC and GHDL
are ordinary dependency builds. No real-time board guarantee is made. Public
plugins remain a later Phase-1B slice; GUI/shared-memory IPC remain Phase 1C.
