#!/usr/bin/env python3
"""Check the native process link boundary without starting a display."""
import argparse
from pathlib import Path
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--build', type=Path, required=True)
args = p.parse_args()
for name in ['vzlab-bench', 'vzlabctl', 'vzlab-board-probe']:
    result = subprocess.run(['ldd', args.build / name], capture_output=True, text=True, timeout=5, check=True)
    assert 'systemc' not in result.stdout.lower(), (name, result.stdout)
worker = subprocess.run(['ldd', args.build / 'vzlab-plsim'], capture_output=True, text=True, timeout=5, check=True)
assert 'libsystemc' in worker.stdout
print('PASS bench, controller and client probe do not link SystemC; simulation worker does')
