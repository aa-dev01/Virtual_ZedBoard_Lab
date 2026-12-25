#!/usr/bin/env python3
"""Provenance sealing and verification for Phase 4A-4C, Phase 5A, and Phase 5B."""
from __future__ import annotations

from _build_common import ROOT
from _provenance_common import ProvenanceSpec, run_provenance_cli

SEALED_SOURCES = tuple(sorted((
    # Phase 4A-4C (17)
    "apps/bench/main.cpp",
    "src/bench/controls.hpp",
    "src/bench/waveform.hpp",
    "src/bench/workspace.hpp",
    "src/ipc/protocol.hpp",
    "src/sim/net.cpp",
    "src/sim/net.hpp",
    "src/trace/analyzer.cpp",
    "src/trace/analyzer.hpp",
    "src/trace/capture.cpp",
    "src/trace/capture.hpp",
    "src/trace/decoder.cpp",
    "src/trace/decoder.hpp",
    "tests/analyzer_tests.cpp",
    "tests/bench_controls.cpp",
    "tests/decoder_tests.cpp",
    "tests/phase4c_tests.cpp",
    # Phase 5A (22)
    "boards/zedboard/phase5a/guest.dts",
    "boards/zedboard/phase5a/hardware.dts",
    "cmake/Gem.cmake",
    "guest/gem/init.c",
    "guest/gem/kernel.config",
    "scripts/bootstrap_gem.py",
    "src/gem/cadence_gem.cpp",
    "src/gem/cadence_gem.hpp",
    "src/gem/gem_bus.hpp",
    "src/gem/gem_dma.hpp",
    "src/gem/gem_regs.hpp",
    "src/gem/phy_88e1512.hpp",
    "src/gem/tap_bridge.cpp",
    "src/gem/tap_bridge.hpp",
    "tests/gem/CMakeLists.txt",
    "tests/gem/integration.py",
    "tests/gem/test_gem_dma.cpp",
    "tests/gem/test_gem_platform.cpp",
    "tests/gem/test_gem_regs.cpp",
    "tests/gem/test_gem_tap.cpp",
    "tools/gem_image.py",
    "tools/gem_provenance.py",
    # Phase 5B (11)
    "cmake/Pmod.cmake",
    "include/vzlab/pmod_acl_ext_v1.h",
    "include/vzlab/pmod_oled_ext_v1.h",
    "plugins/pmod_acl/acl.c",
    "plugins/pmod_oled/oled.c",
    "src/bench/pmod_widgets.hpp",
    "src/sim/pmod_mux.hpp",
    "tests/pmod/test_pmod_acl.cpp",
    "tests/pmod/test_pmod_mux.cpp",
    "tests/pmod/test_pmod_oled.cpp",
    "tests/pmod/test_pmod_widgets.cpp",
)))

SPEC = ProvenanceSpec(
    phase="phase4",
    description=__doc__ or "",
    validation_dir=ROOT / "docs" / "validation" / "phase4",
    retained_required=(
        "source-integrity.json",
        "qualification-summary.md",
        "logs/full-release-ctest.log",
        "logs/vhdl-release-ctest.log",
        "logs/vhdl-ubsan-ctest.log",
        "logs/display-diagnostics.log",
    ),
    sealed_base_commit="33105740e952f2ace2f086be9154e8cbdd368c2d",
    sealed_files=SEALED_SOURCES,
    verify_base_on_seal=True,
    strict_shallow_roots=False,
)

if __name__ == "__main__":
    raise SystemExit(run_provenance_cli(SPEC))
