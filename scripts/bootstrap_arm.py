#!/usr/bin/env python3
"""Explicit, optional ARM integration bootstrap. Never invoked by CMake."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tarfile

from _bootstrap_common import ROOT, download_verified, extract_renamed, require, sha

BASE = ROOT / ".deps/phase2a"


def _inventory() -> dict[str, str]:
    return {str(p.relative_to(BASE / "src")): sha(p) for p in (BASE / "src").rglob("*") if p.is_file() and "__pycache__" not in p.parts}


def _toolchain() -> dict:
    res: dict = {}
    for name in ("arm-none-eabi-gcc", "arm-none-eabi-as", "arm-none-eabi-ld"):
        found = shutil.which(name)
        require(found is not None, f"Missing ARM toolchain executable: {name}")
        path = Path(found).resolve()  # type: ignore[arg-type]
        res[name] = dict(path=str(path), sha256=sha(path), version=subprocess.check_output([name, "--version"], text=True).splitlines()[0])
    cc1 = Path(subprocess.check_output(["arm-none-eabi-gcc", "-print-prog-name=cc1"], text=True).strip()).resolve()
    res["cc1"] = dict(path=str(cc1), sha256=sha(cc1))
    return res


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--jobs", type=int, default=4)
    p.add_argument("--sources-only", action="store_true")
    p.add_argument("--verify-only", action="store_true")
    args = p.parse_args()
    lock_path = ROOT / "arm-dependencies.lock.json"
    lock = json.loads(lock_path.read_text())

    if args.verify_only:
        rec = json.loads((BASE / "receipt.json").read_text())
        require(rec["lock_sha256"] == sha(lock_path), "ARM dependency lock changed; explicit bootstrap required")
        require(rec["patches"] == {str(f.relative_to(ROOT)): sha(f) for f in sorted((ROOT / "patches/phase2a").glob("*.patch"))}, "ARM dependency patches changed; explicit bootstrap required")
        require(rec["source_sha256"] == _inventory(), "ARM dependency source inventory changed")
        require(rec["firmware_toolchain"] == _toolchain(), "ARM firmware toolchain identity changed")
        require(rec.get("qemu_sha256") == sha(BASE / "install/qemu/bin/qemu-system-aarch64"), "ARM QEMU binary identity changed")
        print("Pinned patched ARM dependencies and compiler verified")
        return

    for d in ("downloads", "src", "logs"):
        (BASE / d).mkdir(parents=True, exist_ok=True)
    for name, entry in lock["dependencies"].items():
        archive = BASE / "downloads" / f"{name}-{entry['commit']}.tar.gz"
        download_verified(entry["url"], archive, entry["sha256"])
        extract_renamed(archive, BASE / "src", BASE / "src" / name)
    for name in ("keycodemapdb", "berkeley-softfloat-3", "berkeley-testfloat-3"):
        dest = BASE / "src/qemu/subprojects" / name
        shutil.copytree(BASE / "src" / name, dest)
        if (extra := BASE / "src/qemu/subprojects/packagefiles" / name).exists():
            shutil.copytree(extra, dest, dirs_exist_ok=True)
    patch_receipts = {}
    for patch_file in sorted((ROOT / "patches/phase2a").glob("*.patch")):
        subprocess.run(["patch", "-p1", "--batch", "--forward", "-i", str(patch_file)],
                       cwd=BASE / "src" / ("qemu" if "qemu" in patch_file.name else "libsystemctlm-soc"), check=True)
        patch_receipts[str(patch_file.relative_to(ROOT))] = sha(patch_file)

    archive = BASE / "downloads" / f"libsystemctlm-soc-{lock['dependencies']['libsystemctlm-soc']['commit']}.tar.gz"
    (dest := BASE / "upstream/tlm-bridges").mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive) as t:
        member = next(m for m in t.getmembers() if m.name.endswith("/tlm-bridges/tlm2axilite-bridge.h"))
        (dest / "tlm2axilite-bridge.h").write_bytes(t.extractfile(member).read())

    commands = []
    if not args.sources_only:
        tool = subprocess.check_output(["arm-none-eabi-gcc", "-dumpfullversion"], text=True).strip()
        require(tool == lock["toolchain"]["arm-none-eabi-gcc"], f"Unsupported firmware compiler: {tool}")
        (build := BASE / "build-qemu").mkdir(exist_ok=True)
        cfg = [str(BASE / "src/qemu/configure"), f"--prefix={BASE}/install/qemu", *lock["qemu_configure"]]
        for label, cmd in (("configure", cfg), ("clean", ["ninja", "-t", "clean"]), ("build", ["ninja", "-j", str(args.jobs), "qemu-system-aarch64"])):
            commands.append(cmd)
            with (BASE / "logs" / f"qemu-{label}.log").open("w") as log:
                subprocess.run(cmd, cwd=build, stdout=log, stderr=subprocess.STDOUT, check=True)
        (install := BASE / "install/qemu/bin").mkdir(parents=True, exist_ok=True)
        shutil.copy2(build / "qemu-system-aarch64", install / "qemu-system-aarch64")

    receipt = dict(lock_sha256=sha(lock_path), patches=patch_receipts, source_sha256=_inventory(),
                   commands=commands, firmware_toolchain=_toolchain())
    if not args.sources_only:
        receipt["qemu_sha256"] = sha(BASE / "install/qemu/bin/qemu-system-aarch64")
    (BASE / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n")
    print("Optional ARM dependencies ready; receipt:", BASE / "receipt.json")


if __name__ == "__main__":
    main()
