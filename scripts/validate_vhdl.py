#!/usr/bin/env python3
"""Reproduce Phase-1B VHDL evidence without overwriting Phase-1A evidence."""
import argparse
from datetime import datetime
import hashlib
import json
from pathlib import Path
import shutil
import statistics
import subprocess
from zoneinfo import ZoneInfo
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'docs/validation/vhdl'


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def logged(command, name, timeout=600):
    print('+', ' '.join(map(str, command)), flush=True)
    result = subprocess.run(list(map(str, command)), cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    path = OUT / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('$ ' + ' '.join(map(str, command)) + '\n' + result.stdout + result.stderr)
    if result.returncode:
        raise SystemExit(f'Validation failed ({result.returncode}): {path}')
    return result.stdout


def copy_evidence(build, profile):
    commands = json.loads((build / 'compile_commands.json').read_text())
    host_targets = ['vzlab_plugin_host','vzlab_sim','vzlab-plugin-tests','vzlab-device-demo']
    selected = [row for row in commands if any(f'CMakeFiles/{target}.dir/' in row['output'] for target in host_targets)]
    dest = OUT / profile / 'host-compile-commands.json'
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text(json.dumps(selected,indent=2)+'\n')
    for path in (build / 'public_plugins').rglob('*'):
        if path.is_file() and path.name in ['build-inputs.json','build-record.json','build-identity.c','manifest.json']:
            dest = OUT / profile / 'plugins' / path.relative_to(build / 'public_plugins')
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path,dest)
    for generated in (build / 'vhdl_generated').iterdir():
        if not generated.is_dir(): continue
        dest = OUT / profile / 'generated' / generated.name
        dest.mkdir(parents=True, exist_ok=True)
        for name in ['model.v', 'provenance.json', 'audit.json', 'analyze.log', 'synthesize.log', 'build-inputs.json', 'build-record.json', 'build-identity.cpp']:
            if not (generated / name).exists(): continue  # runner has no synthesis inputs
            shutil.copyfile(generated / name, dest / name)
    # Per-seed comparisons/hashes are retained in result.json. Full per-seed CSVs
    # stay in build/; retain native and representative fast traces in Git.
    keep = {'result.json', 'reference.csv', 'fast-one-1.csv', 'fast-one-1.log', 'reference-analyze.log',
            'reference-elaborate.log', 'reference-run.log', 'observation-contract.json', 'scenario.csv', 'native_tb.vhd',
            'fast.csv', 'fast.log', 'audit.json', 'native-run.log', 'native-analyze.log', 'synthesis-probe.log',
            'unqualified-model.v', 'diagnostic_tb.vhd', 'attempt.json', 'reference-tool.json', 'verified-build.json'}
    for case in (build / 'vhdl_qualification').iterdir():
        if not case.is_dir() or not (case / 'result.json').exists(): continue
        current = json.loads((case / 'result.json').read_text())
        selected = case / current.get('evidence_directory', '.')
        paths = [case / 'result.json'] + list(selected.rglob('*'))
        for path in paths:
            if path.is_file() and path.name in keep and not any(x.endswith('-work') for x in path.parts):
                dest = OUT / profile / 'qualification' / path.relative_to(build / 'vhdl_qualification')
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, dest)


