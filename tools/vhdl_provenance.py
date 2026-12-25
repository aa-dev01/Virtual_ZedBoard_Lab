#!/usr/bin/env python3
"""Local build receipts; detect stale/mixed artifacts, not hostile signed attestation."""
import argparse
import hashlib
import json
from pathlib import Path

from _build_common import ROOT, probe_tool_version, write_if_changed, write_json_atomic

REGISTRY = ROOT / 'designs/vhdl/contracts.json'
GHDL = ROOT / '.deps/install/ghdl/bin/ghdl'


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def identity(data):
    return hashlib.sha256(json.dumps(data, sort_keys=True, separators=(',', ':')).encode()).hexdigest()


def atomic_json(path, data):
    write_json_atomic(path, data, sort_keys=False)


def require_equal(actual, expected, field):
    if actual != expected:
        raise RuntimeError(f'inconsistent provenance: {field}; rebuild the affected target')


def tool(path):
    path = Path(path).resolve()
    return dict(path=str(path), sha256=digest(path), version=probe_tool_version(path))


def ghdl_identity():
    lock = json.loads((ROOT / 'dependencies.lock.json').read_text())['ghdl']
    require_equal(digest(GHDL), lock['executable_sha256'], 'pinned GHDL executable SHA-256')
    actual = tool(GHDL)
    if not actual['version'].startswith('GHDL 6.0.0 (6.0.0.r0.ge589c698c)'):
        raise RuntimeError('Pinned GHDL 6.0.0/e589c698c is required')
    return dict(**actual, lock=lock)


def reviewed_sources(spec, *, reviews=None):
    reviews = json.loads(REGISTRY.read_text())['source_reviews'] if reviews is None else reviews
    for source in spec['sources']:
        if source not in reviews or digest(ROOT / source) != reviews[source]['sha256']:
            raise RuntimeError(f'unreviewed source content: {source}; no arbitrary-VHDL certification')
    return {s: reviews[s] for s in spec['sources']}


def generation_commands(spec, directory):
    work = directory / 'synthesis-work'
    return [[str(x) for x in cmd] for cmd in (
        [GHDL, '-a', '--std=08', f'--workdir={work}', *[ROOT / s for s in spec['sources']]],
        [GHDL, '--synth', '--std=08', f'--workdir={work}', '--out=verilog',
         *[f'-g{k}={str(v).lower()}' for k, v in spec.get('generics', {}).items()], spec['top']],
    )]


def verify_prepared(model, directory, *, reg=None, ghdl=None, reg_hash=None):
    reg = json.loads(REGISTRY.read_text()) if reg is None else reg
    spec = reg['models'][model]
    reviews = reviewed_sources(spec, reviews=reg['source_reviews'])
    prov = json.loads((directory / 'provenance.json').read_text())
    ghdl = ghdl_identity() if ghdl is None else ghdl
    expected = dict(
        model=model, top=spec['top'], generics=spec.get('generics', {}),
        status='negative-control-only' if spec.get('negative_control') else 'candidate-not-yet-qualified',
        sources={s: digest(ROOT / s) for s in spec['sources']},
        contract_sha256=digest(REGISTRY) if reg_hash is None else reg_hash,
        ghdl=ghdl['version'], ghdl_tool=ghdl, ghdl_lock=ghdl['lock'],
        commands=generation_commands(spec, directory),
        netlist_sha256=digest(directory / 'model.v'), audit_sha256=digest(directory / 'audit.json'),
    )
    for field, value in expected.items():
        require_equal(prov.get(field), value, field)
    require_equal(set(prov), set(expected), 'provenance field inventory')
    audit = json.loads((directory / 'audit.json').read_text())
    require_equal(audit['frontend_sha256'], digest(directory / 'frontend.xml'), 'frontend_sha256')
    require_equal(set(audit['sources']), set(spec['sources']), 'audit sources')
    for source, review in reviews.items():
        for field, value in dict(sha256=review['sha256'], reviewed_policies=review['signals'],
                                 registered_outputs=review.get('registered_outputs', [])).items():
            require_equal(audit['sources'][source].get(field), value, f'audit {source} {field}')
    if audit['diagnostics'] and not spec.get('negative_control'):
        raise RuntimeError('unsupported assumptions in positive build audit')
    return prov


