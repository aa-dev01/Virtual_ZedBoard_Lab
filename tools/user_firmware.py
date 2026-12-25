#!/usr/bin/env python3
"""Build and cache bare-metal ARM firmware and lightweight Linux user-app overlays."""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import gzip
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import struct
import subprocess
import sys
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
for _p in (str(ROOT), str(ROOT / "tools")):
    if _p not in sys.path:
        sys.path.insert(0, _p)

from tools._build_common import (  # noqa: E402
    build_cpio_newc as _cpio_newc,
    clean_env as _base_clean_env,
    file_lock,
    is_ccache_wrapper as _is_ccache_wrapper,
    is_safe_cache_filename as _is_safe_cache_filename,
    probe_tool_version,
    run_bounded,
    sha256_bytes as _sha256_bytes,
    sha256_file as _sha256_file,
    write_atomic as _write_atomic,
)

TEMPLATE_DIR = ROOT / "firmware/template"
GUEST_LINUX_DIR = ROOT / "guest/linux"
GUEST_DTS = ROOT / "boards/zedboard/phase2b/guest.dts"
PHASE2B_RECEIPT = ROOT / ".deps/phase2b/receipt.json"

_ELF_MAGIC = b"\x7fELF"
_ELFCLASS32, _ELFDATA2LSB, _ET_EXEC, _EM_ARM = 1, 1, 2, 40
_PT_LOAD, _PT_DYNAMIC, _PT_INTERP = 1, 2, 3
_INITRD_BASE, _INITRD_MAX_SIZE = 0x04000000, 0x01000000
_MAX_INPUT_BYTES = 64 * 1024 * 1024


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
            "schema": 1, "cache_key": self.cache_key, "elf_name": self.elf_path.name,
            "elf_sha256": self.elf_sha256, "elf_path": str(self.elf_path), "source_kind": self.source_kind,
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
            "schema": 1, "cache_key": self.cache_key, "app_kind": self.app_kind,
            "initramfs_name": self.initramfs_path.name, "initramfs_sha256": self.initramfs_sha256,
            "initramfs_path": str(self.initramfs_path), "dtb_name": self.dtb_path.name,
            "dtb_sha256": self.dtb_sha256, "dtb_path": str(self.dtb_path),
            "boot_elf_name": self.boot_elf_path.name if self.boot_elf_path else None,
            "boot_elf_sha256": self.boot_elf_sha256,
            "boot_elf_path": str(self.boot_elf_path) if self.boot_elf_path else None,
        }


def _clean_env() -> dict[str, str]:
    env = _base_clean_env()
    for var in ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH",
                "GCC_EXEC_PREFIX", "COMPILER_PATH", "LIBRARY_PATH"):
        env.pop(var, None)
    return env


def _find_tool(names: tuple[str, ...], stage: str, label: str, explicit: Path | None = None) -> Path:
    cands: list[Path] = []
    if explicit is not None:
        cands.append(Path(os.path.abspath(str(explicit))))
    for directory in (*(Path(p) for p in _clean_env()["PATH"].split(os.pathsep) if p),
                      Path("/usr/bin"), Path("/bin"), Path("/usr/local/bin")):
        cands.extend(Path(os.path.abspath(str(directory / name))) for name in names)
    for cand in cands:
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
            if isinstance(receipt, dict) and isinstance(receipt.get("compiler"), str) and receipt["compiler"]:
                explicit = Path(receipt["compiler"])
        except (OSError, ValueError):
            explicit = None
    return _find_tool(("arm-buildroot-linux-musleabihf-gcc", "arm-linux-musleabihf-gcc"),
                      stage, "ARM static musl C compiler", explicit=explicit)


def _check_stop(stop_event: Any) -> None:
    if stop_event is None:
        return
    if callable(stop_event):
        stop_event()
    elif hasattr(stop_event, "is_set") and stop_event.is_set():
        raise UserFirmwareError("cancelled", "operation cancelled")


def _read_bounded(path: Path, stage: str, max_bytes: int = _MAX_INPUT_BYTES) -> bytes:
    try:
        if path.stat().st_size > max_bytes:
            raise UserFirmwareError(stage, f"file size exceeds {max_bytes}-byte safety limit: {path}")
        with path.open("rb") as fh:
            data = fh.read(max_bytes + 1)
        if len(data) > max_bytes:
            raise UserFirmwareError(stage, f"file exceeds {max_bytes}-byte safety limit while reading: {path}")
        return data
    except UserFirmwareError:
        raise
    except OSError as exc:
        raise UserFirmwareError(stage, f"cannot read {path}: {exc}") from exc


