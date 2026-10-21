#!/usr/bin/env python3
"""Fresh native probes for explicitly rejected startup/metavalue assumptions."""
import argparse
import json
from pathlib import Path

import vhdl


def main(output):
    output.mkdir(parents=True, exist_ok=True)
    results = {}
    for name, top, declaration, ports, checks, expected in [
        ('implicit', 'implicit_fixture',
         "signal clk, advance, idle_q : std_logic := '0'; signal integer_q, unknown_q : std_logic_vector(3 downto 0);",
         'clk, advance, integer_q, idle_q, unknown_q',
         '''wait for 1 ps;
            assert integer_q = "0101" and idle_q = '1' and is_x(unknown_q) severity failure;
            report "NATIVE integer_q=" & to_string(integer_q) & " idle_q=" & std_logic'image(idle_q) & " unknown_q=" & to_string(unknown_q);''',
         'unsupported-implicit'),
        ('meta', 'meta_fixture',
         "signal sel : std_logic_vector(1 downto 0) := \"00\"; signal result_q : std_logic;",
         'sel, result_q',
         '''for n in 0 to 3 loop sel <= std_logic_vector(to_unsigned(n,2)); wait for 1 ps;
              assert result_q = '0' severity failure;
              report "NATIVE sel=" & to_string(sel) & " result_q=" & std_logic'image(result_q);
            end loop;''',
         'metavalue comparison unsupported')]:
        directory = output / name
        directory.mkdir(exist_ok=True)
        source = f'designs/vhdl/negative/unsupported_{name}.vhd'
        audit = vhdl.ast_audit({'sources': [source]}, directory)
        if not any(expected in d for d in audit['diagnostics']):
            raise AssertionError(f'missing typed front-end diagnostic for {name}')
        work = directory / 'native-work'
        work.mkdir(exist_ok=True)
        tb = directory / 'diagnostic_tb.vhd'
        vhdl.write(tb, f'''library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;
entity diagnostic_tb is end;
architecture probe of diagnostic_tb is {declaration} begin
 dut : entity work.{top} port map ({ports});
 process begin {checks} std.env.stop; wait; end process;
end;''')
        vhdl.run([vhdl.GHDL, '-a', '--std=08', f'--workdir={work}', vhdl.ROOT / source, tb], directory, 'native-analyze')
        native = vhdl.run([vhdl.GHDL, '-r', '--std=08', f'--workdir={work}', 'diagnostic_tb', '--assert-level=error', '--stop-delta=4096'], directory, 'native-run')
        netlist = vhdl.run([vhdl.GHDL, '--synth', '--std=08', f'--workdir={work}', '--out=verilog', top], directory, 'synthesis-probe')
        vhdl.write(directory / 'unqualified-model.v', netlist)
        results[name] = dict(status='rejected-from-fast-qualification', diagnostics=audit['diagnostics'], native_output=native,
                             source_sha256=vhdl.digest(vhdl.ROOT / source), netlist_sha256=vhdl.digest(directory / 'unqualified-model.v'))
    # The ingestion gate never treats a source search or an unknown file as approval.
    try:
        vhdl.source_reviews({'sources': ['unreviewed-user-design.vhd']})
    except RuntimeError as e:
        if 'unreviewed source content' not in str(e): raise
    else: raise AssertionError('unreviewed source was accepted')
    vhdl.write(output / 'result.json', json.dumps(results, indent=2) + '\n')
    print('PASS GHDL AST diagnostics, native implicit startup/metavalue probes, and unreviewed-source rejection')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    main(parser.parse_args().output.resolve())
