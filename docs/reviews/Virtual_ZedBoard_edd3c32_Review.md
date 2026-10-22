# Virtual ZedBoard Lab — review of `edd3c32`

Reviewed 22 October 2026. Scope: the uploaded `Virtual_ZedBoard_Lab_edd3c32.zip`, including source, Git history, architecture documents, build tooling, tests and retained validation evidence. This review concerns the uploaded snapshot; it does not establish the state of a newer WSL working directory.

## Recommendation

Keep the current simulation foundation. Complete a small qualification-hardening patch before starting the public device plugin implementation. I found two medium-priority defects in the qualification records and one minor mismatch between a documented timing restriction and its enforcement. I found no new simulation correctness failure within the supported fixtures during this review.

The project has earned a tested fixture baseline. It has not yet qualified arbitrary VHDL, completed all of Phase 1B, or established real-time ZedBoard operation. Public plugins remain the next part of Phase 1B; the GUI and shared-memory transport remain Phase 1C.

## Findings

| Priority | Finding | Location | Consequence |
| --- | --- | --- | --- |
| Medium | A failed rerun preserves the previous success record while replacing its evidence | `tools/vhdl.py:259–317`, particularly the failure at 297–298 before publication at 317 | `result.json` still says `fixture-qualified`, although the current run failed and the referenced trace no longer matches its recorded hash |
| Medium | Qualification copies build provenance without validating it | `tools/vhdl.py:307–316`; reference-tool entry at 235–246 | A passing fixture can publish contradictory source, netlist, contract, top and generic metadata; the record does not establish the claimed connection between those inputs and the tested DSO |
| Low | The non-edge timing guard rejects rising edges only | `tools/vhdl.py:132–141`; `docs/VHDL.md:155–160` | The documented restriction excludes source-clock edge timestamps, but a drive at a falling edge such as 10 ps is accepted |

### 1. Failed requalification leaves a misleading success record

I reproduced this using freshly compiled, real Verilator modules. First, the `feedback/core` qualification passed. In a separate build directory outside the source tree, I then pointed the normal core module filename at the deliberately broken `bad_step` module and reran qualification into the same output directory.

The second command correctly returned failure. However, the old `result.json` survived byte for byte with status `fixture-qualified`. Its recorded SHA-256 for `fast-one-1.csv` disagreed with the trace now present at that path. The exit code is correct; the retained evidence directory is internally inconsistent.

Observed probe output:

```text
failed_rerun_exit 1
old_success_json_survives True
remaining_status fixture-qualified
old_result_now_disagrees_with_its_actual_trace True
```

Requested fix: give each attempt its own directory, record running/failed/completed state, and publish a successful evidence bundle atomically. An earlier success may remain as historical evidence, but it must retain its original artifacts and must not appear to describe the latest failed attempt. Handle simulator failures, native-reference failures, comparison failures and timeouts consistently.

Acceptance check: run a passing qualification, then rerun the same case/model/output with a semantic defect, a failed subprocess and a timeout. None may leave a current success record referring to overwritten evidence.

### 2. Provenance is recorded rather than verified

Qualification reads `provenance.json`, checks its status string, copies its fields into the result, and independently hashes the DSO and runner. Those individual hashes are useful, but there is no validation that the claimed source, contract, netlist, top or generics correspond to the tested artifact.

I kept the correct compiled DSO, copied its metadata outside the project, and changed the claimed top to `not_the_compiled_top`, the generics to `{"STEP": 999}`, and the source, contract and netlist hashes to fabricated values. Qualification returned success and retained those incorrect claims:

```text
false_provenance_exit 0
false_provenance_status fixture-qualified
false_top_retained not_the_compiled_top
```

This does not show a simulation mismatch: the correct executable still passed the finite fixture. It shows that qualification cannot currently authenticate its own build description. Stale metadata or a mixed build directory can cause the same bookkeeping problem without deliberate modification.

Requested fix: validate current reviewed source hashes, contract hash, top, generics, netlist and audit digests, and the pinned native-reference tool before qualification. Generate a build record that connects the actual DSO to its generated inputs, wrapper and relevant tool/build settings; verify that record when qualifying. `reference()` should verify and record the actual GHDL executable/version used for that attempt rather than relying solely on an earlier prepare step.

