#!/usr/bin/env python3
"""Synthetic comparator unit controls; separate from real native-GHDL comparisons."""
import csv
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from vhdl_compare import ComparisonFailure, compare


def main():
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        def attempt(ref, dut, role='expected_known', normalize=False, fail=None):
            for name, value in [('reference', ref), ('fast', dut)]:
                with (root / (name + '.csv')).open('w', newline='') as stream:
                    w = csv.DictWriter(stream, ['time_ps', 'signal', 'sda_o', 'sda_oe'])
                    w.writeheader(); w.writerow(dict(time_ps=1, signal=value, sda_o='0', sda_oe='0'))
            contract = {'signal': dict(width=1, normalize_lh=normalize, windows=[dict(start_ps=1, end_ps=1, role=role)])}
            try: compare(root / 'reference.csv', root / 'fast.csv', contract, [1])
            except ComparisonFailure as e:
                assert fail and fail in str(e), str(e)
            else: assert fail is None, 'missed deliberate comparator defect'
        attempt('U', '0', fail='reference signal')
        attempt('X', 'X', fail='reference signal')
        attempt('W', '1', fail='reference signal')
        attempt('Z', '0', fail='reference signal')
        attempt('Z', 'Z', role='drive')
        attempt('Z', '0', role='drive', fail='mismatch')
        attempt('0', '0', role='drive', fail='inconsistent output/enable')
        attempt('H', '1', normalize=True)
        attempt('L', '0', normalize=True)
        attempt('H', '1', fail='unexpected unknown')
        attempt('X', 'X', role='contention')
        attempt('X', '0', role='contention', fail='unexpected unknown')
        attempt('U', '0', role='dont_care')
        attempt('0', '1', fail='mismatch')
    print('PASS strict U/X/W/Z, role-specific release/contention, explicit dont-care, strength policy and comparator sensitivity')


if __name__ == '__main__': main()