def _run(cmd: list[str], stage: str, env: dict[str, str], cwd: Path | None = None,
         timeout: int = 120, stop_event: Any = None) -> str:
    cancel_fn = (lambda: _check_stop(stop_event)) if stop_event is not None else None
    try:
        rc, stdout_s, stderr_s, timed_out = run_bounded(
            cmd, env=env, cwd=cwd, timeout=timeout, cancel_check=cancel_fn, tail_only=16384,
        )
    except OSError as exc:
        raise UserFirmwareError(stage, f"failed to launch {cmd[0]}: {exc}") from exc
    if timed_out:
        raise UserFirmwareError(stage, f"command timed out after {timeout}s: {cmd[0]}")
    if rc != 0:
        raise UserFirmwareError(stage, (stderr_s or stdout_s or f"exit status {rc}").strip()[-2500:])
    return stdout_s


def _is_valid_sha256_hex(val: object) -> bool:
    return isinstance(val, str) and len(val) == 64 and all(c in "0123456789abcdefABCDEF" for c in val)


def _verify_cached_file(cache_dir: Path, name_obj: object, sha_obj: object) -> Path | None:
    if not _is_safe_cache_filename(name_obj) or not _is_valid_sha256_hex(sha_obj):
        return None
    p = cache_dir / str(name_obj)
    if not p.is_file() or p.is_symlink() or p.parent.resolve() != cache_dir.resolve():
        return None
    return p if _sha256_file(p) == str(sha_obj).lower() else None


def _with_cache_lock(cache_root: Path, cache_key: str, stop_event: Any, fn: Any, *, shared: bool = False) -> Any:
    cancel_fn = (lambda: _check_stop(stop_event)) if stop_event is not None else None
    with file_lock(cache_root / f".lock-{cache_key[:16]}", shared=shared, cancel_check=cancel_fn):
        return fn()


def _atomic_commit_artifacts(cache_dir: Path, staged_files: dict[str, Path], manifest_payload: str) -> None:
    if not cache_dir.exists():
        pub = cache_dir.parent / f".publish-{cache_dir.name[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        pub.mkdir(parents=True, exist_ok=False)
        try:
            for final_name, src_path in staged_files.items():
                os.replace(src_path, pub / final_name)
            _write_atomic(pub / "manifest.json", manifest_payload)
            os.replace(pub, cache_dir)
        finally:
            shutil.rmtree(pub, ignore_errors=True)
        return
    temps: list[Path] = []
    try:
        for final_name, src_path in staged_files.items():
            tmp = cache_dir / f".{final_name}.tmp.{os.getpid()}.{secrets.token_hex(6)}"
            temps.append(tmp)
            shutil.copy2(src_path, tmp)
            os.replace(tmp, cache_dir / final_name)
        _write_atomic(cache_dir / "manifest.json", manifest_payload)
    finally:
        for t in temps:
            t.unlink(missing_ok=True)


