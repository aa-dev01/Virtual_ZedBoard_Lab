#!/usr/bin/env python3
"""Shared atomic download, SHA-256 verification, and safe extraction helpers for bootstrap scripts."""
from __future__ import annotations

import hashlib
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise SystemExit(msg)


def sha(path: Path | str) -> str:
    h = hashlib.sha256()
    with Path(path).open("rb") as fh:
        while chunk := fh.read(65536):
            h.update(chunk)
    return h.hexdigest()


def tree(path: Path, build_inputs: bool = False) -> dict:
    h = hashlib.sha256()
    count = 0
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