def main():
    global OUT
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profiles', nargs='+', default=['vhdl-debug', 'vhdl-release', 'vhdl-ubsan'])
    parser.add_argument('--benchmark-cycles', type=int, default=100000)
    parser.add_argument('--output', type=Path, default=OUT, help='separate evidence root for hardening or later reruns')
    parser.add_argument('--skip-benchmarks', action='store_true')
    parser.add_argument('--bench', action='store_true', help='also configure the pinned native desktop target')
    args = parser.parse_args()
    OUT = args.output.resolve()
    OUT.mkdir(parents=True, exist_ok=True)
    result = dict(timestamp=datetime.now(ZoneInfo('Europe/Berlin')).isoformat(), baseline_commit='9abeea3',
                  baseline_tag='phase-1a-baseline', source_sha256={}, profiles={}, benchmarks=[])
    for pattern in ['src/**/*', 'apps/**/*', 'include/**/*', 'plugins/**/*', 'designs/**/*', 'tests/**/*', 'tools/*.py', 'scripts/*.py',
                    'cmake/**/*', 'boards/**/*', 'firmware/**/*', 'patches/**/*', 'CMakeLists.txt', 'CMakePresets.json', '*dependencies.lock.json']:
        for path in ROOT.glob(pattern):
            if path.is_file() and '__pycache__' not in path.parts:
                result['source_sha256'][str(path.relative_to(ROOT))] = sha(path)
    for profile in args.profiles:
        logged(['cmake', '--preset', profile] + (['-DVZLAB_BENCH=ON'] if args.bench else []), f'{profile}/configure.log')
        logged(['cmake', '--build', '--preset', profile], f'{profile}/build.log')
        junit = OUT / profile / 'tests.xml'
        logged(['ctest', '--preset', profile, '--verbose', '--output-junit', junit], f'{profile}/tests.log')
        suite = ET.parse(junit).getroot()
        build = ROOT / 'build' / profile
        logged(['python3', ROOT / 'tools/plugin_provenance.py', 'verify', '--build', build,
                '--output', build / 'public_plugins/manifest.json'], f'{profile}/plugin-provenance.log')
        copy_evidence(build, profile)
        qualifications = [json.loads(p.read_text()) for p in (build / 'vhdl_qualification').glob('*/result.json')]
        result['profiles'][profile] = dict(tests=suite.get('tests'), failures=suite.get('failures'),
            qualified=[dict(case=q['case'], observations=q['observations'], runs=len(q['runs']),
                            compared=sum(r['compared'] for r in q['runs'])) for q in qualifications if q.get('status')=='fixture-qualified'],
            defects=[dict(model=q['model'], rejected=q['rejected_runs'], runs=len(q['runs'])) for q in qualifications if q.get('status')=='defect-detected'])
        print(profile, suite.get('tests'), 'tests,', suite.get('failures'), 'failures', flush=True)
    tool = ROOT / '.deps/install/ghdl/bin/ghdl'
    result['ghdl_version'] = logged([tool, '--version'], 'ghdl-version.log')
    result['dependencies'] = json.loads((ROOT / 'dependencies.lock.json').read_text())
    if 'vhdl-release' in args.profiles and not args.skip_benchmarks:
        build = ROOT / 'build/vhdl-release'
        command = [build / 'vzlab-vhdl-runner', '--model', build / 'vzlab_vhdl_debounce.so', '--cycles', str(args.benchmark_cycles), '--init', 'one', '--seed', '1']
        for capture in [False, True]:
            for trial in range(1, 4):
                full = command + (['--trace', build / 'vhdl-benchmark.csv'] if capture else [])
                text = logged(full, f'benchmarks/{"capture" if capture else "no-capture"}-{trial}.log', timeout=60)
                line = next(line for line in text.splitlines() if line.startswith('metrics '))
                fields = dict(field.split('=',1) for field in line.split()[1:])
                result['benchmarks'].append(dict(trial=trial, **fields))
        for mode in ['off','on']:
            runs=[r for r in result['benchmarks'] if r['trace']==mode]
            print('capture',mode,'median cycles/s',statistics.median(float(r['cycles_per_second']) for r in runs),flush=True)
    build = ROOT / 'build' / args.profiles[0]
    case = build / 'vhdl_qualification/counter-debounce--debounce'
    evidence = case / json.loads((case / 'result.json').read_text())['evidence_directory']
    logged([build / 'vzlab-vhdl-runner', '--model', build / 'vzlab_vhdl_debounce.so',
            '--scenario', evidence / 'scenario.csv',
            '--output', OUT / 'counter-debounce-demo.csv', '--trace', OUT / 'counter-debounce-trace.csv', '--init', 'one', '--seed', '1'], 'counter-debounce-demo.log')
    (OUT / 'results.json').write_text(json.dumps(result,indent=2)+'\n')
    logged([build / 'vzlab-device-demo', build / 'vzlab_semantic_model.so', build / 'vzlab_device_rom.so',
            build / 'vzlab_device_open_drain.so', OUT / 'device-demo.csv'], 'device-demo.log')
    print(f'Evidence saved in {OUT}',flush=True)


if __name__=='__main__': main()
