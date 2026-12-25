#!/usr/bin/env python3
"""Source/compiler/generated-code/linked-artifact receipts for Phase 1C targets."""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from _build_common import write_if_changed
from vhdl_provenance import ROOT, atomic_json, digest, identity, require_equal, tool


def sources():
    paths = []
    for pattern in [
        'src/**/*', 'apps/**/*', 'include/**/*', 'plugins/**/*', 'designs/**/*',
        'tests/**/*', 'tools/*.py', 'scripts/*.py', 'cmake/*.cmake',
        'boards/**/*', 'firmware/**/*', 'guest/**/*', 'patches/**/*',
        'CMakeLists.txt', 'CMakePresets.json', '*dependencies.lock.json',
    ]:
        paths += [p for p in ROOT.glob(pattern) if p.is_file() and '__pycache__' not in p.parts]
    return {str(p.relative_to(ROOT)): digest(p) for p in sorted(set(paths))}


def _desktop_receipt():
    data = json.loads((ROOT / '.deps/desktop-install.json').read_text())
    for name, expected in data['files'].items():
        require_equal(digest(ROOT / name), expected, 'desktop dependency ' + name)
    return data


def inputs(build, target, compiler, settings, *, cached_sources=None, cached_compiler=None, cached_desktop=None):
    generated = {}
    if target in ['vzlab_bench_native', 'vzlab_bench_broken']:
        variant = target.removeprefix('vzlab_bench_')
        paths = [build / 'bench_generated' / variant / name for name in ['model.v', 'provenance.json']]
        paths += [
            p for p in (build / f'CMakeFiles/{target}.dir/Vbench_{variant}.dir').iterdir()
            if p.suffix in ['.cpp', '.h'] or p.name == 'verilator_args.txt'
        ]
        generated = {str(p.relative_to(build)): digest(p) for p in sorted(paths)}
    desktop = {}
    if target in ('vzlab-bench', 'vzlab-bench-3d'):
        desktop = cached_desktop if cached_desktop is not None else _desktop_receipt()
    return dict(
        schema=1,
        target=target,
        sources=cached_sources if cached_sources is not None else sources(),
        generated=generated,
        compiler=cached_compiler if cached_compiler is not None else tool(compiler),
        settings=settings,
        desktop=desktop,
    )


def directory(build, target):
    return build / 'phase1c_receipts' / target


def _write_target_inputs(build, target, compiler, settings, *, cached_sources=None, cached_compiler=None, cached_desktop=None):
    data = inputs(
        build, target, compiler, settings,
        cached_sources=cached_sources, cached_compiler=cached_compiler, cached_desktop=cached_desktop,
    )
    data['inputs_id'] = identity(data)
    dest = directory(build, target)
    path = dest / 'inputs.json'
    if not path.exists() or json.loads(path.read_text()) != data:
        atomic_json(path, data)
    code = 'static const char identity[] __attribute__((used)) = "VZLAB_PHASE1C_ID:' + data['inputs_id'] + '";\n'
    write_if_changed(dest / 'identity.cpp', code)


def verify_inputs(build, target, *, cached_sources=None, cached_desktop=None, cached_compile_commands=None):
    path = directory(build, target) / 'inputs.json'
    data = json.loads(path.read_text())
    require_equal(data['inputs_id'], identity({k: v for k, v in data.items() if k != 'inputs_id'}), 'phase1c input identity')
    current = inputs(
        build, target, data['compiler']['path'], data['settings'],
        cached_sources=cached_sources, cached_desktop=cached_desktop,
    )
    require_equal({k: v for k, v in data.items() if k != 'inputs_id'}, current, 'phase1c current build inputs')
    artifact = build / (target + '.so' if target.startswith('vzlab_bench_') else target)
    require_equal(('VZLAB_PHASE1C_ID:' + data['inputs_id']).encode() + b'\0' in artifact.read_bytes(), True, 'phase1c compiled identity')
    all_cmds = (
        cached_compile_commands
        if cached_compile_commands is not None
        else json.loads((build / 'compile_commands.json').read_text())
    )
    commands = [row for row in all_cmds if f'CMakeFiles/{target}.dir/' in row['output']]
    require_equal(bool(commands), True, 'phase1c actual compiler commands')
    record = dict(
        target=target,
        inputs_id=data['inputs_id'],
        artifact_sha256=digest(artifact),
        inputs_sha256=digest(path),
        compile_commands=commands,
    )
    record['record_id'] = identity(record)
    return record


def verify(build):
    cache = {}
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if '=' in line and ':' in line.split('=', 1)[0] and not line.startswith('//'):
            name, value = line.split('=', 1)
            cache[name.split(':', 1)[0]] = value
    targets = ['vzlab-plsim', 'vzlabctl']
    if cache.get('VZLAB_VHDL') == 'ON':
        targets += ['vzlab_bench_native', 'vzlab_bench_broken']
    if cache.get('VZLAB_BENCH') == 'ON':
        targets += ['vzlab-bench', 'vzlab-bench-3d']
    src_map = sources()
    desktop_map = _desktop_receipt() if cache.get('VZLAB_BENCH') == 'ON' else None
    all_cmds = json.loads((build / 'compile_commands.json').read_text())
    count = 0
    for target in targets:
        path = directory(build, target)
        data = json.loads((path / 'inputs.json').read_text())
        settings = dict(s.split('=', 1) for s in data['settings'])
        for name, key in [
            ('build_type', 'CMAKE_BUILD_TYPE'), ('ubsan', 'VZLAB_UBSAN'),
            ('bench', 'VZLAB_BENCH'), ('arm', 'VZLAB_ARM'), ('linux', 'VZLAB_LINUX'),
        ]:
            require_equal(settings[name], cache.get(key, 'OFF'), 'configured Phase 1C ' + name)
        require_equal(
            json.loads((path / 'record.json').read_text()),
            verify_inputs(build, target, cached_sources=src_map, cached_desktop=desktop_map, cached_compile_commands=all_cmds),
            'phase1c linked record ' + target,
        )
        count += 1
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['inputs', 'inputs-batch', 'seal', 'verify'])
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--target', action='append', default=[])
    parser.add_argument('--compiler')
    parser.add_argument('--setting', action='append', default=[])
    args = parser.parse_args()
    build = args.build.resolve()
    if args.action == 'inputs':
        target = args.target[-1] if args.target else None
        _write_target_inputs(build, target, args.compiler, args.setting)
    elif args.action == 'inputs-batch':
        src_map = sources()
        comp_info = tool(args.compiler)
        need_desktop = any(t in ('vzlab-bench', 'vzlab-bench-3d') for t in args.target)
        desktop_map = _desktop_receipt() if need_desktop else None
        for target in args.target:
            _write_target_inputs(
                build, target, args.compiler, args.setting,
                cached_sources=src_map, cached_compiler=comp_info, cached_desktop=desktop_map,
            )
    elif args.action == 'seal':
        target = args.target[-1] if args.target else None
        atomic_json(directory(build, target) / 'record.json', verify_inputs(build, target))
    else:
        print('PASS', verify(build), 'Phase 1C source/compiler/generated/linked-artifact receipts')


if __name__ == '__main__':
    main()
