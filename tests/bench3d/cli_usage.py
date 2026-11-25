#!/usr/bin/env python3
"""CLI operand validation for vzlab-bench-3d (--preset / --probe-net)."""
import argparse
from pathlib import Path
import subprocess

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
    print(f"PASS bench3d.cli-usage ({len(BAD_ARGS)} malformed operands rejected)")


if __name__ == "__main__":
    main()
