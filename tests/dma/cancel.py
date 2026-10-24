#!/usr/bin/env python3
"""Independent cancellation-edge oracle; native GHDL and compiled private model.

All observations are expected-known after cold reset, on settled 5 ns half-cycles.
The oracle counts actual pre-edge request/response handshakes and commits memory
only for successful write responses. It does not use native unknowns as wildcards.
"""
import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from vhdl_provenance import ghdl_identity
from peripheral import SEEDS

CASES = [
    'read-before', 'read-coincident', 'read-after', 'read-after-edge-beat',
    'write-before', 'write-coincident', 'write-after', 'write-after-edge-beat',
    'read-backpressure', 'write-backpressure', 'read-edge-beat', 'write-edge-beat',
    'final-before', 'final-coincident', 'final-after',
]


def vectors(case):
    rows, checks = [], []
    values = [0] * 16
    keys = dict(reset=1, active=2, awaddr=3, awvalid=4, data=5, strb=6,
                wvalid=7, bready=8, araddr=9, arvalid=10, rready=11,
                ready=12, response=13, error=14, read_data=15)

    def cycle(**kw):
        for key, value in kw.items():
            values[keys[key]] = value
        values[0] = 0
        rows.append(values.copy())
        values[0] = 1
        rows.append(values.copy())
        return len(rows) - 1

    def prepare(address, data, **kw):
        return cycle(awaddr=address, awvalid=1, data=data, strb=15, wvalid=1, **kw)

    def commit(**kw):
        i = cycle(awvalid=0, wvalid=0, **kw)
        checks.extend([(i, 13, 1, 'ASSERT accepted MMIO BVALID'),
                       (i, 14, 0, 'ASSERT accepted MMIO success')])
        return i

    def write(address, data):
        prepare(address, data)
        i = commit()
        cycle(bready=1)
        cycle(bready=0)
        return i

    def request():
        cycle(ready=1, active=1)
        cycle(ready=0)

    def response(data=0x10203040):
        cycle(response=1, read_data=data)
        cycle(response=0, active=0)

    cycle(reset=0)
    cycle(reset=1)
    length = 4 if case.startswith('final-') else 16
    for address, data in [(4, 0x1000), (8, 0x4000), (12, length), (32, 1)]:
        write(address, data)
    start = write(16, 1)
    expected_bytes = 0
    expected_status = 8
    # Establish one pending read or write. No request is accepted until READY.
    if case not in ('read-backpressure', 'read-edge-beat'):
        request()
    write_phase = case.startswith(('write-', 'final-'))
    if write_phase:
        response()
        if case not in ('write-backpressure', 'write-edge-beat'):
            request()
            expected_bytes = 4

    if case.endswith('before'):
        prepare(16, 2)
        cancel = commit()
        cycle(bready=1, response=1, read_data=0x10203040)
    elif case.endswith('coincident'):
        prepare(16, 2)
        cancel = commit(response=1, read_data=0x10203040)
        cycle(bready=1, response=0, active=0, ready=1)
    elif 'after' in case:
        prepare(16, 2, response=1, read_data=0x10203040)
        allow = case.endswith('edge-beat')
        cancel = commit(response=0, active=0, ready=int(allow))
        cycle(bready=1, ready=0)
        # A request accepted on CANCEL is classified as already issued and drains.
        if allow:
            cycle(response=1, active=1, read_data=0x10207444)
            if not write_phase:
                expected_bytes = 4
        if case == 'final-after':
            expected_status = 2  # CANCEL after DONE cannot reclassify completion.
    else:
        # Withdrawal of an unaccepted private request under backpressure, or a
        # beat whose VALID/READY handshake is exactly on the cancellation edge.
        for _ in range(3):
            cycle(ready=0)
        prepare(16, 2)
        allow = case.endswith('edge-beat')
        cancel = commit(ready=int(allow), active=int(allow))
        cycle(bready=1, ready=0)
        if allow:
            cycle(response=1, read_data=0x10203040)
            if write_phase:
                expected_bytes = 4

    cycle(response=0, active=0, ready=1, bready=0)
    for _ in range(8):
        end = cycle()
        checks.extend([(end, 8, expected_status, 'ASSERT exact cancellation outcome'),
                       (end, 9, expected_bytes, 'ASSERT exact cancellation completed bytes'),
                       (end, 21, 1, 'ASSERT cancellation IRQ held until acknowledgement')])
    # READY remains high after CANCEL: any delayed new request is visible.
    ack = write(36, 1)
    checks.extend([(len(rows)-1, 8, 0, 'ASSERT cancellation acknowledgement'),
                   (len(rows)-1, 21, 0, 'ASSERT cancellation IRQ rearmed')])
    cycle(ready=0)
    for address, data in [(4, 0x1000), (8, 0x4010), (12, 16), (28, 99)]:
        write(address, data)
    successor = write(16, 1)
    for offset in range(0, 16, 4):
        request()
        response(0x10203040 + offset * 0x1101)
        request()
        response(0)
    end = cycle()
    checks.extend([(end, 8, 2, 'ASSERT subsequent transfer success'),
                   (end, 9, 16, 'ASSERT subsequent transfer completed bytes'),
                   (end, 21, 1, 'ASSERT subsequent transfer IRQ')])
    write(36, 1)
    return rows, checks, dict(case=case, start=start, cancel=cancel, ack=ack,
                             successor=successor, expected_bytes=expected_bytes)