def validate_arm_elf_bytes(data: bytes, source_label: str, *, require_static: bool = False) -> None:
    """Validate an in-memory ELF32 image for little-endian ARM32 ET_EXEC layout."""
    stage = "linux-app" if require_static else "firmware"
    file_size = len(data)
    if file_size < 52:
        raise UserFirmwareError(stage, f"file too small to be an ELF32 binary ({file_size} bytes): {source_label}")
    e_ident, e_type, e_machine, _, e_entry, e_phoff, _, _, _, e_phentsize, e_phnum, _, _, _ = struct.unpack_from(
        "<16sHHIIIIIHHHHHH", data, 0
    )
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
        raise UserFirmwareError(stage, f"invalid ELF32 e_phentsize={e_phentsize} (expected {'== 32' if require_static else '>= 32'}): {source_label}")
    if e_phnum == 0:
        raise UserFirmwareError(stage, f"ELF has no program headers (e_phnum=0): {source_label}")
    if e_phoff < 52 or e_phoff + e_phnum * e_phentsize > file_size:
        raise UserFirmwareError(stage, f"program header table out of bounds (phoff={e_phoff}, count={e_phnum}, entsz={e_phentsize}, size={file_size})")

    pt_loads: list[tuple[int, int, int]] = []
    for idx in range(e_phnum):
        p_type, p_offset, p_vaddr, _, p_filesz, p_memsz, p_flags, _ = struct.unpack_from(
            "<IIIIIIII", data, e_phoff + idx * e_phentsize
        )
        if p_filesz > 0 and p_offset + p_filesz > file_size:
            raise UserFirmwareError(stage, f"program header {idx} segment exceeds file size (offset={p_offset}, filesz={p_filesz}, size={file_size})")
        if p_type == _PT_LOAD:
            if p_filesz > p_memsz:
                raise UserFirmwareError(stage, f"program header {idx} has PT_LOAD p_filesz ({p_filesz}) > p_memsz ({p_memsz}): {source_label}")
            if p_vaddr + p_memsz > 0xFFFFFFFF:
                raise UserFirmwareError(stage, f"program header {idx} PT_LOAD address wraps 32-bit space (vaddr=0x{p_vaddr:08x}, memsz=0x{p_memsz:x}): {source_label}")
            pt_loads.append((p_vaddr, p_filesz, p_flags))
        elif require_static and p_type in (_PT_INTERP, _PT_DYNAMIC):
            kind = "PT_INTERP" if p_type == _PT_INTERP else "PT_DYNAMIC"
            raise UserFirmwareError("linux-app", f"dynamically linked ELF ({kind}) is unsupported in initramfs; compile with -static: {source_label}")
    if not pt_loads:
        raise UserFirmwareError(stage, f"ELF contains no PT_LOAD segments: {source_label}")

    entry_stage = "linux-app" if require_static else "firmware-elf"
    if (e_entry & 0x3) == 0x2:
        raise UserFirmwareError(entry_stage, f"ELF entry point e_entry=0x{e_entry:08x} has invalid ARM alignment (low 2 bits == 0b10): {source_label}")
    entry_addr, inst_bytes = e_entry & ~1, (2 if (e_entry & 1) else 4)
    if not any((f & 0x1) and va <= entry_addr and entry_addr + inst_bytes <= va + fsz for va, fsz, f in pt_loads):
        raise UserFirmwareError(entry_stage, f"ELF entry point e_entry=0x{e_entry:08x} is not within an executable (PF_X) file-backed PT_LOAD segment: {source_label}")


def validate_arm_elf(path: Path | str, *, require_static: bool = False) -> None:
    stage = "linux-app" if require_static else "firmware"
    elf_path = Path(path)
    if not elf_path.exists():
        raise UserFirmwareError(stage, f"ELF file not found: {elf_path}")
    if not elf_path.is_file():
        raise UserFirmwareError(stage, f"expected regular ELF file, got: {elf_path}")
    validate_arm_elf_bytes(_read_bounded(elf_path, stage), str(elf_path), require_static=require_static)


def _asm_defines_start(raw: bytes) -> bool:
    text = re.sub(r'/\*.*?\*/|//[^\n]*|@[^\n]*|"(?:\\.|[^"\\\n])*"', " ", raw.decode("utf-8", errors="ignore"), flags=re.S)
    return bool(re.search(r"(?m)(?:^|[;:])\s*_start\s*:", text))


def _tool_ver(tool_path: Path, env: dict[str, str], stage: str = "tool") -> str:
    try:
        return probe_tool_version(tool_path, ("--version",), env=env).splitlines()[0].strip()
    except (OSError, subprocess.SubprocessError) as exc:
        raise UserFirmwareError(stage, f"failed to probe {tool_path}: {exc}") from exc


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
        return BareFirmwareResult(elf_path, manifest, cache_key, True, str(cached.get("source_kind") or source_kind), str(cached["elf_sha256"]).lower())
    except Exception:
        return None


