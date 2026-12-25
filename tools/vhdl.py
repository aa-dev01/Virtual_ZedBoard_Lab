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

from vhdl_attempt import attempt
from vhdl_compare import ComparisonFailure, compare, samples
from vhdl_provenance import atomic_json, generation_commands, ghdl_identity, reviewed_sources, verify_build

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
        res = subprocess.run(list(map(str, command)), cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired as err:
        dec = lambda v: v.decode(errors='replace') if isinstance(v, bytes) else v or ''
        diag = f'{name} timed out after {timeout} seconds'
        write(directory / f'{name}.log', header + dec(err.stdout) + dec(err.stderr) + '\n' + diag + '\n')
        raise RuntimeError(diag) from err
    except OSError as err:
        write(directory / f'{name}.log', header + f'{name} could not start: {err}\n')
        raise RuntimeError(f'{name} could not start: {err}') from err
    write(directory / f'{name}.log', header + res.stdout + res.stderr)
    if res.returncode != expected_returncode:
        raise RuntimeError(f'{name} failed ({res.returncode}): {res.stderr[-2500:]}')
    return res


def registry():
    data = json.loads(REGISTRY.read_text())
    seeds = data.get('random_seeds', [])
    if len(seeds) < 16 or len(set(seeds)) != len(seeds) or any(type(s) is not int or not 0 < s <= 2**31 - 1 for s in seeds):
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
    write(directory / 'frontend.xml', text)
    tree = ET.fromstring(text)
    report = {'sources': {}, 'diagnostics': [], 'frontend_sha256': digest(directory / 'frontend.xml')}
    eq_ops = ('equality_operator', 'inequality_operator', 'match_equality_operator', 'match_inequality_operator')
    for source, review in reviews.items():
        decls, resolved = {}, (ROOT / source).resolve()
        for node in tree.iter():
            fn = node.get('file', '')
            if not fn or Path(fn).resolve() != resolved:
                continue
            kind = node.get('kind')
            if kind == 'signal_declaration':
                decls[node.get('identifier')] = dict(line=int(node.get('line')), explicit_initializer=node.find('default_value') is not None)
            elif kind == 'interface_signal_declaration' and node.get('mode') == 'inout':
                report['diagnostics'].append(f'{source}:{node.get("line")}: top-level inout unsupported; use explicit input/output/enable triples')
            elif kind in eq_ops:
                lits = []
                for c in node.iter():
                    if c.get('kind') == 'string_literal8' and (v := c.find('string8_id')) is not None:
                        lits.append(v.get('content', ''))
                    elif c.get('kind') == 'character_literal':
                        lits.append(c.get('identifier', '').strip("'"))
                if any(any(ch in 'UXWZ-' for ch in v.upper()) for v in lits):
                    report['diagnostics'].append(f'{source}:{node.get("line")}: metavalue comparison unsupported in binary fast profile: {lits}')
        if set(decls) != set(review['signals']):
            raise RuntimeError(f'AST/state review inventory mismatch: {source}: {sorted(decls)}')
        for sig, pol in review['signals'].items():
            if pol == 'explicit-init' and not decls[sig]['explicit_initializer']:
                raise RuntimeError(f'expected explicit initializer absent in GHDL AST: {source}:{sig}')
            if pol.startswith('unsupported'):
                report['diagnostics'].append(f'{source}:{decls[sig]["line"]}: {sig}: {pol}; native defaults do not qualify binary/board startup')
        report['sources'][source] = dict(sha256=review['sha256'], declarations=decls, reviewed_policies=review['signals'],
                                         registered_outputs=review.get('registered_outputs', []))
    write(directory / 'audit.json', json.dumps(report, indent=2) + '\n')
    return report


def prepare(model, directory, *, reg=None, native_tool=None, contract_hash=None):
    reg = registry() if reg is None else reg
    spec = reg['models'][model]
    directory.mkdir(parents=True, exist_ok=True)
    native_tool = ghdl_identity() if native_tool is None else native_tool
    cmd_a, cmd_s = generation_commands(spec, directory)
    expected_cmds = [list(map(str, cmd_a)), list(map(str, cmd_s))]
    expected_srcs = {s: digest(ROOT / s) for s in spec['sources']}
    contract_hash = digest(REGISTRY) if contract_hash is None else contract_hash
    expected_status = 'negative-control-only' if spec.get('negative_control') else 'candidate-not-yet-qualified'

    prov_path, model_v, audit_path, xml_path = (directory / n for n in ('provenance.json', 'model.v', 'audit.json', 'frontend.xml'))
    if all(p.is_file() for p in (prov_path, model_v, audit_path, xml_path)):
        try:
            ex = json.loads(prov_path.read_text())
            if (ex.get('model') == model and ex.get('status') == expected_status and ex.get('top') == spec['top']
                    and ex.get('sources') == expected_srcs and ex.get('ghdl_tool') == native_tool
                    and ex.get('commands') == expected_cmds and ex.get('generics') == spec.get('generics', {})
                    and ex.get('contract_sha256') == contract_hash and ex.get('netlist_sha256') == digest(model_v)
                    and ex.get('audit_sha256') == digest(audit_path)):
                audit_ex = json.loads(audit_path.read_text())
                if audit_ex.get('frontend_sha256') == digest(xml_path):
                    if audit_ex.get('diagnostics') and not spec.get('negative_control', False):
                        raise RuntimeError('unsupported assumptions: ' + '; '.join(audit_ex['diagnostics']))
                    return ex
        except (OSError, json.JSONDecodeError, KeyError, TypeError):
            pass

    audit = ast_audit(spec, directory)
    if audit['diagnostics'] and not spec.get('negative_control', False):
        raise RuntimeError('unsupported assumptions: ' + '; '.join(audit['diagnostics']))
    (directory / 'synthesis-work').mkdir(exist_ok=True)
    run(cmd_a, directory, 'analyze')
    write(model_v, run(cmd_s, directory, 'synthesize'))
    prov = dict(
        model=model, status=expected_status, top=spec['top'], sources=expected_srcs,
        ghdl=native_tool['version'], ghdl_tool=native_tool, ghdl_lock=native_tool['lock'],
        commands=expected_cmds, generics=spec.get('generics', {}),
        netlist_sha256=digest(model_v), audit_sha256=digest(audit_path), contract_sha256=contract_hash,
    )
    write(prov_path, json.dumps(prov, indent=2) + '\n')
    return prov


def scenario(case):
    spec = registry()['cases'][case]
    obs = sorted(set(spec['observations']))
    if not obs or obs[0] < 1:
        raise RuntimeError('observations must start after unpublished t=0 setup')
    for t, target, value in spec['drives']:
        if type(t) is not int or t < 1 or t > obs[-1] or t % 5 == 0:
            raise RuntimeError(f'native reference contract requires positive, non-edge external timestamps: {t} ps; both rising and falling edges are excluded')
        if target not in ('stimulus', 'pull_low', 'external_sda', 'reset_n') or value not in ('0', '1', 'X', 'Z'):
            raise RuntimeError('unsupported external input batch')
    return spec, obs


def scenario_csv(case, directory):
    spec, obs = scenario(case)
    path = directory / 'scenario.csv'
    with path.open('w', newline='') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerows([['config', 'half_period_ps', 5], ['config', 'reset_release_ps', 2],
                     *(['drive', t, tgt, val] for t, tgt, val in spec['drives']),
                     *(['observe', t, 'settled'] for t in obs)])
    return path


def native_testbench(case, output):
    spec, obs = scenario(case)
    model = registry()['models'][spec['reference_model']]
    generics = ', '.join(f'{k} => {str(v).lower()}' for k, v in model.get('generics', {}).items())
    gmap = f'generic map ({generics})' if generics else ''
    ports = 'clk, reset_n, rom_data, external_ff, stimulus, sda, pull_low, addr, comb, captured, cross_capture, stim_capture, sda_o, sda_oe, sda_read, sync_count'
    rows = [
        f'    write(row, string\'(",")); write(row, to_string({"std_logic_vector\'(0 => contribution)" if s == "drive" else f"std_logic_vector\'(0 => {s})" if w == 1 else s}));'
        for s, w in WIDTHS.items()
    ]
    actions = {t: [] for t in sorted({2, *(x[0] for x in spec['drives']), *obs})}
    actions[2].append("reset_n <= '1';")
    for t, tgt, val in spec['drives']:
        actions[t].append(f"{'external_drive' if tgt == 'external_sda' else tgt} <= '{val}';")
    for t in obs:
        actions[t].append('sample_request <= not sample_request;')
    body, prev = ["wait for 0 ns; reset_n <= '0';"], 0
    for t, stmts in actions.items():
        body.append(f'wait for {t - prev} ps; ' + ' '.join(stmts))
        prev = t
    body.append('wait for 1 ps; std.env.stop; wait;')
    return f'''library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;
entity native_tb is end;
architecture reference of native_tb is
  signal clk : std_logic := '0'; signal reset_n : std_logic := '1';
  signal stimulus, pull_low : std_logic := '0';
  signal addr, comb, captured, sync_count, rom_data : std_logic_vector(7 downto 0);
  signal external_ff, sample_request : std_logic := '0';
  signal cross_capture, stim_capture, sda_o, sda_oe, sda_read, sda, contribution : std_logic;
  signal external_drive : std_logic := 'Z';
  type times_t is array(natural range <>) of time;
  constant observation_times : times_t := ({', '.join(f'{t} ps' for t in obs)});
  file result_file : text open write_mode is "{output}";
begin
  dut : entity work.{model['top']} {gmap} port map ({ports});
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
  driver : process begin {' '.join(body)} end process;
  monitor : postponed process(clk, reset_n, rom_data, external_ff, stimulus, pull_low, sda, addr, comb, captured, cross_capture, stim_capture, sync_count, sda_o, sda_oe, sda_read, contribution, sample_request)
    variable row : line; variable selected : boolean; variable header_written : boolean := false;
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
    spec, obs = scenario(case)
    model = registry()['models'][spec['reference_model']]
    source_reviews(model)
    work = directory / 'reference-work'
    work.mkdir(parents=True, exist_ok=True)
    output, tb = directory / 'reference.csv', directory / 'native_tb.vhd'
    write(tb, native_testbench(case, output))
    run([GHDL, '-a', '--std=08', f'--workdir={work}', *[ROOT / s for s in model['sources']], tb], directory, 'reference-analyze')
    run([GHDL, '-e', '--std=08', f'--workdir={work}', 'native_tb'], directory, 'reference-elaborate')
    run([GHDL, '-r', '--std=08', f'--workdir={work}', 'native_tb', '--assert-level=error', '--stop-delta=4096', f'--stop-time={obs[-1] + 2}ps'], directory, 'reference-run')
    if native_tool != ghdl_identity():
        raise RuntimeError('native reference tool changed during the attempt')
    return output


def contract(case):
    spec, obs = scenario(case)
    ov = spec.get('roles', {})
    return {name: dict(width=w, normalize_lh=name in ('sda', 'sda_read'),
                       windows=[dict(start_ps=0, end_ps=0, role='dont_care'),
                                dict(start_ps=1, end_ps=obs[-1], role=ov.get(name, 'drive' if name == 'drive' else 'expected_known'))])
            for name, w in WIDTHS.items()}


def qualify(case, model, build, output, negative=False):
    with attempt(output / f'{case}--{model}', case=case, model=model) as (directory, published):
        res = qualify_attempt(case, model, build, directory, negative)
        published.update(res)
    print(f'PASS {case}/{model}: {len(res["runs"])} startup runs, {res["observations"]} boundaries each; {res["rejected_runs"]} rejected; {res["status"]}')
    return res


def qualify_attempt(case, model, build, directory, negative):
    verified = {n: verify_build(n, build) for n in (model, 'runner')}
    prov = verified[model]['provenance']
    if not negative and prov['status'] != 'candidate-not-yet-qualified':
        raise RuntimeError('negative-only artifact cannot receive qualification')
    atomic_json(directory / 'verified-build.json', verified)
    spec, obs = scenario(case)
    ref, sched, policy = reference(case, directory), scenario_csv(case, directory), contract(case)
    write(directory / 'observation-contract.json', json.dumps(policy, indent=2) + '\n')
    ref_rows = samples(ref)
    for t, sig, val in spec.get('expected', []):
        if ref_rows[t][sig] != val:
            raise RuntimeError(f'native reference violates independent expectation: {t} {sig} {val}')
    runs = []
    for mode, seed in [('zero', 1), ('one', 1)] + [('random', s) for s in registry()['random_seeds']]:
        name = f'{mode}-{seed}'
        actual = directory / f'fast-{name}.csv'
        run([build / 'vzlab-vhdl-runner', '--model', build / f'vzlab_vhdl_{model}.so', '--scenario', sched,
             '--output', actual, '--init', mode, '--seed', seed], directory, f'fast-{name}')
        diag = None
        try:
            compared = compare(ref, actual, policy, obs)
        except ComparisonFailure as e:
            compared, diag = 0, str(e)
        runs.append(dict(mode=mode, seed=seed, matched=diag is None, compared=compared, diagnostic=diag,
                         first_observation=samples(actual)[obs[0]], actual_sha256=digest(actual)))
    rejected = sum(not r['matched'] for r in runs)
    if negative:
        if not rejected:
            raise RuntimeError(f'comparator failed to detect deliberately broken model: {model}')
        exp = registry()['defects'][model]['diagnostic_contains']
        if any(exp not in r['diagnostic'] for r in runs if r['diagnostic']):
            raise RuntimeError(f'unexpected rejection for {model}; expected {exp}')
        if model == 'bad_initializer':
            startup = [r['first_observation']['sync_count'] for r in runs]
            if startup[:2] != ['00000000', '11111111'] or len(set(startup[2:])) < 2:
                raise RuntimeError('initialization controls did not actually exercise zero/one/random startup')
    elif rejected:
        raise RuntimeError(f'{case} qualification failed: {[r for r in runs if not r["matched"]][:2]}')
    if not negative:
        actual = directory / 'fast-devices-first.csv'
        run([build / 'vzlab-vhdl-runner', '--model', build / f'vzlab_vhdl_{model}.so', '--scenario', sched,
             '--output', actual, '--init', 'one', '--seed', 1, '--devices-first'], directory, 'fast-devices-first')
        compare(ref, actual, policy, obs)
        if actual.read_bytes() != (directory / 'fast-one-1.csv').read_bytes():
            raise RuntimeError('construction order changed VHDL settled observations')
    if verified != {n: verify_build(n, build) for n in (model, 'runner')}:
        raise RuntimeError('verified build changed during qualification')
    return dict(
        case=case, model=model, status='defect-detected' if negative else 'fixture-qualified',
        timestamp=datetime.now(ZoneInfo('Europe/Berlin')).isoformat(), reference_sha256=digest(ref),
        observation_contract=policy, observations=len(obs), rejected_runs=rejected, runs=runs,
        netlist_provenance=prov, reference_model=spec['reference_model'],
        native_reference_tool=json.loads((directory / 'reference-tool.json').read_text()),
        build_record_ids={n: v['record']['record_id'] for n, v in verified.items()},
        scenario_sha256=digest(sched), construction_order_checked=not negative,
        model_dso_sha256=digest(build / f'vzlab_vhdl_{model}.so'),
        runner_sha256=digest(build / 'vzlab-vhdl-runner'), native_tb_sha256=digest(directory / 'native_tb.vhd'),
    )


def contention(build, output):
    with attempt(output / 'open-drain-contention', case='contention', model='core') as (directory, published):
        published.update(contention_attempt(build, directory))
    print('PASS native VHDL contention resolves X; binary fast model faults before publication')


def contention_attempt(build, directory):
    verified = {n: verify_build(n, build) for n in ('core', 'runner')}
    atomic_json(directory / 'verified-build.json', verified)
    ref = reference('contention', directory)
    rows = samples(ref)
    if rows[7]['sda'] != 'X' or rows[7]['sda_read'] != 'X' or rows[7]['drive'] != '0':
        raise RuntimeError('native contention was not visible on the resolved pin')
    sched, actual = scenario_csv('contention', directory), directory / 'fast.csv'
    res = execute([str(build / 'vzlab-vhdl-runner'), '--model', str(build / 'vzlab_vhdl_core.so'),
                   '--scenario', str(sched), '--output', str(actual), '--init', 'one', '--seed', '1'],
                  directory, 'fast', timeout=10, expected_returncode=1)
    diag = res.stdout + res.stderr
    if res.returncode != 1 or 'binary RTL input sda received X at 7 ps' not in diag:
        raise RuntimeError('binary boundary failed to reject real VHDL open-drain contention')
    if set(samples(actual)) != {1, 6}:
        raise RuntimeError('fast path published an unsettled/contended observation')
    if verified != {n: verify_build(n, build) for n in ('core', 'runner')}:
        raise RuntimeError('verified build changed during contention check')
    return dict(status='expected-contention-and-binary-boundary-fault', reference_contended_row=rows[7],
                diagnostic=diag, reference_sha256=digest(ref), actual_sha256=digest(actual),
                native_reference_tool=json.loads((directory / 'reference-tool.json').read_text()))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest='command', required=True)
    sp = sub.add_parser('prepare'); sp.add_argument('--model', required=True); sp.add_argument('--output', type=Path, required=True)
    sb = sub.add_parser('prepare-batch'); sb.add_argument('--model', action='append', required=True); sb.add_argument('--output-root', type=Path, required=True)
    sq = sub.add_parser('qualify'); sq.add_argument('--case', required=True); sq.add_argument('--model', required=True)
    sq.add_argument('--build', type=Path, required=True); sq.add_argument('--output', type=Path, required=True); sq.add_argument('--negative', action='store_true')
    sc = sub.add_parser('contention'); sc.add_argument('--build', type=Path, required=True); sc.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    if args.command == 'prepare':
        prepare(args.model, args.output.resolve())
    elif args.command == 'prepare-batch':
        reg, tool_id, chash = registry(), ghdl_identity(), digest(REGISTRY)
        root = args.output_root.resolve()
        for m in args.model:
            prepare(m, root / m, reg=reg, native_tool=tool_id, contract_hash=chash)
    elif args.command == 'qualify':
        qualify(args.case, args.model, args.build.resolve(), args.output.resolve(), args.negative)
    else:
        contention(args.build.resolve(), args.output.resolve())


if __name__ == '__main__':
    try:
        main()
    except Exception as e:
        print(f'VHDL pipeline: {e}', file=sys.stderr)
        sys.exit(1)
