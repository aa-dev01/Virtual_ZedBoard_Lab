#!/usr/bin/env python3
"""Explicit, hash-checked project-local dependency installation (never run by CMake)."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
DEPS = ROOT / '.deps'


def run(args, cwd=ROOT, log=None):
    print('+', ' '.join(map(str, args)), flush=True)
    subprocess.run(list(map(str, args)), cwd=cwd, check=True, stdout=log, stderr=log)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    for tool in ['cmake', 'ninja', 'g++', 'make', 'autoconf', 'flex', 'bison', 'perl']:
        if not shutil.which(tool):
            raise SystemExit(f'Missing prerequisite: {tool}. See docs/BUILD.md.')
    modules = subprocess.run(['perl', '-MFindBin', '-MPod::Usage', '-MJSON::PP', '-e', '1'], capture_output=True, text=True)
    if modules.returncode:
        raise SystemExit('Missing Perl modules for Verilator. See docs/BUILD.md.\n' + modules.stderr)
    lock = json.loads((ROOT / 'dependencies.lock.json').read_text())
    (DEPS / 'logs').mkdir(parents=True, exist_ok=True)
    for name, spec in lock.items():
        archive = DEPS / 'downloads' / f'{name}-{spec["version"]}.tar.gz'
        archive.parent.mkdir(parents=True, exist_ok=True)
        if not archive.exists():
            temporary = archive.with_suffix('.partial')
            with urllib.request.urlopen(spec['url'], timeout=120) as response, temporary.open('wb') as output:
                shutil.copyfileobj(response, output)
            temporary.replace(archive)
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        if digest != spec['sha256']:
            raise SystemExit(f'Archive hash mismatch: {archive}: {digest}')
        prefix = DEPS / 'install' / name
        if spec.get('kind') == 'prebuilt-linux-x86_64-mcode':
            import platform
            if platform.system() != 'Linux' or platform.machine() != 'x86_64':
                raise SystemExit('Locked GHDL binary requires Linux x86-64')
            stamp = prefix / 'vzlab-build.json'
            # Migrate the original lock stamp after adding the independently
            # archive-verified executable hash; never relabel different bytes.
            if (stamp.exists() and (prefix / 'bin/ghdl').exists()
                    and json.loads(stamp.read_text()) == {k: v for k, v in spec.items() if k != 'executable_sha256'}
                    and hashlib.sha256((prefix / 'bin/ghdl').read_bytes()).hexdigest() == spec['executable_sha256']):
                stamp.write_text(json.dumps(spec, indent=2) + '\n')
            if not stamp.exists() or json.loads(stamp.read_text()) != spec or not (prefix / 'bin/ghdl').exists():
                prefix.mkdir(parents=True, exist_ok=True)
                with tarfile.open(archive) as tar:
                    tar.extractall(prefix, filter='data')
                nested = prefix / 'ghdl-mcode-6.0.0-ubuntu24.04-x86_64'
                for child in nested.iterdir():
                    destination = prefix / child.name
                    if destination.exists():
                        raise SystemExit(f'Conflicting partial GHDL installation: {destination}')
                    child.rename(destination)
                nested.rmdir()
                stamp.write_text(json.dumps(spec, indent=2) + '\n')
            if hashlib.sha256((prefix / 'bin/ghdl').read_bytes()).hexdigest() != spec['executable_sha256']:
                raise SystemExit('Installed GHDL executable differs from the locked release; reinstall GHDL')
            run([prefix / 'bin/ghdl', '--version'])
            continue
        source = DEPS / 'src' / f'{name}-{spec["commit"]}'
        source.parent.mkdir(parents=True, exist_ok=True)
        if not source.exists():
            with tarfile.open(archive) as tar:
                tar.extractall(source.parent, filter='data')
        stamp = prefix / 'vzlab-build.json'
        signature = dict(spec, compiler=subprocess.check_output(['g++', '--version'], text=True).splitlines()[0], cxx_standard=20)
        if stamp.exists() and json.loads(stamp.read_text()) == signature:
            print(f'{name}: already installed with matching provenance', flush=True)
            continue
        print(f'Building {name}; full output: .deps/logs/{name}.log', flush=True)
        with (DEPS / 'logs' / f'{name}.log').open('w') as log:
            if name == 'systemc':
                build = DEPS / 'build' / name
                run(['cmake', '-S', source, '-B', build, '-G', 'Ninja',
                     '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_STANDARD=20',
                     '-DCMAKE_CXX_STANDARD_REQUIRED=ON', '-DBUILD_SHARED_LIBS=ON',
                     '-DBUILD_TESTING=OFF', '-DCMAKE_INSTALL_LIBDIR=lib',
                     f'-DCMAKE_INSTALL_PREFIX={prefix}'], log=log)
                run(['cmake', '--build', build, '-j', args.jobs], log=log)
                run(['cmake', '--install', build], log=log)
            elif name == 'verilator':
                run(['autoconf'], cwd=source, log=log)
                run(['./configure', f'--prefix={prefix}'], cwd=source, log=log)
                # Upstream's Linux install target builds both translator variants.
                run(['make', '-j', args.jobs, 'verilator_bin'], cwd=source, log=log)
                run(['make', 'install'], cwd=source, log=log)
            stamp.write_text(json.dumps(signature, indent=2) + '\n')
    inventory = {}
    for command in [['g++', '--version'], ['cmake', '--version'], ['ninja', '--version'],
                    ['ldd', '--version'], [str(DEPS / 'install/verilator/bin/verilator'), '--version']]:
        result = subprocess.run(command, capture_output=True, text=True, check=True)
        inventory[command[0]] = result.stdout.splitlines()[0]
    if 'ghdl' in lock:
        inventory['ghdl'] = subprocess.check_output([str(DEPS / 'install/ghdl/bin/ghdl'), '--version'], text=True).strip()
    (DEPS / 'toolchain.json').write_text(json.dumps(inventory, indent=2) + '\n')
    print('Dependencies ready. Configure with: cmake --preset headless-debug', flush=True)


if __name__ == '__main__':
    main()
