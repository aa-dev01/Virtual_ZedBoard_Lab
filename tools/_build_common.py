#!/usr/bin/env python3
"""Shared build, hashing, atomic I/O, locking, subprocess, cache publish, and cpio utilities."""
from __future__ import annotations

from collections.abc import Callable, Iterator, Mapping, Sequence
from contextlib import ExitStack, contextmanager
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import secrets
import selectors
import shutil
import signal
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
_FILE_HASH_CACHE: dict[tuple[str, int, int], str] = {}
_TOOL_VERSION_CACHE: dict[tuple[str, int, int, tuple[str, ...]], str] = {}
_HOST_ARCH_FP: str | None = None


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_text(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def sha256_file(path: Path | str) -> str:
    """Return SHA-256 hex digest of a file, cached by (resolved_path, mtime_ns, size)."""
    p = Path(path)
    st = p.stat()
    key = (str(p.resolve()), st.st_mtime_ns, st.st_size)
    if (cached := _FILE_HASH_CACHE.get(key)) is not None:
        return cached
    with p.open("rb") as fh:
        digest = hashlib.file_digest(fh, "sha256").hexdigest()
    _FILE_HASH_CACHE[key] = digest
    return digest


def host_arch_fingerprint() -> str:
    """Stable hash of host CPU architecture & ISA flags (protects -march=native caches)."""
    global _HOST_ARCH_FP
    if _HOST_ARCH_FP is None:
        parts = [platform.machine(), platform.system()]
        try:
            for line in Path("/proc/cpuinfo").read_text(encoding="utf-8", errors="replace").splitlines():
                if line.startswith(("flags", "Features", "model name")):
                    parts.append(line.strip())
                    if line.startswith(("flags", "Features")):
                        break
        except OSError:
            pass
        _HOST_ARCH_FP = sha256_text("\n".join(parts))[:16]
    return _HOST_ARCH_FP


def is_safe_cache_filename(name: object) -> bool:
    return (
        isinstance(name, str) and bool(name) and name not in (".", "..")
        and not any(bad in name for bad in ("/", "\\", "\x00", ".."))
        and Path(name).name == name
    )


def verify_cached_file(cache_dir: Path, name_obj: object, sha_obj: object) -> Path | None:
    if not is_safe_cache_filename(name_obj) or not isinstance(sha_obj, str) or len(sha_obj) != 64:
        return None
    sha_norm = sha_obj.lower()
    if not all(c in "0123456789abcdef" for c in sha_norm):
        return None
    p = cache_dir / str(name_obj)
    if not p.is_file() or p.is_symlink() or p.parent.resolve() != cache_dir.resolve():
        return None
    return p if sha256_file(p) == sha_norm else None


def write_atomic(path: Path | str, content: str | bytes, *, mode: int = 0o644) -> None:
    """Atomically write content using a random-nonce O_NOFOLLOW temp file + fsync + replace."""
    dest = Path(path)
    dest.parent.mkdir(parents=True, exist_ok=True)
    raw = content.encode("utf-8") if isinstance(content, str) else content
    tmp = dest.parent / f".{dest.name}.tmp.{os.getpid()}.{secrets.token_hex(6)}"
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_NOFOLLOW", 0)
    fd = -1
    try:
        fd = os.open(str(tmp), flags, mode)
        view, written = memoryview(raw), 0
        while written < len(view):
            n = os.write(fd, view[written:])
            if n <= 0:
                raise OSError(f"short write to {tmp}")
            written += n
        os.fsync(fd)
        os.close(fd)
        fd = -1
        os.replace(tmp, dest)
    except BaseException:
        if fd >= 0:
            try: os.close(fd)
            except OSError: pass
        tmp.unlink(missing_ok=True)
        raise


def write_if_changed(path: Path | str, content: str | bytes, *, mode: int = 0o644) -> bool:
    dest = Path(path)
    raw = content.encode("utf-8") if isinstance(content, str) else content
    try:
        if dest.is_file() and dest.stat().st_size == len(raw) and dest.read_bytes() == raw:
            return False
    except OSError:
        pass
    write_atomic(dest, raw, mode=mode)
    return True


def write_json_atomic(path: Path | str, payload: object, *, sort_keys: bool = True, indent: int = 2) -> None:
    write_atomic(path, json.dumps(payload, indent=indent, sort_keys=sort_keys) + "\n")


def write_json_if_changed(path: Path | str, payload: object, *, sort_keys: bool = True, indent: int = 2) -> bool:
    return write_if_changed(path, json.dumps(payload, indent=indent, sort_keys=sort_keys) + "\n")


def publish_cache_dir(cache_dir: Path, staged_files: Mapping[str, Path], text_files: Mapping[str, str]) -> None:
    """Atomically publish staged binary files and text manifests into cache_dir."""
    if not cache_dir.exists():
        pub = cache_dir.parent / f".publish-{cache_dir.name[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        pub.mkdir(parents=True, exist_ok=False)
        try:
            for name, src in staged_files.items():
                os.replace(src, pub / name)
            for name, content in text_files.items():
                write_atomic(pub / name, content)
            os.replace(pub, cache_dir)
        finally:
            shutil.rmtree(pub, ignore_errors=True)
        return
    temps: list[Path] = []
    try:
        for name, src in staged_files.items():
            tmp = cache_dir / f".{name}.tmp.{os.getpid()}.{secrets.token_hex(6)}"
            temps.append(tmp)
            shutil.copy2(src, tmp)
            os.replace(tmp, cache_dir / name)
        for name, content in text_files.items():
            write_atomic(cache_dir / name, content)
    finally:
        for t in temps:
            t.unlink(missing_ok=True)


@contextmanager
def file_lock(lock_path: Path | str, *, shared: bool = False, cancel_check: Callable[[], None] | None = None) -> Iterator[None]:
    """Process-safe advisory flock with optional cancellation polling."""
    lp = Path(lock_path)
    lp.parent.mkdir(parents=True, exist_ok=True)
    mode = fcntl.LOCK_SH if shared else fcntl.LOCK_EX
    with lp.open("a+b") as fh:
        if cancel_check is None:
            fcntl.flock(fh.fileno(), mode)
        else:
            while True:
                cancel_check()
                try:
                    fcntl.flock(fh.fileno(), mode | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    time.sleep(0.05)
        try:
            yield
        finally:
            fcntl.flock(fh.fileno(), fcntl.LOCK_UN)


def is_ccache_wrapper(path: Path | str) -> bool:
    p = Path(path)
    if "ccache" in p.name.lower() or "ccache" in p.parts:
        return True
    try:
        r = p.resolve()
        return "ccache" in r.name.lower() or "ccache" in str(r).lower()
    except OSError:
        return True


def clean_env(extra: Mapping[str, str] | None = None) -> dict[str, str]:
    env = dict(os.environ)
    filtered = [e for e in env.get("PATH", "").split(os.pathsep) if e and "ccache" not in e.lower()]
    for fb in ("/usr/bin", "/bin", "/usr/local/bin"):
        if fb not in filtered and Path(fb).is_dir():
            filtered.append(fb)
    env["PATH"] = os.pathsep.join(filtered)
    env["CCACHE_DISABLE"] = "1"
    if extra:
        env.update(extra)
    return env


def probe_tool_version(tool_path: Path | str, args: Sequence[str] = ("--version",), *,
                       timeout: float = 10.0, env: Mapping[str, str] | None = None) -> str:
    """Probe a tool's version string, cached in-process by (resolved_path, mtime_ns, size, args)."""
    p = Path(tool_path)
    if not p.is_absolute() and (found := shutil.which(str(tool_path))):
        p = Path(found)
    resolved = p.resolve()
    st = resolved.stat()
    key = (str(resolved), st.st_mtime_ns, st.st_size, tuple(args))
    if (cached := _TOOL_VERSION_CACHE.get(key)) is not None:
        return cached
    proc = subprocess.run([str(resolved), *args], capture_output=True, text=True, timeout=timeout, check=True,
                          env=dict(env) if env is not None else clean_env())
    out = (proc.stdout or proc.stderr).strip()
    _TOOL_VERSION_CACHE[key] = out
    return out


def killpg_and_confirm(pgid: int, *, graceful_sig: int | None = None, wait_s: float = 1.0) -> None:
    sigs = ((graceful_sig, 0.5), (signal.SIGKILL, wait_s)) if graceful_sig is not None else ((signal.SIGKILL, wait_s),)
    for sig, timeout_s in sigs:
        try:
            os.killpg(pgid, sig)
        except OSError:
            return
        end = time.monotonic() + timeout_s
        while time.monotonic() < end:
            try:
                while os.waitpid(-pgid, os.WNOHANG)[0] > 0:
                    pass
            except ChildProcessError:
                pass
            try:
                os.killpg(pgid, 0)
            except OSError:
                return
            time.sleep(0.01)


def run_bounded(cmd: Sequence[str | Path], *, env: Mapping[str, str] | None = None, cwd: Path | str | None = None,
                timeout: float = 120.0, cancel_check: Callable[[], None] | None = None, stdout_path: Path | None = None,
                head_tail_half: int = 8192, tail_only: int | None = None) -> tuple[int, str, str, bool]:
    """Run cmd in a new session with non-blocking bounded pipe capture and strict process-group teardown."""
    tails = [bytearray(), bytearray()]
    deadline, timed_out, rc = time.monotonic() + timeout, False, -9
    with ExitStack() as stack:
        sel = stack.enter_context(selectors.DefaultSelector())
        out_stream = stack.enter_context(stdout_path.open("wb")) if stdout_path else subprocess.PIPE
        if cancel_check:
            cancel_check()
        child = subprocess.Popen(
            [str(c) for c in cmd], cwd=str(cwd) if cwd is not None else None,
            env=dict(env) if env is not None else clean_env(),
            stdin=subprocess.DEVNULL, stdout=out_stream, stderr=subprocess.PIPE, start_new_session=True,
        )
        try:
            for idx, pipe in enumerate((child.stdout, child.stderr)):
                if pipe is not None:
                    stack.enter_context(pipe)
                    os.set_blocking(pipe.fileno(), False)
                    sel.register(pipe, selectors.EVENT_READ, tails[idx])
            while True:
                if cancel_check:
                    cancel_check()
                rem = deadline - time.monotonic()
                if rem <= 0:
                    timed_out = True
                    killpg_and_confirm(child.pid)
                    child.wait(timeout=2)
                    break
                iv = min(rem, 0.05)
                if not sel.get_map():
                    try:
                        rc = child.wait(timeout=iv)
                        break
                    except subprocess.TimeoutExpired:
                        continue
                for key, _ in sel.select(iv):
                    while True:
                        try:
                            chunk = os.read(key.fd, 16384)
                        except BlockingIOError:
                            break
                        if not chunk:
                            sel.unregister(key.fileobj)
                            break
                        key.data.extend(chunk)
                        if tail_only is not None:
                            if len(key.data) > tail_only:
                                del key.data[: len(key.data) - tail_only]
                        elif len(key.data) > 2 * head_tail_half:
                            del key.data[head_tail_half:-head_tail_half]
            killpg_and_confirm(child.pid)
        except BaseException:
            killpg_and_confirm(child.pid)
            if child.poll() is None:
                child.wait(timeout=2)
            raise
    return rc, tails[0].decode("utf-8", errors="replace"), tails[1].decode("utf-8", errors="replace"), timed_out


def build_cpio_newc(entries: Sequence[tuple[str, int, bytes]]) -> bytes:
    """Build a deterministic SVR4 newc cpio archive with zeroed timestamps/ownership."""
    out = bytearray()
    for ino, (name, mode, data) in enumerate([*entries, ("TRAILER!!!", 0, b"")], 1):
        enc = name.encode("utf-8") + b"\0"
        hdr = (ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(enc), 0)
        out.extend(("070701" + "".join(f"{v:08x}" for v in hdr)).encode("ascii") + enc)
        out.extend(b"\0" * (-len(out) % 4) + data)
        out.extend(b"\0" * (-len(out) % 4))
    return bytes(out)
