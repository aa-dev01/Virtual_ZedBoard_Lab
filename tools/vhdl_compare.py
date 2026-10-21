"""Role/window-aware comparison. Native U/X is never an implicit don't-care."""
import csv


class ComparisonFailure(ValueError):
    pass


def samples(path):
    with open(path) as stream:
        rows = list(csv.DictReader(stream))
    result = {}
    for row in rows:
        time = int(row['time_ps'])
        if time in result:
            raise ComparisonFailure(f'duplicate observation boundary {time}')
        result[time] = row
    if not result:
        raise ComparisonFailure('empty observation file')
    return result


def normalize(value, spec, role, location):
    value = value.upper()
    if len(value) != spec['width']:
        raise ComparisonFailure(f'width mismatch at {location}: {value}')
    if spec.get('normalize_lh', False):
        value = value.translate(str.maketrans('LH', '01'))
    valid = '01Z' if role == 'drive' else 'X' if role == 'contention' else '01'
    if any(c not in valid for c in value):
        raise ComparisonFailure(f'unexpected unknown/release at {location}: {value} ({role})')
    return value


def compare(reference, actual, contract, observations):
    ref, dut = samples(reference), samples(actual)
    expected = set(observations)
    if set(ref) != expected or set(dut) != expected:
        raise ComparisonFailure('missing or extra settled observation boundaries')
    count = 0
    for time in observations:
        for signal, spec in contract.items():
            windows = [w for w in spec['windows'] if w['start_ps'] <= time <= w['end_ps']]
            if len(windows) != 1:
                raise ComparisonFailure(f'missing/ambiguous observation window: {signal} at {time}')
            role = windows[0]['role']
            if role == 'dont_care':
                continue
            if role not in ['expected_known', 'drive', 'contention']:
                raise ComparisonFailure(f'unknown signal role: {role}')
            location = f'{signal} at {time} ps'
            # Check the native result FIRST, even when a binarized fast result happens to match.
            a = normalize(ref[time][signal], spec, role, 'reference ' + location)
            b = normalize(dut[time][signal], spec, role, 'fast ' + location)
            if a != b:
                raise ComparisonFailure(f'mismatch {location}: reference={a}, fast={b}')
            if role == 'drive':
                for row in [ref[time], dut[time]]:
                    oe = normalize(row['sda_oe'], {'width': 1}, 'expected_known', 'output enable')
                    bit = normalize(row['sda_o'], {'width': 1}, 'expected_known', 'output value')
                    if row[signal] != ('Z' if oe == '0' else bit):
                        raise ComparisonFailure(f'inconsistent output/enable contribution at {location}')
            count += 1
    return count
