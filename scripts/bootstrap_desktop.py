#!/usr/bin/env python3
"""Install only locked desktop sources; normal CMake configuration never fetches."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    lock = json.loads((ROOT / 'desktop-dependencies.lock.json').read_text())
    for name, spec in lock.items():
        archive = ROOT / '.deps/downloads' / f'{name}-{spec["commit"]}.tar.gz'
        archive.parent.mkdir(parents=True, exist_ok=True)
        if not archive.exists():
            urllib.request.urlretrieve(spec['url'], archive)
        if hashlib.sha256(archive.read_bytes()).hexdigest() != spec['sha256']:
            raise SystemExit(f'Desktop archive hash mismatch: {archive}')
        dest = ROOT / '.deps/src' / f'{name}-{spec["commit"]}'
        if not dest.exists():
            dest.mkdir(parents=True)
            with tarfile.open(archive) as stream:
                for member in stream.getmembers():
                    parts = Path(member.name).parts[1:]
                    if not parts:
                        continue
                    member.name = str(Path(*parts))
                    stream.extract(member, dest, filter='data')
        if name == 'sdl3':
            build = ROOT / '.deps/build/sdl3'
            commands = [
                ['cmake', '-S', dest, '-B', build, '-G', 'Ninja',
                 '-DCMAKE_BUILD_TYPE=Release', f'-DCMAKE_INSTALL_PREFIX={ROOT}/.deps/install/sdl3',
                 '-DCMAKE_INSTALL_LIBDIR=lib', '-DSDL_SHARED=ON', '-DSDL_STATIC=OFF',
                 '-DSDL_TESTS=OFF', '-DSDL_AUDIO=OFF', '-DSDL_JOYSTICK=OFF', '-DSDL_HAPTIC=OFF',
                 '-DSDL_CAMERA=OFF', '-DSDL_SENSOR=OFF', '-DSDL_WAYLAND=ON', '-DSDL_X11=ON'],
                ['cmake', '--build', build, '-j', str(args.jobs)], ['cmake', '--install', build]]
            log = ROOT / '.deps/logs/bootstrap-sdl3.log'
            log.parent.mkdir(parents=True, exist_ok=True)
            with log.open('w') as output:
                for command in commands:
                    print('+', ' '.join(map(str, command)), flush=True)
                    subprocess.run(list(map(str, command)), check=True, stdout=output, stderr=output)
        print(f'{name} {spec["version"]} at {dest}', flush=True)
    print('Desktop source pinning complete. Configure with -DVZLAB_BENCH=ON.', flush=True)


if __name__ == '__main__':
    main()
