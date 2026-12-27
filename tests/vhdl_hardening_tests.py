#!/usr/bin/env python3
"""Fresh hardening regressions; injected orchestration faults are labeled below."""
import argparse
from contextlib import contextmanager
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import vhdl
import vhdl_provenance as provenance
from vhdl_attempt import attempt


def read(path):
    return json.loads(path.read_text())


def expect_failure(call, diagnostic):
    try:
        call()
    except Exception as error:
        assert diagnostic in str(error), f'expected {diagnostic!r}, received {error!r}'
    else:
        raise AssertionError(f'missed defect: {diagnostic}')


def lifecycle(build, root):
    output = root / 'qualification'
    current = output / 'feedback--core/result.json'
    vhdl.qualify('feedback', 'core', build, output)
    success = read(current)
    bundle = current.parent / success['evidence_directory']
    original = {p: p.read_bytes() for p in bundle.rglob('*') if p.is_file()}
    assert success['state'] == 'completed' and success['status'] == 'fixture-qualified'
    assert read(bundle / 'reference-tool.json') == provenance.ghdl_identity()
    real_run = vhdl.run
    # Execute the actual pinned reference and Verilator/SystemC workers. Inject
    # output corruption or an actual failing/timed-out child at a named boundary;
    # these are lifecycle fault controls, not additional HDL design claims.
    failures = [('corrupt-fast-output', 'fast-zero-1', 'mismatch addr'),
                ('child-exit', 'fast-zero-1', 'failed (23)'),
                ('child-exit', 'reference-analyze', 'failed (23)'),
                ('child-exit', 'reference-elaborate', 'failed (23)'),
                ('child-exit', 'reference-run', 'failed (23)'),
                ('child-timeout', 'fast-zero-1', 'timed out'),
                ('child-timeout', 'reference-run', 'timed out'),
                ('launch-error', 'fast-zero-1', 'could not start')]
    identifiers = {success['attempt_id']}
    for fault, boundary, diagnostic in failures:
        def injected(command, directory, name, timeout=20):
            running = read(current)
            assert running['state'] == running['status'] == 'running'
            assert directory == current.parent / running['evidence_directory']
            if name != boundary:
                return real_run(command, directory, name, timeout)
            if fault == 'child-exit':
                return real_run([sys.executable, '-c', 'import sys; print("injected child failure", flush=True); sys.exit(23)'], directory, name)
            if fault == 'child-timeout':
                return real_run([sys.executable, '-c', 'import time; print("before injected timeout", flush=True); time.sleep(60)'], directory, name, timeout=0.15)
            if fault == 'launch-error':
                return real_run([root / 'nonexistent-executable'], directory, name)
            result = real_run(command, directory, name, timeout)
            actual = Path(command[command.index('--output') + 1])
            lines = actual.read_text().splitlines()
            fields = lines[1].split(',')
            fields[1] = '11111111'  # addr at the reset-settled first observation
            lines[1] = ','.join(fields)
            actual.write_text('\n'.join(lines) + '\n')
            return result
        with patch.object(vhdl, 'run', injected):
            expect_failure(lambda: vhdl.qualify('feedback', 'core', build, output), diagnostic)
        failed = read(current)
        assert failed['state'] == failed['status'] == 'failed'
        assert diagnostic in failed['diagnostic']
        assert failed['attempt_id'] not in identifiers
        identifiers.add(failed['attempt_id'])
        failed_dir = current.parent / failed['evidence_directory']
        assert read(failed_dir / 'attempt.json')['state'] == 'failed'
        assert all(p.read_bytes() == data for p, data in original.items()), 'earlier success evidence was overwritten'
        if fault != 'corrupt-fast-output':
            log = (failed_dir / (boundary + '.log')).read_text()
            assert diagnostic in log or fault == 'child-exit' and 'injected child failure' in log
            if fault == 'child-timeout':
                assert 'before injected timeout' in log, 'lost partial child output'
        print(f'PASS lifecycle {fault} at {boundary}: failed current manifest; prior bundle unchanged')
    # The review's module-swap reproduction now fails at provenance admission,
    # while retaining the previous successful bundle and its original hashes.
    with read_overlay({build / 'vzlab_vhdl_core.so': (build / 'vzlab_vhdl_bad_step.so').read_bytes()}):
        expect_failure(lambda: vhdl.qualify('feedback', 'core', build, output), 'core artifact_sha256')
    assert read(current)['state'] == 'failed'
    assert all(p.read_bytes() == data for p, data in original.items())
    print('PASS lifecycle swapped real DSO: rejected before simulation; prior success unchanged')
    # A coherent retry becomes current; all failed attempts remain inspectable.
    vhdl.qualify('feedback', 'core', build, output)
    latest = read(current)
    assert latest['state'] == 'completed' and latest['attempt_id'] not in identifiers
    latest_dir = current.parent / latest['evidence_directory']
    for name, sha in latest['evidence_sha256'].items():
        assert provenance.digest(latest_dir / name) == sha
    # Import an old flat-layout bundle without modifying any of its bytes.
    legacy = root / 'legacy'
    legacy.mkdir()
    shutil.copyfile(bundle / 'fast-one-1.csv', legacy / 'fast-one-1.csv')
    old = dict(status='fixture-qualified', actual_sha256=provenance.digest(legacy / 'fast-one-1.csv'))
    provenance.atomic_json(legacy / 'result.json', old)
    old_bytes = (legacy / 'result.json').read_bytes()
    with attempt(legacy) as (directory, result):
        assert read(legacy / 'result.json')['state'] == 'running'
        expect_failure(lambda: nested_attempt(legacy), 'already running')
        result['status'] = 'fixture-qualified'
    historical = next((legacy / 'attempts').glob('legacy-*'))
    assert (historical / 'result.json').read_bytes() == old_bytes
    assert provenance.digest(historical / 'fast-one-1.csv') == old['actual_sha256']
    interrupted = root / 'interrupted'
    try:
        with attempt(interrupted):
            raise KeyboardInterrupt('injected interruption')
    except KeyboardInterrupt:
        pass
    assert read(interrupted / 'result.json')['state'] == 'failed'
    print('PASS coherent retry, complete evidence hashes, legacy import, concurrent-attempt exclusion and interruption state')