Acceptance check: independently alter each provenance field or replace an input/DSO with an artifact from another build. Qualification must reject inconsistent combinations with a specific diagnostic. A coherent rebuild must pass.

The uploaded validation records themselves checked out against the supplied sources and retained traces. This finding does not invalidate those existing numerical comparisons.

### 3. The edge restriction is narrower in code than in the documentation

The native reference uses a 5 ps half-period. The guard `(time - 5) % 10 == 0` rejects rising edges at 5, 15, 25 ps, but accepts falling edges at 10, 20, 30 ps. I exercised `scenario()` with an otherwise valid stimulus at 10 ps and it accepted it.

Either reject both edge polarities under the currently documented restriction, or explicitly document and test a narrower rising-edge-only restriction. This probe establishes a contract mismatch; it does not demonstrate an incorrect falling-edge waveform in the current fixtures.

Keep the existing limitation explicit: native VHDL versus fast-model qualification does not yet establish the complete edge-coincident external admission contract. Phase 1A tests exercise the SystemC scheduler's post-edge behavior separately.

## Validation performed

The dependencies used for fresh simulation were the locked SystemC 3.0.2 source, Verilator 5.052 source, and GHDL 6.0.0/e589c698c binary. This review environment used GCC 13.3.0, CMake 4.4.4 and Ninja 1.13.2, rather than the original Fedora compiler/CMake versions. Host dependency setup required local development tools and a clean relink after an interrupted dependency build; those setup problems are not findings against the project.

| Check | Result |
| --- | --- |
| Fresh Debug configure/build and full CTest suite | 45/45 passed |
| Fresh UBSan configure/build and full CTest suite | 45/45 passed |
| Fresh Release configure/build and full CTest suite | 45/45 passed |
| Manifest against uploaded source | All 37 recorded source-file hashes matched |
| Retained JUnit reports | 45 tests, zero failures in each original Debug, Release and UBSan report |
| Retained waveform comparisons rerun with the supplied comparator | Five supported cases and seven expected defect detections per profile reproduced |
| Fresh native GHDL reference runs | All seven case traces were byte-identical to the retained native traces |
| Separate behavioral oracle written for this review | 143,808 signal checks passed across supported native/fast traces and the three retained profiles |
| Comparator and VHDL diagnostic checks | Passed; reviewed-source, startup/metavalue and AST rejection controls reproduced |
| Qualification lifecycle/provenance probes | Both medium-priority findings reproduced with fresh real binaries |

The independent oracle covered counter/debounce, initialization, reset, ROM/combinational feedback and open-drain behavior. Its total includes repeated datasets across the three profiles, not 143,808 distinct scenarios. A finite fixture comparison establishes agreement at its declared observation points, not a formal proof for all possible HDL inputs.

The recorded total of 431,424 seeded signal comparisons per profile is consistent with the checked cases, seed count and retained results. Fresh CTest qualification repeats the configured startup sweeps. Performance benchmarks were not independently rerun; the reported medians remain recorded measurements from the original host.

## What is solid

- The code runs actual Verilator-generated RTL in the SystemC simulation core. The native VHDL reference uses the original reviewed VHDL, while the fast route uses GHDL synthesis and Verilator.
- Deferred net resolution, separate input/output/enable paths, explicit unknown checks and settled observations are represented in the implementation. This follows the key v2.1 corrections within the current fixture scope.
- The test suite contains meaningful independent expectations and deliberately broken implementations. Negative controls require the intended diagnostic; an arbitrary crash or timeout does not count as a successful defect detection.
- Construction-order checks, reset boundaries, pending work across pauses, combinational feedback and contention have concrete regression coverage.
- Source review restrictions and limitations are generally stated accurately. The current private model interface is not presented as the completed public device plugin ABI.

## Limits that affect the next phase

These are disclosed scope limits, not additional defects:

- The model/session graph is a fixed fixture with a single integer-period clock. General board wiring, arbitrary top-level port ingestion and richer clock configuration still need design and qualification.
- Native VHDL comparisons exclude the edge-coincident input policy discussed above. Preserve that limitation until an independent harness tests it end to end.
- Verilator internals are binary. Four-state behavior exists at the declared resolved-net boundary; this does not preserve arbitrary internal VHDL nine-state semantics.
- Trace records accumulate in memory. Long interactive sessions will need a bounded or streaming capture policy and clear behavior when a consumer cannot keep up.
- The recorded roughly 1.09 million cycles/s counter/debounce result is about 1.1% of a 100 MHz wall-clock rate. It is a fixture throughput result, not a real-time board guarantee or a prediction for a larger design.
- Public plugin transactions, public ABI compatibility, timer/lifecycle handling, GUI IPC and ARM/QEMU integration have not yet been established.

