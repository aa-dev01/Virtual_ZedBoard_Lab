"""Immutable per-attempt evidence and an atomically replaced current manifest."""
from contextlib import contextmanager
from datetime import datetime
import fcntl
from pathlib import Path
import uuid
from zoneinfo import ZoneInfo

from vhdl_provenance import atomic_json, digest


def timestamp():
    return datetime.now(ZoneInfo('Europe/Berlin')).isoformat()


@contextmanager
def attempt(root, **labels):
    root.mkdir(parents=True, exist_ok=True)
    with (root / '.qualification.lock').open('a') as lock:
        # Two attempts must never race to replace the same current manifest.
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError(f'qualification already running: {root}') from None
        history = root / 'attempts'
        history.mkdir(exist_ok=True)
        current = root / 'result.json'
        if current.exists():
            import json
            old = json.loads(current.read_text())
            if 'evidence_directory' not in old:
                # Preserve the pre-hardening flat bundle byte for byte, including
                # its original result, before replacing the current manifest.
                legacy = history / ('legacy-' + uuid.uuid4().hex)
                legacy.mkdir()
                for path in root.iterdir():
                    if path.name not in ['attempts', '.qualification.lock']:
                        path.rename(legacy / path.name)
                atomic_json(legacy / 'attempt.json', dict(state='completed', imported_legacy=True))
        identifier = uuid.uuid4().hex
        directory = history / identifier
        directory.mkdir()
        state = dict(**labels, attempt_id=identifier, evidence_directory=f'attempts/{identifier}',
                     state='running', status='running', started_at=timestamp())
        atomic_json(directory / 'attempt.json', state)
        atomic_json(current, state)
        try:
            result = {}
            yield directory, result
            if 'status' not in result:
                raise RuntimeError('attempt completed without a result')
            manifest = dict(**state, **{k: v for k, v in result.items() if k not in state})
            manifest.update(result, state='completed', completed_at=timestamp())
            # Hash every retained file before publication. A success is visible
            # via one atomic current-manifest replacement only after its bundle
            # is complete. Completed attempt files are never reused by reruns.
            manifest['evidence_sha256'] = {str(p.relative_to(directory)): digest(p)
                for p in sorted(directory.rglob('*')) if p.is_file() and p.name not in ['attempt.json', 'result.json']}
            atomic_json(directory / 'result.json', manifest)
            atomic_json(directory / 'attempt.json', dict(state, state='completed', status=result['status'], completed_at=manifest['completed_at']))
            atomic_json(current, manifest)
        except BaseException as error:
            failed = dict(state, state='failed', status='failed', failed_at=timestamp(),
                          error_type=type(error).__name__, diagnostic=str(error))
            atomic_json(directory / 'attempt.json', failed)
            atomic_json(directory / 'result.json', failed)
            atomic_json(current, failed)
            raise
