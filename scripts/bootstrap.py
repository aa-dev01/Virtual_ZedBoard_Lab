#!/usr/bin/env python3
"""Explicit, hash-checked project-local dependency installation (never run by CMake)."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import platform
import shutil
import subprocess
import tarfile

from _bootstrap_common import ROOT, download_verified, require, run_logged, sha

DEPS = ROOT / ".deps"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    for tool in ("cmake", "ninja", "g++", "make", "autoconf", "flex", "bison", "perl"):
        require(shutil.which(tool) is not None, f"Missing prerequisite: {tool}. See docs/BUILD.md.")
    modules = subprocess.run(
        ["perl", "-MFindBin", "-MPod::Usage", "-MJSON::PP", "-e", "1"],
        capture_output=True, text=True,
    )
    require(modules.returncode == 0, "Missing Perl modules for Verilator. See docs/BUILD.md.\n" + modules.stderr)

    lock = json.loads((ROOT / "dependencies.lock.json").read_text())
    (DEPS / "logs").mkdir(parents=True, exist_ok=True)
    for name, spec in lock.items():
        archive = DEPS / "downloads" / f'{name}-{spec["version"]}.tar.gz'
        download_verified(spec["url"], archive, spec["sha256"])
        prefix = DEPS / "install" / name
        if spec.get("kind") == "prebuilt-linux-x86_64-mcode":
            require(
                platform.system() == "Linux" and platform.machine() == "x86_64",
                "Locked GHDL binary requires Linux x86-64",
            )
            stamp = prefix / "vzlab-build.json"
            if (
                stamp.exists()
                and (prefix / "bin/ghdl").exists()
                and json.loads(stamp.read_text()) == {k: v for k, v in spec.items() if k != "executable_sha256"}
                and sha(prefix / "bin/ghdl") == spec["executable_sha256"]
            ):
                stamp.write_text(json.dumps(spec, indent=2) + "\n")
            if not stamp.exists() or json.loads(stamp.read_text()) != spec or not (prefix / "bin/ghdl").exists():
                prefix.mkdir(parents=True, exist_ok=True)
                with tarfile.open(archive) as tar:
                    tar.extractall(prefix, filter="data")
                nested = prefix / "ghdl-mcode-6.0.0-ubuntu24.04-x86_64"
                for child in nested.iterdir():
                    destination = prefix / child.name
                    require(not destination.exists(), f"Conflicting partial GHDL installation: {destination}")
                    child.rename(destination)
                nested.rmdir()
                stamp.write_text(json.dumps(spec, indent=2) + "\n")
            require(
                sha(prefix / "bin/ghdl") == spec["executable_sha256"],
                "Installed GHDL executable differs from the locked release; reinstall GHDL",
            )
            run_logged([prefix / "bin/ghdl", "--version"])
            continue

        source = DEPS / "src" / f'{name}-{spec["commit"]}'
        source.parent.mkdir(parents=True, exist_ok=True)
        if not source.exists():
            with tarfile.open(archive) as tar:
                tar.extractall(source.parent, filter="data")
        stamp = prefix / "vzlab-build.json"
        signature = dict(
            spec,
            compiler=subprocess.check_output(["g++", "--version"], text=True).splitlines()[0],
            cxx_standard=20,
        )
        if stamp.exists() and json.loads(stamp.read_text()) == signature:
            print(f"{name}: already installed with matching provenance", flush=True)
            continue
        print(f"Building {name}; full output: .deps/logs/{name}.log", flush=True)
        with (DEPS / "logs" / f"{name}.log").open("w") as log:
            if name == "systemc":
                build = DEPS / "build" / name
                run_logged(
                    [
                        "cmake", "-S", source, "-B", build, "-G", "Ninja",
                        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_STANDARD=20",
                        "-DCMAKE_CXX_STANDARD_REQUIRED=ON", "-DBUILD_SHARED_LIBS=ON",
                        "-DBUILD_TESTING=OFF", "-DCMAKE_INSTALL_LIBDIR=lib",
                        f"-DCMAKE_INSTALL_PREFIX={prefix}",
                    ],
                    log=log,
                )
                run_logged(["cmake", "--build", build, "-j", args.jobs], log=log)
                run_logged(["cmake", "--install", build], log=log)
            elif name == "verilator":
                run_logged(["autoconf"], cwd=source, log=log)
                run_logged(["./configure", f"--prefix={prefix}"], cwd=source, log=log)
                run_logged(["make", "-j", args.jobs, "verilator_bin"], cwd=source, log=log)
                run_logged(["make", "install"], cwd=source, log=log)
            stamp.write_text(json.dumps(signature, indent=2) + "\n")

    inventory = {}
    for cmd in (
        ["g++", "--version"], ["cmake", "--version"], ["ninja", "--version"],
        ["ldd", "--version"], [str(DEPS / "install/verilator/bin/verilator"), "--version"],
    ):
        inventory[cmd[0]] = subprocess.run(cmd, capture_output=True, text=True, check=True).stdout.splitlines()[0]
    if "ghdl" in lock:
        inventory["ghdl"] = subprocess.check_output([str(DEPS / "install/ghdl/bin/ghdl"), "--version"], text=True).strip()
    (DEPS / "toolchain.json").write_text(json.dumps(inventory, indent=2) + "\n")
    print("Dependencies ready. Configure with: cmake --preset headless-debug", flush=True)


if __name__ == "__main__":
    main()
