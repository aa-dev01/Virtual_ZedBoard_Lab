#!/usr/bin/env python3
"""Reproducible GHDL 6 export for the explicitly reviewed native-bench wrapper."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess

from _build_common import ROOT, sha256_file, write_if_changed
from vhdl_provenance import ghdl_identity

SOURCES = (
    'designs/vhdl/semantic_core.vhd',
    'designs/vhdl/counter_debounce.vhd',
    'designs/bench/native_bench.vhd',
)


def _export_one(output: Path, broken: bool, current: dict[str, str], contract_hash: str, tool: dict) -> None:
    output.mkdir(parents=True, exist_ok=True)
    work = output / 'work'
    work.mkdir(exist_ok=True)
    commands = [
        [tool['path'], '-a', '--std=08', f'--workdir={work}', *(str(ROOT / s) for s in SOURCES)],
        [tool['path'], '--synth', '--std=08', f'--workdir={work}', '--out=verilog',
         f'-gBROKEN_LED={str(broken).lower()}', 'native_bench'],
    ]
    netlist, prov = output / 'model.v', output / 'provenance.json'
    if netlist.is_file() and prov.is_file():
        try:
            ex = json.loads(prov.read_text())
            if (ex.get('ghdl') == tool and ex.get('commands') == commands and ex.get('broken') == broken
                    and ex.get('sources') == current and ex.get('contract_sha256') == contract_hash
                    and ex.get('netlist_sha256') == sha256_file(netlist)):
                return
        except (OSError, json.JSONDecodeError, TypeError):
            pass
    logs = []
    for cmd in commands:
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
        if res.returncode:
            raise SystemExit(res.stdout + res.stderr)
        logs.append(res.stderr)
    write_if_changed(netlist, res.stdout)
    record = dict(ghdl=tool, commands=commands, broken=broken, sources=current,
                  contract_sha256=contract_hash, netlist_sha256=sha256_file(netlist), diagnostics=logs)
    write_if_changed(prov, json.dumps(record, indent=2) + '\n')


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', type=Path)
    p.add_argument('--broken', action='store_true')
    p.add_argument('--output-root', type=Path)
    p.add_argument('--variants', nargs='+')
    args = p.parse_args()
    contract = ROOT / 'designs/bench/contracts.json'
    current = {s: sha256_file(ROOT / s) for s in SOURCES}
    if current != json.loads(contract.read_text())['source_sha256']:
        raise SystemExit('Unreviewed native-bench source change; update the explicit fixture review and requalify')
    tool, chash = ghdl_identity(), sha256_file(contract)
    if args.output_root and args.variants:
        for v in args.variants:
            _export_one(args.output_root / v, v == 'broken', current, chash, tool)
    else:
        _export_one(args.output, args.broken, current, chash, tool)


if __name__ == '__main__':
    main()
