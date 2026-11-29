#!/usr/bin/env python3
"""Build and cache bare-metal ARM firmware and lightweight Linux user-app overlays."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import fcntl
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import selectors
import shutil
import signal
import struct
import subprocess
import sys
import time
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
TEMPLATE_DIR = ROOT / "firmware/template"
GUEST_LINUX_DIR = ROOT / "guest/linux"
GUEST_DTS = ROOT / "boards/zedboard/phase2b/guest.dts"
PHASE2B_RECEIPT = ROOT / ".deps/phase2b/receipt.json"

_ELF_MAGIC = b"\x7fELF"
_ELFCLASS32 = 1
_ELFDATA2LSB = 1
_ET_EXEC = 2
_EM_ARM = 40
_PT_LOAD = 1
_PT_DYNAMIC = 2
_PT_INTERP = 3
_INITRD_BASE = 0x04000000
_INITRD_MAX_SIZE = 0x01000000


class UserFirmwareError(RuntimeError):
    """Raised on any user firmware or Linux overlay validation/build failure."""

    def __init__(self, stage: str, message: str) -> None:
        self.stage = stage
        self.message = message
        super().__init__(f"[stage: {stage}] {message}")


@dataclass(frozen=True)
class BareFirmwareResult:
    elf_path: Path
    manifest_path: Path
    cache_key: str
    cache_hit: bool
    source_kind: str
    elf_sha256: str

    def to_manifest_dict(self) -> dict[str, object]:
        return {
            "schema": 1,
            "cache_key": self.cache_key,
            "elf_name": self.elf_path.name,
            "elf_sha256": self.elf_sha256,
            "elf_path": str(self.elf_path),
            "source_kind": self.source_kind,
        }


@dataclass(frozen=True)
class LinuxAppResult:
    initramfs_path: Path
    dtb_path: Path
    boot_elf_path: Path | None
    manifest_path: Path
    cache_key: str
    cache_hit: bool
    app_kind: str
    initramfs_sha256: str
    dtb_sha256: str
    boot_elf_sha256: str | None

    def to_manifest_dict(self) -> dict[str, object]:
        return {
            "schema": 1,
            "cache_key": self.cache_key,
            "app_kind": self.app_kind,
            "initramfs_name": self.initramfs_path.name,
            "initramfs_sha256": self.initramfs_sha256,
            "initramfs_path": str(self.initramfs_path),
            "dtb_name": self.dtb_path.name,
            "dtb_sha256": self.dtb_sha256,
            "dtb_path": str(self.dtb_path),
            "boot_elf_name": self.boot_elf_path.name if self.boot_elf_path else None,
            "boot_elf_sha256": self.boot_elf_sha256,
            "boot_elf_path": str(self.boot_elf_path) if self.boot_elf_path else None,
        }


def _clean_env() -> dict[str, str]:
    env = os.environ.copy()
    for var in (
        "CPATH",
        "C_INCLUDE_PATH",
        "CPLUS_INCLUDE_PATH",
        "OBJC_INCLUDE_PATH",
        "GCC_EXEC_PREFIX",
        "COMPILER_PATH",
        "LIBRARY_PATH",
    ):
        env.pop(var, None)
    raw_path = env.get("PATH", "/usr/bin:/bin:/usr/local/bin")
    filtered = [p for p in raw_path.split(os.pathsep) if p and "ccache" not in p.lower()]
    for fallback in ("/usr/bin", "/bin", "/usr/local/bin"):
        if fallback not in filtered and Path(fallback).is_dir():
            filtered.append(fallback)
    env["PATH"] = os.pathsep.join(filtered)
    return env


def _is_ccache_wrapper(path: Path) -> bool:
    try:
        resolved = path.resolve()
    except OSError:
        return True
    return "ccache" in path.name.lower() or "ccache" in str(resolved).lower()


def _find_tool(names: tuple[str, ...], stage: str, label: str, explicit: Path | None = None) -> Path:
    if explicit is not None:
        abs_explicit = Path(os.path.abspath(str(explicit)))
        if abs_explicit.is_file() and os.access(abs_explicit, os.X_OK) and not _is_ccache_wrapper(abs_explicit):
            return abs_explicit
    path_dirs = [Path(p) for p in _clean_env()["PATH"].split(os.pathsep) if p]
    for directory in path_dirs:
        for name in names:
            cand = Path(os.path.abspath(str(directory / name)))
            if cand.is_file() and os.access(cand, os.X_OK) and not _is_ccache_wrapper(cand):
                return cand
    for prefix in (Path("/usr/bin"), Path("/bin"), Path("/usr/local/bin")):
        for name in names:
            cand = prefix / name
            if cand.is_file() and os.access(cand, os.X_OK) and not _is_ccache_wrapper(cand):
                return cand
    raise UserFirmwareError(stage, f"{label} not found in clean PATH")


def _find_arm_gcc(stage: str = "tool") -> Path:
    return _find_tool(("arm-none-eabi-gcc",), stage, "arm-none-eabi-gcc")


def _find_dtc(stage: str = "tool") -> Path:
    return _find_tool(("dtc",), stage, "device tree compiler (dtc)")


def _find_musl_gcc(stage: str = "tool") -> Path:
    explicit: Path | None = None
    if PHASE2B_RECEIPT.is_file():
        try:
            receipt = json.loads(PHASE2B_RECEIPT.read_text(encoding="utf-8"))
            if isinstance(receipt, dict):
                raw = receipt.get("compiler")
                if isinstance(raw, str) and raw:
                    explicit = Path(raw)
        except (OSError, ValueError):
            explicit = None
    return _find_tool(
        ("arm-buildroot-linux-musleabihf-gcc", "arm-linux-musleabihf-gcc"),
        stage,
        "ARM static musl C compiler",
        explicit=explicit,
    )


def _check_stop(stop_event: Any) -> None:
    if stop_event is None:
        return
    if callable(stop_event):
        stop_event()
    elif hasattr(stop_event, "is_set") and stop_event.is_set():
        raise UserFirmwareError("cancelled", "operation cancelled")


def _terminate_and_reap_group(proc: subprocess.Popen[bytes]) -> None:
    pgid = proc.pid
    for sig, wait_s in ((signal.SIGTERM, 1.0), (signal.SIGKILL, 2.0)):
        try:
            os.killpg(pgid, sig)
        except ProcessLookupError:
            break
        end = time.monotonic() + wait_s
        group_gone = False
        while time.monotonic() < end:
            proc.poll()
            while True:
                try:
                    reaped, _ = os.waitpid(-pgid, os.WNOHANG)
                except ChildProcessError:
                    reaped = 0
                if reaped <= 0:
                    break
            try:
                os.killpg(pgid, 0)
            except ProcessLookupError:
                group_gone = True
                break
            time.sleep(0.02)
        if group_gone:
            break
    if proc.poll() is None:
        try:
            proc.kill()
        except OSError:
            pass
        proc.wait(timeout=2)
    reap_end = time.monotonic() + 2.0
    while time.monotonic() < reap_end:
        try:
            pid, _ = os.waitpid(-pgid, os.WNOHANG)
        except ChildProcessError:
            break
        if pid == 0:
            time.sleep(0.01)


def _run(
    cmd: list[str],
    stage: str,
    env: dict[str, str],
    cwd: Path | None = None,
    timeout: int = 120,
    stop_event: Any = None,
) -> str:
    try:
        proc = subprocess.Popen(
            cmd,
            cwd=str(cwd) if cwd else None,
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
        )
    except OSError as exc:
        raise UserFirmwareError(stage, f"failed to launch {cmd[0]}: {exc}") from exc

    sel: selectors.DefaultSelector | None = None
    try:
        assert proc.stdout is not None and proc.stderr is not None
        sel = selectors.DefaultSelector()
        stdout_tail = bytearray()
        stderr_tail = bytearray()
        max_keep = 16384
        os.set_blocking(proc.stdout.fileno(), False)
        os.set_blocking(proc.stderr.fileno(), False)
        sel.register(proc.stdout, selectors.EVENT_READ, stdout_tail)
        sel.register(proc.stderr, selectors.EVENT_READ, stderr_tail)

        deadline = time.monotonic() + timeout
        while sel.get_map() or proc.poll() is None:
            _check_stop(stop_event)
            if time.monotonic() > deadline:
                raise UserFirmwareError(stage, f"command timed out after {timeout}s: {cmd[0]}")

            events = sel.select(timeout=0.05)
            for key, _ in events:
                buf: bytearray = key.data
                try:
                    chunk = os.read(key.fd, 8192)
                except BlockingIOError:
                    continue
                if chunk:
                    buf.extend(chunk)
                    if len(buf) > max_keep:
                        del buf[: len(buf) - max_keep]
                else:
                    sel.unregister(key.fileobj)
                    key.fileobj.close()

        rc = proc.wait(timeout=2)
        reap_end = time.monotonic() + 2.0
        while time.monotonic() < reap_end:
            _check_stop(stop_event)
            try:
                pid, _ = os.waitpid(-proc.pid, os.WNOHANG)
            except ChildProcessError:
                break
            if pid == 0:
                if time.monotonic() > deadline:
                    raise UserFirmwareError(stage, f"descendant cleanup timed out after {timeout}s: {cmd[0]}")
                time.sleep(0.01)
    except BaseException:
        _terminate_and_reap_group(proc)
        raise
    finally:
        if sel is not None:
            for key in list(sel.get_map().values()):
                sel.unregister(key.fileobj)
                key.fileobj.close()
            sel.close()
        for pipe in (proc.stdout, proc.stderr):
            if pipe is not None and not pipe.closed:
                pipe.close()

    stdout_str = bytes(stdout_tail).decode("utf-8", errors="replace")
    stderr_str = bytes(stderr_tail).decode("utf-8", errors="replace")
    if rc != 0:
        detail = (stderr_str or stdout_str or f"exit status {rc}").strip()
        if len(detail) > 2500:
            detail = detail[-2500:]
        raise UserFirmwareError(stage, detail)
    return stdout_str


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(65536):
            h.update(chunk)
    return h.hexdigest()


def _is_safe_cache_filename(name: object) -> bool:
    if not isinstance(name, str) or not name or name in (".", ".."):
        return False
    if "/" in name or "\\" in name or "\x00" in name or ".." in name:
        return False
    return Path(name).name == name


def _is_valid_sha256_hex(val: object) -> bool:
    return isinstance(val, str) and len(val) == 64 and all(c in "0123456789abcdefABCDEF" for c in val)


def _verify_cached_file(cache_dir: Path, name_obj: object, sha_obj: object) -> Path | None:
    if not _is_safe_cache_filename(name_obj) or not _is_valid_sha256_hex(sha_obj):
        return None
    p = cache_dir / str(name_obj)
    if not p.is_file() or p.is_symlink():
        return None
    if p.parent.resolve() != cache_dir.resolve():
        return None
    if _sha256_file(p) != str(sha_obj).lower():
        return None
    return p


def _with_cache_lock(cache_root: Path, cache_key: str, stop_event: Any, fn: Any) -> Any:
    cache_root.mkdir(parents=True, exist_ok=True)
    lock_path = cache_root / f".lock-{cache_key[:16]}"
    with lock_path.open("w", encoding="utf-8") as lock_fh:
        while True:
            _check_stop(stop_event)
            try:
                fcntl.flock(lock_fh.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                time.sleep(0.05)
        try:
            return fn()
        finally:
            fcntl.flock(lock_fh.fileno(), fcntl.LOCK_UN)


def _atomic_commit_artifacts(
    cache_dir: Path,
    tmp_dir: Path,
    staged_files: dict[str, Path],
    manifest_payload: str,
) -> None:
    if not cache_dir.exists():
        publish_dir = cache_dir.parent / f".publish-{cache_dir.name[:12]}-{os.getpid()}-{secrets.token_hex(4)}"
        publish_dir.mkdir(parents=True, exist_ok=False)
        try:
            for final_name, src_path in staged_files.items():
                os.replace(src_path, publish_dir / final_name)
            (publish_dir / "manifest.json").write_text(manifest_payload, encoding="utf-8")
            os.replace(publish_dir, cache_dir)
        finally:
            if publish_dir.exists():
                shutil.rmtree(publish_dir, ignore_errors=True)
        return

    staged_temps: list[Path] = []
    stage_manifest = cache_dir / f".manifest.json.tmp.{os.getpid()}.{secrets.token_hex(4)}"
    try:
        for final_name, src_path in staged_files.items():
            temp_dest = cache_dir / f".{final_name}.tmp.{os.getpid()}.{secrets.token_hex(4)}"
            staged_temps.append(temp_dest)
            shutil.copy2(src_path, temp_dest)
            os.replace(temp_dest, cache_dir / final_name)
        stage_manifest.write_text(manifest_payload, encoding="utf-8")
        os.replace(stage_manifest, cache_dir / "manifest.json")
    finally:
        for t in staged_temps:
            t.unlink(missing_ok=True)
        stage_manifest.unlink(missing_ok=True)


def validate_arm_elf_bytes(data: bytes, source_label: str, *, require_static: bool = False) -> None:
    """Validate an in-memory ELF32 image for little-endian ARM32 ET_EXEC layout."""
    stage = "linux-app" if require_static else "firmware"
    file_size = len(data)
    if file_size < 52:
        raise UserFirmwareError(stage, f"file too small to be an ELF32 binary ({file_size} bytes): {source_label}")

    ehdr_fmt = "<16sHHIIIIIHHHHHH"
    (
        e_ident,
        e_type,
        e_machine,
        _e_version,
        e_entry,
        e_phoff,
        _e_shoff,
        _e_flags,
        _e_ehsize,
        e_phentsize,
        e_phnum,
        _e_shentsize,
        _e_shnum,
        _e_shstrndx,
    ) = struct.unpack_from(ehdr_fmt, data, 0)

    if e_ident[:4] != _ELF_MAGIC:
        raise UserFirmwareError(stage, f"not an ELF file (bad magic): {source_label}")
    if e_ident[4] != _ELFCLASS32:
        raise UserFirmwareError(stage, f"expected 32-bit ELF32 (EI_CLASS=1), got EI_CLASS={e_ident[4]}: {source_label}")
    if e_ident[5] != _ELFDATA2LSB:
        raise UserFirmwareError(stage, f"expected little-endian ELF (EI_DATA=1), got EI_DATA={e_ident[5]}: {source_label}")
    if e_type != _ET_EXEC:
        raise UserFirmwareError(stage, f"expected ET_EXEC (e_type=2), got e_type={e_type}: {source_label}")
    if e_machine != _EM_ARM:
        raise UserFirmwareError(stage, f"expected ARM ELF (e_machine=40), got e_machine={e_machine}: {source_label}")
    if e_phentsize < 32 or (require_static and e_phentsize != 32):
        expected_msg = "== 32" if require_static else ">= 32"
        raise UserFirmwareError(
            stage,
            f"invalid ELF32 e_phentsize={e_phentsize} (expected {expected_msg}): {source_label}",
        )
    if e_phnum == 0:
        raise UserFirmwareError(stage, f"ELF has no program headers (e_phnum=0): {source_label}")
    if e_phoff < 52 or e_phoff + e_phnum * e_phentsize > file_size:
        raise UserFirmwareError(
            stage,
            f"program header table out of bounds (phoff={e_phoff}, count={e_phnum}, entsz={e_phentsize}, size={file_size})",
        )

    phdr_fmt = "<IIIIIIII"
    pt_loads: list[tuple[int, int, int]] = []
    for idx in range(e_phnum):
        off = e_phoff + idx * e_phentsize
        p_type, p_offset, p_vaddr, _p_paddr, p_filesz, p_memsz, p_flags, _p_align = struct.unpack_from(
            phdr_fmt, data, off
        )
        if p_filesz > 0 and p_offset + p_filesz > file_size:
            raise UserFirmwareError(
                stage,
                f"program header {idx} segment exceeds file size (offset={p_offset}, filesz={p_filesz}, size={file_size})",
            )
        if p_type == _PT_LOAD:
            if p_filesz > p_memsz:
                raise UserFirmwareError(
                    stage,
                    f"program header {idx} has PT_LOAD p_filesz ({p_filesz}) > p_memsz ({p_memsz}): {source_label}",
                )
            pt_loads.append((p_vaddr, p_filesz, p_flags))
        elif require_static and p_type == _PT_INTERP:
            raise UserFirmwareError(
                "linux-app",
                f"dynamically linked ELF (PT_INTERP) is unsupported in initramfs; compile with -static: {source_label}",
            )
        elif require_static and p_type == _PT_DYNAMIC:
            raise UserFirmwareError(
                "linux-app",
                f"dynamically linked ELF (PT_DYNAMIC) is unsupported in initramfs; compile with -static: {source_label}",
            )

    if not pt_loads:
        raise UserFirmwareError(stage, f"ELF contains no PT_LOAD segments: {source_label}")

    entry_stage = "linux-app" if require_static else "firmware-elf"
    if (e_entry & 0x3) == 0x2:
        raise UserFirmwareError(
            entry_stage,
            f"ELF entry point e_entry=0x{e_entry:08x} has invalid ARM alignment (low 2 bits == 0b10): {source_label}",
        )
    entry_addr = e_entry & ~1
    inst_bytes = 2 if (e_entry & 1) else 4
    if not any(
        (p_flags & 0x1) != 0 and p_vaddr <= entry_addr and entry_addr + inst_bytes <= p_vaddr + p_filesz
        for p_vaddr, p_filesz, p_flags in pt_loads
    ):
        raise UserFirmwareError(
            entry_stage,
            f"ELF entry point e_entry=0x{e_entry:08x} is not within an executable (PF_X) file-backed PT_LOAD segment: {source_label}",
        )


def validate_arm_elf(path: Path | str, *, require_static: bool = False) -> None:
    """Validate that path is a little-endian ARM32 ET_EXEC ELF with valid program headers."""
    stage = "linux-app" if require_static else "firmware"
    elf_path = Path(path)
    if not elf_path.exists():
        raise UserFirmwareError(stage, f"ELF file not found: {elf_path}")
    if not elf_path.is_file():
        raise UserFirmwareError(stage, f"expected regular ELF file, got: {elf_path}")
    try:
        data = elf_path.read_bytes()
    except OSError as exc:
        raise UserFirmwareError(stage, f"cannot read ELF {elf_path}: {exc}") from exc
    validate_arm_elf_bytes(data, str(elf_path), require_static=require_static)


def _asm_defines_start(raw: bytes) -> bool:
    text = raw.decode("utf-8", errors="ignore")
    text = re.sub(
        r'/\*.*?\*/|//[^\n]*|@[^\n]*|"(?:\\.|[^"\\\n])*"',
        " ",
        text,
        flags=re.S,
    )
    return bool(re.search(r"(?m)(?:^|[;:])\s*_start\s*:", text))


def _try_load_bare_cached(cache_key: str, cache_dir: Path, source_kind: str) -> BareFirmwareResult | None:
    manifest = cache_dir / "manifest.json"
    if not manifest.is_file():
        return None
    try:
        cached = json.loads(manifest.read_text(encoding="utf-8"))
        if cached.get("schema") != 1 or cached.get("cache_key") != cache_key:
            return None
        elf_path = _verify_cached_file(cache_dir, cached.get("elf_name"), cached.get("elf_sha256"))
        if elf_path is None:
            return None
        return BareFirmwareResult(
            elf_path=elf_path,
            manifest_path=manifest,
            cache_key=cache_key,
            cache_hit=True,
            source_kind=str(cached.get("source_kind") or source_kind),
            elf_sha256=str(cached["elf_sha256"]).lower(),
        )
    except Exception:
        return None


def prepare_bare_firmware(
    source_path: Path | str,
    build_dir: Path | str,
    *,
    rebuild: bool = False,
    stop_event: Any = None,
) -> BareFirmwareResult:
    """Validate an ELF or compile bare-metal C/ASM firmware into build/user-fw-cache."""
    _check_stop(stop_event)
    src = Path(source_path).resolve()
    build = Path(build_dir).resolve()
    if not src.exists():
        raise UserFirmwareError("firmware", f"firmware path does not exist: {src}")

    cache_root = build / "user-fw-cache"
    env = _clean_env()

    if src.is_file():
        raw_bytes = src.read_bytes()
        is_elf = src.suffix.lower() == ".elf" or raw_bytes[:4] == _ELF_MAGIC
        if is_elf:
            validate_arm_elf_bytes(raw_bytes, str(src), require_static=False)
            source_kind = "elf"
            payload = {
                "schema": "user-fw-v1",
                "kind": "elf",
                "elf_sha256": _sha256_bytes(raw_bytes),
                "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
            }
            cache_key = _sha256_bytes(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8"))
            cache_dir = cache_root / cache_key
            if not rebuild:
                hit = _try_load_bare_cached(cache_key, cache_dir, source_kind)
                if hit is not None:
                    return hit

            def _commit_elf() -> BareFirmwareResult:
                if not rebuild:
                    hit = _try_load_bare_cached(cache_key, cache_dir, source_kind)
                    if hit is not None:
                        return hit
                _check_stop(stop_event)
                tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(4)}"
                tmp_dir.mkdir(parents=True, exist_ok=False)
                try:
                    elf_sha = _sha256_bytes(raw_bytes)
                    elf_name = f"firmware.{elf_sha[:16]}.elf"
                    staged_elf = tmp_dir / "firmware.elf"
                    staged_elf.write_bytes(raw_bytes)
                    res = BareFirmwareResult(
                        elf_path=cache_dir / elf_name,
                        manifest_path=cache_dir / "manifest.json",
                        cache_key=cache_key,
                        cache_hit=False,
                        source_kind=source_kind,
                        elf_sha256=elf_sha,
                    )
                    manifest_payload = json.dumps(res.to_manifest_dict(), indent=2) + "\n"
                    _atomic_commit_artifacts(cache_dir, tmp_dir, {elf_name: staged_elf}, manifest_payload)
                    return res
                finally:
                    if tmp_dir.exists():
                        shutil.rmtree(tmp_dir, ignore_errors=True)

            return _with_cache_lock(cache_root, cache_key, stop_event, _commit_elf)

        ext = src.suffix
        if ext not in (".c", ".S", ".s"):
            raise UserFirmwareError(
                "firmware",
                f"unsupported firmware source {src} (expected .elf, .c, .S, or source directory)",
            )
        source_kind = "c" if ext == ".c" else "asm"
        src_files_map: dict[str, bytes] = {src.name: raw_bytes}
        compile_rel_srcs = [src.name]
        include_dirs_rel: list[str] = []
        if ext in (".S", ".s") and _asm_defines_start(raw_bytes):
            custom_start = True
        else:
            custom_start = False
        custom_link = False
    elif src.is_dir():
        source_kind = "directory"
        src_files_map = {}
        compile_rel_srcs = []
        custom_start = False
        custom_link = False
        for p in sorted(src.rglob("*")):
            if not p.is_file():
                continue
            rp = p.resolve()
            if "user-fw-cache" in rp.parts or (build != src and src in build.parents and (rp == build or rp.is_relative_to(build))):
                continue
            rel = p.relative_to(src).as_posix()
            if p.suffix in (".c", ".S", ".s"):
                raw_file = p.read_bytes()
                src_files_map[rel] = raw_file
                compile_rel_srcs.append(rel)
                if rel in ("start.S", "start.s") or (p.suffix in (".S", ".s") and _asm_defines_start(raw_file)):
                    custom_start = True
            elif p.suffix in (".h", ".ld", ".inc"):
                src_files_map[rel] = p.read_bytes()
                if rel == "link.ld":
                    custom_link = True
        if not compile_rel_srcs:
            raise UserFirmwareError("firmware", f"no .c/.S/.s firmware sources found under directory: {src}")
        include_dirs_rel = ["."]
    else:
        raise UserFirmwareError("firmware", f"firmware path is neither a file nor directory: {src}")

    arm_gcc = _find_arm_gcc("firmware")
    gcc_ver = _run([str(arm_gcc), "--version"], "tool", env, stop_event=stop_event).splitlines()[0].strip()

    template_files = {
        "start.S": (TEMPLATE_DIR / "start.S").read_bytes(),
        "link.ld": (TEMPLATE_DIR / "link.ld").read_bytes(),
        "vzlab_bare.h": (TEMPLATE_DIR / "vzlab_bare.h").read_bytes(),
    }
    key_payload = {
        "schema": "user-fw-v1",
        "kind": source_kind,
        "sources": [[k, _sha256_bytes(v)] for k, v in sorted(src_files_map.items())],
        "compile_srcs": compile_rel_srcs,
        "custom_start": custom_start,
        "custom_link": custom_link,
        "template": {k: _sha256_bytes(v) for k, v in sorted(template_files.items())},
        "arm_gcc_version": gcc_ver,
        "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    }
    cache_key = _sha256_bytes(json.dumps(key_payload, sort_keys=True, separators=(",", ":")).encode("utf-8"))
    cache_dir = cache_root / cache_key

    if not rebuild:
        hit = _try_load_bare_cached(cache_key, cache_dir, source_kind)
        if hit is not None:
            return hit

    def _build_bare() -> BareFirmwareResult:
        if not rebuild:
            hit = _try_load_bare_cached(cache_key, cache_dir, source_kind)
            if hit is not None:
                return hit
        tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(4)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        try:
            snap_dir = tmp_dir / "src"
            tpl_dir = tmp_dir / "template"
            tpl_dir.mkdir(parents=True, exist_ok=True)
            for tname, tbytes in template_files.items():
                (tpl_dir / tname).write_bytes(tbytes)
            for rel, content in src_files_map.items():
                dest = snap_dir / rel
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(content)

            staged_srcs = [str(snap_dir / rel) for rel in compile_rel_srcs]
            if not custom_start:
                staged_srcs.insert(0, str(tpl_dir / "start.S"))
            link_ld = (snap_dir / "link.ld") if custom_link else (tpl_dir / "link.ld")
            out_elf = tmp_dir / "firmware.elf"

            cmd = [
                str(arm_gcc),
                "-mcpu=cortex-a9",
                "-marm",
                "-mfloat-abi=soft",
                "-O2",
                "-g",
                "-ffreestanding",
                "-fno-builtin",
                "-nostdlib",
                "-Wall",
                "-Wextra",
                f"-fdebug-prefix-map={snap_dir}=/vzlab-fw-src",
                f"-fdebug-prefix-map={tpl_dir}=/vzlab-fw-template",
                "-I",
                str(tpl_dir),
            ]
            for inc in include_dirs_rel:
                cmd.extend(["-I", str(snap_dir / inc)])
            cmd.extend(staged_srcs)
            cmd.extend(["-T", str(link_ld), "-Wl,--build-id=none", "-lgcc", "-o", str(out_elf)])
            _run(cmd, "firmware", env, cwd=snap_dir, stop_event=stop_event)
            validate_arm_elf(out_elf, require_static=False)
            _check_stop(stop_event)

            elf_sha = _sha256_file(out_elf)
            elf_name = f"firmware.{elf_sha[:16]}.elf"
            res = BareFirmwareResult(
                elf_path=cache_dir / elf_name,
                manifest_path=cache_dir / "manifest.json",
                cache_key=cache_key,
                cache_hit=False,
                source_kind=source_kind,
                elf_sha256=elf_sha,
            )
            manifest_payload = json.dumps(res.to_manifest_dict(), indent=2) + "\n"
            _atomic_commit_artifacts(cache_dir, tmp_dir, {elf_name: out_elf}, manifest_payload)
            return res
        finally:
            if tmp_dir.exists():
                shutil.rmtree(tmp_dir, ignore_errors=True)

    return _with_cache_lock(cache_root, cache_key, stop_event, _build_bare)


def _cpio_newc(entries: list[tuple[str, int, bytes]]) -> bytes:
    output = bytearray()
    for ino, (name, mode, data) in enumerate([*entries, ("TRAILER!!!", 0, b"")], 1):
        encoded = name.encode("utf-8") + b"\0"
        fields = [ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(encoded), 0]
        output.extend(("070701" + "".join(f"{v:08x}" for v in fields)).encode("ascii"))
        output.extend(encoded)
        output.extend(b"\0" * (-len(output) % 4))
        output.extend(data)
        output.extend(b"\0" * (-len(output) % 4))
    return bytes(output)


def _compile_user_boot_elf(
    arm_gcc: Path,
    tmp_dir: Path,
    env: dict[str, str],
    boot_sources: dict[str, bytes],
    stop_event: Any = None,
) -> Path:
    boot_dir = tmp_dir / "boot"
    boot_dir.mkdir(parents=True, exist_ok=True)
    for name, content in boot_sources.items():
        (boot_dir / name).write_bytes(content)
    out_elf = tmp_dir / "user_boot.elf"
    cmd = [
        str(arm_gcc),
        "-mcpu=cortex-a9",
        "-marm",
        "-mfloat-abi=soft",
        "-Os",
        "-g",
        "-ffreestanding",
        "-fno-builtin",
        "-nostdlib",
        "-Wall",
        "-Wextra",
        "-Werror",
        f"-fdebug-prefix-map={boot_dir}=/vzlab-source/guest/linux",
        str(boot_dir / "boot.S"),
        str(boot_dir / "user_boot.c"),
        "-T",
        str(boot_dir / "boot.ld"),
        "-Wl,--build-id=none",
        "-o",
        str(out_elf),
    ]
    _run(cmd, "linux-boot", env, cwd=boot_dir, stop_event=stop_event)
    validate_arm_elf(out_elf, require_static=False)
    return out_elf


def _try_load_linux_app_cached(
    cache_key: str,
    cache_dir: Path,
    custom_rtl: bool,
    app_kind: str,
) -> LinuxAppResult | None:
    manifest = cache_dir / "manifest.json"
    if not manifest.is_file():
        return None
    try:
        cached = json.loads(manifest.read_text(encoding="utf-8"))
        if cached.get("schema") != 1 or cached.get("cache_key") != cache_key:
            return None
        initramfs_path = _verify_cached_file(cache_dir, cached.get("initramfs_name"), cached.get("initramfs_sha256"))
        dtb_path = _verify_cached_file(cache_dir, cached.get("dtb_name"), cached.get("dtb_sha256"))
        if initramfs_path is None or dtb_path is None:
            return None
        boot_elf_path: Path | None = None
        boot_elf_sha: str | None = None
        if custom_rtl:
            boot_elf_path = _verify_cached_file(cache_dir, cached.get("boot_elf_name"), cached.get("boot_elf_sha256"))
            if boot_elf_path is None:
                return None
            boot_elf_sha = str(cached["boot_elf_sha256"]).lower()
        return LinuxAppResult(
            initramfs_path=initramfs_path,
            dtb_path=dtb_path,
            boot_elf_path=boot_elf_path,
            manifest_path=manifest,
            cache_key=cache_key,
            cache_hit=True,
            app_kind=str(cached.get("app_kind") or app_kind),
            initramfs_sha256=str(cached["initramfs_sha256"]).lower(),
            dtb_sha256=str(cached["dtb_sha256"]).lower(),
            boot_elf_sha256=boot_elf_sha,
        )
    except Exception:
        return None


def prepare_linux_app(
    app_path: Path | str,
    build_dir: Path | str,
    *,
    custom_rtl: bool = False,
    rebuild: bool = False,
    stop_event: Any = None,
) -> LinuxAppResult:
    """Build or validate a static Linux user app and pack a deterministic initramfs + DTB."""
    _check_stop(stop_event)
    app = Path(app_path).resolve()
    build = Path(build_dir).resolve()
    cache_root = build / "user-linux-cache"

    if "," in str(build) or "," in str(cache_root):
        raise UserFirmwareError(
            "linux-path",
            f"build/cache path cannot contain ',' (rejected by QEMU loader option syntax): {cache_root}",
        )

    if not app.exists():
        raise UserFirmwareError("linux-app", f"Linux application path does not exist: {app}")
    if not app.is_file():
        raise UserFirmwareError("linux-app", f"expected a self-contained C source file or non-PIE static ARM32 ET_EXEC ELF, got: {app}")

    app_bytes = app.read_bytes()
    is_c_source = app.suffix.lower() == ".c" and app_bytes[:4] != _ELF_MAGIC
    if is_c_source:
        app_kind = "c"
    else:
        app_kind = "elf"
        validate_arm_elf_bytes(app_bytes, str(app), require_static=True)

    env = _clean_env()
    musl_gcc = _find_musl_gcc("linux-app")
    dtc = _find_dtc("linux-dtb")
    musl_ver = _run([str(musl_gcc), "--version"], "tool", env, stop_event=stop_event).splitlines()[0].strip()
    dtc_ver = _run([str(dtc), "--version"], "tool", env, stop_event=stop_event).splitlines()[0].strip()

    arm_gcc: Path | None = None
    arm_gcc_ver = ""
    if custom_rtl:
        arm_gcc = _find_arm_gcc("linux-boot")
        arm_gcc_ver = _run([str(arm_gcc), "--version"], "tool", env, stop_event=stop_event).splitlines()[0].strip()

    user_init_bytes = (GUEST_LINUX_DIR / "user_init.c").read_bytes()
    guest_dts_bytes = GUEST_DTS.read_bytes()
    boot_sources: dict[str, bytes] = {}
    if custom_rtl:
        boot_sources = {
            "boot.S": (GUEST_LINUX_DIR / "boot.S").read_bytes(),
            "user_boot.c": (GUEST_LINUX_DIR / "user_boot.c").read_bytes(),
            "boot.ld": (GUEST_LINUX_DIR / "boot.ld").read_bytes(),
        }

    payload: dict[str, object] = {
        "schema": "user-linux-app-v1",
        "app_kind": app_kind,
        "app_name": app.name,
        "app_sha256": _sha256_bytes(app_bytes),
        "user_init_sha256": _sha256_bytes(user_init_bytes),
        "guest_dts_sha256": _sha256_bytes(guest_dts_bytes),
        "custom_rtl": custom_rtl,
        "musl_gcc_version": musl_ver,
        "dtc_version": dtc_ver,
        "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    }
    if custom_rtl:
        payload["boot_S_sha256"] = _sha256_bytes(boot_sources["boot.S"])
        payload["user_boot_c_sha256"] = _sha256_bytes(boot_sources["user_boot.c"])
        payload["boot_ld_sha256"] = _sha256_bytes(boot_sources["boot.ld"])
        payload["arm_gcc_version"] = arm_gcc_ver

    cache_key = _sha256_bytes(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8"))
    cache_dir = cache_root / cache_key
    if "," in str(cache_dir):
        raise UserFirmwareError("linux-path", f"resolved cache directory contains ',': {cache_dir}")

    if not rebuild:
        hit = _try_load_linux_app_cached(cache_key, cache_dir, custom_rtl, app_kind)
        if hit is not None:
            return hit

    def _build_linux_app() -> LinuxAppResult:
        if not rebuild:
            hit = _try_load_linux_app_cached(cache_key, cache_dir, custom_rtl, app_kind)
            if hit is not None:
                return hit

        tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(4)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        try:
            _check_stop(stop_event)
            staged_init_c = tmp_dir / "user_init.c"
            staged_init_c.write_bytes(user_init_bytes)
            init_bin = tmp_dir / "init"
            _run(
                [
                    str(musl_gcc),
                    "-static",
                    "-Os",
                    "-g",
                    "-std=c11",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-mcpu=cortex-a9",
                    "-mfpu=neon",
                    f"-ffile-prefix-map={tmp_dir}=/vzlab-linux-app",
                    "-Wl,--build-id=none",
                    str(staged_init_c),
                    "-o",
                    str(init_bin),
                ],
                "linux-init",
                env,
                cwd=tmp_dir,
                stop_event=stop_event,
            )

            if is_c_source:
                _check_stop(stop_event)
                staged_app_c = tmp_dir / "user_app.c"
                staged_app_c.write_bytes(app_bytes)
                user_app_bin = tmp_dir / "user_app"
                _run(
                    [
                        str(musl_gcc),
                        "-static",
                        "-Os",
                        "-g",
                        "-std=c11",
                        "-Wall",
                        "-Wextra",
                        "-mcpu=cortex-a9",
                        "-mfpu=neon",
                        f"-ffile-prefix-map={tmp_dir}=/vzlab-linux-app",
                        "-Wl,--build-id=none",
                        str(staged_app_c),
                        "-o",
                        str(user_app_bin),
                    ],
                    "linux-app",
                    env,
                    cwd=tmp_dir,
                    stop_event=stop_event,
                )
                validate_arm_elf(user_app_bin, require_static=True)
                user_app_bytes = user_app_bin.read_bytes()
            else:
                user_app_bytes = app_bytes

            raw_cpio = _cpio_newc(
                [
                    ("dev", 0o040755, b""),
                    ("proc", 0o040755, b""),
                    ("sys", 0o040755, b""),
                    ("init", 0o100755, init_bin.read_bytes()),
                    ("user_app", 0o100755, user_app_bytes),
                ]
            )
            gz_bytes = gzip.compress(raw_cpio, mtime=0)
            if len(gz_bytes) >= _INITRD_MAX_SIZE:
                raise UserFirmwareError(
                    "linux-initramfs",
                    f"compressed initramfs size {len(gz_bytes)} bytes exceeds 16 MiB budget ({_INITRD_MAX_SIZE})",
                )
            initrd_end = _INITRD_BASE + len(gz_bytes)
            if initrd_end >= _INITRD_BASE + _INITRD_MAX_SIZE:
                raise UserFirmwareError(
                    "linux-initramfs",
                    f"initrd_end=0x{initrd_end:08x} exceeds 0x05000000 boundary",
                )

            staged_initramfs = tmp_dir / "initramfs.cpio.gz"
            staged_initramfs.write_bytes(gz_bytes)

            orig_dts = guest_dts_bytes.decode("utf-8")
            placeholder = "linux,initrd-end = <0x04100000>;"
            if placeholder not in orig_dts:
                raise UserFirmwareError("linux-dtb", f"placeholder {placeholder!r} not found in {GUEST_DTS}")
            patched_dts = orig_dts.replace(placeholder, f"linux,initrd-end = <0x{initrd_end:08x}>;", 1)
            staged_dts = tmp_dir / "guest.dts"
            staged_dts.write_text(patched_dts, encoding="utf-8")
            staged_dtb = tmp_dir / "guest.dtb"
            _run(
                [str(dtc), "-I", "dts", "-O", "dtb", "-o", str(staged_dtb), str(staged_dts)],
                "linux-dtb",
                env,
                stop_event=stop_event,
            )

            initramfs_sha = _sha256_bytes(gz_bytes)
            dtb_sha = _sha256_file(staged_dtb)
            initramfs_name = f"initramfs.{initramfs_sha[:16]}.cpio.gz"
            dtb_name = f"guest.{dtb_sha[:16]}.dtb"

            staged_files: dict[str, Path] = {
                initramfs_name: staged_initramfs,
                dtb_name: staged_dtb,
            }
            boot_elf_path: Path | None = None
            boot_elf_sha: str | None = None
            if custom_rtl:
                assert arm_gcc is not None
                staged_boot = _compile_user_boot_elf(arm_gcc, tmp_dir, env, boot_sources, stop_event=stop_event)
                boot_elf_sha = _sha256_file(staged_boot)
                boot_elf_name = f"user_boot.{boot_elf_sha[:16]}.elf"
                staged_files[boot_elf_name] = staged_boot
                boot_elf_path = cache_dir / boot_elf_name

            _check_stop(stop_event)

            res = LinuxAppResult(
                initramfs_path=cache_dir / initramfs_name,
                dtb_path=cache_dir / dtb_name,
                boot_elf_path=boot_elf_path,
                manifest_path=cache_dir / "manifest.json",
                cache_key=cache_key,
                cache_hit=False,
                app_kind=app_kind,
                initramfs_sha256=initramfs_sha,
                dtb_sha256=dtb_sha,
                boot_elf_sha256=boot_elf_sha,
            )
            manifest_payload = json.dumps(res.to_manifest_dict(), indent=2) + "\n"
            _atomic_commit_artifacts(cache_dir, tmp_dir, staged_files, manifest_payload)
            return res
        finally:
            if tmp_dir.exists():
                shutil.rmtree(tmp_dir, ignore_errors=True)

    return _with_cache_lock(cache_root, cache_key, stop_event, _build_linux_app)


def _try_load_custom_boot_cached(cache_key: str, cache_dir: Path) -> Path | None:
    manifest = cache_dir / "manifest.json"
    if not manifest.is_file():
        return None
    try:
        cached = json.loads(manifest.read_text(encoding="utf-8"))
        if cached.get("schema") != 1 or cached.get("cache_key") != cache_key:
            return None
        return _verify_cached_file(cache_dir, cached.get("boot_elf_name"), cached.get("boot_elf_sha256"))
    except Exception:
        return None


def prepare_linux_custom_pl_boot(
    build_dir: Path | str,
    *,
    rebuild: bool = False,
    stop_event: Any = None,
) -> Path:
    """Build and cache standalone user_boot.elf for --profile linux --rtl without --linux-app."""
    _check_stop(stop_event)
    build = Path(build_dir).resolve()
    cache_root = build / "user-linux-cache"
    env = _clean_env()
    arm_gcc = _find_arm_gcc("linux-boot")
    arm_gcc_ver = _run([str(arm_gcc), "--version"], "tool", env, stop_event=stop_event).splitlines()[0].strip()

    boot_sources = {
        "boot.S": (GUEST_LINUX_DIR / "boot.S").read_bytes(),
        "user_boot.c": (GUEST_LINUX_DIR / "user_boot.c").read_bytes(),
        "boot.ld": (GUEST_LINUX_DIR / "boot.ld").read_bytes(),
    }
    payload = {
        "schema": "user-linux-boot-v1",
        "boot_S_sha256": _sha256_bytes(boot_sources["boot.S"]),
        "user_boot_c_sha256": _sha256_bytes(boot_sources["user_boot.c"]),
        "boot_ld_sha256": _sha256_bytes(boot_sources["boot.ld"]),
        "arm_gcc_version": arm_gcc_ver,
        "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    }
    cache_key = _sha256_bytes(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8"))
    cache_dir = cache_root / cache_key

    if not rebuild:
        hit = _try_load_custom_boot_cached(cache_key, cache_dir)
        if hit is not None:
            return hit

    def _build_boot() -> Path:
        if not rebuild:
            hit = _try_load_custom_boot_cached(cache_key, cache_dir)
            if hit is not None:
                return hit
        tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(4)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        try:
            _check_stop(stop_event)
            staged_boot = _compile_user_boot_elf(arm_gcc, tmp_dir, env, boot_sources, stop_event=stop_event)
            _check_stop(stop_event)
            boot_sha = _sha256_file(staged_boot)
            boot_name = f"user_boot.{boot_sha[:16]}.elf"
            manifest_payload = json.dumps(
                {
                    "schema": 1,
                    "cache_key": cache_key,
                    "boot_elf_name": boot_name,
                    "boot_elf_sha256": boot_sha,
                    "boot_elf_path": str(cache_dir / boot_name),
                },
                indent=2,
            ) + "\n"
            _atomic_commit_artifacts(cache_dir, tmp_dir, {boot_name: staged_boot}, manifest_payload)
            return cache_dir / boot_name
        finally:
            if tmp_dir.exists():
                shutil.rmtree(tmp_dir, ignore_errors=True)

    return _with_cache_lock(cache_root, cache_key, stop_event, _build_boot)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True, help="Build directory for caches")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--firmware", type=Path, help="Bare-metal ELF/C/ASM path or directory")
    group.add_argument("--linux-app", type=Path, help="Linux user-space self-contained C file or non-PIE static ARM32 ET_EXEC ELF")
    group.add_argument("--linux-custom-boot", action="store_true", help="Build standalone user_boot.elf")
    parser.add_argument("--custom-rtl", action="store_true", help="Include custom-PL boot shim with --linux-app")
    parser.add_argument("--rebuild", action="store_true", help="Bypass cache and rebuild")
    args = parser.parse_args(argv)

    try:
        if args.firmware is not None:
            res = prepare_bare_firmware(args.firmware, args.build, rebuild=args.rebuild)
            out = res.to_manifest_dict()
            out["cache_hit"] = res.cache_hit
            print(json.dumps(out, indent=2))
            return 0
        if args.linux_app is not None:
            res_l = prepare_linux_app(
                args.linux_app,
                args.build,
                custom_rtl=args.custom_rtl,
                rebuild=args.rebuild,
            )
            out_l = res_l.to_manifest_dict()
            out_l["cache_hit"] = res_l.cache_hit
            print(json.dumps(out_l, indent=2))
            return 0
        boot_path = prepare_linux_custom_pl_boot(args.build, rebuild=args.rebuild)
        print(json.dumps({"boot_elf_path": str(boot_path)}, indent=2))
        return 0
    except UserFirmwareError as exc:
        print(str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
