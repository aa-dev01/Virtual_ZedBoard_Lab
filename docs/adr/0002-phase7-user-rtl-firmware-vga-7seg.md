# ADR-0002: Custom User RTL/Firmware Drop-In, Pmod 7-Segment, Live VGA Monitor, and `v1.0.0` Roadmap (Phase 7–8)

- **Status:** Accepted (Phase 7 M0a in progress)

## Context

Phase 6 delivered the procedural 3D ZedBoard workbench (`vzlab-bench-3d`), IPC v12 `BoardVisualState`, live `PmodMux`, and snap-on 3D Pmod OLED and ACL cards, sealed at commit `0d0ac3f615684403429258c876facb78b220d44b`. However, the workbench currently runs only built-in repository fixtures: students and hardware engineers cannot yet drop in their own Verilog/SystemVerilog/VHDL designs with Digilent ZedBoard `.xdc` constraints, load custom bare-metal ARM or Linux userspace programs, drive a dual 7-segment display Pmod, or inspect a live 12-bit VGA output. At the same time, parallel test execution (`ctest -j4`) had latent temp-dir collisions (`tests/smp/probe.py`, `plugin.detect.bad-rom`) and lacked processor-slot throttling for heavy QEMU/GDB/`llvmpipe` tests, while Phase 6's live-tree source-integrity check prevented modularizing `apps/bench3d/` without invalidating Phase 6's historical manifest.

## Decisions

### 1. Phase 7 M0 — Velocity Foundation, Parallel-Safe CTest, and `bench3d` Modularization

- **Agent & Review Policy (`AGENTS.md`):** Standardize on `antigravity`-only model routing (Gemini 4 Neon for architecture/scouting/review, Gemini 4 Hydrogen for routine implementation/build-test/git/docs, selective Wise-Owl Claude Opus 5.5 for serious architectural, concurrency/timing, or visual UI critiques with explicit critical evaluation/pushback). Adopt the *Review first, seal once* workflow, pragmatic zero-bug review bar, and vertical-slice PR sizing (≤ ~600 LOC logical diff).
- **Parallel-Safe CTest (`ctest -j4`):** Isolate per-run temporary directories (including `tests/smp/probe.py` auto-cleaned tempdirs / safe rotation and an isolated trace dir for `plugin.detect.bad-rom`) and assign `PROCESSORS 2` weights to heavy QEMU, SMP, GDB, Linux, GEM-Linux, and `llvmpipe` tests via `cmake/ParallelTestLimits.cmake`, ensuring at most two heavy VMs execute concurrently under `-j4` without touching any sealed Phase 4/6 files.
- **Modular `bench3d` & Default Launcher:** Split `apps/bench3d/` into maintainable modules and update `scripts/lab.py` to launch `vzlab-bench-3d` by default while retaining `--legacy-2d` for the Phase 4 2D bench.

### 2. Phase 7 M1 — Custom User RTL Drop-In (`lab.py run --rtl`)

- Accept user Verilog/SystemVerilog designs compiled via Verilator and VHDL designs ingested via GHDL (`--std=08` default, plus `--vhdl-std 93|93c` with `-frelaxed-rules` and `-fexplicit` for legacy university labs).
- Provide an optional Digilent ZedBoard `.xdc` `PACKAGE_PIN` wrapper generator supporting both scalar (`{VGA_B1}`) and vector-indexed (`{led[0]}`) top-level ports, mapping physical ZedBoard pins onto the simulator's board-I/O, Pmod, and VGA signals.
- Compile user RTL into content-addressed cached worker binaries executed via cold process restarts, strictly preserving Master Architecture v2.1 Invariant 2 (no `dlclose` of simulation/Verilated/plugin shared libraries inside a live process).

### 3. Phase 7 M2 — Custom User Firmware Drop-In

- Support `--firmware <app.elf>` to boot user bare-metal Cortex-A9 ELFs directly on the QEMU Remote-Port + SystemC/RTL co-simulation stack.
- Support `--linux-app <path>` to inject user binaries or scripts into a lightweight Linux userspace overlay without rebuilding the pinned kernel or base rootfs.

### 4. Phase 7 M3 — Pmod Dual 7-Segment Display (`vzlab_pmod_ssd.so` + 3D Card)

- Implement `vzlab_pmod_ssd.so` as a strict C11 public-ABI device plugin (`include/vzlab/plugin_v1.h`) performing simulation-time persistence-of-vision (POV) multiplexing across the cathode select pin (`CAT`) and segments `AA–AG`.
- Render a snap-on 3D Dual 7-Segment card attachable to headers `JA–JD` in `vzlab-bench-3d`, supporting a documented 8-pin single-header pinout as well as optional `.xdc` dual-header top-row mapping (`JA+JB` or `JC+JD`) matching Digilent Pmod SSD wiring.

### 5. Phase 7 M4 — Live 12-Bit Virtual VGA Monitor & Phase 7 Seal

- Capture 12-bit ZedBoard VGA signals (`R[3:0]`, `G[3:0]`, `B[3:0]`, `HSYNC`, `VSYNC`) in the worker and publish completed frames via an additive shared-memory framebuffer lease (leaving existing IPC v11/v12 structures backward-compatible).
- Support standard `640×480 @ 60 Hz` timing plus fast `160×120` and `320×240` simulation presets for interactive iteration.
- Add a collapsible Live Virtual VGA Monitor panel to `vzlab-bench-3d`, subject it to a Wise-Owl Claude Opus 5.5 visual/screenshot critique, and seal Phase 7 qualification evidence under `docs/validation/phase7/`.

### 6. Phase 8 (`v1.0.0`) — Native Linux First-Class Release & Starter Curriculum

- Provide native Fedora (`dnf`) and Ubuntu (`apt`) bootstrap paths and GitHub Actions CI while preserving WSL2 compatibility.
- Ship four self-contained starter labs under `examples/` (including both Verilog and VHDL variants for Lab 01), a showcase `README.md`, release packaging, and the `v1.0.0` provenance seal.

### 7. Provenance Continuum (Immutable Historical Seals)

- `docs/validation/phase4/` (sealed at `33105740`) and `docs/validation/phase6/` (sealed at `0d0ac3f615684403429258c876facb78b220d44b`) remain completely immutable historical qualification records — never edited after sealing.
- `tools/phase6_provenance.py verify-sources` verifies the 26 Phase 6 sealed files directly against git commit `0d0ac3f615684403429258c876facb78b220d44b` (via `git cat-file blob`, with an explicit `--live-tree` opt-in for working-tree checks) and verifies that `HEAD` descends from `0d0ac3f615684403429258c876facb78b220d44b`, while `verify-retained` continues hashing `docs/validation/phase6/` on disk.
- This allows Phase 7 to evolve and modularize `bench3d` cleanly while preserving cryptographic verifiability of Phase 6's sealed state and establishing a fresh `docs/validation/phase7/` seal at M4 completion.

## Consequences

- **Faster, deterministic local iteration:** `ctest -j4` runs reliably back-to-back without output-directory collisions or QEMU timeout contention.
- **Unbroken provenance chain:** Phase 4 (`33105740`), Phase 6 (`0d0ac3f6`), and future Phase 7 evidence remain cryptographically auditable without freezing active UI development.
- **End-to-end user hardware/software workflow:** Users can run their own RTL (Verilog/SV/VHDL + `.xdc`) and ARM firmware/Linux apps against live 3D board I/O, Pmod cards (OLED, ACL, Dual 7-Segment), and a live Virtual VGA Monitor without breaking process isolation or Master Architecture v2.1 invariants.
