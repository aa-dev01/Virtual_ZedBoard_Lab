#!/usr/bin/env python3
"""Local build receipts; detect stale/mixed artifacts, not hostile signed attestation."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
REGISTRY = ROOT / 'designs/vhdl/contracts.json'
GHDL = ROOT / '.deps/install/ghdl/bin/ghdl'


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def identity(data):
    return hashlib.sha256(json.dumps(data, sort_keys=True, separators=(',', ':')).encode()).hexdigest()


def atomic_json(path, data):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode='w', dir=path.parent, delete=False) as stream:
        temporary = Path(stream.name)
        try:
            stream.write(json.dumps(data, indent=2) + '\n')
            stream.flush()
            os.fsync(stream.fileno())
        except BaseException:
            temporary.unlink(missing_ok=True)
            raise
    try:
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def require_equal(actual, expected, field):
    if actual != expected:
        raise RuntimeError(f'inconsistent provenance: {field}; rebuild the affected target')


def tool(path):
    path = Path(path).resolve()
    return dict(path=str(path), sha256=digest(path),
                version=subprocess.check_output([str(path), '--version'], text=True, timeout=10).strip())


def ghdl_identity():
    lock = json.loads((ROOT / 'dependencies.lock.json').read_text())['ghdl']
    # Check bytes before executing; the executable hash was extracted from the
    # SHA-256-verified locked release archive, not learned from this installation.
    require_equal(digest(GHDL), lock['executable_sha256'], 'pinned GHDL executable SHA-256')
    actual = tool(GHDL)
    if not actual['version'].startswith('GHDL 6.0.0 (6.0.0.r0.ge589c698c)'):
        raise RuntimeError('Pinned GHDL 6.0.0/e589c698c is required')
    return dict(**actual, lock=lock)


def reviewed_sources(spec):
    reviews = json.loads(REGISTRY.read_text())['source_reviews']
    for source in spec['sources']:
        if source not in reviews or digest(ROOT / source) != reviews[source]['sha256']:
            raise RuntimeError(f'unreviewed source content: {source}; no arbitrary-VHDL certification')
    return {s: reviews[s] for s in spec['sources']}


def generation_commands(spec, directory):
    work = directory / 'synthesis-work'
    return [[str(x) for x in command] for command in [
        [GHDL, '-a', '--std=08', f'--workdir={work}', *[ROOT / s for s in spec['sources']]],
        [GHDL, '--synth', '--std=08', f'--workdir={work}', '--out=verilog',
         *[f'-g{k}={str(v).lower()}' for k, v in spec.get('generics', {}).items()], spec['top']]]]


def verify_prepared(model, directory):
    spec = json.loads(REGISTRY.read_text())['models'][model]
    reviews = reviewed_sources(spec)
    provenance = json.loads((directory / 'provenance.json').read_text())
    ghdl = ghdl_identity()
    expected = dict(model=model, top=spec['top'], generics=spec.get('generics', {}),
                    status='negative-control-only' if spec.get('negative_control') else 'candidate-not-yet-qualified',
                    sources={s: digest(ROOT / s) for s in spec['sources']},
                    contract_sha256=digest(REGISTRY), ghdl=ghdl['version'], ghdl_tool=ghdl,
                    ghdl_lock=ghdl['lock'], commands=generation_commands(spec, directory),
                    netlist_sha256=digest(directory / 'model.v'), audit_sha256=digest(directory / 'audit.json'))
    for field, value in expected.items():
        require_equal(provenance.get(field), value, field)
    require_equal(set(provenance), set(expected), 'provenance field inventory')
    audit = json.loads((directory / 'audit.json').read_text())
    require_equal(audit['frontend_sha256'], digest(directory / 'frontend.xml'), 'frontend_sha256')
    require_equal(set(audit['sources']), set(spec['sources']), 'audit sources')
    for source, review in reviews.items():
        for field, value in dict(sha256=review['sha256'], reviewed_policies=review['signals'],
                                 registered_outputs=review.get('registered_outputs', [])).items():
            require_equal(audit['sources'][source].get(field), value, f'audit {source} {field}')
    if audit['diagnostics'] and not spec.get('negative_control'):
        raise RuntimeError('unsupported assumptions in positive build audit')
    return provenance


def input_files(model, build):
    project = ['CMakeLists.txt', 'cmake/Vhdl.cmake', 'dependencies.lock.json',
               'tools/vhdl.py', 'tools/vhdl_provenance.py', 'tools/vhdl_attempt.py',
               'cmake/Plugins.cmake', 'tools/plugin_provenance.py']
    project += [str(p.relative_to(ROOT)) for p in (ROOT / 'include').rglob('*.h')]
    project += [str(p.relative_to(ROOT)) for p in (ROOT / 'plugins').rglob('*.c')]
    project += [str(p.relative_to(ROOT)) for p in (ROOT / 'cmake').glob('*.cmake')]
    project += ['desktop-dependencies.lock.json']
    if model == 'runner':
        project += ['apps/plsim/vhdl_runner.cpp']
        project += [str(p.relative_to(ROOT)) for p in (ROOT / 'src').rglob('*') if p.suffix in ['.cpp', '.hpp', '.h']]
        generated = []
    else:
        project += ['src/model/fixture.cpp', 'src/model/private_abi.h', 'src/model/exports.map',
                    'designs/vhdl/contracts.json']
        directory = build / 'vhdl_generated' / model
        project += json.loads(REGISTRY.read_text())['models'][model]['sources']
        generated = [directory / name for name in ['provenance.json', 'model.v', 'audit.json', 'frontend.xml']]
        cpp = build / f'CMakeFiles/vzlab_vhdl_{model}.dir/Vhdl_{model}.dir'
        generated += [p for p in cpp.iterdir() if p.suffix in ['.cpp', '.h'] or p.name == 'verilator_args.txt']
        if not any(p.suffix == '.cpp' for p in generated):
            raise RuntimeError('missing Verilator generated C++ inputs')
    return dict(project={s: digest(ROOT / s) for s in sorted(set(project))},
                generated={str(p.relative_to(build)): digest(p) for p in sorted(generated)})


def inputs_path(model, build):
    return build / 'vhdl_generated' / model / 'build-inputs.json'


def identity_source(identifier):
    return 'namespace { __attribute__((used)) const char build_identity[] = "VZLAB_BUILD_ID:' + identifier + '"; }\n'


def create_inputs(model, build, compiler, verilator, settings):
    if model != 'runner':
        verify_prepared(model, build / 'vhdl_generated' / model)
    data = dict(schema=1, model=model, files=input_files(model, build),
                compiler=tool(compiler), verilator=tool(verilator), settings=settings)
    if not data['verilator']['version'].startswith('Verilator 5.052 '):
        raise RuntimeError('Pinned Verilator 5.052 is required')
    data['inputs_id'] = identity(data)
    path = inputs_path(model, build)
    if not path.exists() or json.loads(path.read_text()) != data:
        atomic_json(path, data)
    source = path.with_name('build-identity.cpp')
    text = identity_source(data['inputs_id'])
    if not source.exists() or source.read_text() != text:
        source.write_text(text)
    return data['inputs_id']


def verify_inputs(model, build):
    data = json.loads(inputs_path(model, build).read_text())
    unsigned = {k: v for k, v in data.items() if k != 'inputs_id'}
    require_equal(data['inputs_id'], identity(unsigned), 'build inputs identity')
    require_equal(data['model'], model, 'build inputs model')
    require_equal(inputs_path(model, build).with_name('build-identity.cpp').read_text(),
                  identity_source(data['inputs_id']), 'compiled identity source')
    current = input_files(model, build)
    for category in ['project', 'generated']:
        require_equal(set(data['files'][category]), set(current[category]), f'{category} input inventory')
        for name, value in current[category].items():
            require_equal(data['files'][category][name], value, f'{category} input {name}')
    for name in ['compiler', 'verilator']:
        require_equal(data[name], tool(data[name]['path']), f'{name} tool')
    if model != 'runner':
        verify_prepared(model, build / 'vhdl_generated' / model)
    return data


def artifact(model, build):
    return build / ('vzlab-vhdl-runner' if model == 'runner' else f'vzlab_vhdl_{model}.so')


def compile_commands(model, build):
    target = 'vzlab-vhdl-runner' if model == 'runner' else f'vzlab_vhdl_{model}'
    commands = [row for row in json.loads((build / 'compile_commands.json').read_text())
                if f'CMakeFiles/{target}.dir/' in row['output']]
    if not commands:
        raise RuntimeError(f'missing actual compiler commands for {target}')
    return commands


def embedded_identity(model, build, inputs):
    marker = ('VZLAB_BUILD_ID:' + inputs['inputs_id']).encode() + b'\0'
    if marker not in artifact(model, build).read_bytes():
        raise RuntimeError(f'inconsistent provenance: {model} compiled build identity; rebuild the target')


def seal(model, build):
    inputs = verify_inputs(model, build)
    embedded_identity(model, build, inputs)
    record = dict(schema=1, model=model, inputs_id=inputs['inputs_id'],
                  inputs_sha256=digest(inputs_path(model, build)), artifact_sha256=digest(artifact(model, build)),
                  compile_commands=compile_commands(model, build))
    record['record_id'] = identity(record)
    atomic_json(inputs_path(model, build).with_name('build-record.json'), record)


def verify_build(model, build):
    # Validate claimed generation fields before the aggregate receipt, so stale
    # top/generic/source/netlist metadata gets an actionable field diagnostic.
    provenance = None if model == 'runner' else verify_prepared(model, build / 'vhdl_generated' / model)
    inputs = verify_inputs(model, build)
    record = json.loads(inputs_path(model, build).with_name('build-record.json').read_text())
    require_equal(record['record_id'], identity({k: v for k, v in record.items() if k != 'record_id'}), 'build record identity')
    for field, value in dict(model=model, inputs_id=inputs['inputs_id'], inputs_sha256=digest(inputs_path(model, build)),
                              artifact_sha256=digest(artifact(model, build)), compile_commands=compile_commands(model, build)).items():
        require_equal(record.get(field), value, f'{model} {field}')
    embedded_identity(model, build, inputs)
    return dict(inputs=inputs, record=record, provenance=provenance)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=['inputs', 'seal'])
    parser.add_argument('--model', required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--compiler')
    parser.add_argument('--verilator')
    parser.add_argument('--setting', action='append', default=[])
    args = parser.parse_args()
    if args.command == 'inputs':
        print(create_inputs(args.model, args.build.resolve(), args.compiler, args.verilator, args.setting))
    else:
        seal(args.model, args.build.resolve())


if __name__ == '__main__':
    main()
