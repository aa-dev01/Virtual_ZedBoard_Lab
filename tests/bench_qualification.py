#!/usr/bin/env python3
"""Finite native-GHDL/production-worker comparison with independent board checks."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from vhdl_provenance import ghdl_identity


def run(command, log, env=None):
    result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=30, env=env)
    log.write_text('$ ' + ' '.join(map(str, command)) + '\n' + result.stdout + result.stderr)
    assert result.returncode == 0, log.read_text()


def scenario():
    rows = []
    time = 0
    def add(op, value=0, extra=0, label=''):
        nonlocal time
        time += 1 if op == 'inputs' else value * 10000
        rows.append(dict(op=op, value=value, extra=extra, time=time, label=label))
    for n in range(32):
        add('inputs', n * 37 & 255)
    add('inputs', 0xa5, label='initial-switches')
    add('advance', 1)
    for n in range(8):
        add('inputs', 1 << n, label='switch-bit')
    add('inputs', 0x5a, 1)
    add('advance', 1)
    add('inputs', 0x5a, 0)
    add('advance', 6, label='short-pulse')
    add('inputs', 0x5a, 1)
    add('advance', 6, label='first-press')
    add('advance', 6, label='held-press')
    add('inputs', 0x5a, 0)
    add('advance', 6)
    add('inputs', 0x5a, 1)
    add('advance', 6, label='second-press')
    add('inputs', 0xaf, 4, 'display-switches')
    add('inputs', 0xaf, 6, 'address-leds')
    add('inputs', 0xaf, 22, 'display-blank')
    add('inputs', 0xaf, 14, 'open-drain-low')
    add('inputs', 0xaf, 6, 'open-drain-release')
    add('inputs', 0xa5, 0, 'final')
    add('advance', 3)
    return rows


def native_tb(rows, output):
    previous = 0
    actions = []
    for row in rows:
        actions.append(f'wait for {row["time"] - previous} ps;')
        if row['op'] == 'inputs':
            actions.append(f'switches <= x"{row["value"]:02x}"; buttons <= std_logic_vector(to_unsigned({row["extra"]},5)); stimulus <= \'{row["extra"] & 1}\';')
        actions.append('observe <= not observe;')
        previous = row['time']
    return '''library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;
entity bench_tb is end;
architecture test of bench_tb is
  signal clk : std_logic := '0';
  signal reset_n : std_logic := '1';
  signal stimulus, pull_low, external_ff, cross_capture, stim_capture, sda_o, sda_oe, sda_read : std_logic := '0';
  signal sda_i : std_logic;
  signal bus_sda : std_logic := 'H';
  signal rom_data, addr, comb, captured, sync_count, leds : std_logic_vector(7 downto 0);
  signal switches : std_logic_vector(7 downto 0) := (others => '0');
  signal buttons : std_logic_vector(4 downto 0) := (others => '0');
  signal segments_lo, segments_hi : std_logic_vector(6 downto 0);
  signal observe : std_logic := '0';
  file samples : text open write_mode is "''' + str(output) + '''";
  procedure put(variable row : inout line; value : std_logic_vector) is
  begin
    assert not is_x(value) report "unexpected unknown in expected-known native bench observation" severity failure;
    write(row, string'(",")); write(row, to_integer(unsigned(value)));
  end procedure;
begin
  dut : entity work.native_bench port map (clk,reset_n,rom_data,external_ff,stimulus,sda_i,pull_low,
    switches,buttons,addr,comb,captured,cross_capture,stim_capture,sda_o,sda_oe,sda_read,sync_count,leds,segments_lo,segments_hi);
  clk <= not clk after 5000 ps;
  process begin reset_n <= '0'; wait for 2000 ps; reset_n <= '1'; wait; end process;
  rom_data <= std_logic_vector(to_unsigned((to_integer(unsigned(addr))*13+7) mod 256,8));
  process(clk,reset_n) begin
    if reset_n='0' then external_ff <= '0'; elsif rising_edge(clk) then external_ff <= addr(0); end if;
  end process;
  bus_sda <= 'H';
  bus_sda <= '0' when sda_oe='1' else 'Z';
  process begin
    bus_sda <= 'Z'; wait for 7 ps; bus_sda <= '0'; wait for 5 ps; bus_sda <= 'Z';
    wait for 5 ps; bus_sda <= '0'; wait for 5 ps; bus_sda <= 'Z'; wait;
  end process;
  sda_i <= to_x01(bus_sda);
  process begin
    ''' + '\n    '.join(actions) + '''
    wait for 1 ps; std.env.stop; wait;
  end process;
  -- A postponed observer executes after the normal delta cycles at this time.
  -- No guessed resolver-hop count is used as a publication boundary.
  postponed process(observe)
    variable row : line;
    variable telemetry : integer;
  begin
    if now=0 ps then
      write(row,string'("time_ps,switches,buttons,leds,segments_lo,segments_hi,addr,rom_data,comb,captured,external_ff,cross_capture,stim_capture,sync_count,sda,sda_read,sda_o,sda_oe,telemetry"));
    else
      write(row, integer(now/1 ps));
      put(row,switches); put(row,buttons); put(row,leds); put(row,segments_lo); put(row,segments_hi);
      put(row,addr); put(row,rom_data); put(row,comb); put(row,captured); put(row,std_logic_vector'(0=>external_ff));
      put(row,std_logic_vector'(0=>cross_capture)); put(row,std_logic_vector'(0=>stim_capture)); put(row,sync_count);
      put(row,std_logic_vector'(0=>sda_i)); put(row,std_logic_vector'(0=>sda_read));
      put(row,std_logic_vector'(0=>sda_o)); put(row,std_logic_vector'(0=>sda_oe));
      telemetry:=0;
      if now>=7 ps then telemetry:=telemetry+1; end if;
      if now>=12 ps then telemetry:=telemetry+1; end if;
      if now>=17 ps then telemetry:=telemetry+1; end if;
      if now>=22 ps then telemetry:=telemetry+1; end if;
      write(row,string'(",")); write(row,telemetry);
    end if;
    writeline(samples,row);
  end process;
end architecture;
'''


def values(path):
    with path.open() as stream:
        return [{k: int(v) for k, v in row.items()} for row in csv.DictReader(stream)]


def independent(rows, observed):
    # Expected results follow the declared board wiring and debounce intervals,
    # independently of both generated RTL and the native reference output.
    for row, value in zip(rows, observed, strict=True):
        assert value['time_ps'] == row['time']
        label = row['label']
        if label in ['initial-switches', 'switch-bit']:
            assert value['leds'] == row['value'], 'independent switch-to-LED expectation'
        elif label == 'short-pulse':
            assert value['sync_count'] == 0, 'short pulse must be filtered'
        elif label in ['first-press', 'held-press']:
            assert value['sync_count'] == 1, 'one debounced count for held press'
        elif label == 'second-press':
            assert value['sync_count'] == 2, 'second debounced press counted'
        elif label == 'display-switches':
            assert (value['segments_hi'], value['segments_lo']) == (0x77, 0x71), 'external hexadecimal AF segments'
        elif label == 'address-leds':
            assert value['addr'] == 32 and value['leds'] == 0x8f, 'address-select LED expectation'
        elif label == 'display-blank':
            assert value['segments_hi'] == value['segments_lo'] == 0, 'external panel blank control'
        elif label == 'open-drain-low':
            assert value['sda'] == value['sda_read'] == value['sda_o'] == 0 and value['sda_oe'] == 1, 'RTL open-drain pull low'
        elif label == 'open-drain-release':
            assert value['sda'] == value['sda_read'] == 1 and value['sda_oe'] == 0, 'release restores pull-up'
        elif label == 'final':
            assert value['leds'] == 0xa7 and value['telemetry'] == 4, 'final real board and C11 device state'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=['qualify', 'detect-broken'])
    parser.add_argument('--build', required=True, type=Path)
    args = parser.parse_args()
    build = args.build.resolve()
    out = build / 'bench_qualification' / args.mode
    out.mkdir(parents=True, exist_ok=True)
    rows = scenario()
    scenario_file = out / 'scenario.txt'
    scenario_file.write_text(''.join(f'{r["op"]} {r["value"]} {r["extra"]}\n' for r in rows))
    reference = out / 'native.csv'
    tb = out / 'bench_tb.vhd'
    tb.write_text(native_tb(rows, reference))
    ghdl = ghdl_identity()
    work = out / 'work'
    work.mkdir(exist_ok=True)
    sources = [ROOT / p for p in ['designs/vhdl/semantic_core.vhd', 'designs/vhdl/counter_debounce.vhd', 'designs/bench/native_bench.vhd']]
    run([ghdl['path'], '-a', '--std=08', f'--workdir={work}', *sources, tb], out / 'native-analyze.log')
    run([ghdl['path'], '-r', '--std=08', f'--workdir={work}', 'bench_tb', '--assert-level=error', '--stop-delta=1024'], out / 'native-run.log')
    expected = values(reference)
    independent(rows, expected)
    seeds = json.loads((ROOT / 'designs/bench/contracts.json').read_text())['random_seeds']
    profiles = [('zero', 0, 1), ('one', 1, 1)] + [('random', 2, seed) for seed in seeds]
    if args.mode == 'detect-broken':
        profiles = [('one', 1, 1)]
    results = []
    for label, mode, seed in profiles:
        env = dict(os.environ, VZLAB_INIT_MODE=str(mode), VZLAB_INIT_SEED=str(seed))
        observed = out / f'fast-{label}-{seed}.csv'
        model = build / ('vzlab_bench_broken.so' if args.mode == 'detect-broken' else 'vzlab_bench_native.so')
        run([build / 'vzlab-board-probe', build, scenario_file, observed, model], out / f'fast-{label}-{seed}.log', env)
        actual = values(observed)
        if args.mode == 'detect-broken':
            assert any(a['leds'] != b['leds'] for a, b in zip(actual, expected, strict=True)), 'broken LED design escaped native comparison'
            try:
                independent(rows, actual)
            except AssertionError as error:
                assert 'switch-to-LED' in str(error), str(error)
                results.append(dict(mode=label, seed=seed, defect_detected=str(error)))
            else:
                raise AssertionError('broken design escaped independent board expectations')
        else:
            assert actual == expected, next((str((i, a, b)) for i, (a, b) in enumerate(zip(actual, expected, strict=True)) if a != b), 'row count mismatch')
            independent(rows, actual)
            results.append(dict(mode=label, seed=seed, compared=len(actual) * len(actual[0]), sha256=hashlib.sha256(observed.read_bytes()).hexdigest()))
    record = dict(status='defect-detected' if args.mode == 'detect-broken' else 'finite-fixture-qualified',
                  ghdl=ghdl, sources={str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in sources},
                  observation=dict(roles='expected-known', sampling='native postponed observer; settled worker acknowledgements/snapshots',
                                   restrictions='binary controls; explicitly reset state; no native edge-coincident input certification',
                                   first_ps=1, last_ps=rows[-1]['time']), runs=results)
    (out / 'result.json').write_text(json.dumps(record, indent=2) + '\n')
    print('PASS', args.mode, len(profiles), 'initialization runs;', sum(r.get('compared', 0) for r in results), 'production-path signal comparisons')


if __name__ == '__main__':
    main()
