#!/usr/bin/env python3
"""Capture fresh build/test logs, source identities and host provenance."""
import argparse
from datetime import datetime
import hashlib
import json
from pathlib import Path
import platform
import subprocess
from zoneinfo import ZoneInfo
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'docs/validation'


def logged(command, name, timeout=240):
    print('+', ' '.join(command), flush=True)
    result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    (OUT / name).write_text('$ ' + ' '.join(command) + '\n' + result.stdout + result.stderr)
    if result.returncode:
        raise SystemExit(f'Command failed ({result.returncode}); see docs/validation/{name}')
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profiles', nargs='+', default=['headless-debug', 'release', 'ubsan'])
    parser.add_argument('--benchmark-cycles', type=int, default=100000)
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    results = {'timestamp': datetime.now(ZoneInfo('Europe/Berlin')).isoformat(),
               'environment': {'platform': platform.platform(), 'architecture': platform.machine()},
               'source_sha256': {}, 'profiles': {}, 'benchmarks': []}
    for pattern in ['src/**/*', 'apps/**/*', 'include/**/*', 'plugins/**/*', 'cmake/**/*', 'tools/*.py', 'designs/**/*', 'tests/**/*', 'scripts/*.py', 'CMakeLists.txt', 'CMakePresets.json', 'dependencies.lock.json']:
        for path in ROOT.glob(pattern):
            if path.is_file() and '__pycache__' not in path.parts:
                results['source_sha256'][str(path.relative_to(ROOT))] = hashlib.sha256(path.read_bytes()).hexdigest()
    for profile in args.profiles:
        logged(['cmake', '--preset', profile], f'{profile}-configure.log')
        logged(['cmake', '--build', '--preset', profile], f'{profile}-build.log')
        junit = OUT / f'{profile}-tests.xml'
        logged(['ctest', '--preset', profile, '--verbose', '--output-junit', str(junit)], f'{profile}-tests.log')
        tree = ET.parse(junit).getroot()
        results['profiles'][profile] = {k: tree.attrib.get(k) for k in ['tests', 'failures', 'disabled', 'time']}
        print(profile, results['profiles'][profile], flush=True)
    logged(['rpm', '-q', 'gcc', 'gcc-c++', 'libstdc++', 'glibc', 'cmake', 'ninja-build', 'autoconf', 'flex', 'bison',
            'help2man', 'perl-FindBin', 'perl-Pod-Usage', 'perl-Time-HiRes', 'perl-JSON-PP', 'libubsan'], 'host-packages.log')
    logged(['lscpu'], 'cpu.log')
    (OUT / 'dependency-toolchain.json').write_text((ROOT / '.deps/toolchain.json').read_text())
    demo = ROOT / 'build/headless-debug/vzlab-plsim'
    logged([str(demo), '--cycles', '8', '--trace', str(OUT / 'demo.csv')], 'demo.log')
    if 'release' in args.profiles:
        for tracing in [False, True]:
            for trial in range(1, 4):
                command = [str(ROOT / 'build/release/vzlab-plsim'), '--cycles', str(args.benchmark_cycles), '--benchmark']
                if tracing:
                    command += ['--trace', str(ROOT / 'build/release/benchmark.csv')]
                output = logged(command, f'benchmark-{"trace" if tracing else "no-trace"}-{trial}.log', timeout=60)
                line = next(line for line in output.splitlines() if line.startswith('metrics '))
                metrics = dict(item.split('=', 1) for item in line.split()[1:])
                results['benchmarks'].append(dict(trial=trial, **metrics))
    (OUT / 'results.json').write_text(json.dumps(results, indent=2) + '\n')
    print('Fresh evidence saved in docs/validation/', flush=True)


if __name__ == '__main__':
    main()
