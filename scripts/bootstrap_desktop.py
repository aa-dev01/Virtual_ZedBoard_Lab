#!/usr/bin/env python3
"""Install only locked desktop sources; normal CMake configuration never fetches."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import tarfile

from _bootstrap_common import ROOT, download_verified, require, run_logged, sha


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--jobs", type=int, default=4)
    p.add_argument("--verify-only", action="store_true")
    args = p.parse_args()
    if args.jobs < 1:
        p.error("--jobs must be positive")
    lock_path, receipt = ROOT / "desktop-dependencies.lock.json", ROOT / ".deps/desktop-install.json"
    lock = json.loads(lock_path.read_text())
    if args.verify_only:
        data = json.loads(receipt.read_text())
        require(data["lock_sha256"] == sha(lock_path), "desktop lock changed; bootstrap again")
        for name, digest in data["files"].items():
            require(sha(ROOT / name) == digest, f"desktop dependency modified: {name}")
        print("PASS pinned desktop source/header/library inventory")
        return

    bound: list[Path] = []
    for name, spec in lock.items():
        archive = ROOT / ".deps/downloads" / f"{name}-{spec['commit']}.tar.gz"
        download_verified(spec["url"], archive, spec["sha256"])
        dest = ROOT / ".deps/src" / f"{name}-{spec['commit']}"
        if not dest.exists():
            dest.mkdir(parents=True)
            with tarfile.open(archive) as s:
                for m in s.getmembers():
                    if parts := Path(m.name).parts[1:]:
                        m.name = str(Path(*parts))
                        s.extract(m, dest, filter="data")
        with tarfile.open(archive) as s:
            for m in s.getmembers():
                if m.isfile():
                    rel = Path(*Path(m.name).parts[1:])
                    require(sha(dest / rel) == hashlib.sha256(s.extractfile(m).read()).hexdigest(), f"Pinned SDK source differs from archive: {dest / rel}")
        if name == "sdl3":
            build = ROOT / ".deps/build/sdl3"
            cmds = [
                ["cmake", "-S", dest, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                 f"-DCMAKE_INSTALL_PREFIX={ROOT}/.deps/install/sdl3", "-DCMAKE_INSTALL_LIBDIR=lib",
                 "-DSDL_SHARED=ON", "-DSDL_STATIC=OFF", "-DSDL_TESTS=OFF", "-DSDL_AUDIO=OFF",
                 "-DSDL_JOYSTICK=OFF", "-DSDL_HAPTIC=OFF", "-DSDL_CAMERA=OFF", "-DSDL_SENSOR=OFF",
                 "-DSDL_WAYLAND=ON", "-DSDL_X11=ON"],
                ["cmake", "--build", build, "-j", str(args.jobs)],
                ["cmake", "--install", build],
            ]
            log = ROOT / ".deps/logs/bootstrap-sdl3.log"
            log.parent.mkdir(parents=True, exist_ok=True)
            with log.open("w") as out:
                for cmd in cmds:
                    run_logged(cmd, log=out)
        print(f"{name} {spec['version']} at {dest}", flush=True)
        bound.extend(f for f in dest.rglob("*") if f.is_file() and f.suffix in (".c", ".cpp", ".h", ".hpp"))
    bound.extend(f for f in (ROOT / ".deps/install/sdl3").rglob("*") if f.is_file())
    receipt.write_text(json.dumps(dict(lock_sha256=sha(lock_path), files={str(f.relative_to(ROOT)): sha(f) for f in sorted(bound)}), indent=2) + "\n")
    print("Desktop source pinning complete. Configure with -DVZLAB_BENCH=ON.", flush=True)


if __name__ == "__main__":
    main()
