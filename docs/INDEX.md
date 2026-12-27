# Virtual ZedBoard Lab — Documentation Hub

Welcome to the `Virtual_ZedBoard_Lab` documentation index. Use this hub to navigate user guides, architectural specifications, benchmarks, ADRs, and cryptographically sealed qualification evidence.

---

## 1. Start Here & Daily Usage

- **[Landing Showcase](../README.md)** ([Deutsch](../README.de.md)): Flagship overview, 60-second quickstart, 3D Studio gallery, architecture diagram, and Keymap v2 controls.
- **[Student Guide](STUDENT_GUIDE.md)** ([Deutsch](STUDENT_GUIDE.de.md)): One page from the Linux download to a first design.
- **[System Architecture & Module Map](../IMPLEMENTATION.md)**: Current subsystem map, integration invariants, and 5-line quickstart.
- **[Build & Setup Guide](BUILD.md)**: Host requirements, pinned dependency bootstrap (SystemC, Verilator, GHDL, SDL3, ImGui, QEMU), CMake presets, and portable Linux packaging.
- **[Manual Quickstart](MANUAL_QUICKSTART.md)**: All 8 launch profiles, Keymap v2 shortcuts, Vivado `.xpr` / `--rtl` / `--xdc` / `--firmware` / `--linux-app` usage, GPU selection, and UART/GDB attachment.
- **[Desktop & Display Diagnostics](DESKTOP_DIAGNOSTICS.md)**: Display backend verification, OpenGL/D3D12 render validation, and `scripts/lab.py doctor --probe` guide.
- **[Native Fedora Guide](NATIVE_FEDORA.md)**: Qualified bare-metal installation instructions for Fedora Linux workstations.

---

## 2. Architecture, Benchmarks & Contributor Rules

- **[Master Architecture v2.1 Reference](ARCHITECTURE_V2_1.md)**: Binding architectural invariants, SystemC single-thread ownership, four-state pin resolution, C11 plugin ABI, and peripheral memory/IRQ map.
- **[Phase 7.5 100+ MHz Real-Time PL Benchmark Dossier](benchmarks/phase75-realtime-100mhz-pl.md)**: Batched PL fast-path ABI (`vzlab_model_batch_entry_v1`), 4-tier static analyzer (`user-rtl-v2`), `1× RT` vs. `1.65 GHz` Turbo throughput, and RTX 5070 PRIME offload metrics.
- **[Architecture Decision Records (`docs/adr/`)](adr/0001-phase6-3d-zedboard-bench.md)**:
  - [`0001-phase6-3d-zedboard-bench.md`](adr/0001-phase6-3d-zedboard-bench.md) — Phase 6 OpenGL 3.3 Core 3D ZedBoard Workbench.
  - [`0002-phase7-user-rtl-firmware-vga-7seg.md`](adr/0002-phase7-user-rtl-firmware-vga-7seg.md) — Phase 7 User RTL/XDC Drop-In, Firmware/Linux Overlays, Pmod SSD & Virtual VGA Monitor.
- **[Agent & Domain Conventions (`docs/agents/`)](agents/domain.md)**: [`issue-tracker.md`](agents/issue-tracker.md), [`triage-labels.md`](agents/triage-labels.md), and [`domain.md`](agents/domain.md).
- **[Contributing & Workflow Guide](../CONTRIBUTING.md)**: Branching policy (`stable` vs. frozen `main`), exact head-SHA merge guards, hygiene rules, and PR ledger.
- **[Studio Redesign](STUDIO_REDESIGN.md)**: What changed in the 3D Studio UI (PR #58) and why.
- **[Milestone & Handoff Ledger](PROGRESS.md)**: Chronological changelog across Phases 1A–7.5, UI Slices 1–4, Showcase/Vivado/Redesign PRs, and the Neon architectural overhaul.

---

## 3. Sealed Qualification Evidence (`docs/validation/`)

Cryptographically sealed provenance manifests, verbatim dual-profile CTest logs, and GPU screenshot probes are preserved as immutable qualification history:

| Seal | Scope & Milestone | Qualification Summary | Provenance Verifier |
| :--- | :--- | :--- | :--- |
| **Phase 4 / 5** | Phases 4A–4C, 5A (GEM0/1), 5B (Pmod JA–JD, OLED/ACL) — **50** sealed live-tree sources, **6** retained artifacts | [`validation/phase4/qualification-summary.md`](validation/phase4/qualification-summary.md) | `python3 tools/phase4_provenance.py verify-sources && python3 tools/phase4_provenance.py verify-retained` |
| **Phase 6** | 3D ZedBoard Rev D PBR Studio, IPC v12 visual telemetry, pin probing, snap-on Pmod cards — **26** historical sources (`0d0ac3f6`), **5** retained artifacts | [`validation/phase6/qualification-summary.md`](validation/phase6/qualification-summary.md) | `python3 tools/phase6_provenance.py verify-sources && python3 tools/phase6_provenance.py verify-retained` |
| **Phase 7** | User RTL/XDC drop-in, firmware/Linux overlays, Pmod SSD, Virtual VGA Monitor — **96** historical sources (`7a1ce32e`), **5** retained artifacts | [`validation/phase7/qualification-summary.md`](validation/phase7/qualification-summary.md) | `python3 tools/phase7_provenance.py verify-sources && python3 tools/phase7_provenance.py verify-retained` |

> Historical per-phase drafts, early architecture audits, and resolved review notes from Phases 1A–5 are preserved in Git history; current milestones and PR SHAs are tracked in [`PROGRESS.md`](PROGRESS.md).
