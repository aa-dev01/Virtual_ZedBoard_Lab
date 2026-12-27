#!/usr/bin/env python3
"""Provenance sealing and verification for Phase 7 (M0a-M4c User RTL, Firmware, Pmod SSD & Virtual VGA)."""
from __future__ import annotations

from _build_common import ROOT
from _provenance_common import ProvenanceSpec, run_provenance_cli

PHASE7_SEALED_FILES = tuple(sorted("""
apps/bench3d/app.hpp apps/bench3d/app_core.cpp apps/bench3d/app_demo.cpp apps/bench3d/app_session.cpp
apps/bench3d/artifacts.cpp apps/bench3d/artifacts.hpp apps/bench3d/cli.cpp apps/bench3d/cli.hpp
apps/bench3d/fonts.cpp apps/bench3d/fonts.hpp apps/bench3d/main.cpp apps/bench3d/net_meta.cpp
apps/bench3d/net_meta.hpp apps/bench3d/ui_analyzer.cpp apps/bench3d/ui_inspector.cpp
apps/bench3d/ui_vga.cpp apps/bench3d/ui_viewport.cpp apps/ctl/launch_info.hpp apps/plsim/main.cpp
cmake/Bench3d.cmake cmake/Launch.cmake cmake/ParallelTestLimits.cmake cmake/Phase1cReceipts.cmake
cmake/Phase7Provenance.cmake cmake/Phase7Ssd.cmake cmake/Phase7Vga.cmake cmake/Plugins.cmake
cmake/UserFirmware.cmake cmake/UserRtl.cmake firmware/template/example_blink.c firmware/template/link.ld
firmware/template/start.S firmware/template/vzlab_bare.h guest/linux/user_boot.c guest/linux/user_init.c
include/vzlab/pmod_ssd_ext_v1.h plugins/pmod_ssd/ssd.c scripts/lab.py tools/phase7_provenance.py
tools/user_firmware.py tools/user_rtl.py tools/zedboard_xdc.py src/arm/model_abi.h src/arm/platform.cpp
src/arm/platform.hpp src/arm/worker.cpp src/arm/worker.hpp src/bench/3d/control_client.hpp
src/bench/3d/gl_renderer.cpp src/bench/3d/gl_renderer.hpp src/bench/3d/pmod_cards.hpp src/bench/3d/scene.hpp
src/bench/3d/vga_test_pattern.hpp src/bench/3d/vga_texture.cpp src/bench/3d/vga_texture.hpp
src/bench/3d/workspace3d.hpp src/control/supervisor.cpp src/ipc/board_visual.hpp src/ipc/transport.cpp
src/ipc/transport.hpp src/ipc/vga_visual.hpp src/model/loader.cpp src/model/loader.hpp src/model/private_abi.h
src/sim/session.cpp src/sim/session.hpp src/worker/pmod_card_runtime.hpp src/worker/pmod_visual_bridge.hpp
src/worker/vga_capture.hpp src/worker/worker.cpp src/worker/worker.hpp tests/bench3d/cli_usage.py
tests/bench3d/gl_smoke.py tests/bench3d/test_bench3d_headless.cpp tests/launch/lifecycle.py
tests/plugin_tests.cpp tests/pmod_ssd/check_symbols.py tests/pmod_ssd/test_pmod_ssd.cpp tests/smp/probe.py
tests/user_firmware/test_user_firmware.py tests/user_rtl/probe.cpp tests/user_rtl/test_user_rtl.py
tests/vga/fixtures/arm_fast160/arm_vga_fw.c tests/vga/fixtures/arm_fast160/arm_vga_top.v
tests/vga/fixtures/vga160_div1/vga160_div1.v tests/vga/fixtures/vga160_div4/vga160_div4.v
tests/vga/fixtures/vga640_div2/vga640_div2.v tests/vga/fixtures/vga640_div4/vga640_div4.v
tests/vga/fixtures/vga_bars.vhd tests/vga/fixtures/vga_bars_core.v tests/vga/fixtures/vga_custom/vga_custom.v
tests/vga/fixtures/vga_skew/vga_skew.v tests/vga/fixtures/zedboard_vga.xdc tests/vga/test_vga_capture.cpp
tests/vga/test_vga_e2e.py tests/vga/vga_probe.cpp
""".split()))

SPEC = ProvenanceSpec(
    phase="phase7", description=__doc__ or "", validation_dir=ROOT / "docs/validation/phase7",
    retained_required=("source-integrity.json", "qualification-summary.md", "logs/full-release-ctest.log",
                       "logs/vhdl-ubsan-ctest.log", "logs/gpu-screenshot-probe.log"),
    sealed_base_commit="0d0ac3f615684403429258c876facb78b220d44b", sealed_files=PHASE7_SEALED_FILES,
    qualified_commit="7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a", supports_live_tree=True,
    check_phase4_overlap=True, strict_shallow_roots=True,
)

if __name__ == "__main__":
    raise SystemExit(run_provenance_cli(SPEC))
