#!/usr/bin/env python3
"""Shared atomic download, SHA-256 verification, extraction, and kernel-overlay bootstrap helpers."""
from __future__ import annotations

import argparse
from collections.abc import Callable
import hashlib
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.request

ROOT = Path(__file__).resolve().parents[1]


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise SystemExit(msg)


def sha(path: Path | str) -> str:
    with Path(path).open("rb") as fh:
        return hashlib.file_digest(fh, "sha256").hexdigest()


def tree(path: Path, build_inputs: bool = False) -> dict:
    h, count = hashlib.sha256(), 0
    for f in sorted(path.rglob("*")):
        if not f.is_file():
            continue
        rel = f.relative_to(path)
        if build_inputs and f.suffix not in (".h", ".a", ".o") and "bin" not in rel.parts and "libexec" not in rel.parts:
            continue
        h.update(str(rel).encode() + b"\0" + sha(f).encode() + b"\n")
        count += 1
    return dict(files=count, sha256=h.hexdigest())


def download_verified(url: str, archive: Path, expected_sha256: str, *, timeout: int = 120) -> None:
    """Atomically download url to archive if absent, then verify SHA-256."""
    archive.parent.mkdir(parents=True, exist_ok=True)
    if not archive.exists():
        partial = archive.with_name(f".{archive.name}.partial.{os.getpid()}.{secrets.token_hex(4)}")
        try:
            with urllib.request.urlopen(url, timeout=timeout) as resp, partial.open("wb") as out:
                shutil.copyfileobj(resp, out)
                out.flush()
                os.fsync(out.fileno())
            os.replace(partial, archive)
        except BaseException:
            partial.unlink(missing_ok=True)
            raise
    actual = sha(archive)
    require(actual == expected_sha256, f"Archive hash mismatch: {archive}: {actual}")


def extract_renamed(archive: Path, parent: Path, dest: Path) -> None:
    """Safely extract single-top-dir tar archive into parent and rename to dest."""
    parent.mkdir(parents=True, exist_ok=True)
    if dest.exists():
        shutil.rmtree(dest)
    with tarfile.open(archive) as tar:
        names = tar.getnames()
        require(bool(names), f"Empty archive: {archive}")
        top = names[0].split("/")[0]
        tar.extractall(parent, filter="data")
    (parent / top).rename(dest)


def run_logged(cmd: list, *, cwd: Path = ROOT, log=None, env=None) -> None:
    argv = [str(x) for x in cmd]
    print("+", " ".join(argv), flush=True)
    subprocess.run(argv, cwd=cwd, env=env, check=True, stdout=log, stderr=log)


def kernel_build_env(cross_prefix: str, kconfig: Path, epoch: int | str) -> dict[str, str]:
    return {
        **os.environ, "ARCH": "arm", "CROSS_COMPILE": cross_prefix, "KCONFIG_ALLCONFIG": str(kconfig),
        "KBUILD_BUILD_TIMESTAMP": "2024-11-18 00:00:00 +0000", "KBUILD_BUILD_USER": "vzlab",
        "KBUILD_BUILD_HOST": "reproducible", "KBUILD_BUILD_VERSION": "1", "SOURCE_DATE_EPOCH": str(epoch),
    }


def run_kernel_overlay_bootstrap(
    *, doc: str, label: str, base: Path, kconfig: Path, input_files: list[Path],
    overlay_comment: str, prepare_overlay: Callable[[Path], None], check_config: Callable[[str], None] | None = None,
) -> None:
    """Shared Phase 2C/2D Linux kernel overlay verify/build driver reusing the verified Phase 2B SDK."""
    old = ROOT / ".deps/phase2b"
    p = argparse.ArgumentParser(description=doc)
    p.add_argument("--verify-only", action="store_true")
    p.add_argument("--jobs", type=int, default=4)
    a = p.parse_args()
    subprocess.run([sys.executable, str(ROOT / "scripts/bootstrap_linux.py"), "--verify-only"], check=True)
    inp = {str(f.relative_to(ROOT)): sha(f) for f in input_files}
    receipt = base / "receipt.json"
    if a.verify_only:
        r = json.loads(receipt.read_text())
        require(r["source_sha256"] == inp, f"{label} kernel inputs changed: explicit bootstrap required")
        require(r["linux_receipt_sha256"] == sha(old / "receipt.json"), "Linux receipt changed")
        for f, h in r["artifact_sha256"].items():
            require(sha(base / f) == h, f"{label} kernel artifact changed: {f}")
        print(f"PASS pinned optional {label} kernel/driver")
        return

    base.mkdir(parents=True, exist_ok=True)
    lock = json.loads((ROOT / "linux-dependencies.lock.json").read_text())
    archive = old / "downloads" / Path(lock["kernel"]["url"]).name
    require(sha(archive) == lock["kernel"]["sha256"], f"{label} kernel archive hash mismatch")
    ident = hashlib.sha256(json.dumps(inp, sort_keys=True).encode()).hexdigest()[:16]
    attempt = base / (f"{ident}-{time.time_ns()}" if (base / ident).exists() else ident)
    attempt.mkdir()
    source = attempt / "kernel"
    extract_renamed(archive, attempt, source)
    overlay = source / "drivers/misc/vzlab"
    overlay.mkdir()
    prepare_overlay(overlay)
    (overlay / "Makefile").write_text("obj-y += driver.o\n")
    with (source / "drivers/misc/Makefile").open("a") as f:
        f.write(f"\n# {overlay_comment}\nobj-y += vzlab/\n")

    cc = json.loads((old / "receipt.json").read_text())["compiler"]
    build = attempt / "build"
    build.mkdir()
    env = kernel_build_env(cc[:-3], kconfig, lock["source_date_epoch"])
    commands = []
    for name, tail in (("configure", ["allnoconfig"]), ("build", [f"-j{a.jobs}", "Image"])):
        cmd = ["make", "-C", str(source), f"O={build}", *tail]
        commands.append(cmd)
        with (attempt / f"{name}.log").open("w") as f:
            subprocess.run(cmd, env=env, stdout=f, stderr=subprocess.STDOUT, check=True)
    if check_config is not None:
        check_config((build / ".config").read_text())
    install = attempt / "install"
    install.mkdir()
    for src, name in ((build / "arch/arm/boot/Image", "Image"), (build / "vmlinux", "vmlinux"), (build / ".config", "kernel.config")):
        shutil.copyfile(src, install / name)
    data = dict(
        schema=1, source_sha256=inp, linux_receipt_sha256=sha(old / "receipt.json"),
        kernel_archive_sha256=sha(archive), overlay_sha256={f.name: sha(f) for f in overlay.iterdir() if f.is_file()},
        kernel_source=tree(source), commands=commands,
        environment={k: v for k, v in env.items() if k.startswith(("KBUILD", "KCONFIG", "CROSS", "ARCH", "SOURCE_DATE"))},
        compiler=cc, artifact_sha256={str(f.relative_to(base)): sha(f) for f in install.iterdir()},
        image=str(install / "Image"), vmlinux=str(install / "vmlinux"), attempt=str(attempt),
    )
    receipt.write_text(json.dumps(data, indent=2) + "\n")
    print(f"PASS {label} kernel", data["image"])
