#!/usr/bin/env python3
"""Reproducible GHDL 6 export for the explicitly reviewed native-bench wrapper."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from vhdl_provenance import ghdl_identity

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ['designs/vhdl/semantic_core.vhd', 'designs/vhdl/counter_debounce.vhd', 'designs/bench/native_bench.vhd']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--broken', action='store_true')
    args = parser.parse_args()
    contract = ROOT / 'designs/bench/contracts.json'
    reviewed = json.loads(contract.read_text())
    current = {s: hashlib.sha256((ROOT / s).read_bytes()).hexdigest() for s in SOURCES}
    if current != reviewed['source_sha256']:
        raise SystemExit('Unreviewed native-bench source change; update the explicit fixture review and requalify')
    args.output.mkdir(parents=True, exist_ok=True)
    work = args.output / 'work'
    work.mkdir(exist_ok=True)
    tool = ghdl_identity()
    commands = [[tool['path'], '-a', '--std=08', f'--workdir={work}', *[str(ROOT / s) for s in SOURCES]],
                [tool['path'], '--synth', '--std=08', f'--workdir={work}', '--out=verilog',
                 f'-gBROKEN_LED={str(args.broken).lower()}', 'native_bench']]
    logs = []
    for command in commands:
        result = subprocess.run(command, capture_output=True, text=True, timeout=30)
        if result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        logs.append(result.stderr)
    netlist = args.output / 'model.v'
    netlist.write_text(result.stdout)
    record = dict(ghdl=tool, commands=commands, broken=args.broken,
                  sources=current, contract_sha256=hashlib.sha256(contract.read_bytes()).hexdigest(),
                  netlist_sha256=hashlib.sha256(netlist.read_bytes()).hexdigest(), diagnostics=logs)
    (args.output / 'provenance.json').write_text(json.dumps(record, indent=2) + '\n')


if __name__ == '__main__':
    main()
