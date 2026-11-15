#!/usr/bin/env python3
"""Optional Phase 5A Linux CONFIG_MACB probe and ICMP Echo ping acceptance tests."""
import argparse
import json
import os
import re
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests/linux'))
from session import Session, complete_console  # noqa: E402


def wait_for_marker(session, marker, timeout=180):
    generation = session.status()[0]['generation']
    session.control('resume')
    start = time.monotonic()
    end = start + timeout
    last_uart = ''
    while time.monotonic() < end:
        path = session.out / 'sessions' / str(generation) / 'uart.log'
        text = complete_console(path.read_text()) if path.exists() else ''
        last_uart = text
        assert 'VZLAB FAIL' not in text and 'Kernel panic' not in text and 'Oops:' not in text, text[-3000:]
        if marker in text:
            return text, time.monotonic() - start
        assert session.process.poll() is None, 'supervisor exited during GEM Linux boot'
        time.sleep(0.05)
    raise AssertionError(f'Timed out waiting for {marker}; last UART:\n{last_uart[-3000:]}')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--case', choices=['probe-macb', 'ping-loopback'], required=True)
    a = p.parse_args()
    b = a.build.resolve()

    base_out = (
        Path(os.environ['VZLAB_GEM_TEST_OUTPUT'])
        if os.getenv('VZLAB_GEM_TEST_OUTPUT')
        else b / 'gem-production'
    )
    out = base_out / a.case

    if a.case == 'probe-macb':
        with Session(b, out, ['--gem-mode', 'socketpair'], launch_mode='--gem') as s:
            text, elapsed = wait_for_marker(
                s,
                'VZLAB GEM PROBED eth0=00:0a:35:00:01:22 eth1=00:0a:35:00:01:23',
            )
            assert 'eth0=00:0a:35:00:01:22' in text and 'eth1=00:0a:35:00:01:23' in text
            meta, _, _ = s.status()
            assert meta['mode'] == 1, ('unexpected ARM mode for GEM session', meta)
            s.control('pause')
            s.control('shutdown')
            result = dict(
                case='probe-macb',
                elapsed_seconds=elapsed,
                mode=meta['mode'],
                eth0_mac='00:0a:35:00:01:22',
                eth1_mac='00:0a:35:00:01:23',
            )
        (s.out / 'results.json').write_text(json.dumps(result, indent=2) + '\n')
        print(f'PASS gem.linux-probe-macb ({elapsed:.2f}s)')
        return

    with Session(b, out, ['--gem-mode', 'socketpair', '--gem-echo'], launch_mode='--gem') as s:
        text, elapsed = wait_for_marker(s, 'VZLAB PASS GEM-LINUX')
        matches = re.findall(r'VZLAB PASS GEM-LINUX (\{[^\n]+\})', text)
        assert matches, ('missing JSON payload on VZLAB PASS GEM-LINUX line', text[-2000:])
        verdict = json.loads(matches[-1])
        assert verdict.get('result') == 'PASS', verdict
        assert verdict.get('eth0') == 'up', verdict
        assert verdict.get('eth1') == 'up', verdict
        assert verdict.get('rtt_us', 0) > 0, verdict
        meta, _, _ = s.status()
        assert meta['mode'] == 1, ('unexpected ARM mode for GEM session', meta)
        s.control('pause')
        s.control('shutdown')
        qemu = '\n'.join(f.read_text() for f in sorted((s.out / 'sessions').glob('*/qemu.log')))
        irq_receipts = [
            (int(q), int(pl), int(level))
            for q, pl, level in re.findall(
                r'VZLAB_IRQ_RECEIPT qemu_ns=(\d+) raw_qemu_ns=\d+ pl_ns=(\d+) dev=14 line=0 level=([01])',
                qemu,
            )
        ]
        assert any(level == 1 for _, _, level in irq_receipts), (
            'missing VZLAB_IRQ_RECEIPT dev=14 line=0 level=1 in qemu.log',
            qemu[-2000:],
        )
        result = dict(
            case='ping-loopback',
            elapsed_seconds=elapsed,
            mode=meta['mode'],
            verdict=verdict,
            irq_receipts_dev14_line0=irq_receipts,
        )
    (s.out / 'results.json').write_text(json.dumps(result, indent=2) + '\n')
    print(f'PASS gem.linux-ping-loopback ({elapsed:.2f}s rtt_us={verdict["rtt_us"]})')


if __name__ == '__main__':
    main()