def nested_attempt(directory):
    with attempt(directory):
        raise AssertionError('concurrent attempt admitted')


@contextmanager
def read_overlay(files):
    """Private byte overlays keep concurrent CTests and real builds untouched.

    Mutated files are read from fresh temporary copies in this Python process.
    The original build path/commands remain intact; rejection must happen before
    starting the native or fast workers. Nothing patches the verification code.
    """
    real_text, real_bytes = Path.read_text, Path.read_bytes
    with tempfile.TemporaryDirectory(prefix='provenance-overlay-') as temporary:
        mapping = {}
        for index, (path, data) in enumerate(files.items()):
            copy = Path(temporary) / str(index)
            copy.write_bytes(data if isinstance(data, bytes) else data.encode())
            mapping[Path(path)] = copy
        def text(path, *args, **kwargs):
            return real_text(mapping.get(path, path), *args, **kwargs)
        def binary(path, *args, **kwargs):
            return real_bytes(mapping.get(path, path), *args, **kwargs)
        with patch.object(Path, 'read_text', text), patch.object(Path, 'read_bytes', binary):
            yield


def provenance_checks(build, root):
    meta = build / 'vhdl_generated/core'
    provenance.verify_build('core', build)
    provenance.verify_build('runner', build)
    original = read(meta / 'provenance.json')
    values = dict(model='debounce', status='fixture-qualified', top='not_the_compiled_top', generics={'STEP': 999},
                  sources={s: '2' * 64 for s in original['sources']}, ghdl='GHDL 99', ghdl_tool={}, ghdl_lock={},
                  commands=[['false']], netlist_sha256='1' * 64, audit_sha256='3' * 64, contract_sha256='0' * 64)
    probes = []
    for field, value in values.items():
        changed = dict(original, **{field: value})
        probes.append((f'claimed {field}', {meta / 'provenance.json': json.dumps(changed)}, field))
    for filename, diagnostic in [('model.v', 'netlist_sha256'), ('audit.json', 'audit_sha256'), ('frontend.xml', 'frontend_sha256')]:
        path = meta / filename
        probes.append((filename, {path: path.read_bytes() + b'\n'}, diagnostic))
    replacement = (build / 'vhdl_generated/bad_step/model.v').read_bytes()
    changed = dict(original, netlist_sha256=provenance.hashlib.sha256(replacement).hexdigest())
    probes.append(('different-build netlist with updated metadata',
        {meta / 'model.v': replacement, meta / 'provenance.json': json.dumps(changed)}, 'generated input'))
    changed_audit = read(meta / 'audit.json')
    source = next(iter(changed_audit['sources'].values()))
    next(iter(source['declarations'].values()))['line'] += 1
    encoded_audit = json.dumps(changed_audit).encode()
    changed = dict(original, audit_sha256=provenance.hashlib.sha256(encoded_audit).hexdigest())
    probes.append(('changed audit with updated metadata',
        {meta / 'audit.json': encoded_audit, meta / 'provenance.json': json.dumps(changed)}, 'generated input'))
    for relative, diagnostic in [('designs/vhdl/semantic_core.vhd', 'unreviewed source content'),
                                  ('designs/vhdl/contracts.json', 'contract_sha256'),
                                  ('src/model/fixture.cpp', 'project input src/model/fixture.cpp'),
                                  ('src/model/private_abi.h', 'project input src/model/private_abi.h'),
                                  ('src/model/exports.map', 'project input src/model/exports.map')]:
        path = vhdl.ROOT / relative
        probes.append((relative, {path: path.read_bytes() + b'\n'}, diagnostic))
    cpp = next((build / 'CMakeFiles/vzlab_vhdl_core.dir/Vhdl_core.dir').glob('*.cpp'))
    probes.append(('generated C++', {cpp: cpp.read_bytes() + b'\n'}, 'generated input'))
    # Replace real binaries with artifacts from another model/target.
    probes.append(('swapped DSO', {build / 'vzlab_vhdl_core.so': (build / 'vzlab_vhdl_bad_step.so').read_bytes()}, 'core artifact_sha256'))
    probes.append(('swapped runner', {build / 'vzlab-vhdl-runner': (build / 'vzlab-plsim').read_bytes()}, 'runner artifact_sha256'))
    probes.append(('pinned GHDL bytes', {provenance.GHDL: b'not the locked executable'}, 'pinned GHDL executable SHA-256'))
    commands = read(build / 'compile_commands.json')
    for row in commands:
        if 'CMakeFiles/vzlab_vhdl_core.dir/' in row['output']:
            row['command'] += ' -DWRONG_BUILD=1'
    probes.append(('actual compiler command', {build / 'compile_commands.json': json.dumps(commands)}, 'core compile_commands'))
    inputs_path = meta / 'build-inputs.json'
    record_path = meta / 'build-record.json'
    probes.append(('different-build record', {record_path: (build / 'vhdl_generated/bad_step/build-record.json').read_bytes()}, 'core model'))
    probes.append(('different-build inputs', {inputs_path: (build / 'vhdl_generated/bad_step/build-inputs.json').read_bytes()}, 'build inputs model'))
    inputs = read(inputs_path)
    inputs['settings'].append('forged-setting=1')
    probes.append(('edited build inputs', {inputs_path: json.dumps(inputs)}, 'build inputs identity'))
    # Updating all ordinary checksums still cannot change the compiled receipt.
    inputs['inputs_id'] = provenance.identity({k: v for k, v in inputs.items() if k != 'inputs_id'})
    encoded = json.dumps(inputs).encode()
    record = read(record_path)
    record.update(inputs_id=inputs['inputs_id'], inputs_sha256=provenance.hashlib.sha256(encoded).hexdigest())
    record['record_id'] = provenance.identity({k: v for k, v in record.items() if k != 'record_id'})
    probes.append(('rehashed inputs and record', {inputs_path: encoded, record_path: json.dumps(record),
        meta / 'build-identity.cpp': provenance.identity_source(inputs['inputs_id'])}, 'compiled build identity'))
    for name, files, diagnostic in probes:
        with read_overlay(files), patch.object(vhdl, 'reference') as native:
            expect_failure(lambda: vhdl.qualify('feedback', 'core', build, root / 'rejections'), diagnostic)
            native.assert_not_called()
            current = read(root / 'rejections/feedback--core/result.json')
            assert current['state'] == 'failed' and diagnostic in current['diagnostic']
        print(f'PASS provenance rejects {name}: {diagnostic}')
    # reference() checks the pinned executable independently of prepare/build.
    with read_overlay({provenance.GHDL: b'wrong executable'}):
        expect_failure(lambda: vhdl.reference('feedback', root / 'native'), 'pinned GHDL executable SHA-256')
    import _build_common
    real_run = subprocess.run
    def wrong_version(command, *args, **kwargs):
        if list(map(str, command)) == [str(provenance.GHDL.resolve()), '--version']:
            return subprocess.CompletedProcess(command, 0, stdout='GHDL 6.0.1 (different build)\n', stderr='')
        return real_run(command, *args, **kwargs)
    with patch.dict(_build_common._TOOL_VERSION_CACHE, {}, clear=True), patch.object(subprocess, 'run', wrong_version):
        expect_failure(lambda: vhdl.reference('feedback', root / 'native'), 'Pinned GHDL 6.0.0')
    print('PASS standalone native reference rejects changed executable and version')
    provenance.verify_build('core', build)
    print(f'PASS coherent build, {len(probes)} independent provenance/artifact mutations, no rejected attempt starts simulation')


def timing():
    registry = vhdl.registry()
    original = json.loads(json.dumps(registry))
    for time in [5, 10, 15, 20, 25, 30]:
        registry['cases']['feedback']['drives'] = [[time, 'stimulus', '1']]
        with patch.object(vhdl, 'registry', lambda: registry):
            expect_failure(lambda: vhdl.scenario('feedback'), f'{time} ps; both rising and falling edges')
    for time in [1, 4, 6, 9, 11, 14, 16, 19, 21, 29, 31]:
        registry['cases']['feedback']['drives'] = [[time, 'stimulus', '1']]
        with patch.object(vhdl, 'registry', lambda: registry):
            vhdl.scenario('feedback')
    for case in original['cases']:
        vhdl.scenario(case)
    print('PASS reject both edge polarities (5/15/25 and 10/20/30 ps); adjacent off-edge times and all existing schedules accepted')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--group', required=True, choices=['lifecycle', 'provenance', 'timing'])
    parser.add_argument('--build', type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vzlab-hardening-') as temporary:
        if args.group == 'timing': timing()
        elif args.group == 'lifecycle': lifecycle(args.build.resolve(), Path(temporary))
        else: provenance_checks(args.build.resolve(), Path(temporary))


if __name__ == '__main__': main()