## Concrete next step

Ask the implementation agent for one narrowly scoped hardening change addressing findings 1–3, with regression tests for the demonstrated failure paths. Retain the baseline tag and keep the existing semantic fixtures passing. This change should not rewrite the simulation scheduler.

Then continue Phase 1B with the public C device interface and transactional host. Before committing that interface, review and test:

1. A separately compiled C11 plugin, ABI/version/size negotiation and useful load errors.
2. Integer pin handles with owner, width and session/generation checks.
3. Staged drive/timer effects, commit only after successful callbacks, and complete discard on callback failure before anything becomes externally visible.
4. Timer ordering/cancellation, stale events after instance removal, and pause/resume behavior under the existing admission policy.
5. Predictable fault handling and process restart for replacement, consistent with the v2.1 amendment.

Keep this slice headless. Extend the existing tests through the public boundary so a sample device exercises real resolved pins, feedback and fault behavior. GUI/shared-memory work can follow once that public host boundary is stable.

No tracked project source or original validation document was changed during this review.

## Reproducing the two medium-priority findings

The following review-only probe uses an existing `vhdl-debug` build and creates its own copies/symlinks under a separate temporary directory. Run it from the project root after building. It deliberately changes only the copied metadata and the temporary module symlink.

```python
import hashlib, json, pathlib, shutil, subprocess, sys, tempfile

root = pathlib.Path.cwd().resolve()
original = root / "build/vhdl-debug"
probe = pathlib.Path(tempfile.mkdtemp(prefix="vzlab-review-"))
build = probe / "build"
build.mkdir()
for name in ["vzlab-vhdl-runner", "vzlab_vhdl_core.so"]:
    (build / name).symlink_to(original / name)
meta = build / "vhdl_generated/core"
meta.mkdir(parents=True)
for name in ["provenance.json", "audit.json", "model.v"]:
    shutil.copyfile(original / "vhdl_generated/core" / name, meta / name)
command = [sys.executable, str(root / "tools/vhdl.py"), "qualify",
           "--case", "feedback", "--model", "core", "--build", str(build),
           "--output", str(probe / "output")]

def run(label):
    result = subprocess.run(command, cwd=root, capture_output=True,
                            text=True, timeout=45)
    (probe / (label + ".log")).write_text(result.stdout + result.stderr)
    return result

assert run("baseline").returncode == 0
result_file = probe / "output/feedback--core/result.json"
old_bytes = result_file.read_bytes()
alias = build / "vzlab_vhdl_core.so"
alias.unlink()
alias.symlink_to(original / "vzlab_vhdl_bad_step.so")
failed = run("failed-rerun")
assert failed.returncode != 0 and "mismatch addr" in failed.stderr
old_result = json.loads(result_file.read_text())
old_run = next(r for r in old_result["runs"] if r["mode"] == "one")
current_hash = hashlib.sha256(
    (result_file.parent / "fast-one-1.csv").read_bytes()).hexdigest()
print("old success survives:", result_file.read_bytes() == old_bytes)
print("status after failure:", old_result["status"])
print("trace hash disagrees:", current_hash != old_run["actual_sha256"])

alias.unlink()
alias.symlink_to(original / "vzlab_vhdl_core.so")
metadata_file = meta / "provenance.json"
metadata = json.loads(metadata_file.read_text())
metadata.update(top="not_the_compiled_top", generics={"STEP": 999},
                contract_sha256="0" * 64, netlist_sha256="1" * 64)
metadata["sources"] = {name: "2" * 64 for name in metadata["sources"]}
metadata_file.write_text(json.dumps(metadata))
passed = run("false-provenance")
print("false provenance exit:", passed.returncode)
if passed.returncode == 0:
    published = json.loads(result_file.read_text())
    print("published top:", published["netlist_provenance"]["top"])
print("review artifacts:", probe)
```
