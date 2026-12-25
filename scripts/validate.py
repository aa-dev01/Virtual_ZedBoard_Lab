#!/usr/bin/env python3
"""Run isolated preset configure, build, and CTest qualification into a fresh output directory."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import platform
import secrets
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))
from _build_common import clean_env, write_json_atomic  # noqa: E402
from phase1c_provenance import sources  # noqa: E402


def _logged(cmd: list[str], log_path: Path, *, timeout: int, env: dict[str, str]) -> str:
    print("+", " ".join(cmd), flush=True)
    proc = subprocess.run(cmd, cwd=ROOT, env=env, capture_output=True, text=True, timeout=timeout)
    log_path.parent.mkdir(parents=True, exist_ok=True)
    log_path.write_text("$ " + " ".join(cmd) + "\n" + proc.stdout + proc.stderr, encoding="utf-8")
    if proc.returncode != 0:
        raise SystemExit(f"Command failed ({proc.returncode}); see {log_path}")
    return proc.stdout


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profiles", nargs="+", default=["headless-debug", "release", "ubsan"])
    parser.add_argument("--output", type=Path, help="Fresh dedicated output directory (never overwrites existing evidence)")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--timeout", type=int, default=600)
    args = parser.parse_args(argv)
    if args.jobs < 1 or args.jobs > 8:
        parser.error("--jobs must be in [1, 8]")

    out = (
        args.output.resolve()
        if args.output
        else (ROOT / "build" / "validation" / f"run-{datetime.now(timezone.utc):%Y%m%d-%H%M%S}-{secrets.token_hex(4)}")
    )
    if out.exists():
        raise SystemExit(f"Refusing to overwrite existing evidence directory: {out}")
    out.mkdir(parents=True, exist_ok=False)

    env = clean_env()
    results: dict = {
        "timestamp": datetime.now(timezone.utc).isoformat(),
        "environment": {"platform": platform.platform(), "architecture": platform.machine()},
        "source_sha256": sources(),
        "profiles": {},
    }
    for profile in args.profiles:
        pdir = out / profile
        _logged(["cmake", "--preset", profile], pdir / "configure.log", timeout=args.timeout, env=env)
        _logged(["cmake", "--build", "--preset", profile, "-j", str(args.jobs)], pdir / "build.log", timeout=args.timeout, env=env)
        junit = pdir / "tests.xml"
        _logged(
            ["ctest", "--preset", profile, "--output-on-failure", "-j", str(args.jobs), "--output-junit", str(junit)],
            pdir / "tests.log",
            timeout=args.timeout,
            env=env,
        )
        root_el = ET.parse(junit).getroot()
        results["profiles"][profile] = {
            k: root_el.attrib.get(k) for k in ("tests", "failures", "disabled", "time")
        }
        print(profile, results["profiles"][profile], flush=True)

    write_json_atomic(out / "results.json", results)
    print(f"Fresh qualification evidence saved in {out}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
