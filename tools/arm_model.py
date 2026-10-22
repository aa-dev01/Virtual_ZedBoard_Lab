#!/usr/bin/env python3
"""Explicit finite AXI fixture synthesis, with exact native GHDL identity."""
import argparse, hashlib, json, subprocess
from pathlib import Path
from arm_registers import generate
from vhdl_provenance import ghdl_identity
ROOT=Path(__file__).resolve().parents[1]
def main():
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);p.add_argument('--broken',action='store_true');a=p.parse_args()
    out=a.output.resolve();generate(out);work=out/'work';work.mkdir(exist_ok=True)
    contract=json.loads((ROOT/'designs/arm/contracts.json').read_text())
    for source,expected in contract['source_sha256'].items():
        if hashlib.sha256((ROOT/source).read_bytes()).hexdigest()!=expected:raise SystemExit('Unreviewed ARM HDL/register-map change; update explicit fixture contract and requalify')
    tool=ghdl_identity();sources=[out/'registers.vhd',ROOT/'designs/arm/lab_axil.vhd']
    commands=[[tool['path'],'-a','--std=08',f'--workdir={work}',*map(str,sources)],
              [tool['path'],'--synth','--std=08',f'--workdir={work}','--out=verilog',f'-gBROKEN_GPIO={str(a.broken).lower()}','lab_axil']]
    for cmd in commands:
        r=subprocess.run(cmd,capture_output=True,text=True,timeout=30)
        if r.returncode: raise SystemExit(r.stdout+r.stderr)
    (out/'model.v').write_text(r.stdout)
    hashes={str(s):hashlib.sha256(s.read_bytes()).hexdigest() for s in sources}
    (out/'provenance.json').write_text(json.dumps(dict(ghdl=tool,commands=commands,source_sha256=hashes,contract_sha256=hashlib.sha256((ROOT/'designs/arm/contracts.json').read_bytes()).hexdigest(),netlist_sha256=hashlib.sha256(r.stdout.encode()).hexdigest(),broken=a.broken),indent=2)+'\n')
if __name__=='__main__': main()
