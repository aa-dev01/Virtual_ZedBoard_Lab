#!/usr/bin/env python3
"""Run actual-display SDL mouse/keyboard/IPC/failure checks and retain screenshots."""
import argparse
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import time
from zoneinfo import ZoneInfo


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    build, out = args.build.resolve(), args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    if not os.environ.get('DISPLAY') and not os.environ.get('WAYLAND_DISPLAY'):
        raise SystemExit('GUI validation blocked: neither DISPLAY nor WAYLAND_DISPLAY is set; no GUI pass recorded')
    socket = build / f'gui-{os.getpid()}.sock'
    temporary = build / f'gui-images-{os.getpid()}'
    temporary.mkdir(exist_ok=True)
    command = [build / 'vzlab-bench', '--socket', socket, '--smoke', temporary]
    with (out / 'supervisor.log').open('w') as log:
        supervisor = subprocess.Popen([build / 'vzlabctl', '--socket', socket, 'serve'], stdout=log, stderr=subprocess.STDOUT)
        try:
            for _ in range(200):
                if socket.exists():
                    break
                if supervisor.poll() is not None:
                    raise RuntimeError('GUI supervisor exited before setup')
                time.sleep(.01)
            result = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=45)
            text = result.stdout + result.stderr
            (out / 'gui.log').write_text('$ ' + ' '.join(map(str, command)) + '\n' + text)
            assert result.returncode == 0, text
            required = ['mouse switch -> worker -> LED', 'mouse hold + six cycles -> debounced count 1',
                        'external seven-segment A5 confirmed', 'edge step confirmed',
                        'confirmed worker death; GUI remains responsive', 'cold restart new generation',
                        'faulted session shown; normal controls disabled', 'cold restart after session fault',
                        'worker shutdown confirmed']
            for event in required:
                assert event in text, event
            stop = subprocess.run([build / 'vzlabctl', '--socket', socket, 'stop'], capture_output=True, text=True, timeout=5)
            (out / 'stop.log').write_text(stop.stdout + stop.stderr)
            assert stop.returncode == 0, stop.stdout + stop.stderr
            assert supervisor.wait(timeout=5) == 0
        finally:
            if supervisor.poll() is None:
                supervisor.terminate()
                try:
                    supervisor.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    supervisor.kill()
                    supervisor.wait(timeout=3)
    assert not socket.exists(), 'supervisor socket leaked'
    # Screenshot conversion uses the documented host Pillow prerequisite, not an
    # image generator or reconstructed UI. PPM bytes came from glReadPixels.
    code = '''from pathlib import Path
from PIL import Image
import sys
source, output = map(Path, sys.argv[1:])
for path in source.glob('*.ppm'):
    image = Image.open(path)
    assert image.size == (1160,800), image.size
    image.save(output / (path.stem + '.png'))
'''
    subprocess.run(['/usr/bin/python3', '-c', code, temporary, out], check=True, timeout=10)
    expected = ['cold', 'switches', 'count', 'external-panel', 'worker-exited', 'restarted', 'faulted', 'shutdown']
    screenshots = {}
    for name in expected:
        path = out / (name + '.png')
        assert path.is_file() and path.stat().st_size > 1000, path
        screenshots[path.name] = hashlib.sha256(path.read_bytes()).hexdigest()
    pause = int(re.search(r'GUI pause responsiveness ns=(\d+)', text).group(1))
    frames, gap = map(int, re.search(r'frames=(\d+) max_frame_gap_ns=(\d+)', text).groups())
    record = dict(timestamp=datetime.now(ZoneInfo('Europe/Berlin')).isoformat(), status='passed',
                  build=str(build), command=list(map(str, command)), environment={k: os.environ.get(k) for k in ['DISPLAY', 'WAYLAND_DISPLAY', 'XDG_RUNTIME_DIR']},
                  observations=required, pause_ns=pause, frames=frames, max_frame_gap_ns=gap,
                  backend=[line for line in text.splitlines() if line.startswith(('SDL driver=', 'OpenGL renderer=', 'OpenGL version='))],
                  screenshots_sha256=screenshots,
                  qualification='actual WSLg window; SDL-injected mouse/keyboard events; real supervisor/worker/IPC; no manual interaction claim')
    (out / 'results.json').write_text(json.dumps(record, indent=2) + '\n')
    print('PASS actual-display GUI', build.name, 'pause_ms', pause / 1e6, 'frames', frames, flush=True)


if __name__ == '__main__':
    main()
