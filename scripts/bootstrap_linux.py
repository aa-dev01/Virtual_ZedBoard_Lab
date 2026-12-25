#!/usr/bin/env python3
"""Explicit optional Linux kernel/toolchain bootstrap; never downloads from CMake."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

# Re-export sha & tree so Phase-4 sealed scripts/bootstrap_gem.py keeps working unchanged.
from _bootstrap_common import ROOT, download_verified, extract_renamed, require, sha, tree  # noqa: F401

BASE = ROOT / ".deps/phase2b"


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--jobs", type=int, default=4)
    p.add_argument("--verify-only", action="store_true")
    p.add_argument("--verify-sources", action="store_true")
    p.add_argument("--sources-only", action="store_true")
    a = p.parse_args()
    lock = ROOT / "linux-dependencies.lock.json"
    data = json.loads(lock.read_text())
    receipt = BASE / "receipt.json"

    if a.verify_only:
        r = json.loads(receipt.read_text())
        require(r["lock_sha256"] == sha(lock), "Linux lock changed")
        require(r["configuration_sha256"] == sha(ROOT / "guest/linux/kernel.config"), "Linux configuration changed; explicit bootstrap required")
        for name, expected in r["artifact_sha256"].items():
            require(sha(BASE / name) == expected, f"Linux artifact changed: {name}")
        for name, expected in r["compiler_sha256"].items():
            require(sha(Path(name)) == expected, f"Linux toolchain changed: {name}")
        require(tree(BASE / "src/toolchain", True) == r["toolchain_build_inputs"], "Linux toolchain/sysroot build inputs changed")
        if a.verify_sources:
            require(tree(BASE / "src/kernel") == r["kernel_source"], "Linux source tree changed")
            require(tree(BASE / "src/toolchain") == r["toolchain_source"], "Linux toolchain tree changed")
        print("PASS pinned Linux kernel/toolchain/config/artifacts")
        return

    for d in ("downloads", "src", "logs"):
        (BASE / d).mkdir(parents=True, exist_ok=True)
    for name in ("kernel", "toolchain"):
        entry = data[name]
        archive = BASE / "downloads" / Path(entry["url"]).name
        download_verified(entry["url"], archive, entry["sha256"])
        extract_renamed(archive, BASE / "src", BASE / "src" / name)
    if a.sources_only:
        return

    cc = BASE / "src/toolchain/bin/arm-buildroot-linux-musleabihf-gcc"
    require(cc.is_file(), f"Missing toolchain compiler: {cc}")
    prefix = str(cc)[:-3]
    build = BASE / "build-kernel"
    build.mkdir(exist_ok=True)
    env = {
        **os.environ,
        "ARCH": "arm",
        "CROSS_COMPILE": prefix,
        "KCONFIG_ALLCONFIG": str(ROOT / "guest/linux/kernel.config"),
        "KBUILD_BUILD_TIMESTAMP": "2024-11-18 00:00:00 +0000",
        "KBUILD_BUILD_USER": "vzlab",
        "KBUILD_BUILD_HOST": "reproducible",
        "KBUILD_BUILD_VERSION": "1",
        "SOURCE_DATE_EPOCH": str(data["source_date_epoch"]),
    }
    commands = []
    for name, tail in (("configure", ["allnoconfig"]), ("clean", ["clean"]), ("build", ["-j" + str(a.jobs), "Image"])):
        cmd = ["make", "-C", str(BASE / "src/kernel"), "O=" + str(build), *tail]
        commands.append(cmd)
        with (BASE / "logs" / f"{name}.log").open("w") as f:
            subprocess.run(cmd, env=env, stdout=f, stderr=subprocess.STDOUT, check=True)
        config = (build / ".config").read_text()
        for flag in ("MMU", "ARCH_VIRT", "AEABI", "VFP", "UIO", "UIO_PDRV_GENIRQ", "ARM_GLOBAL_TIMER", "SERIAL_XILINX_PS_UART_CONSOLE", "BLK_DEV_INITRD", "DEVTMPFS", "HIGH_RES_TIMERS"):
            require(f"CONFIG_{flag}=y\n" in config, f"required kernel option unavailable: {flag}")
        require("CONFIG_SMP=y" not in config and "CONFIG_ARCH_ZYNQ=y" not in config, "unsupported kernel machine profile")

    install = BASE / "install"
    install.mkdir(exist_ok=True)
    for src, name in ((build / "arch/arm/boot/Image", "Image"), (build / "vmlinux", "vmlinux"), (build / ".config", "kernel.config")):
        shutil.copyfile(src, install / name)
    names = [cc, Path(subprocess.check_output([str(cc), "-print-prog-name=cc1"], text=True).strip()), Path(prefix + "as"), Path(prefix + "ld")]
    r = dict(
        lock_sha256=sha(lock),
        configuration_sha256=sha(ROOT / "guest/linux/kernel.config"),
        kernel_source=tree(BASE / "src/kernel"),
        toolchain_source=tree(BASE / "src/toolchain"),
        toolchain_build_inputs=tree(BASE / "src/toolchain", True),
        compiler=str(cc),
        compiler_sha256={str(f): sha(f.resolve()) for f in names},
        compiler_version=subprocess.check_output([str(cc), "--version"], text=True).splitlines()[0],
        commands=commands,
        environment={k: v for k, v in env.items() if k.startswith(("KBUILD", "KCONFIG", "CROSS", "ARCH", "SOURCE_DATE"))},
        toolchain_readme=(BASE / "src/toolchain/README.txt").read_text(),
        toolchain_buildroot_config=(BASE / "src/toolchain/buildroot.config").read_text(),
        artifact_sha256={str(f.relative_to(BASE)): sha(f) for f in install.iterdir() if f.is_file()},
    )
    receipt.write_text(json.dumps(r, indent=2) + "\n")
    print("PASS Linux bootstrap", r["compiler_version"], flush=True)


if __name__ == "__main__":
    main()
