#!/usr/bin/env python3
"""Pinned VHDL fixture ingestion, native reference, seeded qualification and evidence."""
import argparse
import csv
from datetime import datetime
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET
from zoneinfo import ZoneInfo

from vhdl_compare import ComparisonFailure, compare, samples
from vhdl_attempt import attempt
from vhdl_provenance import (ghdl_identity, generation_commands, reviewed_sources,
                             verify_build, atomic_json)

ROOT = Path(__file__).resolve().parents[1]
GHDL = ROOT / '.deps/install/ghdl/bin/ghdl'
REGISTRY = ROOT / 'designs/vhdl/contracts.json'
WIDTHS = dict(addr=8, rom_data=8, comb=8, captured=8, external_ff=1, cross_capture=1,
              stim_capture=1, reset_n=1, sync_count=8, sda=1, sda_read=1, sda_o=1, sda_oe=1, drive=1)


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write(path, text):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def run(command, directory, name, timeout=20):
    return execute(command, directory, name, timeout).stdout


def execute(command, directory, name, timeout=20, expected_returncode=0):
    header = '$ ' + ' '.join(map(str, command)) + '\n'
    try:
        result = subprocess.run(list(map(str, command)), cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired as error:
        def decoded(value):
            return value.decode(errors='replace') if isinstance(value, bytes) else value or ''
        diagnostic = f'{name} timed out after {timeout} seconds'
        write(directory / (name + '.log'), header + decoded(error.stdout) + decoded(error.stderr) + '\n' + diagnostic + '\n')
        raise RuntimeError(diagnostic) from error
    except OSError as error:
        write(directory / (name + '.log'), header + f'{name} could not start: {error}\n')
        raise RuntimeError(f'{name} could not start: {error}') from error
    write(directory / (name + '.log'), header + result.stdout + result.stderr)
    if result.returncode != expected_returncode:
        raise RuntimeError(f'{name} failed ({result.returncode}): {result.stderr[-2500:]}')
    return result


def registry():
    data = json.loads(REGISTRY.read_text())
    seeds = data.get('random_seeds', [])
    if len(seeds) < 16 or len(set(seeds)) != len(seeds) or any(type(s) is not int or not 0 < s <= 2**31-1 for s in seeds):
        raise RuntimeError('qualification requires at least 16 distinct recorded positive int32 random seeds')
    return data


def version():
    return ghdl_identity()['version']


def source_reviews(spec):
    return reviewed_sources(spec)


def ast_audit(spec, directory):
    reviews = source_reviews(spec)
    ast_work = directory / 'ast-work'
    ast_work.mkdir(parents=True, exist_ok=True)
    text = run([GHDL, 'file-to-xml', '--std=08', f'--workdir={ast_work}', *[ROOT / s for s in spec['sources']]], directory, 'ast')
    # Full front-end tree retained in the build directory; report only project nodes.
    write(directory / 'frontend.xml', text)
    tree = ET.fromstring(text)
    report = {'sources': {}, 'diagnostics': [], 'frontend_sha256': digest(directory / 'frontend.xml')}
    for source, review in reviews.items():
        declarations = {}
        for node in tree.iter():
            filename = node.get('file', '')
            if not filename or Path(filename).resolve() != (ROOT / source).resolve():
                continue
            kind = node.get('kind')
            if kind == 'signal_declaration':
                declarations[node.get('identifier')] = dict(line=int(node.get('line')), explicit_initializer=node.find('default_value') is not None)
            if kind == 'interface_signal_declaration' and node.get('mode') == 'inout':
                report['diagnostics'].append(f'{source}:{node.get("line")}: top-level inout unsupported; use explicit input/output/enable triples')
            if kind in ['equality_operator', 'inequality_operator', 'match_equality_operator', 'match_inequality_operator']:
                literals = []
                for child in node.iter():
                    if child.get('kind') == 'string_literal8':
                        value = child.find('string8_id')
                        if value is not None: literals.append(value.get('content', ''))
                    elif child.get('kind') == 'character_literal':
                        literals.append(child.get('identifier', '').strip("'"))
                if any(any(c in 'UXWZ-' for c in v.upper()) for v in literals):
                    report['diagnostics'].append(f'{source}:{node.get("line")}: metavalue comparison unsupported in binary fast profile: {literals}')
        if set(declarations) != set(review['signals']):
            raise RuntimeError(f'AST/state review inventory mismatch: {source}: {sorted(declarations)}')
        for signal, policy in review['signals'].items():
            if policy == 'explicit-init' and not declarations[signal]['explicit_initializer']:
                raise RuntimeError(f'expected explicit initializer absent in GHDL AST: {source}:{signal}')
            if policy.startswith('unsupported'):
                report['diagnostics'].append(f'{source}:{declarations[signal]["line"]}: {signal}: {policy}; native defaults do not qualify binary/board startup')
        report['sources'][source] = dict(sha256=review['sha256'], declarations=declarations, reviewed_policies=review['signals'], registered_outputs=review.get('registered_outputs', []))
    write(directory / 'audit.json', json.dumps(report, indent=2) + '\n')
    return report


def prepare(model, directory):
    spec = registry()['models'][model]
    directory.mkdir(parents=True, exist_ok=True)
    native_tool = ghdl_identity()
    tool_version = native_tool['version']
    command_a, command_s = generation_commands(spec, directory)
    expected_commands = [list(map(str, command_a)), list(map(str, command_s))]
    expected_sources = {s: digest(ROOT / s) for s in spec['sources']}
    contract_hash = digest(REGISTRY)
    expected_status = 'negative-control-only' if spec.get('negative_control') else 'candidate-not-yet-qualified'

    # Warm-reconfigure fast path: verify existing outputs before re-invoking GHDL.
    prov_path = directory / 'provenance.json'
    model_v = directory / 'model.v'
    audit_path = directory / 'audit.json'
    xml_path = directory / 'frontend.xml'
    if prov_path.is_file() and model_v.is_file() and audit_path.is_file() and xml_path.is_file():
        try:
            existing = json.loads(prov_path.read_text())
            if (
                existing.get('model') == model
                and existing.get('status') == expected_status
                and existing.get('top') == spec['top']
                and existing.get('sources') == expected_sources
                and existing.get('ghdl_tool') == native_tool
                and existing.get('commands') == expected_commands
                and existing.get('generics') == spec.get('generics', {})
                and existing.get('contract_sha256') == contract_hash
                and existing.get('netlist_sha256') == digest(model_v)
                and existing.get('audit_sha256') == digest(audit_path)
            ):
                audit_existing = json.loads(audit_path.read_text())
                if audit_existing.get('frontend_sha256') == digest(xml_path):
                    if audit_existing.get('diagnostics') and not spec.get('negative_control', False):
                        raise RuntimeError('unsupported assumptions: ' + '; '.join(audit_existing['diagnostics']))
                    return existing
        except (OSError, json.JSONDecodeError, KeyError, TypeError):
            pass

    audit = ast_audit(spec, directory)
    if audit['diagnostics'] and not spec.get('negative_control', False):
        raise RuntimeError('unsupported assumptions: ' + '; '.join(audit['diagnostics']))
    work = directory / 'synthesis-work'
    work.mkdir(exist_ok=True)
    run(command_a, directory, 'analyze')
    netlist = run(command_s, directory, 'synthesize')
    write(directory / 'model.v', netlist)
    provenance = dict(model=model, status=expected_status,
                      top=spec['top'], sources=expected_sources,
                      ghdl=tool_version, ghdl_tool=native_tool, ghdl_lock=native_tool['lock'],
                      commands=expected_commands, generics=spec.get('generics', {}),
                      netlist_sha256=digest(directory / 'model.v'), audit_sha256=digest(directory / 'audit.json'),
                      contract_sha256=contract_hash)
    write(directory / 'provenance.json', json.dumps(provenance, indent=2) + '\n')
    return provenance


def scenario(case):
    spec = registry()['cases'][case]
    observations = sorted(set(spec['observations']))
    if not observations or observations[0] < 1:
        raise RuntimeError('observations must start after unpublished t=0 setup')
    for time, target, value in spec['drives']:
        if type(time) is not int or time < 1 or time > observations[-1] or time % 5 == 0:
            raise RuntimeError(f'native reference contract requires positive, non-edge external timestamps: {time} ps; both rising and falling edges are excluded')
        if target not in ['stimulus', 'pull_low', 'external_sda', 'reset_n'] or value not in ['0', '1', 'X', 'Z']:
            raise RuntimeError('unsupported external input batch')
    return spec, observations


def scenario_csv(case, directory):
    spec, observations = scenario(case)
    path = directory / 'scenario.csv'
    with path.open('w', newline='') as stream:
        out = csv.writer(stream, lineterminator='\n')
        out.writerows([['config', 'half_period_ps', 5], ['config', 'reset_release_ps', 2]])
        out.writerows([['drive', time, target, value] for time, target, value in spec['drives']])
        out.writerows([['observe', time, 'settled'] for time in observations])
    return path


def native_testbench(case, output):
    spec, observations = scenario(case)
    model = registry()['models'][spec['reference_model']]
    end = observations[-1]
    # Inputs and clock are native VHDL signal assignments. A postponed monitor
    # publishes only after normal delta activity at the timestamp has quiesced.
    generics = ', '.join(f'{k} => {str(v).lower()}' for k, v in model.get('generics', {}).items())
    generic_map = f'generic map ({generics})' if generics else ''
    signals = [s for s in WIDTHS if s not in ['drive', 'sda']]
    ports = 'clk, reset_n, rom_data, external_ff, stimulus, sda, pull_low, addr, comb, captured, cross_capture, stim_capture, sda_o, sda_oe, sda_read, sync_count'
    rows = []
    for signal in WIDTHS:
        expression = "std_logic_vector'(0 => contribution)" if signal == 'drive' else f"std_logic_vector'(0 => {signal})" if WIDTHS[signal] == 1 else signal
        rows.append(f'    write(row, string\'(\",\")); write(row, to_string({expression}));')
    actions = {t: [] for t in sorted(set([2] + [x[0] for x in spec['drives']] + observations))}
    actions[2].append("reset_n <= '1';")
    targets = {'external_sda': 'external_drive'}
    for time, target, value in spec['drives']:
        actions[time].append(f"{targets.get(target,target)} <= '{value}';")
    for t in observations:
        actions[t].append('sample_request <= not sample_request;')
    body = ["wait for 0 ns; reset_n <= '0';"]
    previous = 0
    for time, statements in actions.items():
        body.append(f'wait for {time-previous} ps; ' + ' '.join(statements))
        previous = time
    body.append('wait for 1 ps; std.env.stop; wait;')
    return f'''library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;
entity native_tb is end;
architecture reference of native_tb is
  signal clk : std_logic := '0'; signal reset_n : std_logic := '1';
  signal stimulus, pull_low : std_logic := '0';
  signal addr, comb, captured, sync_count : std_logic_vector(7 downto 0);
  signal rom_data : std_logic_vector(7 downto 0);
  signal external_ff : std_logic := '0';
  signal cross_capture, stim_capture, sda_o, sda_oe, sda_read : std_logic;
  signal sda, contribution : std_logic; signal external_drive : std_logic := 'Z';
  signal sample_request : std_logic := '0';
  type times_t is array(natural range <>) of time;
  constant observation_times : times_t := ({', '.join(str(t)+' ps' for t in observations)});
  file result_file : text open write_mode is "{output}";
begin
  dut : entity work.{model['top']} {generic_map} port map ({ports});
  clock_source : process begin wait for 5 ps; clk <= not clk; end process;
  external_rom : process(addr) begin
    if is_x(addr) then rom_data <= (others => 'X');
    else rom_data <= std_logic_vector(to_unsigned((to_integer(unsigned(addr))*13+7) mod 256, 8)); end if;
  end process;
  external_flop : process(clk, reset_n) begin
    if reset_n = '0' then external_ff <= '0';
    elsif rising_edge(clk) then external_ff <= addr(0); end if;
  end process;
  contribution <= sda_o when sda_oe='1' else 'Z' when sda_oe='0' else 'X';
  sda <= 'H'; sda <= contribution; sda <= external_drive;
  driver : process begin
    {' '.join(body)}
  end process;
  monitor : postponed process(clk, reset_n, rom_data, external_ff, stimulus, pull_low, sda, addr, comb, captured, cross_capture, stim_capture, sync_count, sda_o, sda_oe, sda_read, contribution, sample_request)
    variable row : line; variable selected : boolean;
    variable header_written : boolean := false;
  begin
    selected := false;
    for i in observation_times'range loop if now = observation_times(i) then selected := true; end if; end loop;
    if selected then
      if not header_written then
        write(row, string'("time_ps,{','.join(WIDTHS)}")); writeline(result_file, row); header_written := true;
      end if;
      write(row, integer(now / 1 ps));
{chr(10).join(rows)}
      writeline(result_file, row);
    end if;
  end process;
end architecture;
'''


def reference(case, directory):
    native_tool = ghdl_identity()
    atomic_json(directory / 'reference-tool.json', native_tool)
    spec, observations = scenario(case)
    model = registry()['models'][spec['reference_model']]
    source_reviews(model)
    work = directory / 'reference-work'
    work.mkdir(parents=True, exist_ok=True)
    output = directory / 'reference.csv'
    tb = directory / 'native_tb.vhd'
    write(tb, native_testbench(case, output))
    run([GHDL, '-a', '--std=08', f'--workdir={work}', *[ROOT / s for s in model['sources']], tb], directory, 'reference-analyze')
    run([GHDL, '-e', '--std=08', f'--workdir={work}', 'native_tb'], directory, 'reference-elaborate')
    run([GHDL, '-r', '--std=08', f'--workdir={work}', 'native_tb', '--assert-level=error', '--stop-delta=4096', f'--stop-time={observations[-1]+2}ps'], directory, 'reference-run')
    if native_tool != ghdl_identity():
        raise RuntimeError('native reference tool changed during the attempt')
    return output


def contract(case):
    spec, observations = scenario(case)
    overrides = spec.get('roles', {})
    return {name: dict(width=width, normalize_lh=name in ['sda', 'sda_read'],
                      windows=[dict(start_ps=0, end_ps=0, role='dont_care'),
                               dict(start_ps=1, end_ps=observations[-1], role=overrides.get(name, 'drive' if name == 'drive' else 'expected_known'))])
            for name, width in WIDTHS.items()}


def qualify(case, model, build, output, negative=False):
    with attempt(output / f'{case}--{model}', case=case, model=model) as (directory, published):
        result = qualify_attempt(case, model, build, directory, negative)
        published.update(result)
    print(f'PASS {case}/{model}: {len(result["runs"])} startup runs, {result["observations"]} boundaries each; {result["rejected_runs"]} rejected; {result["status"]}')
    return result


def qualify_attempt(case, model, build, directory, negative):
    verified = {name: verify_build(name, build) for name in [model, 'runner']}
    provenance = verified[model]['provenance']
    if not negative and provenance['status'] != 'candidate-not-yet-qualified':
        raise RuntimeError('negative-only artifact cannot receive qualification')
    atomic_json(directory / 'verified-build.json', verified)
    spec, observations = scenario(case)
    ref = reference(case, directory)
    schedule = scenario_csv(case, directory)
    policy = contract(case)
    write(directory / 'observation-contract.json', json.dumps(policy, indent=2) + '\n')
    expected_checks = spec.get('expected', [])
    reference_rows = samples(ref)
    for time, signal, value in expected_checks:
        if reference_rows[time][signal] != value:
            raise RuntimeError(f'native reference violates independent expectation: {time} {signal} {value}')
    runs = []
    for mode, seed in [('zero', 1), ('one', 1)] + [('random', seed) for seed in registry()['random_seeds']]:
        name = f'{mode}-{seed}'
        actual = directory / f'fast-{name}.csv'
        command = [build / 'vzlab-vhdl-runner', '--model', build / f'vzlab_vhdl_{model}.so', '--scenario', schedule,
                   '--output', actual, '--init', mode, '--seed', seed]
        run(command, directory, f'fast-{name}')
        diagnostic = None
        try:
            compared = compare(ref, actual, policy, observations)
        except ComparisonFailure as e:
            compared, diagnostic = 0, str(e)
        runs.append(dict(mode=mode, seed=seed, matched=diagnostic is None, compared=compared, diagnostic=diagnostic,
                         first_observation=samples(actual)[observations[0]],
                         actual_sha256=digest(actual)))
    rejected = sum(not r['matched'] for r in runs)
    if negative:
        if rejected == 0: raise RuntimeError(f'comparator failed to detect deliberately broken model: {model}')
        expected = registry()['defects'][model]['diagnostic_contains']
        if any(expected not in r['diagnostic'] for r in runs if r['diagnostic']):
            raise RuntimeError(f'unexpected rejection for {model}; expected {expected}')
        if model == 'bad_initializer':
            startup = [r['first_observation']['sync_count'] for r in runs]
            if startup[:2] != ['00000000', '11111111'] or len(set(startup[2:])) < 2:
                raise RuntimeError('initialization controls did not actually exercise zero/one/random startup')
    elif rejected:
        raise RuntimeError(f'{case} qualification failed: {[r for r in runs if not r["matched"]][:2]}')
    # Also compare the second construction order using a hostile initialization.
    if not negative:
        actual = directory / 'fast-devices-first.csv'
        run([build / 'vzlab-vhdl-runner', '--model', build / f'vzlab_vhdl_{model}.so', '--scenario', schedule,
             '--output', actual, '--init', 'one', '--seed', 1, '--devices-first'], directory, 'fast-devices-first')
        compare(ref, actual, policy, observations)
        if actual.read_bytes() != (directory / 'fast-one-1.csv').read_bytes():
            raise RuntimeError('construction order changed VHDL settled observations')
    # Recheck before publication as well as before simulation: a build must not
    # change while its reference or seeded workers are running.
    if verified != {name: verify_build(name, build) for name in [model, 'runner']}:
        raise RuntimeError('verified build changed during qualification')
    result = dict(case=case, model=model, status='defect-detected' if negative else 'fixture-qualified',
                  timestamp=datetime.now(ZoneInfo('Europe/Berlin')).isoformat(), reference_sha256=digest(ref),
                  observation_contract=policy, observations=len(observations), rejected_runs=rejected,
                  runs=runs, netlist_provenance=provenance, reference_model=spec['reference_model'],
                  native_reference_tool=json.loads((directory / 'reference-tool.json').read_text()),
                  build_record_ids={name: value['record']['record_id'] for name, value in verified.items()},
                  scenario_sha256=digest(schedule), construction_order_checked=not negative)
    result.update(model_dso_sha256=digest(build / f'vzlab_vhdl_{model}.so'), runner_sha256=digest(build / 'vzlab-vhdl-runner'),
                  native_tb_sha256=digest(directory / 'native_tb.vhd'))
    return result


def contention(build, output):
    with attempt(output / 'open-drain-contention', case='contention', model='core') as (directory, published):
        published.update(contention_attempt(build, directory))
    print('PASS native VHDL contention resolves X; binary fast model faults before publication')


def contention_attempt(build, directory):
    verified = {name: verify_build(name, build) for name in ['core', 'runner']}
    atomic_json(directory / 'verified-build.json', verified)
    ref = reference('contention', directory)
    rows = samples(ref)
    if rows[7]['sda'] != 'X' or rows[7]['sda_read'] != 'X' or rows[7]['drive'] != '0':
        raise RuntimeError('native contention was not visible on the resolved pin')
    schedule = scenario_csv('contention', directory)
    actual = directory / 'fast.csv'
    command = [str(build / 'vzlab-vhdl-runner'), '--model', str(build / 'vzlab_vhdl_core.so'),
               '--scenario', str(schedule), '--output', str(actual), '--init', 'one', '--seed', '1']
    result = execute(command, directory, 'fast', timeout=10, expected_returncode=1)
    diagnostic = result.stdout + result.stderr
    if result.returncode != 1 or 'binary RTL input sda received X at 7 ps' not in diagnostic:
        raise RuntimeError('binary boundary failed to reject real VHDL open-drain contention')
    if set(samples(actual)) != {1, 6}:
        raise RuntimeError('fast path published an unsettled/contended observation')
    if verified != {name: verify_build(name, build) for name in ['core', 'runner']}:
        raise RuntimeError('verified build changed during contention check')
    return dict(status='expected-contention-and-binary-boundary-fault',
          reference_contended_row=rows[7], diagnostic=diagnostic, reference_sha256=digest(ref), actual_sha256=digest(actual),
          native_reference_tool=json.loads((directory / 'reference-tool.json').read_text()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('prepare'); p.add_argument('--model', required=True); p.add_argument('--output', type=Path, required=True)
    p = sub.add_parser('qualify'); p.add_argument('--case', required=True); p.add_argument('--model', required=True)
    p.add_argument('--build', type=Path, required=True); p.add_argument('--output', type=Path, required=True); p.add_argument('--negative', action='store_true')
    p = sub.add_parser('contention'); p.add_argument('--build', type=Path, required=True); p.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.command == 'prepare': prepare(args.model, args.output.resolve())
    elif args.command == 'qualify': qualify(args.case, args.model, args.build.resolve(), args.output.resolve(), args.negative)
    elif args.command == 'contention': contention(args.build.resolve(), args.output.resolve())


if __name__ == '__main__':
    try: main()
    except Exception as e:
        print(f'VHDL pipeline: {e}', file=sys.stderr)
        sys.exit(1)
