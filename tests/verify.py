#!/usr/bin/env python3
"""Process-isolated controls; a crash/timeout is never an accepted assertion failure."""
import csv
import re
from pathlib import Path
import subprocess
import sys


def run(command):
    return subprocess.run(command, capture_output=True, text=True, timeout=8)


def main():
    mode, *args = sys.argv[1:]
    if mode == 'reject':
        assert args[0] == '--contains' and args[2] == '--'
        expected, command = args[1], args[3:]
        result = run(command)
        output = result.stdout + result.stderr
        if result.returncode != 1 or expected not in output:
            raise AssertionError(f'Expected clean failure with {expected!r}; got {result.returncode}:\n{output}')
        print(output.strip())
        print(f'PASS expected rejection: {expected}')
    elif mode == 'order':
        cli, model, directory = args
        root = Path(directory)
        root.mkdir(parents=True, exist_ok=True)
        paths = []
        for order in ['rtl-first', 'devices-first']:
            path = root / f'{order}.csv'
            result = run([cli, '--model', model, '--cycles', '32', '--order', order, '--trace', str(path)])
            if result.returncode:
                raise AssertionError(result.stdout + result.stderr)
            paths.append(path)
        assert paths[0].read_bytes() == paths[1].read_bytes(), 'construction order changed canonical raw trace'
        with paths[0].open() as stream:
            rows = list(csv.DictReader(stream))
        assert len(rows) > 200
        stamps = [(int(r['time_ps']), int(r['local_delta']), int(r['sequence'])) for r in rows]
        assert stamps == sorted(stamps)
        assert [r[2] for r in stamps] == list(range(len(rows)))
        assert len({(r['time_ps'], r['local_delta'], r['net']) for r in rows}) == len(rows), 'two distinct updates received the same delta label'
        assert len({r[1] for r in stamps if r[0] == 5000}) > 2, 'trace did not retain delta activity'
        startup_reset = [r['value'] for r in rows if r['net'] == 'reset_n' and r['time_ps'] == '0']
        assert startup_reset == ['1', '0'], 'startup did not establish a real asynchronous reset edge'
        for row in rows:
            mask = (1 << int(row['width'])) - 1
            bits, x, z = (int(row[k]) for k in ['bits', 'x_mask', 'z_mask'])
            assert not (x & z or bits & (x | z) or (bits | x | z) & ~mask)
        # Edge-clock update and its sampling precede the externally admitted value.
        at_edge = [r for r in rows if int(r['time_ps']) == 5000]
        clock_delta = next(int(r['local_delta']) for r in at_edge if r['net'] == 'clk')
        input_delta = next(int(r['local_delta']) for r in at_edge if r['net'] == 'stimulus')
        assert input_delta > clock_delta
        print(f'PASS identical canonical traces across construction orders: {len(rows)} raw transitions')
    elif mode == 'symbols':
        result = run(['nm', '-D', '--defined-only', args[0]])
        assert result.returncode == 0, result.stderr
        symbols = [line.split()[-1] for line in result.stdout.splitlines()]
        assert symbols == ['vzlab_model_entry_v1'], symbols
        print('PASS exactly one private model export; generated types/runtime remain hidden')
    elif mode == 'console':
        cli, directory = args
        root = Path(directory)
        root.mkdir(parents=True, exist_ok=True)
        path = root / 'console.csv'
        script = f'run 5000\npause\nsnapshot\ndrive 15000 stimulus 0\nstep\nrun 35000\ntrace {path}\nquit\n'
        result = subprocess.run([cli, '--interactive'], input=script, capture_output=True, text=True, timeout=8)
        assert result.returncode == 0, result.stdout + result.stderr
        times = list(map(int, re.findall(r'settled time_ps=(\d+)', result.stdout)))
        assert times == [0, 5000, 5000, 5000, 10000, 35000], times
        assert path.is_file() and path.stat().st_size > 500
        result = run([cli, '--step-edges', '0'])
        assert result.returncode == 0 and 'metrics cycles=0 ' in result.stdout
        result = run([cli, '--cycles', '4', '--until-ps', '100'])
        assert result.returncode == 1 and 'choose one' in result.stderr
        print('PASS console run/pause/snapshot/admission/step/resume/export and batch argument checks')
    else:
        raise ValueError(mode)


if __name__ == '__main__':
    main()
