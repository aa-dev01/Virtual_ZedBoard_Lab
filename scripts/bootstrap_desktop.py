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
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    lock_path = ROOT / "desktop-dependencies.lock.json"
    lock = json.loads(lock_path.read_text())
    receipt = ROOT / ".deps/desktop-install.json"
    if args.verify_only:
        data = json.loads(receipt.read_text())
        require(data["lock_sha256"] == sha(lock_path), "desktop lock changed; bootstrap again")
        for name, digest in data["files"].items():
            require(sha(ROOT / name) == digest, f"desktop dependency modified: {name}")
        print("PASS pinned desktop source/header/library inventory")
        return

    bound: list[Path] = []
    for name, spec in lock.items():
        archive = ROOT / ".deps/downloads" / f'{name}-{spec["commit"]}.tar.gz'
        download_verified(spec["url"], archive, spec["sha256"])
        dest = ROOT / ".deps/src" / f'{name}-{spec["commit"]}'
        if not dest.exists():
            dest.mkdir(parents=True)
            with tarfile.open(archive) as stream:
                for member in stream.getmembers():
                    parts = Path(member.name).parts[1:]
                    if not parts:
                        continue
                    member.name = str(Path(*parts))
                    stream.extract(member, dest, filter="data")
        with tarfile.open(archive) as stream:
            for member in stream.getmembers():
                if not member.isfile():
                    continue
                relative = Path(*Path(member.name).parts[1:])
                expected = hashlib.sha256(stream.extractfile(member).read()).hexdigest()
                require(sha(dest / relative) == expected, f"Pinned SDK source differs from archive: {dest / relative}")
        if name == "sdl3":
            build = ROOT / ".deps/build/sdl3"
            commands = [
                [
                    "cmake", "-S", dest, "-B", build, "-G", "Ninja",
                    "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_INSTALL_PREFIX={ROOT}/.deps/install/sdl3",
                    "-DCMAKE_INSTALL_LIBDIR=lib", "-DSDL_SHARED=ON", "-DSDL_STATIC=OFF",
                    "-DSDL_TESTS=OFF", "-DSDL_AUDIO=OFF", "-DSDL_JOYSTICK=OFF", "-DSDL_HAPTIC=OFF",
                    "-DSDL_CAMERA=OFF", "-DSDL_SENSOR=OFF", "-DSDL_WAYLAND=ON", "-DSDL_X11=ON",
                ],
                ["cmake", "--build", build, "-j", str(args.jobs)],
                ["cmake", "--install", build],
            ]
            log = ROOT / ".deps/logs/bootstrap-sdl3.log"
            log.parent.mkdir(parents=True, exist_ok=True)
            with log.open("w") as output:
                for cmd in commands:
                    run_logged(cmd, log=output)
        print(f'{name} {spec["version"]} at {dest}', flush=True)
        bound.extend(p for p in dest.rglob("*") if p.is_file() and p.suffix in (".c", ".cpp", ".h", ".hpp"))
    bound.extend(p for p in (ROOT / ".deps/install/sdl3").rglob("*") if p.is_file())
    receipt.write_text(
        json.dumps(
            dict(lock_sha256=sha(lock_path), files={str(p.relative_to(ROOT)): sha(p) for p in sorted(bound)}),
            indent=2,
        ) + "\n"
    )
    print("Desktop source pinning complete. Configure with -DVZLAB_BENCH=ON.", flush=True)


if __name__ == "__main__":
    main()
