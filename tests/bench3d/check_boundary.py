#!/usr/bin/env python3
"""Check that vzlab-bench-3d does not link libsystemc."""
import argparse
from pathlib import Path
import subprocess


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bin", type=Path, required=True)
    args = p.parse_args()

    res = subprocess.run(["ldd", str(args.bin)], capture_output=True, text=True, timeout=5, check=True)
    assert "systemc" not in res.stdout.lower(), (args.bin, res.stdout)
    print(f"PASS bench3d.process-link-boundary ({args.bin.name} does not link SystemC)")


if __name__ == "__main__":
    main()
