#!/usr/bin/env python3
"""Verify that vzlab_pmod_ssd.so exports ONLY vzlab_plugin_entry_v1."""
import argparse
from pathlib import Path
import subprocess


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plugin", type=Path, required=True)
    args = parser.parse_args()
    res = subprocess.run(
        ["nm", "-D", "--defined-only", str(args.plugin.resolve())],
        capture_output=True,
        text=True,
        timeout=10,
    )
    assert res.returncode == 0, res.stdout + res.stderr
    exports = [line.split()[-1] for line in res.stdout.splitlines() if line.strip()]
    assert exports == ["vzlab_plugin_entry_v1"], (str(args.plugin), exports)
    print(f"PASS pmod_ssd.symbols ({args.plugin.name}: {exports[0]})")


if __name__ == "__main__":
    main()
