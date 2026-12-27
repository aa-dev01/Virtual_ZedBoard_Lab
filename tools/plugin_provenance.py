#!/usr/bin/env python3
"""Build receipts for project C DSOs; external plugins need not carry a receipt."""
import argparse
import json
from pathlib import Path

from _build_common import write_if_changed
from vhdl_provenance import ROOT, atomic_json, digest, identity, require_equal, tool


def directory(build, target):
    return build / 'public_plugins' / target


def _shared_hashes():
    files = [
        ROOT / 'CMakeLists.txt', ROOT / 'cmake/Plugins.cmake', ROOT / 'src/plugin/exports.map',
        ROOT / 'tools/plugin_provenance.py', ROOT / 'tools/vhdl_provenance.py', ROOT / 'dependencies.lock.json',
        *(ROOT / 'include').rglob('*.h'),
    ]
    return {str(p.relative_to(ROOT)): digest(p) for p in sorted(set(files))}


def source_files(source, *, shared=None, test_headers=None):
    res = dict(_shared_hashes() if shared is None else shared)
    res[source] = digest(ROOT / source)
    if source.startswith('tests/'):
        th = {str(p.relative_to(ROOT)): digest(p) for p in (ROOT / 'tests/plugins').glob('*.h')} if test_headers is None else test_headers
        res.update(th)
    return dict(sorted(res.items()))


def _write_one(build, target, source, compiler_info, settings, *, shared=None, test_headers=None):
    data = dict(schema=1, target=target, source=source,
                source_sha256=source_files(source, shared=shared, test_headers=test_headers),
                compiler=compiler_info, settings=settings)
    data['inputs_id'] = identity(data)
    dest = directory(build, target)
    path = dest / 'build-inputs.json'
    if not path.exists() or json.loads(path.read_text()) != data:
        atomic_json(path, data)
    write_if_changed(dest / 'build-identity.c',
                     f'static const char build_identity[] __attribute__((used)) = "VZLAB_BUILD_ID:{data["inputs_id"]}";\n')


def create(args):
    _write_one(args.build, args.target, args.source, tool(args.compiler), args.setting)


def inputs(build, target):
    data = json.loads((directory(build, target) / 'build-inputs.json').read_text())
    require_equal(data['inputs_id'], identity({k: v for k, v in data.items() if k != 'inputs_id'}), 'plugin inputs identity')
    require_equal(data['target'], target, 'plugin target')
    current = source_files(data['source'])
    require_equal(set(data['source_sha256']), set(current), 'plugin input inventory')
    for name, value in current.items():
        require_equal(data['source_sha256'][name], value, 'plugin source input ' + name)
    require_equal(data['compiler'], tool(data['compiler']['path']), 'plugin C compiler')
    if ('VZLAB_BUILD_ID:' + data['inputs_id']).encode() + b'\0' not in (build / f'{target}.so').read_bytes():
        raise RuntimeError('plugin compiled identity mismatch; coherent rebuild required')
    return data


def commands(build, target):
    rows = [c for c in json.loads((build / 'compile_commands.json').read_text()) if f'CMakeFiles/{target}.dir/' in c['output']]
    if not rows:
        raise RuntimeError('plugin compiler commands missing')
    return rows


def seal(build, target):
    data = inputs(build, target)
    rec = dict(target=target, inputs_id=data['inputs_id'],
               inputs_sha256=digest(directory(build, target) / 'build-inputs.json'),
               artifact_sha256=digest(build / f'{target}.so'), compile_commands=commands(build, target))
    rec['record_id'] = identity(rec)
    atomic_json(directory(build, target) / 'build-record.json', rec)


def verify(build, target):
    data = inputs(build, target)
    rec = json.loads((directory(build, target) / 'build-record.json').read_text())
    require_equal(rec['record_id'], identity({k: v for k, v in rec.items() if k != 'record_id'}), 'plugin record identity')
    for field, value in dict(target=target, inputs_id=data['inputs_id'],
                             inputs_sha256=digest(directory(build, target) / 'build-inputs.json'),
                             artifact_sha256=digest(build / f'{target}.so'), compile_commands=commands(build, target)).items():
        require_equal(rec[field], value, 'plugin ' + field)
    return dict(inputs=data, record=rec)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('command', choices=['inputs', 'inputs-batch', 'seal', 'verify'])
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--target'); p.add_argument('--source'); p.add_argument('--compiler')
    p.add_argument('--item', action='append', default=[])
    p.add_argument('--setting', action='append', default=[])
    p.add_argument('--output', type=Path)
    args = p.parse_args()
    args.build = args.build.resolve()
    if args.command == 'inputs':
        create(args)
    elif args.command == 'inputs-batch':
        shared = _shared_hashes()
        th = {str(x.relative_to(ROOT)): digest(x) for x in (ROOT / 'tests/plugins').glob('*.h')}
        comp = tool(args.compiler)
        for spec in args.item:
            target, source, defs = spec.split('|', 2)
            _write_one(args.build, target, source, comp, [*args.setting, f'definitions={defs}'], shared=shared, test_headers=th)
    elif args.command == 'seal':
        seal(args.build, args.target)
    else:
        res = {d.name: verify(args.build, d.name) for d in sorted((args.build / 'public_plugins').iterdir()) if d.is_dir()}
        for name in ('vzlab-plugin-tests', 'vzlab-device-demo', 'libvzlab_plugin_host.a'):
            if (args.build / name).exists():
                res[name] = dict(artifact_sha256=digest(args.build / name))
        if args.output:
            atomic_json(args.output, res)
        print('PASS public C plugin source/compiler/compiled-identity/artifact receipts')


if __name__ == '__main__':
    main()
