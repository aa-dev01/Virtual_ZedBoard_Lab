#!/usr/bin/env python3
"""Independent DSO/export and external-compiler controls for the fresh public ABI."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def run(command, timeout=15):
    result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=timeout)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def symbols(path):
    output = run(['nm', '-D', '--defined-only', path])
    exports = [line.split()[-1] for line in output.splitlines() if line.strip()]
    assert exports == ['vzlab_plugin_entry_v1'], (path, exports)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['symbols', 'external'])
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--compiler')
    parser.add_argument('--ubsan', default='OFF')
    args = parser.parse_args()
    build = args.build.resolve()
    if args.action == 'symbols':
        for name in ['rom', 'open_drain', 'probe']:
            symbols(build / f'vzlab_device_{name}.so')
        assert (build / 'plugin-traces/feedback.csv').read_bytes() == (build / 'plugin-traces/feedback.devices-first.csv').read_bytes(), 'public-plugin construction order changed canonical raw trace'
        print('PASS one exported public entry per real C DSO; byte-identical feedback construction-order traces')
    else:
        with tempfile.TemporaryDirectory(prefix='external-c11-', dir=build) as temporary:
            module = Path(temporary) / 'external-rom.so'
            flags = ['-fsanitize=undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer'] if args.ubsan == 'ON' else []
            command = [args.compiler, '-std=c11', '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-fPIC', '-shared',
                       '-fvisibility=hidden', '-I', ROOT / 'include', *flags, ROOT / 'plugins/rom/rom.c',
                       f'-Wl,--version-script={ROOT}/src/plugin/exports.map', '-o', module]
            run(command, timeout=20)
            symbols(module)
            output = run([build / 'vzlab-plugin-tests', 'feedback', build / 'vzlab_semantic_model.so', module,
                          build / 'vzlab_device_open_drain.so', build / 'vzlab_device_probe.so', temporary])
            assert 'PASS public plugin feedback' in output
            print('PASS independently compiled strict C11 DSO loads and passes 300-edge real RTL feedback oracle')
            print('compiler:', ' '.join(map(str, command)))


if __name__ == '__main__': main()
