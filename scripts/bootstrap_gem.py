#!/usr/bin/env python3
"""Explicit optional Phase 5A Linux kernel build (CONFIG_MACB + MARVELL_PHY) using verified 2B archive/SDK."""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / '.deps/phase5a'
OLD = ROOT / '.deps/phase2b'
sys.path.insert(0, str(ROOT / 'scripts'))
from bootstrap_linux import sha, tree  # noqa: E402


def inputs():
    files = [
        ROOT / 'linux-dependencies.lock.json',
        ROOT / 'guest/gem/kernel.config',
        ROOT / 'scripts/bootstrap_gem.py',
    ]
    return {str(f.relative_to(ROOT)): sha(f) for f in files}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--verify-only', action='store_true')
    p.add_argument('--jobs', type=int, default=4)
    a = p.parse_args()

    subprocess.run([sys.executable, str(ROOT / 'scripts/bootstrap_linux.py'), '--verify-only'], check=True)
    receipt = BASE / 'receipt.json'
    if a.verify_only:
        assert receipt.is_file(), 'Phase 5A GEM kernel missing: run scripts/bootstrap_gem.py explicitly'
        r = json.loads(receipt.read_text())
        assert r['source_sha256'] == inputs(), 'GEM kernel inputs changed: explicit bootstrap required'
        assert r['linux_receipt_sha256'] == sha(OLD / 'receipt.json')
        for f, h in r['artifact_sha256'].items():
            assert sha(BASE / f) == h, ('GEM kernel artifact changed', f)
        print('PASS pinned optional Phase 5A GEM Linux kernel')
        return

    BASE.mkdir(parents=True, exist_ok=True)
    lock = json.loads((ROOT / 'linux-dependencies.lock.json').read_text())
    archive = OLD / 'downloads' / Path(lock['kernel']['url']).name
    assert sha(archive) == lock['kernel']['sha256']

    identity = hashlib.sha256(json.dumps(inputs(), sort_keys=True).encode()).hexdigest()[:16]
    attempt = BASE / identity
    if attempt.exists():
        import time
        attempt = BASE / f'{identity}-{time.time_ns()}'
    source = attempt / 'kernel'
    attempt.mkdir()
    with tarfile.open(archive) as t:
        top = t.getnames()[0].split('/')[0]
        if sys.version_info >= (3, 12):
            t.extractall(attempt, filter='data')
        else:
            attempt_resolved = attempt.resolve()
            for member in t.getmembers():
                dest = (attempt / member.name).resolve()
                if not dest.is_relative_to(attempt_resolved):
                    raise RuntimeError(f'unsafe tar member path: {member.name}')
                if member.issym() or member.islnk():
                    link_path = Path(member.linkname)
                    if link_path.is_absolute():
                        raise RuntimeError(f'unsafe absolute tar link: {member.name} -> {member.linkname}')
                    target = (dest.parent / link_path).resolve()
                    if not target.is_relative_to(attempt_resolved):
                        raise RuntimeError(f'unsafe tar link target: {member.name} -> {member.linkname}')
            t.extractall(attempt)
    (attempt / top).rename(source)

    cc = json.loads((OLD / 'receipt.json').read_text())['compiler']
    build = attempt / 'build'
    build.mkdir()
    env = {
        **os.environ,
        'ARCH': 'arm',
        'CROSS_COMPILE': cc[:-3],
        'KCONFIG_ALLCONFIG': str(ROOT / 'guest/gem/kernel.config'),
        'KBUILD_BUILD_TIMESTAMP': '2024-11-18 00:00:00 +0000',
        'KBUILD_BUILD_USER': 'vzlab',
        'KBUILD_BUILD_HOST': 'reproducible',
        'KBUILD_BUILD_VERSION': '1',
        'SOURCE_DATE_EPOCH': str(lock['source_date_epoch']),
    }
    commands = []
    for name, tail in [('configure', ['allnoconfig']), ('build', ['-j' + str(a.jobs), 'Image'])]:
        cmd = ['make', '-C', str(source), 'O=' + str(build), *tail]
        commands.append(cmd)
        with (attempt / f'{name}.log').open('w') as f:
            subprocess.run(cmd, env=env, stdout=f, stderr=subprocess.STDOUT, check=True)
        config = (build / '.config').read_text()
        for flag in (
            'MMU', 'ARCH_VIRT', 'AEABI', 'VFP', 'NET', 'PACKET', 'UNIX', 'INET',
            'NETDEVICES', 'ETHERNET', 'NET_VENDOR_CADENCE', 'MACB',
            'PHYLIB', 'OF_MDIO', 'MARVELL_PHY', 'COMMON_CLK',
            'SERIAL_XILINX_PS_UART_CONSOLE', 'BLK_DEV_INITRD', 'DEVTMPFS',
        ):
            assert f'CONFIG_{flag}=y\n' in config, ('required GEM kernel option unavailable', flag)
        assert 'CONFIG_SMP=y' not in config and 'CONFIG_ARCH_ZYNQ=y' not in config

    install = attempt / 'install'
    install.mkdir()
    for src, name in [(build / 'arch/arm/boot/Image', 'Image'), (build / 'vmlinux', 'vmlinux'), (build / '.config', 'kernel.config')]:
        shutil.copyfile(src, install / name)
    data = dict(
        schema=1,
        source_sha256=inputs(),
        linux_receipt_sha256=sha(OLD / 'receipt.json'),
        kernel_archive_sha256=sha(archive),
        kernel_source=tree(source),
        commands=commands,
        environment={k: v for k, v in env.items() if k.startswith(('KBUILD', 'KCONFIG', 'CROSS', 'ARCH', 'SOURCE_DATE'))},
        compiler=cc,
        artifact_sha256={str(f.relative_to(BASE)): sha(f) for f in install.iterdir()},
        image=str(install / 'Image'),
        vmlinux=str(install / 'vmlinux'),
        attempt=str(attempt),
    )
    receipt.write_text(json.dumps(data, indent=2) + '\n')
    print('PASS Phase 5A GEM kernel', data['image'])


if __name__ == '__main__':
    main()