def _base_project_hashes():
    paths = [
        'CMakeLists.txt', 'cmake/Vhdl.cmake', 'dependencies.lock.json', 'desktop-dependencies.lock.json',
        'tools/vhdl.py', 'tools/vhdl_provenance.py', 'tools/vhdl_attempt.py',
        'cmake/Plugins.cmake', 'tools/plugin_provenance.py',
        *(str(p.relative_to(ROOT)) for p in (ROOT / 'include').rglob('*.h')),
        *(str(p.relative_to(ROOT)) for p in (ROOT / 'plugins').rglob('*.c')),
        *(str(p.relative_to(ROOT)) for p in (ROOT / 'cmake').glob('*.cmake')),
    ]
    return {s: digest(ROOT / s) for s in sorted(set(paths))}


def input_files(model, build, *, base_project=None, reg=None):
    proj = dict(_base_project_hashes() if base_project is None else base_project)
    if model == 'runner':
        extra = ['apps/plsim/vhdl_runner.cpp',
                 *(str(p.relative_to(ROOT)) for p in (ROOT / 'src').rglob('*') if p.suffix in ('.cpp', '.hpp', '.h'))]
        generated = []
    else:
        reg = json.loads(REGISTRY.read_text()) if reg is None else reg
        extra = ['src/model/fixture.cpp', 'src/model/private_abi.h', 'src/model/exports.map',
                 'designs/vhdl/contracts.json', *reg['models'][model]['sources']]
        d = build / 'vhdl_generated' / model
        generated = [d / n for n in ('provenance.json', 'model.v', 'audit.json', 'frontend.xml')]
        cpp = build / f'CMakeFiles/vzlab_vhdl_{model}.dir/Vhdl_{model}.dir'
        generated += [p for p in cpp.iterdir() if p.suffix in ('.cpp', '.h') or p.name == 'verilator_args.txt']
        if not any(p.suffix == '.cpp' for p in generated):
            raise RuntimeError('missing Verilator generated C++ inputs')
    for s in extra:
        if s not in proj:
            proj[s] = digest(ROOT / s)
    return dict(project=dict(sorted(proj.items())),
                generated={str(p.relative_to(build)): digest(p) for p in sorted(generated)})


def inputs_path(model, build):
    return build / 'vhdl_generated' / model / 'build-inputs.json'


def identity_source(identifier):
    return 'namespace { __attribute__((used)) const char build_identity[] = "VZLAB_BUILD_ID:' + identifier + '"; }\n'


def create_inputs(model, build, compiler, verilator, settings, *, cached=None):
    reg = cached['reg'] if cached else None
    ghdl = cached['ghdl'] if cached else None
    reg_hash = cached['reg_hash'] if cached else None
    if model != 'runner':
        verify_prepared(model, build / 'vhdl_generated' / model, reg=reg, ghdl=ghdl, reg_hash=reg_hash)
    comp_info = cached['compiler'] if cached else tool(compiler)
    ver_info = cached['verilator'] if cached else tool(verilator)
    if not ver_info['version'].startswith('Verilator 5.052 '):
        raise RuntimeError('Pinned Verilator 5.052 is required')
    data = dict(schema=1, model=model,
                files=input_files(model, build, base_project=cached['base_project'] if cached else None, reg=reg),
                compiler=comp_info, verilator=ver_info, settings=settings)
    data['inputs_id'] = identity(data)
    path = inputs_path(model, build)
    if not path.exists() or json.loads(path.read_text()) != data:
        atomic_json(path, data)
    write_if_changed(path.with_name('build-identity.cpp'), identity_source(data['inputs_id']))
    return data['inputs_id']


