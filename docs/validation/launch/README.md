# Phase 3D author execution and desktop observation

The Phase 3C merge is recorded in `merge.json` and `source-integrity.json`:
approved c39a08be6250f6f3d5517721affb5dd6a4dc69ec, guarded merge
588f1994746fcd8d246ff4af300426ab3f3277fd, identical tree/all 272 qualified source
hashes. These are source/merge checks, not a runtime test rerun. Independent
Phase 3C focused audit remains distinct from author full execution.

All new automated runtime records here are **author execution**. The user reply
in `manual-visibility.json` is separate direct human observation of the frozen
PL/X11 preview. `windows-inspection.json` records an unavailable Windows helper;
no Windows screenshot/input result is claimed from that failed attempt. The
native Fedora setup is prepared, not executed on a native Fedora host.

Final `full-attempt4/results.json` is **passed**:281/281 per full profile,
111/111 PL-only and 43/43 selected optional UP/headless I2C. The
`qualification-summary.json` verifies preserved name sets/all 279 inputs and the
original 5,984-entry local seal. `gui-observations.json` indexes13 passed display
workflows/98 screenshots; supplementary `optional-build-inputs` retains PL/UP
compiled-input verification records. See [the results report](../../PHASE3D_RESULTS.md).

`ATTEMPTS.md` explains failed/interrupted and development attempts. Every attempt
has its own directory/logs. Preserve them. Do not combine a partial full run with
a targeted recheck and call it a complete pass. The full entry is:

```bash
python3 scripts/validate_launch.py --output <fresh-directory> --jobs 4
```

Consult the selected attempt's `results.json` for status, exact commands, exit
codes/durations, source checkpoint and 279 SHA-256 inputs. A running, failed,
interrupted, focused or GUI-skipped run is not milestone completion. XML records
the full test-name inventories and failures. The entry asserts every reviewed267
full name,97 PL-only name and 29 optional UP/headless I2C name remains.

Full profiles retain compiled-path/source/compiler/generated/linked receipts,
CMake cache/compiler commands, guest/device-tree/netlist input identities,
actual command lines, UART/bus observations and live launch sessions. Each
`launch-profiles` result exercises seven real profile launches, guest verdicts,
confirmed control and cleanup, with actual two-context GDB on SMP.
`launch-failures` covers six owned-process failure/loss/stall/rollback workflows.
`launch-probes` separates X11, software X11 and Wayland rendering from visibility.
Existing actual-display I2C/SPI/UART-SMP-DMA workflows and Release's original
DMA/Linux/bare/PL runs remain separately retained, including screenshots/GDB
receipts. Fresh process/pipe fixtures are labelled; they are not guest simulation.

The full runner's `evidence-sha256.json` seals files observed locally, including
some rebuildable artifact identities. Git excludes generated native binaries,
ELF/DTB/work caches; retained text receipts contain their SHA-256 identities and
regeneration inputs. The root `retained-sha256.json` seals only actual tracked
text/image/log records under this directory (excluding itself). Verify it against
a checkout rather than assuming every local rebuildable artifact was published.
No dependency installation, build tree, credential or compiled executable is
intentionally tracked.

UBSan scope: project C/C++, generated models and locally compiled Remote-Port /
ImGui code in the UBSan profile. Installed SystemC/QEMU/SDL 3, graphics stack,
guest kernel/programs and toolchain remain ordinary builds. Python launcher and
harness execution is not sanitizer instrumentation. Existing focused ASan control
fixtures remain separately identified; this is not a full ASan/TSan qualification.

For the PR #12 null-SDL-string and pidfd-cleanup hardening, the original complete
Phase 3D evidence remains in `full-attempt4`. New author evidence is in
`hardening-attempt1` through `hardening-attempt3`: the old-code sensitivity
reproductions, Debug/Release full runs, the completed UBSan suite and live
workflows, plus fresh PL-only and optional UP/headless I2C runs. The combined
status and source inventory are in `hardening-attempt3/final-qualification.json`.
`hardening-attempt2/results.json` is intentionally marked interrupted because
its runner stopped before UBSan/live/headless steps; its completed Debug/Release
results are preserved there. Do not infer a completed gate from that file alone.
