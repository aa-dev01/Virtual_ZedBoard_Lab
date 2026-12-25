#!/usr/bin/env python3
"""Reproducible GHDL 6 export for the explicitly reviewed native-bench wrapper."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess

from _build_common import ROOT, sha256_file, write_if_changed
from vhdl_provenance import ghdl_identity

SOURCES = [
    'designs/vhdl/semantic_core.vhd',
    'designs/vhdl/counter_debounce.vhd',
    'designs/bench/native_bench.vhd',
]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--broken', action='store_true')
    args = parser.parse_args()
    contract = ROOT / 'designs/bench/contracts.json'
    reviewed = json.loads(contract.read_text())
    current = {s: sha256_file(ROOT / s) for s in SOURCES}
    if current != reviewed['source_sha256']:
        raise SystemExit(
            'Unreviewed native-bench source change; update the explicit fixture review and requalify'
        )
    args.output.mkdir(parents=True, exist_ok=True)
    work = args.output / 'work'
    work.mkdir(exist_ok=True)
    tool = ghdl_identity()
    contract_hash = sha256_file(contract)
    commands = [
        [tool['path'], '-a', '--std=08', f'--workdir={work}', *[str(ROOT / s) for s in SOURCES]],
        [
            tool['path'], '--synth', '--std=08', f'--workdir={work}', '--out=verilog',
            f'-gBROKEN_LED={str(args.broken).lower()}', 'native_bench',
        ],
    ]

    netlist = args.output / 'model.v'
    prov = args.output / 'provenance.json'
    if netlist.is_file() and prov.is_file():
        try:
            existing = json.loads(prov.read_text())
            if (
                existing.get('ghdl') == tool
                and existing.get('commands') == commands
                and existing.get('broken') == args.broken
                and existing.get('sources') == current
                and existing.get('contract_sha256') == contract_hash
                and existing.get('netlist_sha256') == sha256_file(netlist)
            ):
                return
        except (OSError, json.JSONDecodeError, TypeError):
            pass

    logs = []
    for command in commands:
        result = subprocess.run(command, capture_output=True, text=True, timeout=30)
        if result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        logs.append(result.stderr)
    write_if_changed(netlist, result.stdout)
    record = dict(
        ghdl=tool,
        commands=commands,
        broken=args.broken,
        sources=current,
        contract_sha256=contract_hash,
        netlist_sha256=sha256_file(netlist),
        diagnostics=logs,
    )
    write_if_changed(prov, json.dumps(record, indent=2) + '\n')


if __name__ == '__main__':
    main()
