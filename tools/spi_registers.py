#!/usr/bin/env python3
"""Authoritative finite SPI register contract, C and VHDL views."""
import argparse,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def generate(out):
    m=json.loads((ROOT/'designs/spi/registers.json').read_text());out.mkdir(parents=True,exist_ok=True)
    entries=dict(BASE=m['base'],SPAN=m['span'],ID_VALUE=m['id'],**m['registers'],**m['constants'])
    c=['/* Generated from designs/spi/registers.json. */','#ifndef VZLAB_SPI_REGISTERS_H','#define VZLAB_SPI_REGISTERS_H']
    v=['library ieee; use ieee.std_logic_1164.all;','package spi_registers is']
    for k,val in entries.items():
        c.append(f'#define SPI_{k} 0x{val:08x}u')
        if k=='ID_VALUE':v.append(f'constant SPI_{k}: std_logic_vector(31 downto 0) := x"{val:08X}";')
        else:v.append(f'constant SPI_{k}: natural := {val};')
    (out/'spi_registers.h').write_text('\n'.join(c+['#endif','']))
    (out/'spi_registers.vhd').write_text('\n'.join(v+['end package;','']))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);generate(p.parse_args().output)
