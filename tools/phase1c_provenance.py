#!/usr/bin/env python3
"""Source/compiler/generated-code/linked-artifact receipts for Phase 1C targets."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path

from _build_common import write_if_changed
from vhdl_provenance import ROOT, atomic_json, digest, identity, require_equal, tool

_SOURCE_PATTERNS = (
    'src/**/*', 'apps/**/*', 'include/**/*', 'plugins/**/*', 'designs/**/*', 'tests/**/*',
    'tools/*.py', 'scripts/*.py', 'cmake/*.cmake', 'boards/**/*', 'firmware/**/*', 'guest/**/*',
    'patches/**/*', 'CMakeLists.txt', 'CMakePresets.json', '*dependencies.lock.json',
)


def _digest_many(paths: list[Path]) -> list[str]:
    if len(paths) < 32:
        return [digest(p) for p in paths]
    with ThreadPoolExecutor(max_workers=4) as pool:
        return list(pool.map(digest, paths))


def sources():
    paths = sorted({
        p for pat in _SOURCE_PATTERNS for p in ROOT.glob(pat)
        if p.is_file() and '__pycache__' not in p.parts
    })
    return {str(p.relative_to(ROOT)): h for p, h in zip(paths, _digest_many(paths))}


def _desktop_receipt():
    data = json.loads((ROOT / '.deps/desktop-install.json').read_text())
    items = list(data['files'].items())
    for (name, expected), actual in zip(items, _digest_many([ROOT / n for n, _ in items])):
        require_equal(actual, expected, 'desktop dependency ' + name)
    return data


def inputs(build, target, compiler, settings, *, cached_sources=None, cached_compiler=None, cached_desktop=None):
    generated = {}
    if target in ('vzlab_bench_native', 'vzlab_bench_broken'):
        var = target.removeprefix('vzlab_bench_')
        paths = [build / 'bench_generated' / var / n for n in ('model.v', 'provenance.json')]
        paths += [p for p in (build / f'CMakeFiles/{target}.dir/Vbench_{var}.dir').iterdir()
                  if p.suffix in ('.cpp', '.h') or p.name == 'verilator_args.txt']
        generated = {str(p.relative_to(build)): digest(p) for p in sorted(paths)}
    desktop = (cached_desktop if cached_desktop is not None else _desktop_receipt()) if target in ('vzlab-bench', 'vzlab-bench-3d') else {}
    return dict(
        schema=1, target=target,
        sources=sources() if cached_sources is None else cached_sources,
        generated=generated,
        compiler=tool(compiler) if cached_compiler is None else cached_compiler,
        settings=settings, desktop=desktop,
    )


def directory(build, target):
    return build / 'phase1c_receipts' / target


def _write_target_inputs(build, target, compiler, settings, **cached):
    data = inputs(build, target, compiler, settings, **cached)
    data['inputs_id'] = identity(data)
    dest = directory(build, target)
    path = dest / 'inputs.json'
    if not path.exists() or json.loads(path.read_text()) != data:
        atomic_json(path, data)
    write_if_changed(dest / 'identity.cpp',
                     f'static const char identity[] __attribute__((used)) = "VZLAB_PHASE1C_ID:{data["inputs_id"]}";\n')


def verify_inputs(build, target, *, cached_sources=None, cached_desktop=None, cached_compile_commands=None):
    path = directory(build, target) / 'inputs.json'
    data = json.loads(path.read_text())
    require_equal(data['inputs_id'], identity({k: v for k, v in data.items() if k != 'inputs_id'}), 'phase1c input identity')
    current = inputs(build, target, data['compiler']['path'], data['settings'],
                     cached_sources=cached_sources, cached_desktop=cached_desktop)
    require_equal({k: v for k, v in data.items() if k != 'inputs_id'}, current, 'phase1c current build inputs')
    art = build / (f'{target}.so' if target.startswith('vzlab_bench_') else target)
    require_equal(('VZLAB_PHASE1C_ID:' + data['inputs_id']).encode() + b'\0' in art.read_bytes(), True, 'phase1c compiled identity')
    all_cmds = json.loads((build / 'compile_commands.json').read_text()) if cached_compile_commands is None else cached_compile_commands
    cmds = [row for row in all_cmds if f'CMakeFiles/{target}.dir/' in row['output']]
    require_equal(bool(cmds), True, 'phase1c actual compiler commands')
    rec = dict(target=target, inputs_id=data['inputs_id'], artifact_sha256=digest(art),
               inputs_sha256=digest(path), compile_commands=cmds)
    rec['record_id'] = identity(rec)
    return rec


def verify(build):
    cache = {
        line.split('=', 1)[0].split(':', 1)[0]: line.split('=', 1)[1]
        for line in (build / 'CMakeCache.txt').read_text().splitlines()
        if '=' in line and ':' in line.split('=', 1)[0] and not line.startswith('//')
    }
    targets = ['vzlab-plsim', 'vzlabctl']
    if cache.get('VZLAB_VHDL') == 'ON':
        targets += ['vzlab_bench_native', 'vzlab_bench_broken']
    if cache.get('VZLAB_BENCH') == 'ON':
        targets += ['vzlab-bench', 'vzlab-bench-3d']
    src_map = sources()
    desktop_map = _desktop_receipt() if cache.get('VZLAB_BENCH') == 'ON' else None
    all_cmds = json.loads((build / 'compile_commands.json').read_text())
    for target in targets:
        path = directory(build, target)
        settings = dict(s.split('=', 1) for s in json.loads((path / 'inputs.json').read_text())['settings'])
        for name, key in (('build_type', 'CMAKE_BUILD_TYPE'), ('ubsan', 'VZLAB_UBSAN'),
                          ('bench', 'VZLAB_BENCH'), ('arm', 'VZLAB_ARM'), ('linux', 'VZLAB_LINUX')):
            require_equal(settings[name], cache.get(key, 'OFF'), 'configured Phase 1C ' + name)
        require_equal(
            json.loads((path / 'record.json').read_text()),
            verify_inputs(build, target, cached_sources=src_map, cached_desktop=desktop_map, cached_compile_commands=all_cmds),
            'phase1c linked record ' + target,
        )
    return len(targets)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('action', choices=['inputs', 'inputs-batch', 'seal', 'verify'])
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--target', action='append', default=[])
    p.add_argument('--compiler')
    p.add_argument('--setting', action='append', default=[])
    args = p.parse_args()
    build = args.build.resolve()
    if args.action == 'inputs':
        _write_target_inputs(build, args.target[-1] if args.target else None, args.compiler, args.setting)
    elif args.action == 'inputs-batch':
        src_map, comp = sources(), tool(args.compiler)
        desktop = _desktop_receipt() if any(t in ('vzlab-bench', 'vzlab-bench-3d') for t in args.target) else None
        for t in args.target:
            _write_target_inputs(build, t, args.compiler, args.setting,
                                 cached_sources=src_map, cached_compiler=comp, cached_desktop=desktop)
    elif args.action == 'seal':
        t = args.target[-1] if args.target else None
        atomic_json(directory(build, t) / 'record.json', verify_inputs(build, t))
    else:
        print('PASS', verify(build), 'Phase 1C source/compiler/generated/linked-artifact receipts')


if __name__ == '__main__':
    main()
