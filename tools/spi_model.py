#!/usr/bin/env python3
"""Finite SPI synthesis and generated-netlist provenance; no arbitrary HDL certification."""
import argparse,hashlib,json,subprocess
from pathlib import Path
from spi_registers import generate
from vhdl_provenance import ghdl_identity
ROOT=Path(__file__).resolve().parents[1]
def main():
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);p.add_argument('--defect',type=int,default=0);a=p.parse_args()
    out=a.output.resolve();generate(out);work=out/'work';work.mkdir(exist_ok=True)
    tool=ghdl_identity();sources=[out/'spi_registers.vhd',ROOT/'designs/spi/lab_spi.vhd']
    commands=[[tool['path'],'-a','--std=08',f'--workdir={work}',*map(str,sources)],
      [tool['path'],'--synth','--std=08',f'--workdir={work}','--out=verilog',f'-gDEFECT={a.defect}','lab_spi']]
    for cmd in commands:
        r=subprocess.run(cmd,capture_output=True,text=True,timeout=30)
        if r.returncode:raise SystemExit(r.stdout+r.stderr)
    (out/'model.v').write_text(r.stdout)
    (out/'provenance.json').write_text(json.dumps(dict(ghdl=tool,commands=commands,defect=a.defect,source_sha256={str(s):hashlib.sha256(s.read_bytes()).hexdigest() for s in sources},netlist_sha256=hashlib.sha256(r.stdout.encode()).hexdigest()),indent=2)+'\n')
if __name__=='__main__':main()
