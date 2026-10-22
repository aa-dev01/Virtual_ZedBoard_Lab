#!/usr/bin/env python3
"""Build receipts for project C DSOs; external plugins need not carry a receipt."""
import argparse
import json
from pathlib import Path
import subprocess

from vhdl_provenance import ROOT, atomic_json, digest, identity, require_equal, tool


def directory(build, target):
    return build / 'public_plugins' / target


def source_files(source):
    files = [ROOT / source, ROOT / 'CMakeLists.txt', ROOT / 'cmake/Plugins.cmake',
             ROOT / 'src/plugin/exports.map', ROOT / 'tools/plugin_provenance.py',
             ROOT / 'tools/vhdl_provenance.py', ROOT / 'dependencies.lock.json']
    files += list((ROOT / 'include').rglob('*.h'))
    if source.startswith('tests/'):
        files += list((ROOT / 'tests/plugins').glob('*.h'))
    return {str(p.relative_to(ROOT)): digest(p) for p in sorted(set(files))}


def create(args):
    data = dict(schema=1, target=args.target, source=args.source, source_sha256=source_files(args.source),
                compiler=tool(args.compiler), settings=args.setting)
    data['inputs_id'] = identity(data)
    dest = directory(args.build, args.target)
    path = dest / 'build-inputs.json'
    if not path.exists() or json.loads(path.read_text()) != data:
        atomic_json(path, data)
    source = dest / 'build-identity.c'
    text = 'static const char build_identity[] __attribute__((used)) = "VZLAB_BUILD_ID:' + data['inputs_id'] + '";\n'
    if not source.exists() or source.read_text() != text:
        source.write_text(text)


def inputs(build, target):
    path = directory(build, target) / 'build-inputs.json'
    data = json.loads(path.read_text())
    require_equal(data['inputs_id'], identity({k:v for k,v in data.items() if k != 'inputs_id'}), 'plugin inputs identity')
    require_equal(data['target'], target, 'plugin target')
    current = source_files(data['source'])
    require_equal(set(data['source_sha256']), set(current), 'plugin input inventory')
    for name, value in current.items():
        require_equal(data['source_sha256'][name], value, 'plugin source input ' + name)
    require_equal(data['compiler'], tool(data['compiler']['path']), 'plugin C compiler')
    marker = ('VZLAB_BUILD_ID:' + data['inputs_id']).encode() + b'\0'
    if marker not in (build / (target + '.so')).read_bytes():
        raise RuntimeError('plugin compiled identity mismatch; coherent rebuild required')
    return data


def commands(build, target):
    rows = [c for c in json.loads((build / 'compile_commands.json').read_text()) if f'CMakeFiles/{target}.dir/' in c['output']]
    if not rows: raise RuntimeError('plugin compiler commands missing')
    return rows


def seal(build, target):
    data = inputs(build, target)
    record = dict(target=target, inputs_id=data['inputs_id'],
                  inputs_sha256=digest(directory(build,target) / 'build-inputs.json'),
                  artifact_sha256=digest(build / (target + '.so')), compile_commands=commands(build,target))
    record['record_id'] = identity(record)
    atomic_json(directory(build,target) / 'build-record.json', record)


def verify(build, target):
    data = inputs(build, target)
    record = json.loads((directory(build,target) / 'build-record.json').read_text())
    require_equal(record['record_id'], identity({k:v for k,v in record.items() if k != 'record_id'}), 'plugin record identity')
    for field, value in dict(target=target, inputs_id=data['inputs_id'],
        inputs_sha256=digest(directory(build,target) / 'build-inputs.json'),
        artifact_sha256=digest(build / (target + '.so')), compile_commands=commands(build,target)).items():
        require_equal(record[field], value, 'plugin ' + field)
    return dict(inputs=data, record=record)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('command', choices=['inputs','seal','verify'])
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--target'); p.add_argument('--source'); p.add_argument('--compiler')
    p.add_argument('--setting', action='append', default=[])
    p.add_argument('--output', type=Path)
    args = p.parse_args(); args.build = args.build.resolve()
    if args.command == 'inputs': create(args)
    elif args.command == 'seal': seal(args.build,args.target)
    else:
        result = {path.name:verify(args.build,path.name) for path in sorted((args.build/'public_plugins').iterdir()) if path.is_dir()}
        for name in ['vzlab-plugin-tests','vzlab-device-demo','libvzlab_plugin_host.a']:
            if (args.build/name).exists(): result[name] = dict(artifact_sha256=digest(args.build/name))
        if args.output: atomic_json(args.output,result)
        print('PASS public C plugin source/compiler/compiled-identity/artifact receipts')


if __name__ == '__main__': main()
