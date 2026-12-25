#!/usr/bin/env python3
"""CLI operand validation for vzlab-bench-3d."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

TESTS_DIR = Path(__file__).resolve().parents[1]
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from _harness import require, wrap_display_cmd  # noqa: E402

BAD_ARGS = [
    ["--probe-net", "27junk"], ["--probe-net", "abc"], ["--probe-net", ""],
    ["--probe-net", "99999999999999999999"], ["--probe-net", "26"], ["--probe-net", "59"], ["--probe-net"],
    ["--preset", "2x"], ["--preset", "bogus"], ["--preset", ""], ["--preset", "5"],
    ["--preset", "-1"], ["--preset", "99999999999999999999"], ["--preset"],
    ["--pmod-oled"], ["--pmod-oled", ""], ["--pmod-oled", "JE"], ["--pmod-oled", "0"], ["--pmod-oled", "JA1"],
    ["--pmod-acl"], ["--pmod-acl", ""], ["--pmod-acl", "JZ"], ["--pmod-acl", "3"],
    ["--pmod-oled", "JB", "--pmod-acl", "jb"],
    ["--pmod-ssd"], ["--pmod-ssd", ""], ["--pmod-ssd", "JE"], ["--pmod-ssd", "JA+JC"],
    ["--pmod-ssd", "JB+JC"], ["--pmod-ssd", "JA+JA"],
    ["--pmod-ssd", "JA", "--pmod-oled", "ja"], ["--pmod-ssd", "JA+JB", "--pmod-acl", "JB"],
    ["--pmod-ssd", "JC+JD", "--pmod-oled", "jd"],
    ["--acl-tilt"], ["--acl-tilt", ""], ["--acl-tilt", "25"], ["--acl-tilt", "25,10,5"],
    ["--acl-tilt", "abc,10"], ["--acl-tilt", "10,20deg"], ["--acl-tilt", "90,0"],
    ["--acl-tilt", "0,-90"], ["--acl-tilt", "nan,0"], ["--acl-tilt", "inf,0"],
    ["--screenshot"], ["--screenshot", ""], ["--screenshot", "--software"], ["--screenshot", "-x"],
    ["--size"], ["--size", "1440"], ["--size", "0x900"], ["--size", "1440x900px"],
    ["--launch-report"], ["--launch-report", ""], ["--launch-report", "-x"],
    ["--rtl-bindings"], ["--rtl-bindings", ""], ["--rtl-bindings", "-x"], ["--rtl-bindings", "--software"],
    ["--display-probe"], ["--display-probe", ""], ["--display-probe", "-x"],
    ["--profile-label"], ["--profile-label", ""], ["--profile-label", "x" * 129],
    ["--workspace"], ["--workspace", ""], ["--workspace", "-x"], ["--workspace", "foo"], ["--workspace", "vidoe"],
    ["--launch-report", "foo.json", "--display-probe", "bar.json"],
    ["--launch-report", "foo.json", "--screenshot", "out.png"],
    ["--display-probe", "foo.json", "--smoke-out", "dir"],
    ["--launch-report", "foo.json", "--window-out", "dir"],
    ["--pacing"], ["--pacing", ""], ["--pacing", "bogus"], ["--pacing", "1x"],
]

VALID_BEFORE_BAD_SIZE = [
    (["--screenshot", "./--software"], "Invalid --screenshot"),
    (["--vga-monitor", "--software"], "usage:"),
    (["--pacing", "realtime"], "Invalid --pacing"),
    (["--pacing", "max"], "Invalid --pacing"),
    (["--workspace", "bench"], "Invalid --workspace"),
    (["--workspace", "scope"], "Invalid --workspace"),
    (["--workspace", "video"], "Invalid --workspace"),
    (["--workspace", "Video"], "Invalid --workspace"),
    (["--rtl-bindings", "./bindings.tsv"], "Invalid --rtl-bindings"),
]


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bin", type=Path, required=True)
    bin_path = str(p.parse_args().bin.resolve())

    for bad in BAD_ARGS:
        res = subprocess.run([bin_path, "--demo", *bad], capture_output=True, text=True, timeout=10)
        require(res.returncode == 2 and "Invalid --" in res.stderr, f"{bad}: rc={res.returncode} {res.stderr!r}")

    for ok_args, forbid in VALID_BEFORE_BAD_SIZE:
        res = subprocess.run([bin_path, "--demo", *ok_args, "--size", "0x0"], capture_output=True, text=True, timeout=10)
        require(res.returncode == 2 and "Invalid --size" in res.stderr and forbid not in res.stderr and "usage:" not in res.stderr,
                f"{ok_args}: rc={res.returncode} {res.stderr!r}")

    help_res = subprocess.run([bin_path, "--help"], capture_output=True, text=True, timeout=10)
    for token in ("--pacing realtime|max", "--workspace bench|scope|video", "--rtl-bindings PATH.tsv"):
        require(help_res.returncode == 2 and token in help_res.stderr, f"--help missing {token!r}: {help_res.stderr!r}")

    env = {**os.environ, "LIBGL_ALWAYS_SOFTWARE": "1", "GALLIUM_DRIVER": "llvmpipe"}
    _, disp_mode = wrap_display_cmd([bin_path], env)
    if disp_mode != "no-display":
        with tempfile.TemporaryDirectory(prefix="vzlab_cli_shot_") as td:
            shot_cmd, _ = wrap_display_cmd(
                [bin_path, "--demo", "--software", "--builtin-font", "--size", "320x240", "--screenshot", "./--software"], env)
            res = subprocess.run(shot_cmd, cwd=td, env=env, capture_output=True, text=True, timeout=20)
            out_png = Path(td) / "--software"
            require(res.returncode == 0 and out_png.is_file() and out_png.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n",
                    f"screenshot failed: rc={res.returncode}\n{res.stdout}\n{res.stderr}")

            probe_json = Path(td) / "probe.json"
            probe_cmd, _ = wrap_display_cmd(
                [bin_path, "--software", "--builtin-font", "--profile-label", "test-3d", "--display-probe", str(probe_json)], env)
            pres = subprocess.run(probe_cmd, cwd=td, env=env, capture_output=True, text=True, timeout=20)
            require(pres.returncode == 0 and probe_json.is_file(), f"display-probe failed: {pres.stderr}")
            pdata = json.loads(probe_json.read_text(encoding="utf-8"))
            require(pdata.get("schema") == 1 and pdata.get("kind") == "render-probe"
                    and pdata.get("frames", 0) >= 3 and pdata.get("title") == "Virtual ZedBoard Lab / test-3d", pdata)
        render_status = f"render-verified-{disp_mode}"
    else:
        render_status = "render-skipped-headless"

    print(f"PASS bench3d.cli-usage ({len(BAD_ARGS)} malformed rejected, {render_status})")


if __name__ == "__main__":
    main()
