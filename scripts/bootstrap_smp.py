#!/usr/bin/env python3
"""Explicit optional Phase 2D Linux build using the unchanged verified 2B archive/SDK."""
from __future__ import annotations

from pathlib import Path
import shutil
import subprocess
import sys

from _bootstrap_common import ROOT, require, run_kernel_overlay_bootstrap

sys.path.insert(0, str(ROOT / "tools"))
from _gen_common import generate_registers  # noqa: E402


def _prepare(overlay: Path) -> None:
    generate_registers("dma", overlay)
    for f in ("driver.c", "uapi.h"):
        shutil.copyfile(ROOT / "guest/dma" / f, overlay / f)
    shutil.copyfile(ROOT / "guest/smp/dma_stats.h", overlay / "dma_stats.h")
    subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", str(ROOT / "guest/smp/dma.patch")], cwd=overlay, check=True)


def _check_config(config: str) -> None:
    for flag in ("SMP", "ARM_PSCI", "ARM_PSCI_FW", "ARM_GLOBAL_TIMER", "COMPAT_32BIT_TIME"):
        require(f"CONFIG_{flag}=y\n" in config, f"Missing SMP kernel option: {flag}")
    require("CONFIG_NR_CPUS=2\n" in config and "CONFIG_ARCH_ZYNQ=y" not in config, "Unexpected SMP kernel config")


def main() -> None:
    run_kernel_overlay_bootstrap(
        doc=__doc__ or "", label="SMP", base=ROOT / ".deps/phase2d", kconfig=ROOT / "guest/smp/kernel.config",
        input_files=[
            ROOT / "linux-dependencies.lock.json", ROOT / "guest/smp/kernel.config",
            ROOT / "scripts/bootstrap_smp.py", ROOT / "designs/dma/registers.json",
            ROOT / "tools/_gen_common.py", ROOT / "guest/dma/driver.c", ROOT / "guest/dma/uapi.h",
            ROOT / "guest/smp/dma.patch", ROOT / "guest/smp/dma_stats.h",
        ],
        overlay_comment="Project Phase 2D built-in driver overlay", prepare_overlay=_prepare, check_config=_check_config,
    )


if __name__ == "__main__":
    main()
