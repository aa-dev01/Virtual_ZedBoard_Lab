#!/usr/bin/env python3
"""Explicit optional Phase 2C Linux build using the unchanged verified 2B archive/SDK."""
from __future__ import annotations

from pathlib import Path
import shutil
import sys

from _bootstrap_common import ROOT, run_kernel_overlay_bootstrap

sys.path.insert(0, str(ROOT / "tools"))
from _gen_common import generate_registers  # noqa: E402


def _prepare(overlay: Path) -> None:
    generate_registers("dma", overlay)
    for f in ("driver.c", "uapi.h"):
        shutil.copyfile(ROOT / "guest/dma" / f, overlay / f)


def main() -> None:
    run_kernel_overlay_bootstrap(
        doc=__doc__ or "", label="DMA", base=ROOT / ".deps/phase2c", kconfig=ROOT / "guest/linux/kernel.config",
        input_files=[
            ROOT / "linux-dependencies.lock.json", ROOT / "guest/linux/kernel.config",
            ROOT / "scripts/bootstrap_dma.py", ROOT / "designs/dma/registers.json",
            ROOT / "tools/_gen_common.py", ROOT / "guest/dma/driver.c", ROOT / "guest/dma/uapi.h",
        ],
        overlay_comment="Project Phase 2C built-in driver overlay", prepare_overlay=_prepare,
    )


if __name__ == "__main__":
    main()
