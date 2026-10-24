#!/usr/bin/env python3
"""Authoritative finite DMA register contract, C and VHDL views."""
import argparse,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def generate(out):
    m=json.loads((ROOT/'designs/dma/registers.json').read_text());out.mkdir(parents=True,exist_ok=True)
    entries=dict(BASE=m['base'],SPAN=m['span'],ID_VALUE=m['id'],DDR_END=m['ddr_end'],MAX_LENGTH=m['max_length'],**m['registers'],**m['constants'])
    c=['/* Generated from designs/dma/registers.json. */','#ifndef VZLAB_DMA_REGISTERS_H','#define VZLAB_DMA_REGISTERS_H']
    v=['library ieee; use ieee.std_logic_1164.all;','package dma_registers is']
    for k,val in entries.items():
        c.append(f'#define DMA_{k} 0x{val:08x}u')
        if k=='ID_VALUE':v.append(f'constant DMA_{k}: std_logic_vector(31 downto 0) := x"{val:08X}";')
        else:v.append(f'constant DMA_{k}: natural := {val};')
    (out/'dma_registers.h').write_text('\n'.join(c+['#endif','']))
    (out/'dma_registers.vhd').write_text('\n'.join(v+['end package;','']))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);generate(p.parse_args().output)
