#!/usr/bin/env python3
"""Full Phase 1C source-bound build/CTest/GUI evidence, separately from history."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profiles', nargs='+', default=['vhdl-debug', 'vhdl-release', 'vhdl-ubsan'])
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--skip-gui', action='store_true', help='record incomplete validation when no display is available')
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    subprocess.run(['python3', ROOT / 'scripts/validate_vhdl.py', '--profiles', *args.profiles,
                    '--output', out, '--skip-benchmarks', '--bench'], cwd=ROOT, check=True)
    base = json.loads((out / 'results.json').read_text())
    record = dict(status='incomplete-headless-only' if args.skip_gui else 'passed', source_files=len(base['source_sha256']), profiles={})
    for name, digest in base['source_sha256'].items():
        assert hashlib.sha256((ROOT / name).read_bytes()).hexdigest() == digest, name
    for profile in args.profiles:
        build, dest = ROOT / 'build' / profile, out / profile
        actual = ET.parse(dest / 'tests.xml').getroot()
        historical = ET.parse(ROOT / 'docs/validation/timer-retirement' / profile / 'tests.xml').getroot()
        names = {t.get('name') for t in actual.findall('testcase')}
        previous = {t.get('name') for t in historical.findall('testcase')}
        assert len(previous) == 89 and previous <= names, 'an existing regression was removed'
        checked = subprocess.run(['python3', ROOT / 'tools/phase1c_provenance.py', 'verify', '--build', build],
                                 capture_output=True, text=True, check=True, timeout=30)
        (dest / 'phase1c-provenance.log').write_text(checked.stdout + checked.stderr)
        for directory in ['phase1c_receipts', 'bench_generated', 'bench_qualification']:
            for path in (build / directory).rglob('*'):
                if not path.is_file() or 'work' in path.relative_to(build / directory).parts:
                    continue
                target = dest / directory / path.relative_to(build / directory)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, target)
        shutil.copyfile(build / 'compile_commands.json', dest / 'all-compile-commands.json')
        result = dict(tests=int(actual.get('tests')), failures=int(actual.get('failures')), previous_tests_preserved=len(previous))
        if not args.skip_gui:
            subprocess.run(['python3', ROOT / 'scripts/validate_gui.py', '--build', build, '--output', dest / 'gui'], cwd=ROOT, check=True)
            result['gui'] = json.loads((dest / 'gui/results.json').read_text())
        record['profiles'][profile] = result
    (out / 'phase1c-results.json').write_text(json.dumps(record, indent=2) + '\n')
    print('Phase 1C evidence saved:', out, flush=True)


if __name__ == '__main__':
    main()
