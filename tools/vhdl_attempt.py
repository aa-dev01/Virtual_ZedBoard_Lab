"""Immutable per-attempt evidence and an atomically replaced current manifest."""
from contextlib import contextmanager
from datetime import datetime
import fcntl
import json
import uuid
from zoneinfo import ZoneInfo

from vhdl_provenance import atomic_json, digest


def timestamp():
    return datetime.now(ZoneInfo('Europe/Berlin')).isoformat()


@contextmanager
def attempt(root, **labels):
    root.mkdir(parents=True, exist_ok=True)
    with (root / '.qualification.lock').open('a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError(f'qualification already running: {root}') from None
        history = root / 'attempts'
        history.mkdir(exist_ok=True)
        current = root / 'result.json'
        if current.exists() and 'evidence_directory' not in json.loads(current.read_text()):
            legacy = history / ('legacy-' + uuid.uuid4().hex)
            legacy.mkdir()
            for p in root.iterdir():
                if p.name not in ('attempts', '.qualification.lock'):
                    p.rename(legacy / p.name)
            atomic_json(legacy / 'attempt.json', dict(state='completed', imported_legacy=True))
        ident = uuid.uuid4().hex
        directory = history / ident
        directory.mkdir()
        state = dict(**labels, attempt_id=ident, evidence_directory=f'attempts/{ident}',
                     state='running', status='running', started_at=timestamp())
        atomic_json(directory / 'attempt.json', state)
        atomic_json(current, state)
        try:
            result = {}
            yield directory, result
            if 'status' not in result:
                raise RuntimeError('attempt completed without a result')
            manifest = {**state, **result, 'state': 'completed', 'completed_at': timestamp()}
            manifest['evidence_sha256'] = {
                str(p.relative_to(directory)): digest(p)
                for p in sorted(directory.rglob('*'))
                if p.is_file() and p.name not in ('attempt.json', 'result.json')
            }
            atomic_json(directory / 'result.json', manifest)
            atomic_json(directory / 'attempt.json', {**state, 'state': 'completed', 'status': result['status'], 'completed_at': manifest['completed_at']})
            atomic_json(current, manifest)
        except BaseException as err:
            failed = {**state, 'state': 'failed', 'status': 'failed', 'failed_at': timestamp(),
                      'error_type': type(err).__name__, 'diagnostic': str(err)}
            for p in (directory / 'attempt.json', directory / 'result.json', current):
                atomic_json(p, failed)
            raise
