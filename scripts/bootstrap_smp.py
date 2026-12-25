#!/usr/bin/env python3
"""Explicit optional Phase 2D Linux build using the unchanged verified 2B archive/SDK."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

from _bootstrap_common import ROOT, extract_renamed, require, sha, tree

BASE = ROOT / ".deps/phase2d"
OLD = ROOT / ".deps/phase2b"
sys.path.insert(0, str(ROOT / "tools"))
from _gen_common import generate_registers  # noqa: E402


def inputs() -> dict[str, str]:
    files = [
        ROOT / "linux-dependencies.lock.json",
        ROOT / "guest/smp/kernel.config",
        ROOT / "scripts/bootstrap_smp.py",
        ROOT / "designs/dma/registers.json",
        ROOT / "tools/_gen_common.py",
        ROOT / "guest/dma/driver.c",
        ROOT / "guest/dma/uapi.h",
        ROOT / "guest/smp/dma.patch",
        ROOT / "guest/smp/dma_stats.h",
    ]
    return {str(f.relative_to(ROOT)): sha(f) for f in files}


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--verify-only", action="store_true")
    p.add_argument("--jobs", type=int, default=4)
    a = p.parse_args()
    subprocess.run([sys.executable, str(ROOT / "scripts/bootstrap_linux.py"), "--verify-only"], check=True)
    receipt = BASE / "receipt.json"
    if a.verify_only:
        r = json.loads(receipt.read_text())
        require(r["source_sha256"] == inputs(), "SMP kernel inputs changed: explicit bootstrap required")
        require(r["linux_receipt_sha256"] == sha(OLD / "receipt.json"), "Linux receipt changed")
        for f, h in r["artifact_sha256"].items():
            require(sha(BASE / f) == h, f"SMP kernel artifact changed: {f}")
        print("PASS pinned optional SMP kernel/driver")
        return

    BASE.mkdir(parents=True, exist_ok=True)
    lock = json.loads((ROOT / "linux-dependencies.lock.json").read_text())
    archive = OLD / "downloads" / Path(lock["kernel"]["url"]).name
    require(sha(archive) == lock["kernel"]["sha256"], "SMP kernel archive hash mismatch")
    ident = hashlib.sha256(json.dumps(inputs(), sort_keys=True).encode()).hexdigest()[:16]
    attempt = BASE / ident
    if attempt.exists():
        attempt = BASE / f"{ident}-{time.time_ns()}"
    attempt.mkdir()
    source = attempt / "kernel"
    extract_renamed(archive, attempt, source)
    overlay = source / "drivers/misc/vzlab"
    overlay.mkdir()
    generate_registers("dma", overlay)
    for f in ("driver.c", "uapi.h"):
        shutil.copyfile(ROOT / "guest/dma" / f, overlay / f)
    shutil.copyfile(ROOT / "guest/smp/dma_stats.h", overlay / "dma_stats.h")
    subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", str(ROOT / "guest/smp/dma.patch")], cwd=overlay, check=True)
    (overlay / "Makefile").write_text("obj-y += driver.o\n")
    with (source / "drivers/misc/Makefile").open("a") as f:
        f.write("\n# Project Phase 2D built-in driver overlay\nobj-y += vzlab/\n")
    cc = json.loads((OLD / "receipt.json").read_text())["compiler"]
    build = attempt / "build"
    build.mkdir()
    env = {
        **os.environ,
        "ARCH": "arm",
        "CROSS_COMPILE": cc[:-3],
        "KCONFIG_ALLCONFIG": str(ROOT / "guest/smp/kernel.config"),
        "KBUILD_BUILD_TIMESTAMP": "2024-11-18 00:00:00 +0000",
        "KBUILD_BUILD_USER": "vzlab",
        "KBUILD_BUILD_HOST": "reproducible",
        "KBUILD_BUILD_VERSION": "1",
        "SOURCE_DATE_EPOCH": str(lock["source_date_epoch"]),
    }
    commands = []
    for name, tail in (("configure", ["allnoconfig"]), ("build", ["-j" + str(a.jobs), "Image"])):
        cmd = ["make", "-C", str(source), "O=" + str(build), *tail]
        commands.append(cmd)
        with (attempt / f"{name}.log").open("w") as f:
            subprocess.run(cmd, env=env, stdout=f, stderr=subprocess.STDOUT, check=True)
    config = (build / ".config").read_text()
    for flag in ("SMP", "ARM_PSCI", "ARM_PSCI_FW", "ARM_GLOBAL_TIMER", "COMPAT_32BIT_TIME"):
        require(f"CONFIG_{flag}=y\n" in config, f"Missing SMP kernel option: {flag}")
    require("CONFIG_NR_CPUS=2\n" in config and "CONFIG_ARCH_ZYNQ=y" not in config, "Unexpected SMP kernel config")
    install = attempt / "install"
    install.mkdir()
    for src, name in ((build / "arch/arm/boot/Image", "Image"), (build / "vmlinux", "vmlinux"), (build / ".config", "kernel.config")):
        shutil.copyfile(src, install / name)
    data = dict(
        schema=1,
        source_sha256=inputs(),
        linux_receipt_sha256=sha(OLD / "receipt.json"),
        kernel_archive_sha256=sha(archive),
        overlay_sha256={f.name: sha(f) for f in overlay.iterdir() if f.is_file()},
        kernel_source=tree(source),
        commands=commands,
        environment={k: v for k, v in env.items() if k.startswith(("KBUILD", "KCONFIG", "CROSS", "ARCH", "SOURCE_DATE"))},
        compiler=cc,
        artifact_sha256={str(f.relative_to(BASE)): sha(f) for f in install.iterdir()},
        image=str(install / "Image"),
        vmlinux=str(install / "vmlinux"),
        attempt=str(attempt),
    )
    receipt.write_text(json.dumps(data, indent=2) + "\n")
    print("PASS SMP kernel", data["image"])


if __name__ == "__main__":
    main()