def prepare_bare_firmware(source_path: Path | str, build_dir: Path | str, *, rebuild: bool = False, stop_event: Any = None) -> BareFirmwareResult:
    """Validate an ELF or compile bare-metal C/ASM firmware into build/user-fw-cache."""
    _check_stop(stop_event)
    src, build = Path(source_path).resolve(), Path(build_dir).resolve()
    if not src.exists():
        raise UserFirmwareError("firmware", f"firmware path does not exist: {src}")
    cache_root, env = build / "user-fw-cache", _clean_env()

    if src.is_file():
        raw_bytes = _read_bounded(src, "firmware")
        if src.suffix.lower() == ".elf" or raw_bytes[:4] == _ELF_MAGIC:
            validate_arm_elf_bytes(raw_bytes, str(src), require_static=False)
            elf_sha = _sha256_bytes(raw_bytes)
            cache_key = _sha256_bytes(json.dumps(
                {"schema": "user-fw-v1", "kind": "elf", "elf_sha256": elf_sha,
                 "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve())},
                sort_keys=True, separators=(",", ":"),
            ).encode("utf-8"))
            cache_dir = cache_root / cache_key
            if not rebuild and (cache_dir / "manifest.json").is_file():
                if (hit := _with_cache_lock(cache_root, cache_key, stop_event, lambda: _try_load_bare_cached(cache_key, cache_dir, "elf"), shared=True)) is not None:
                    return hit

            def _commit_elf() -> BareFirmwareResult:
                if not rebuild and (hit := _try_load_bare_cached(cache_key, cache_dir, "elf")) is not None:
                    return hit
                _check_stop(stop_event)
                tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
                tmp_dir.mkdir(parents=True, exist_ok=False)
                try:
                    elf_name = f"firmware.{elf_sha[:16]}.elf"
                    staged_elf = tmp_dir / "firmware.elf"
                    staged_elf.write_bytes(raw_bytes)
                    res = BareFirmwareResult(cache_dir / elf_name, cache_dir / "manifest.json", cache_key, False, "elf", elf_sha)
                    _atomic_commit_artifacts(cache_dir, {elf_name: staged_elf}, json.dumps(res.to_manifest_dict(), indent=2) + "\n")
                    return res
                finally:
                    shutil.rmtree(tmp_dir, ignore_errors=True)

            return _with_cache_lock(cache_root, cache_key, stop_event, _commit_elf)

        if src.suffix not in (".c", ".S", ".s"):
            raise UserFirmwareError("firmware", f"unsupported firmware source {src} (expected .elf, .c, .S, or source directory)")
        source_kind = "c" if src.suffix == ".c" else "asm"
        src_files_map, compile_rel_srcs, include_dirs_rel = {src.name: raw_bytes}, [src.name], []
        custom_start, custom_link = (src.suffix in (".S", ".s") and _asm_defines_start(raw_bytes)), False
    elif src.is_dir():
        source_kind, src_files_map, compile_rel_srcs, custom_start, custom_link = "directory", {}, [], False, False
        for p in sorted(src.rglob("*")):
            if not p.is_file():
                continue
            rp = p.resolve()
            if "user-fw-cache" in rp.parts or (build != src and src in build.parents and (rp == build or rp.is_relative_to(build))):
                continue
            rel = p.relative_to(src).as_posix()
            if p.suffix in (".c", ".S", ".s"):
                raw_file = _read_bounded(p, "firmware")
                src_files_map[rel] = raw_file
                compile_rel_srcs.append(rel)
                if rel in ("start.S", "start.s") or (p.suffix in (".S", ".s") and _asm_defines_start(raw_file)):
                    custom_start = True
            elif p.suffix in (".h", ".ld", ".inc"):
                src_files_map[rel] = _read_bounded(p, "firmware")
                if rel == "link.ld":
                    custom_link = True
        if not compile_rel_srcs:
            raise UserFirmwareError("firmware", f"no .c/.S/.s firmware sources found under directory: {src}")
        include_dirs_rel = ["."]
    else:
        raise UserFirmwareError("firmware", f"firmware path is neither a file nor directory: {src}")

    arm_gcc = _find_arm_gcc("firmware")
    gcc_ver = _tool_ver(arm_gcc, env)
    template_files = {name: (TEMPLATE_DIR / name).read_bytes() for name in ("start.S", "link.ld", "vzlab_bare.h")}
    cache_key = _sha256_bytes(json.dumps({
        "schema": "user-fw-v1", "kind": source_kind,
        "sources": [[k, _sha256_bytes(v)] for k, v in sorted(src_files_map.items())],
        "compile_srcs": compile_rel_srcs, "custom_start": custom_start, "custom_link": custom_link,
        "template": {k: _sha256_bytes(v) for k, v in sorted(template_files.items())},
        "arm_gcc_version": gcc_ver, "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    }, sort_keys=True, separators=(",", ":")).encode("utf-8"))
    cache_dir = cache_root / cache_key
    if not rebuild and (cache_dir / "manifest.json").is_file():
        if (hit := _with_cache_lock(cache_root, cache_key, stop_event, lambda: _try_load_bare_cached(cache_key, cache_dir, source_kind), shared=True)) is not None:
            return hit

    def _build_bare() -> BareFirmwareResult:
        if not rebuild and (hit := _try_load_bare_cached(cache_key, cache_dir, source_kind)) is not None:
            return hit
        tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        try:
            snap_dir, tpl_dir = tmp_dir / "src", tmp_dir / "template"
            tpl_dir.mkdir(parents=True, exist_ok=True)
            for tname, tbytes in template_files.items():
                (tpl_dir / tname).write_bytes(tbytes)
            for rel, content in src_files_map.items():
                dest = snap_dir / rel
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(content)
            staged_srcs = [*([] if custom_start else [str(tpl_dir / "start.S")]), *(str(snap_dir / r) for r in compile_rel_srcs)]
            link_ld = (snap_dir / "link.ld") if custom_link else (tpl_dir / "link.ld")
            out_elf = tmp_dir / "firmware.elf"
            _run([
                str(arm_gcc), "-mcpu=cortex-a9", "-marm", "-mfloat-abi=soft", "-O2", "-g",
                "-ffreestanding", "-fno-builtin", "-nostdlib", "-Wall", "-Wextra",
                f"-fdebug-prefix-map={snap_dir}=/vzlab-fw-src", f"-fdebug-prefix-map={tpl_dir}=/vzlab-fw-template",
                "-I", str(tpl_dir), *(arg for inc in include_dirs_rel for arg in ("-I", str(snap_dir / inc))),
                *staged_srcs, "-T", str(link_ld), "-Wl,--build-id=none", "-lgcc", "-o", str(out_elf),
            ], "firmware", env, cwd=snap_dir, stop_event=stop_event)
            validate_arm_elf(out_elf, require_static=False)
            _check_stop(stop_event)
            elf_sha = _sha256_file(out_elf)
            elf_name = f"firmware.{elf_sha[:16]}.elf"
            res = BareFirmwareResult(cache_dir / elf_name, cache_dir / "manifest.json", cache_key, False, source_kind, elf_sha)
            _atomic_commit_artifacts(cache_dir, {elf_name: out_elf}, json.dumps(res.to_manifest_dict(), indent=2) + "\n")
            return res
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)

    return _with_cache_lock(cache_root, cache_key, stop_event, _build_bare)


def _ensure_cached_user_init(cache_root: Path, musl_gcc: Path, musl_ver: str, user_init_bytes: bytes,
                             env: dict[str, str], *, rebuild: bool = False, stop_event: Any = None) -> bytes:
    """Compile and cache static user_init independently of app_bytes."""
    init_key = _sha256_bytes(json.dumps(
        {"schema": "user-init-v1", "init_sha256": _sha256_bytes(user_init_bytes), "musl_ver": musl_ver},
        sort_keys=True, separators=(",", ":"),
    ).encode("utf-8"))[:24]
    init_root = cache_root / "_init"
    init_bin = init_root / f"init.{init_key}"
    if not rebuild and init_bin.is_file() and not init_bin.is_symlink():
        try:
            return init_bin.read_bytes()
        except OSError:
            pass

    def _build_init() -> bytes:
        if not rebuild and init_bin.is_file() and not init_bin.is_symlink():
            return init_bin.read_bytes()
        tmp_dir = init_root / f".tmp-{init_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        try:
            staged_c = tmp_dir / "user_init.c"
            staged_c.write_bytes(user_init_bytes)
            out_bin = tmp_dir / "init"
            _run([
                str(musl_gcc), "-static", "-Os", "-g", "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-mcpu=cortex-a9", "-mfpu=neon", f"-ffile-prefix-map={tmp_dir}=/vzlab-linux-app",
                "-Wl,--build-id=none", str(staged_c), "-o", str(out_bin),
            ], "linux-init", env, cwd=tmp_dir, stop_event=stop_event)
            raw = out_bin.read_bytes()
            _write_atomic(init_bin, raw, mode=0o755)
            return raw
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)

    return _with_cache_lock(init_root, f"init-{init_key}", stop_event, _build_init)


def _compile_user_boot_elf(arm_gcc: Path, tmp_dir: Path, env: dict[str, str],
                           boot_sources: dict[str, bytes], stop_event: Any = None) -> Path:
    boot_dir = tmp_dir / "boot"
    boot_dir.mkdir(parents=True, exist_ok=True)
    for name, content in boot_sources.items():
        (boot_dir / name).write_bytes(content)
    out_elf = tmp_dir / "user_boot.elf"
    _run([
        str(arm_gcc), "-mcpu=cortex-a9", "-marm", "-mfloat-abi=soft", "-Os", "-g",
        "-ffreestanding", "-fno-builtin", "-nostdlib", "-Wall", "-Wextra", "-Werror",
        f"-fdebug-prefix-map={boot_dir}=/vzlab-source/guest/linux",
        str(boot_dir / "boot.S"), str(boot_dir / "user_boot.c"),
        "-T", str(boot_dir / "boot.ld"), "-Wl,--build-id=none", "-o", str(out_elf),
    ], "linux-boot", env, cwd=boot_dir, stop_event=stop_event)
    validate_arm_elf(out_elf, require_static=False)
    return out_elf


def _try_load_linux_app_cached(cache_key: str, cache_dir: Path, custom_rtl: bool, app_kind: str) -> LinuxAppResult | None:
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
        boot_elf_path, boot_elf_sha = None, None
        if custom_rtl:
            boot_elf_path = _verify_cached_file(cache_dir, cached.get("boot_elf_name"), cached.get("boot_elf_sha256"))
            if boot_elf_path is None:
                return None
            boot_elf_sha = str(cached["boot_elf_sha256"]).lower()
        return LinuxAppResult(
            initramfs_path, dtb_path, boot_elf_path, manifest, cache_key, True,
            str(cached.get("app_kind") or app_kind),
            str(cached["initramfs_sha256"]).lower(), str(cached["dtb_sha256"]).lower(), boot_elf_sha,
        )
    except Exception:
        return None


def prepare_linux_app(app_path: Path | str, build_dir: Path | str, *,
                      custom_rtl: bool = False, rebuild: bool = False, stop_event: Any = None) -> LinuxAppResult:
    """Build or validate a static Linux user app and pack a deterministic initramfs + DTB."""
    _check_stop(stop_event)
    app, build = Path(app_path).resolve(), Path(build_dir).resolve()
    cache_root = build / "user-linux-cache"
    if "," in str(build) or "," in str(cache_root):
        raise UserFirmwareError("linux-path", f"build/cache path cannot contain ',' (rejected by QEMU loader option syntax): {cache_root}")
    if not app.exists():
        raise UserFirmwareError("linux-app", f"Linux application path does not exist: {app}")
    if not app.is_file():
        raise UserFirmwareError("linux-app", f"expected a self-contained C source file or non-PIE static ARM32 ET_EXEC ELF, got: {app}")

    app_bytes = _read_bounded(app, "linux-app")
    is_c_source = app.suffix.lower() == ".c" and app_bytes[:4] != _ELF_MAGIC
    app_kind = "c" if is_c_source else "elf"
    if not is_c_source:
        validate_arm_elf_bytes(app_bytes, str(app), require_static=True)

    env = _clean_env()
    musl_gcc, dtc = _find_musl_gcc("linux-app"), _find_dtc("linux-dtb")
    musl_ver, dtc_ver = _tool_ver(musl_gcc, env), _tool_ver(dtc, env)
    arm_gcc = _find_arm_gcc("linux-boot") if custom_rtl else None
    arm_gcc_ver = _tool_ver(arm_gcc, env) if arm_gcc is not None else ""

    user_init_bytes, guest_dts_bytes = (GUEST_LINUX_DIR / "user_init.c").read_bytes(), GUEST_DTS.read_bytes()
    boot_sources = {n: (GUEST_LINUX_DIR / n).read_bytes() for n in ("boot.S", "user_boot.c", "boot.ld")} if custom_rtl else {}
    payload: dict[str, object] = {
        "schema": "user-linux-app-v1", "app_kind": app_kind, "app_name": app.name,
        "app_sha256": _sha256_bytes(app_bytes), "user_init_sha256": _sha256_bytes(user_init_bytes),
        "guest_dts_sha256": _sha256_bytes(guest_dts_bytes), "custom_rtl": custom_rtl,
        "musl_gcc_version": musl_ver, "dtc_version": dtc_ver,
        "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    }
    if custom_rtl:
        payload.update(
            boot_S_sha256=_sha256_bytes(boot_sources["boot.S"]),
            user_boot_c_sha256=_sha256_bytes(boot_sources["user_boot.c"]),
            boot_ld_sha256=_sha256_bytes(boot_sources["boot.ld"]),
            arm_gcc_version=arm_gcc_ver,
        )
    cache_key = _sha256_bytes(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8"))
    cache_dir = cache_root / cache_key
    if "," in str(cache_dir):
        raise UserFirmwareError("linux-path", f"resolved cache directory contains ',': {cache_dir}")
    if not rebuild and (cache_dir / "manifest.json").is_file():
        if (hit := _with_cache_lock(cache_root, cache_key, stop_event, lambda: _try_load_linux_app_cached(cache_key, cache_dir, custom_rtl, app_kind), shared=True)) is not None:
            return hit

    def _build_linux_app() -> LinuxAppResult:
        if not rebuild and (hit := _try_load_linux_app_cached(cache_key, cache_dir, custom_rtl, app_kind)) is not None:
            return hit
        init_bin_bytes = _ensure_cached_user_init(cache_root, musl_gcc, musl_ver, user_init_bytes, env, rebuild=rebuild, stop_event=stop_event)
        tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        try:
            _check_stop(stop_event)
            if is_c_source:
                staged_app_c = tmp_dir / "user_app.c"
                staged_app_c.write_bytes(app_bytes)
                user_app_bin = tmp_dir / "user_app"
                _run([
                    str(musl_gcc), "-static", "-Os", "-g", "-std=c11", "-Wall", "-Wextra",
                    "-mcpu=cortex-a9", "-mfpu=neon", f"-ffile-prefix-map={tmp_dir}=/vzlab-linux-app",
                    "-Wl,--build-id=none", str(staged_app_c), "-o", str(user_app_bin),
                ], "linux-app", env, cwd=tmp_dir, stop_event=stop_event)
                validate_arm_elf(user_app_bin, require_static=True)
                user_app_bytes = user_app_bin.read_bytes()
            else:
                user_app_bytes = app_bytes

            gz_bytes = gzip.compress(_cpio_newc([
                ("dev", 0o040755, b""), ("proc", 0o040755, b""), ("sys", 0o040755, b""),
                ("init", 0o100755, init_bin_bytes), ("user_app", 0o100755, user_app_bytes),
            ]), mtime=0)
            if len(gz_bytes) >= _INITRD_MAX_SIZE:
                raise UserFirmwareError("linux-initramfs", f"compressed initramfs size {len(gz_bytes)} bytes exceeds 16 MiB budget ({_INITRD_MAX_SIZE})")
            initrd_end = _INITRD_BASE + len(gz_bytes)
            if initrd_end >= _INITRD_BASE + _INITRD_MAX_SIZE:
                raise UserFirmwareError("linux-initramfs", f"initrd_end=0x{initrd_end:08x} exceeds 0x05000000 boundary")

            staged_initramfs = tmp_dir / "initramfs.cpio.gz"
            staged_initramfs.write_bytes(gz_bytes)
            orig_dts = guest_dts_bytes.decode("utf-8")
            placeholder = "linux,initrd-end = <0x04100000>;"
            if placeholder not in orig_dts:
                raise UserFirmwareError("linux-dtb", f"placeholder {placeholder!r} not found in {GUEST_DTS}")
            staged_dts, staged_dtb = tmp_dir / "guest.dts", tmp_dir / "guest.dtb"
            staged_dts.write_text(orig_dts.replace(placeholder, f"linux,initrd-end = <0x{initrd_end:08x}>;", 1), encoding="utf-8")
            _run([str(dtc), "-I", "dts", "-O", "dtb", "-o", str(staged_dtb), str(staged_dts)], "linux-dtb", env, stop_event=stop_event)

            initramfs_sha, dtb_sha = _sha256_bytes(gz_bytes), _sha256_file(staged_dtb)
            initramfs_name, dtb_name = f"initramfs.{initramfs_sha[:16]}.cpio.gz", f"guest.{dtb_sha[:16]}.dtb"
            staged_files: dict[str, Path] = {initramfs_name: staged_initramfs, dtb_name: staged_dtb}
            boot_elf_path, boot_elf_sha = None, None
            if custom_rtl:
                if arm_gcc is None:
                    raise UserFirmwareError("linux-boot", "internal error: arm_gcc missing for custom_rtl")
                staged_boot = _compile_user_boot_elf(arm_gcc, tmp_dir, env, boot_sources, stop_event=stop_event)
                boot_elf_sha = _sha256_file(staged_boot)
                boot_elf_name = f"user_boot.{boot_elf_sha[:16]}.elf"
                staged_files[boot_elf_name] = staged_boot
                boot_elf_path = cache_dir / boot_elf_name

            _check_stop(stop_event)
            res = LinuxAppResult(
                cache_dir / initramfs_name, cache_dir / dtb_name, boot_elf_path, cache_dir / "manifest.json",
                cache_key, False, app_kind, initramfs_sha, dtb_sha, boot_elf_sha,
            )
            _atomic_commit_artifacts(cache_dir, staged_files, json.dumps(res.to_manifest_dict(), indent=2) + "\n")
            return res
        finally:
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


def prepare_linux_custom_pl_boot(build_dir: Path | str, *, rebuild: bool = False, stop_event: Any = None) -> Path:
    """Build and cache standalone user_boot.elf for --profile linux --rtl without --linux-app."""
    _check_stop(stop_event)
    cache_root, env = Path(build_dir).resolve() / "user-linux-cache", _clean_env()
    arm_gcc = _find_arm_gcc("linux-boot")
    boot_sources = {n: (GUEST_LINUX_DIR / n).read_bytes() for n in ("boot.S", "user_boot.c", "boot.ld")}
    cache_key = _sha256_bytes(json.dumps({
        "schema": "user-linux-boot-v1",
        "boot_S_sha256": _sha256_bytes(boot_sources["boot.S"]),
        "user_boot_c_sha256": _sha256_bytes(boot_sources["user_boot.c"]),
        "boot_ld_sha256": _sha256_bytes(boot_sources["boot.ld"]),
        "arm_gcc_version": _tool_ver(arm_gcc, env),
        "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    }, sort_keys=True, separators=(",", ":")).encode("utf-8"))
    cache_dir = cache_root / cache_key
    if not rebuild and (cache_dir / "manifest.json").is_file():
        if (hit := _with_cache_lock(cache_root, cache_key, stop_event, lambda: _try_load_custom_boot_cached(cache_key, cache_dir), shared=True)) is not None:
            return hit

    def _build_boot() -> Path:
        if not rebuild and (hit := _try_load_custom_boot_cached(cache_key, cache_dir)) is not None:
            return hit
        tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        try:
            _check_stop(stop_event)
            staged_boot = _compile_user_boot_elf(arm_gcc, tmp_dir, env, boot_sources, stop_event=stop_event)
            _check_stop(stop_event)
            boot_sha = _sha256_file(staged_boot)
            boot_name = f"user_boot.{boot_sha[:16]}.elf"
            manifest_payload = json.dumps({
                "schema": 1, "cache_key": cache_key, "boot_elf_name": boot_name,
                "boot_elf_sha256": boot_sha, "boot_elf_path": str(cache_dir / boot_name),
            }, indent=2) + "\n"
            _atomic_commit_artifacts(cache_dir, {boot_name: staged_boot}, manifest_payload)
            return cache_dir / boot_name
        finally:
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
            print(json.dumps({**res.to_manifest_dict(), "cache_hit": res.cache_hit}, indent=2))
        elif args.linux_app is not None:
            res_l = prepare_linux_app(args.linux_app, args.build, custom_rtl=args.custom_rtl, rebuild=args.rebuild)
            print(json.dumps({**res_l.to_manifest_dict(), "cache_hit": res_l.cache_hit}, indent=2))
        else:
            print(json.dumps({"boot_elf_path": str(prepare_linux_custom_pl_boot(args.build, rebuild=args.rebuild))}, indent=2))
        return 0
    except UserFirmwareError as exc:
        print(str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
