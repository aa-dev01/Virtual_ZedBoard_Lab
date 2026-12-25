#!/usr/bin/env python3
"""Provenance sealing and verification for Phase 6 (M1-M4 3D ZedBoard Workbench)."""
from __future__ import annotations

from _build_common import ROOT
from _provenance_common import ProvenanceSpec, run_provenance_cli

PHASE6_SEALED_FILES = tuple(sorted((
    # Phase 6 Bench3D Application (2)
    "apps/bench3d/main.cpp",
    "apps/bench3d/ui_widgets.hpp",
    # Phase 6 CMake Integration (1)
    "cmake/Bench3d.cmake",
    # Phase 6 3D Core, GL Renderer, Pmod Cards, PNG & Workspace3D (15)
    "src/bench/3d/board_model.hpp",
    "src/bench/3d/control_client.hpp",
    "src/bench/3d/gl3_procs.hpp",
    "src/bench/3d/gl_renderer.cpp",
    "src/bench/3d/gl_renderer.hpp",
    "src/bench/3d/math.hpp",
    "src/bench/3d/meshgen.hpp",
    "src/bench/3d/pmod_cards.hpp",
    "src/bench/3d/png_writer.hpp",
    "src/bench/3d/probe_mask_sync.hpp",
    "src/bench/3d/scene.hpp",
    "src/bench/3d/silkscreen.hpp",
    "src/bench/3d/theme.hpp",
    "src/bench/3d/workbench_layout.hpp",
    "src/bench/3d/workspace3d.hpp",
    # Phase 6 Companion IPC v12 & Worker Bridges (3)
    "src/ipc/board_visual.hpp",
    "src/worker/pmod_card_runtime.hpp",
    "src/worker/pmod_visual_bridge.hpp",
    # Phase 6 Tests & Verification Harnesses (5)
    "tests/bench3d/check_boundary.py",
    "tests/bench3d/cli_usage.py",
    "tests/bench3d/gl_smoke.py",
    "tests/bench3d/test_bench3d_headless.cpp",
    "tests/control/supervisor_status_order.cpp",
)))

SPEC = ProvenanceSpec(
    phase="phase6",
    description=__doc__ or "",
    validation_dir=ROOT / "docs" / "validation" / "phase6",
    retained_required=(
        "source-integrity.json",
        "qualification-summary.md",
        "logs/full-release-ctest.log",
        "logs/vhdl-ubsan-ctest.log",
        "logs/gpu-screenshot-probe.log",
    ),
    sealed_base_commit="070aafdcd121cc15ec8f6630eda85b864fb381e4",
    sealed_files=PHASE6_SEALED_FILES,
    qualified_commit="0d0ac3f615684403429258c876facb78b220d44b",
    supports_live_tree=True,
    check_phase4_overlap=True,
    strict_shallow_roots=False,
)

if __name__ == "__main__":
    raise SystemExit(run_provenance_cli(SPEC))
