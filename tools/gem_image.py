#!/usr/bin/env python3
"""Build optional Phase 5A GEM Linux guest artifacts deterministically; never fetch dependencies."""
import argparse
import gzip
import hashlib
import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEPS = ROOT / '.deps/phase2b'
GEM_DEPS = ROOT / '.deps/phase5a'


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def cpio(entries):
    output = bytearray()
    for ino, (name, mode, data) in enumerate([*entries, ('TRAILER!!!', 0, b'')], 1):
        encoded = name.encode() + b'\0'
        fields = [ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(encoded), 0]
        output.extend(('070701' + ''.join(f'{v:08x}' for v in fields)).encode())
        output.extend(encoded)
        output.extend(b'\0' * (-len(output) % 4))
        output.extend(data)
        output.extend(b'\0' * (-len(output) % 4))
    return bytes(output)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    out = a.output.resolve()
    out.mkdir(parents=True, exist_ok=True)

    deps = json.loads((DEPS / 'receipt.json').read_text())
    gem_deps = json.loads((GEM_DEPS / 'receipt.json').read_text())
    cc = deps['compiler']
    commands = []

    def run(cmd):
        cmd = list(map(str, cmd))
        commands.append(cmd)
        subprocess.run(cmd, cwd=ROOT, check=True)

    run([
        cc, '-static', '-Os', '-g', '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-mcpu=cortex-a9', '-mfpu=neon',
        '-ffile-prefix-map=' + str(ROOT) + '=/vzlab-source',
        '-Wl,--build-id=none',
        ROOT / 'guest/gem/init.c', '-o', out / 'init',
    ])
    raw = cpio([
        ('dev', 0o040755, b''),
        ('proc', 0o040755, b''),
        ('sys', 0o040755, b''),
        ('init', 0o100755, (out / 'init').read_bytes()),
    ])
    (out / 'initramfs.cpio.gz').write_bytes(gzip.compress(raw, mtime=0))
    initrd_end = 0x04000000 + (out / 'initramfs.cpio.gz').stat().st_size
    assert initrd_end < 0x05000000

    dts = (ROOT / 'boards/zedboard/phase5a/guest.dts').read_text().replace(
        'linux,initrd-end = <0x04100000>;',
        f'linux,initrd-end = <0x{initrd_end:08x}>;',
    )
    (out / 'guest.dts').write_text(dts)
    run(['dtc', '-I', 'dts', '-O', 'dtb', '-o', out / 'guest.dtb', out / 'guest.dts'])
    run(['dtc', '-I', 'dts', '-O', 'dtb', '-o', out / 'hardware.dtb', ROOT / 'boards/zedboard/phase5a/hardware.dts'])

    assert Path(gem_deps['image']).stat().st_size < 0x01000000
    inputs = [
        ROOT / 'linux-dependencies.lock.json',
        ROOT / 'tools/gem_image.py',
        *sorted((ROOT / 'guest/gem').iterdir()),
        *sorted((ROOT / 'boards/zedboard/phase5a').iterdir()),
    ]
    data = dict(
        schema=1,
        commands=commands,
        kernel_receipt_sha256=sha(DEPS / 'receipt.json'),
        gem_kernel_receipt_sha256=sha(GEM_DEPS / 'receipt.json'),
        kernel_image_sha256=sha(Path(gem_deps['image'])),
        source_sha256={str(f.relative_to(ROOT)): sha(f) for f in inputs if f.is_file()},
        artifacts_sha256={f.name: sha(f) for f in out.iterdir() if f.is_file() and f.name != 'receipt.json'},
        ram_layout=dict(image=0x8000, initramfs=0x4000000, dtb=0x6000000, shim=0x7f00000, initrd_end=initrd_end),
    )
    (out / 'receipt.json').write_text(json.dumps(data, indent=2) + '\n')


if __name__ == '__main__':
    main()