def verify_inputs(model, build):
    data = json.loads(inputs_path(model, build).read_text())
    require_equal(data['inputs_id'], identity({k: v for k, v in data.items() if k != 'inputs_id'}), 'build inputs identity')
    require_equal(data['model'], model, 'build inputs model')
    require_equal(inputs_path(model, build).with_name('build-identity.cpp').read_text(),
                  identity_source(data['inputs_id']), 'compiled identity source')
    current = input_files(model, build)
    for cat in ('project', 'generated'):
        require_equal(set(data['files'][cat]), set(current[cat]), f'{cat} input inventory')
        for name, value in current[cat].items():
            require_equal(data['files'][cat][name], value, f'{cat} input {name}')
    for name in ('compiler', 'verilator'):
        require_equal(data[name], tool(data[name]['path']), f'{name} tool')
    if model != 'runner':
        verify_prepared(model, build / 'vhdl_generated' / model)
    return data


def artifact(model, build):
    return build / ('vzlab-vhdl-runner' if model == 'runner' else f'vzlab_vhdl_{model}.so')


def compile_commands(model, build):
    target = 'vzlab-vhdl-runner' if model == 'runner' else f'vzlab_vhdl_{model}'
    cmds = [row for row in json.loads((build / 'compile_commands.json').read_text()) if f'CMakeFiles/{target}.dir/' in row['output']]
    if not cmds:
        raise RuntimeError(f'missing actual compiler commands for {target}')
    return cmds


def embedded_identity(model, build, inputs):
    if ('VZLAB_BUILD_ID:' + inputs['inputs_id']).encode() + b'\0' not in artifact(model, build).read_bytes():
        raise RuntimeError(f'inconsistent provenance: {model} compiled build identity; rebuild the target')


def seal(model, build):
    inp = verify_inputs(model, build)
    embedded_identity(model, build, inp)
    rec = dict(schema=1, model=model, inputs_id=inp['inputs_id'],
               inputs_sha256=digest(inputs_path(model, build)), artifact_sha256=digest(artifact(model, build)),
               compile_commands=compile_commands(model, build))
    rec['record_id'] = identity(rec)
    atomic_json(inputs_path(model, build).with_name('build-record.json'), rec)


def verify_build(model, build):
    prov = None if model == 'runner' else verify_prepared(model, build / 'vhdl_generated' / model)
    inp = verify_inputs(model, build)
    rec = json.loads(inputs_path(model, build).with_name('build-record.json').read_text())
    require_equal(rec['record_id'], identity({k: v for k, v in rec.items() if k != 'record_id'}), 'build record identity')
    for field, value in dict(model=model, inputs_id=inp['inputs_id'], inputs_sha256=digest(inputs_path(model, build)),
                             artifact_sha256=digest(artifact(model, build)), compile_commands=compile_commands(model, build)).items():
        require_equal(rec.get(field), value, f'{model} {field}')
    embedded_identity(model, build, inp)
    return dict(inputs=inp, record=rec, provenance=prov)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('command', choices=['inputs', 'inputs-batch', 'seal'])
    p.add_argument('--model', action='append', default=[])
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--compiler')
    p.add_argument('--verilator')
    p.add_argument('--setting', action='append', default=[])
    args = p.parse_args()
    build = args.build.resolve()
    if args.command == 'inputs':
        print(create_inputs(args.model[-1], build, args.compiler, args.verilator, args.setting))
    elif args.command == 'inputs-batch':
        cached = dict(
            reg=json.loads(REGISTRY.read_text()), reg_hash=digest(REGISTRY), ghdl=ghdl_identity(),
            compiler=tool(args.compiler), verilator=tool(args.verilator), base_project=_base_project_hashes(),
        )
        for m in args.model:
            create_inputs(m, build, args.compiler, args.verilator, args.setting, cached=cached)
    else:
        seal(args.model[-1], build)


if __name__ == '__main__':
    main()
