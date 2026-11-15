#!/usr/bin/env python3
"""Source, dependency, kernel, and guest artifact identities for optional Phase 5A GEM."""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path

from phase1c_provenance import sources

ROOT = Path(__file__).resolve().parents[1]


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def inputs(settings):
    d = dict(
        schema=1,
        source_sha256=sources(),
        settings=settings,
        dependency_receipts={
            n: sha(ROOT / n)
            for n in ('.deps/phase2a/receipt.json', '.deps/phase2b/receipt.json', '.deps/phase5a/receipt.json')
        },
    )
    d['id'] = hashlib.sha256(json.dumps(d, sort_keys=True).encode()).hexdigest()
    return d


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('action', choices=['inputs', 'seal', 'verify'])
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--setting', action='append', default=[])
    a = p.parse_args()
    b = a.build.resolve()
    out = b / 'gem_receipts'
    out.mkdir(exist_ok=True)

    if a.action == 'inputs':
        d = inputs(a.setting)
        (out / 'inputs.json').write_text(json.dumps(d, indent=2) + '\n')
        (out / 'identity.cpp').write_text(
            'extern "C" { __attribute__((used,visibility("hidden"))) extern const char vzlab_gem_identity[] = "VZLAB_GEM_ID:'
            + d['id'] + '"; }\n'
        )
        return

    d = json.loads((out / 'inputs.json').read_text())
    assert d == inputs(d['settings']), 'GEM implementation/dependencies changed; reconfigure/rebuild'
    cache = {
        line.split(':', 1)[0]: line.split('=', 1)[1]
        for line in (b / 'CMakeCache.txt').read_text().splitlines()
        if '=' in line and ':' in line.split('=', 1)[0] and not line.startswith('//')
    }
    for k in ('VZLAB_GEM', 'VZLAB_GEM_LINUX', 'VZLAB_ARM', 'VZLAB_LINUX'):
        assert cache.get(k) == 'ON', ('GEM configuration disabled/stale', k)
    settings = dict(s.split('=', 1) for s in d['settings'])
    for k, key in [('build_type', 'CMAKE_BUILD_TYPE'), ('ubsan', 'VZLAB_UBSAN'), ('bench', 'VZLAB_BENCH')]:
        assert settings[k] == cache[key], ('GEM configuration changed', k)

    guest = json.loads((b / 'gem_generated/receipt.json').read_text())
    assert guest['gem_kernel_receipt_sha256'] == sha(ROOT / '.deps/phase5a/receipt.json')
    for n, h in guest['source_sha256'].items():
        assert sha(ROOT / n) == h, ('stale GEM guest source', n)
    for n, h in guest['artifacts_sha256'].items():
        assert sha(b / 'gem_generated' / n) == h, ('stale GEM guest artifact', n)
    kernel = json.loads((ROOT / '.deps/phase5a/receipt.json').read_text())
    assert guest['kernel_image_sha256'] == sha(Path(kernel['image']))

    targets = ['vzlabctl', 'vzlab-plsim'] + (['vzlab-bench'] if settings['bench'] == 'ON' else [])
    for n in targets:
        assert ('VZLAB_GEM_ID:' + d['id']).encode() + b'\0' in (b / n).read_bytes(), (
            'GEM compiled identity absent', n
        )

    record = dict(
        inputs_id=d['id'],
        artifacts_sha256={n: sha(b / n) for n in targets},
        guest=guest,
        kernel=kernel,
        compile_commands=json.loads((b / 'compile_commands.json').read_text()),
    )
    if a.action == 'seal':
        (out / 'record.json').write_text(json.dumps(record, indent=2) + '\n')
    else:
        assert record == json.loads((out / 'record.json').read_text()), 'GEM artifact/command seal changed'
        subprocess.run(['python3', str(ROOT / 'scripts/bootstrap_gem.py'), '--verify-only'], check=True, timeout=90)
        print('PASS GEM source/dependency/kernel/guest/host provenance')


if __name__ == '__main__':
    main()