def inspect(rows, outputs, checks, meta):
    failures = set()
    for i, field, expected, label in checks:
        if outputs[i][field] != expected:
            failures.add(label)
    memory = {a: 0xa5a5a5a5 for a in range(0x3ff8, 0x4030, 4)}
    source = {0x1000 + o: 0x10203040 + o * 0x1101 for o in range(0, 16, 4)}
    pending = None
    accepted, committed = [], []
    terminals, irqs = [0, 0], [0, 0]
    for i in range(1, len(rows), 2):
        before, now, pins = outputs[i-1], outputs[i], rows[i]
        job = int(i >= meta['successor'])
        if now[8] & 14 and not before[8] & 14:
            terminals[job] += 1
        if now[21] and not before[21]:
            irqs[job] += 1
        if pins[12] and before[18]:
            if meta['cancel'] < i < meta['successor']:
                failures.add('ASSERT CANCEL no later-edge transaction')
            if pending is not None:
                failures.add('ASSERT one outstanding transaction')
            pending = (bool(before[19]), before[1], before[2], job)
            accepted.append(dict(edge=i, write=pending[0], address=pending[1]))
            if pending[0]:
                offset = pending[1] - (0x4010 if job else 0x4000)
                if offset not in (0, 4, 8, 12) or pending[2] != source.get(0x1000+offset):
                    failures.add('ASSERT exact destination write data and ordering')
        if pins[13] and before[20]:
            if pending is None:
                failures.add('ASSERT response belongs to accepted request')
            else:
                write, address, data, _ = pending
                if write:
                    memory[address] = data
                    committed.append(address)
                elif pins[15] != source.get(address):
                    failures.add('ASSERT independent source read data')
                pending = None
        if i == meta['ack']:
            expected = {a: source[0x1000+a-0x4000] if 0x4000 <= a < 0x4000+meta['expected_bytes'] else 0xa5a5a5a5 for a in memory}
            if memory != expected:
                failures.add('ASSERT cancelled destination contents and sentinels')
    expected = {a: source[0x1000+a-0x4010] if 0x4010 <= a < 0x4020 else source[0x1000+a-0x4000] if 0x4000 <= a < 0x4000+meta['expected_bytes'] else 0xa5a5a5a5 for a in memory}
    if memory != expected:
        failures.add('ASSERT successful subsequent data and sentinels')
    if terminals != [1, 1] or irqs != [1, 1] or pending is not None:
        failures.add('ASSERT exactly one terminal outcome and IRQ per job')
    return dict(**meta, failures=sorted(failures), accepted=accepted,
                successful_writes=committed, terminals=terminals, irq_assertions=irqs)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--output', type=Path)
    p.add_argument('--backend', choices=['native', 'compiled'], required=True)
    p.add_argument('--hdl', type=Path, default=ROOT/'designs/dma/lab_dma.vhd')
    p.add_argument('--model', type=Path)
    p.add_argument('--probe', type=Path)
    p.add_argument('--expect-reviewed-failure', action='store_true')
    a = p.parse_args(); b = a.build.resolve()
    out = (a.output or Path(os.getenv('VZLAB_DMA_TEST_OUTPUT', b/'dma-qualification'))/('cancel-'+a.backend)).resolve()
    if a.output is None and out.exists():
        out.rename(out.with_name(out.name+'.previous-'+str(time.time_ns())))
    out.mkdir(parents=True, exist_ok=False)
    work = out/'work'; work.mkdir()
    commands, runs = [], []
    ghdl = ghdl_identity()['path']
    def run(cmd):
        commands.append(list(map(str, cmd)))
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
        if r.returncode:
            raise RuntimeError(r.stdout+r.stderr)
    run([ghdl, '-a', '--std=08', f'--workdir={work}', b/'dma_generated/native/dma_registers.vhd', a.hdl.resolve(), ROOT/'tests/dma/native_tb.vhd'])

    def load(path):
        try:
            outputs = [[int(v, 16) for v in line.split()] for line in path.read_text().splitlines()]
        except ValueError as e:
            raise AssertionError('ASSERT unexpected unknown in expected-known cancellation observation') from e
        assert len(outputs) == len(rows) and all(len(row) == 22 for row in outputs)
        return outputs
    modes = [(0, 1)] if a.backend == 'native' else [(0, 1), (1, 1), *[(2, s) for s in SEEDS]]
    for case in CASES:
        rows, checks, meta = vectors(case)
        pins = out/(case+'-pins.txt')
        pins.write_text(''.join(' '.join(f'{v:08x}' for v in row)+'\n' for row in rows))
        reference = out/(case+'-reference.txt')
        run([ghdl, '-r', '--std=08', f'--workdir={work}', 'dma_native_tb', f'-gINPUT_FILE={pins}', f'-gOUTPUT_FILE={reference}'])
        native = load(reference)
        for mode, seed in modes:
            dest = out/f'{case}-{mode}-{seed}.txt'
            if a.backend == 'native':
                outputs = native
            else:
                run([str((a.probe or b/'vzlab-dma-model-probe').resolve()), str((a.model or b/'vzlab_dma_native.so').resolve()), str(mode), str(seed), str(pins), str(dest)])
                outputs = load(dest)
            record = inspect(rows, outputs, checks, meta)
            mismatches = sum(x != y for r, s in zip(native, outputs) for x, y in zip(r, s))
            if mismatches:
                record['failures'].append('ASSERT native and compiled settled outputs agree')
            runs.append(dict(mode=mode, seed=seed, observations=len(rows)*22, mismatches=mismatches, **record))
    failures = sorted({failure for run in runs for failure in run['failures']})
    passed = not failures
    (out/'results.json').write_text(json.dumps(dict(author_execution=True, backend=a.backend, passed=passed, expected_reviewed_failure=a.expect_reviewed_failure, roles='all outputs expected-known after explicit reset', window='settled 5ns half-cycles; inputs established on low clock', commands=commands, runs=runs, failures=failures), indent=2)+'\n')
    if a.expect_reviewed_failure:
        assert 'ASSERT CANCEL no later-edge transaction' in failures, ('reviewed defect escaped specific assertion', failures)
        print('DETECTED reviewed cancellation defect:', ', '.join(failures))
    else:
        assert passed, failures
        print('PASS CANCEL', a.backend, len(runs), 'cases/initializations', sum(r['observations'] for r in runs), 'observations')


if __name__ == '__main__':
    main()
