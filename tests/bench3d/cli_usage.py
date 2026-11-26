#!/usr/bin/env python3
"""CLI operand validation for vzlab-bench-3d (--preset / --probe-net / --pmod-* / --acl-tilt / --screenshot / --size)."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

BAD_ARGS = [
    ["--probe-net", "27junk"],
    ["--probe-net", "abc"],
    ["--probe-net", ""],
    ["--probe-net", "99999999999999999999"],
    ["--probe-net", "26"],
    ["--probe-net", "59"],
    ["--probe-net"],
    ["--preset", "2x"],
    ["--preset", "bogus"],
    ["--preset", ""],
    ["--preset", "5"],
    ["--preset", "-1"],
    ["--preset", "99999999999999999999"],
    ["--preset"],
    ["--pmod-oled"],
    ["--pmod-oled", ""],
    ["--pmod-oled", "JE"],
    ["--pmod-oled", "0"],
    ["--pmod-oled", "JA1"],
    ["--pmod-acl"],
    ["--pmod-acl", ""],
    ["--pmod-acl", "JZ"],
    ["--pmod-acl", "3"],
    ["--pmod-oled", "JB", "--pmod-acl", "jb"],
    ["--acl-tilt"],
    ["--acl-tilt", ""],
    ["--acl-tilt", "25"],
    ["--acl-tilt", "25,10,5"],
    ["--acl-tilt", "abc,10"],
    ["--acl-tilt", "10,20deg"],
    ["--acl-tilt", "90,0"],
    ["--acl-tilt", "0,-90"],
    ["--acl-tilt", "nan,0"],
    ["--acl-tilt", "inf,0"],
    ["--screenshot"],
    ["--screenshot", ""],
    ["--screenshot", "--software"],
    ["--screenshot", "-x"],
    ["--size"],
    ["--size", "1440"],
    ["--size", "0x900"],
    ["--size", "1440x900px"],
]


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bin", type=Path, required=True)
    args = p.parse_args()

    for bad in BAD_ARGS:
        res = subprocess.run(
            [str(args.bin), "--demo", *bad], capture_output=True, text=True, timeout=10
        )
        assert res.returncode == 2, (
            f"{bad}: expected CliUsageError exit 2, got {res.returncode}\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )
        assert "Invalid --" in res.stderr, f"{bad}: missing usage diagnostic: {res.stderr!r}"

    # Verify explicitly './'-prefixed dash-leading filename is accepted by --screenshot
    with tempfile.TemporaryDirectory(prefix="vzlab_cli_shot_") as tmpdir:
        env = os.environ.copy()
        env["LIBGL_ALWAYS_SOFTWARE"] = "1"
        env["GALLIUM_DRIVER"] = "llvmpipe"
        res = subprocess.run(
            [
                str(args.bin),
                "--demo",
                "--software",
                "--builtin-font",
                "--size",
                "320x200",
                "--screenshot",
                "./--software",
            ],
            cwd=tmpdir,
            env=env,
            capture_output=True,
            text=True,
            timeout=20,
        )
        assert res.returncode == 0, (
            f"--screenshot ./--software failed with {res.returncode}\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )
        out_png = Path(tmpdir) / "--software"
        assert out_png.is_file() and out_png.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n", (
            f"expected valid PNG at {out_png}"
        )

    print(f"PASS bench3d.cli-usage ({len(BAD_ARGS)} malformed operands rejected, ./--software accepted)")


if __name__ == "__main__":
    main()
