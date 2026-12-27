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
    probe_tool_version,
    publish_cache_dir,
    run_bounded,
    sha256_bytes as _sha256_bytes,
    sha256_file as _sha256_file,
    verify_cached_file as _verify_cached_file,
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
        self.stage, self.message = stage, message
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
    cands = [Path(os.path.abspath(str(explicit)))] if explicit is not None else []
    for d in (*(Path(p) for p in _clean_env()["PATH"].split(os.pathsep) if p),
              Path("/usr/bin"), Path("/bin"), Path("/usr/local/bin")):
        cands.extend(Path(os.path.abspath(str(d / name))) for name in names)
    for cand in cands:
        if cand.is_file() and os.access(cand, os.X_OK) and not _is_ccache_wrapper(cand):
            return cand
    raise UserFirmwareError(stage, f"{label} not found in clean PATH")


def _find_arm_gcc(stage: str = "tool") -> Path:
    return _find_tool(("arm-none-eabi-gcc",), stage, "arm-none-eabi-gcc")


def _find_dtc(stage: str = "tool") -> Path:
    return _find_tool(("dtc",), stage, "device tree compiler (dtc)")


def _find_musl_gcc(stage: str = "tool") -> Path:
    explicit = None
    if PHASE2B_RECEIPT.is_file():
        try:
            r = json.loads(PHASE2B_RECEIPT.read_text(encoding="utf-8"))
            if isinstance(r, dict) and isinstance(r.get("compiler"), str) and r["compiler"]:
                explicit = Path(r["compiler"])
        except (OSError, ValueError):
            pass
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
    cancel = (lambda: _check_stop(stop_event)) if stop_event is not None else None
    try:
        rc, out, err, timed_out = run_bounded(cmd, env=env, cwd=cwd, timeout=timeout, cancel_check=cancel, tail_only=16384)
    except OSError as exc:
        raise UserFirmwareError(stage, f"failed to launch {cmd[0]}: {exc}") from exc
    if timed_out:
        raise UserFirmwareError(stage, f"command timed out after {timeout}s: {cmd[0]}")
    if rc:
        raise UserFirmwareError(stage, (err or out or f"exit status {rc}").strip()[-2500:])
    return out


def _key_hash(payload: dict) -> str:
    return _sha256_bytes(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8"))


def _cached_build(cache_root: Path, cache_key: str, rebuild: bool, stop_event: Any,
                  loader: Any, builder: Any) -> Any:
    cache_dir = cache_root / cache_key
    lock_path = cache_root / f".lock-{cache_key[:16]}"
    cancel = (lambda: _check_stop(stop_event)) if stop_event is not None else None
    if not rebuild and (cache_dir / "manifest.json").is_file():
        with file_lock(lock_path, shared=True, cancel_check=cancel):
            if (hit := loader(cache_dir)) is not None:
                return hit
    with file_lock(lock_path, cancel_check=cancel):
        if not rebuild and (hit := loader(cache_dir)) is not None:
            return hit
        tmp = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp.mkdir(parents=True, exist_ok=False)
        try:
            return builder(cache_dir, tmp)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


def validate_arm_elf_bytes(data: bytes, source_label: str, *, require_static: bool = False) -> None:
    """Validate an in-memory ELF32 image for little-endian ARM32 ET_EXEC layout."""
    stage = "linux-app" if require_static else "firmware"
    size = len(data)
    if size < 52:
        raise UserFirmwareError(stage, f"file too small to be an ELF32 binary ({size} bytes): {source_label}")
    ident, etype, emach, _, entry, phoff, _, _, _, phentsz, phnum, _, _, _ = struct.unpack_from("<16sHHIIIIIHHHHHH", data, 0)
    checks = (
        (ident[:4] != _ELF_MAGIC, f"not an ELF file (bad magic): {source_label}"),
        (ident[4] != _ELFCLASS32, f"expected 32-bit ELF32 (EI_CLASS=1), got EI_CLASS={ident[4]}: {source_label}"),
        (ident[5] != _ELFDATA2LSB, f"expected little-endian ELF (EI_DATA=1), got EI_DATA={ident[5]}: {source_label}"),
        (etype != _ET_EXEC, f"expected ET_EXEC (e_type=2), got e_type={etype}: {source_label}"),
        (emach != _EM_ARM, f"expected ARM ELF (e_machine=40), got e_machine={emach}: {source_label}"),
        (phentsz < 32 or (require_static and phentsz != 32), f"invalid ELF32 e_phentsize={phentsz} (expected {'== 32' if require_static else '>= 32'}): {source_label}"),
        (phnum == 0, f"ELF has no program headers (e_phnum=0): {source_label}"),
        (phoff < 52 or phoff + phnum * phentsz > size, f"program header table out of bounds (phoff={phoff}, count={phnum}, entsz={phentsz}, size={size})"),
    )
    for bad, msg in checks:
        if bad:
            raise UserFirmwareError(stage, msg)

    pt_loads: list[tuple[int, int, int]] = []
    for idx in range(phnum):
        ptype, poff, pvaddr, _, pfilesz, pmemsz, pflags, _ = struct.unpack_from("<IIIIIIII", data, phoff + idx * phentsz)
        if pfilesz > 0 and poff + pfilesz > size:
            raise UserFirmwareError(stage, f"program header {idx} segment exceeds file size (offset={poff}, filesz={pfilesz}, size={size})")
        if ptype == _PT_LOAD:
            if pfilesz > pmemsz:
                raise UserFirmwareError(stage, f"program header {idx} has PT_LOAD p_filesz ({pfilesz}) > p_memsz ({pmemsz}): {source_label}")
            if pvaddr + pmemsz > 0xFFFFFFFF:
                raise UserFirmwareError(stage, f"program header {idx} PT_LOAD address wraps 32-bit space (vaddr=0x{pvaddr:08x}, memsz=0x{pmemsz:x}): {source_label}")
            pt_loads.append((pvaddr, pfilesz, pflags))
        elif require_static and ptype in (_PT_INTERP, _PT_DYNAMIC):
            kind = "PT_INTERP" if ptype == _PT_INTERP else "PT_DYNAMIC"
            raise UserFirmwareError("linux-app", f"dynamically linked ELF ({kind}) is unsupported in initramfs; compile with -static: {source_label}")
    if not pt_loads:
        raise UserFirmwareError(stage, f"ELF contains no PT_LOAD segments: {source_label}")

    estage = "linux-app" if require_static else "firmware-elf"
    if (entry & 0x3) == 0x2:
        raise UserFirmwareError(estage, f"ELF entry point e_entry=0x{entry:08x} has invalid ARM alignment (low 2 bits == 0b10): {source_label}")
    eaddr, ibytes = entry & ~1, (2 if (entry & 1) else 4)
    if not any((f & 1) and va <= eaddr and eaddr + ibytes <= va + fsz for va, fsz, f in pt_loads):
        raise UserFirmwareError(estage, f"ELF entry point e_entry=0x{entry:08x} is not within an executable (PF_X) file-backed PT_LOAD segment: {source_label}")


def validate_arm_elf(path: Path | str, *, require_static: bool = False) -> None:
    stage = "linux-app" if require_static else "firmware"
    p = Path(path)
    if not p.exists():
        raise UserFirmwareError(stage, f"ELF file not found: {p}")
    if not p.is_file():
        raise UserFirmwareError(stage, f"expected regular ELF file, got: {p}")
    validate_arm_elf_bytes(_read_bounded(p, stage), str(p), require_static=require_static)


def _asm_defines_start(raw: bytes) -> bool:
    text = re.sub(r'/\*.*?\*/|//[^\n]*|@[^\n]*|"(?:\\.|[^"\\\n])*"', " ", raw.decode("utf-8", errors="ignore"), flags=re.S)
    return bool(re.search(r"(?m)(?:^|[;:])\s*_start\s*:", text))


def _tool_ver(tool_path: Path, env: dict[str, str], stage: str = "tool") -> str:
    try:
        return probe_tool_version(tool_path, ("--version",), env=env).splitlines()[0].strip()
    except (OSError, subprocess.SubprocessError) as exc:
        raise UserFirmwareError(stage, f"failed to probe {tool_path}: {exc}") from exc


def _load_manifest(cache_dir: Path, cache_key: str) -> dict | None:
    m = cache_dir / "manifest.json"
    if not m.is_file():
        return None
    try:
        d = json.loads(m.read_text(encoding="utf-8"))
        return d if d.get("schema") == 1 and d.get("cache_key") == cache_key else None
    except Exception:
        return None


def prepare_bare_firmware(source_path: Path | str, build_dir: Path | str, *, rebuild: bool = False, stop_event: Any = None) -> BareFirmwareResult:
    """Validate an ELF or compile bare-metal C/ASM firmware into build/user-fw-cache."""
    _check_stop(stop_event)
    src, build = Path(source_path).resolve(), Path(build_dir).resolve()
    if not src.exists():
        raise UserFirmwareError("firmware", f"firmware path does not exist: {src}")
    cache_root, env = build / "user-fw-cache", _clean_env()
    self_sha = _sha256_file(Path(__file__).resolve())

    def _load_bare(cache_key: str, source_kind: str):
        def _loader(cdir: Path) -> BareFirmwareResult | None:
            if (c := _load_manifest(cdir, cache_key)) is None:
                return None
            if (elf := _verify_cached_file(cdir, c.get("elf_name"), c.get("elf_sha256"))) is None:
                return None
            return BareFirmwareResult(elf, cdir / "manifest.json", cache_key, True, str(c.get("source_kind") or source_kind), str(c["elf_sha256"]).lower())
        return _loader

    if src.is_file():
        raw = _read_bounded(src, "firmware")
        if src.suffix.lower() == ".elf" or raw[:4] == _ELF_MAGIC:
            validate_arm_elf_bytes(raw, str(src), require_static=False)
            elf_sha = _sha256_bytes(raw)
            key = _key_hash({"schema": "user-fw-v1", "kind": "elf", "elf_sha256": elf_sha, "user_firmware_py_sha256": self_sha})

            def _build_elf(cdir: Path, tmp: Path) -> BareFirmwareResult:
                _check_stop(stop_event)
                ename, staged = f"firmware.{elf_sha[:16]}.elf", tmp / "firmware.elf"
                staged.write_bytes(raw)
                res = BareFirmwareResult(cdir / ename, cdir / "manifest.json", key, False, "elf", elf_sha)
                publish_cache_dir(cdir, {ename: staged}, {"manifest.json": json.dumps(res.to_manifest_dict(), indent=2) + "\n"})
                return res

            return _cached_build(cache_root, key, rebuild, stop_event, _load_bare(key, "elf"), _build_elf)

        if src.suffix not in (".c", ".S", ".s"):
            raise UserFirmwareError("firmware", f"unsupported firmware source {src} (expected .elf, .c, .S, or source directory)")
        source_kind = "c" if src.suffix == ".c" else "asm"
        src_map, compile_srcs, inc_dirs = {src.name: raw}, [src.name], []
        custom_start, custom_link = (src.suffix in (".S", ".s") and _asm_defines_start(raw)), False
    elif src.is_dir():
        source_kind, src_map, compile_srcs, custom_start, custom_link = "directory", {}, [], False, False
        for p in sorted(src.rglob("*")):
            if not p.is_file():
                continue
            rp = p.resolve()
            if "user-fw-cache" in rp.parts or (build != src and src in build.parents and (rp == build or rp.is_relative_to(build))):
                continue
            rel = p.relative_to(src).as_posix()
            if p.suffix in (".c", ".S", ".s"):
                rf = _read_bounded(p, "firmware")
                src_map[rel] = rf
                compile_srcs.append(rel)
                if rel in ("start.S", "start.s") or (p.suffix in (".S", ".s") and _asm_defines_start(rf)):
                    custom_start = True
            elif p.suffix in (".h", ".ld", ".inc"):
                src_map[rel] = _read_bounded(p, "firmware")
                if rel == "link.ld":
                    custom_link = True
        if not compile_srcs:
            raise UserFirmwareError("firmware", f"no .c/.S/.s firmware sources found under directory: {src}")
        inc_dirs = ["."]
    else:
        raise UserFirmwareError("firmware", f"firmware path is neither a file nor directory: {src}")

    arm_gcc = _find_arm_gcc("firmware")
    tpl = {n: (TEMPLATE_DIR / n).read_bytes() for n in ("start.S", "link.ld", "vzlab_bare.h")}
    key = _key_hash({
        "schema": "user-fw-v1", "kind": source_kind,
        "sources": [[k, _sha256_bytes(v)] for k, v in sorted(src_map.items())],
        "compile_srcs": compile_srcs, "custom_start": custom_start, "custom_link": custom_link,
        "template": {k: _sha256_bytes(v) for k, v in sorted(tpl.items())},
        "arm_gcc_version": _tool_ver(arm_gcc, env), "user_firmware_py_sha256": self_sha,
    })

    def _build_bare(cdir: Path, tmp: Path) -> BareFirmwareResult:
        snap, tpl_dir = tmp / "src", tmp / "template"
        tpl_dir.mkdir(parents=True, exist_ok=True)
        for n, b in tpl.items():
            (tpl_dir / n).write_bytes(b)
        for rel, b in src_map.items():
            dest = snap / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(b)
        srcs = [*(() if custom_start else (str(tpl_dir / "start.S"),)), *(str(snap / r) for r in compile_srcs)]
        out_elf = tmp / "firmware.elf"
        _run([
            str(arm_gcc), "-mcpu=cortex-a9", "-marm", "-mfloat-abi=soft", "-O2", "-g",
            "-ffreestanding", "-fno-builtin", "-nostdlib", "-Wall", "-Wextra",
            f"-fdebug-prefix-map={snap}=/vzlab-fw-src", f"-fdebug-prefix-map={tpl_dir}=/vzlab-fw-template",
            "-I", str(tpl_dir), *(a for inc in inc_dirs for a in ("-I", str(snap / inc))),
            *srcs, "-T", str((snap if custom_link else tpl_dir) / "link.ld"), "-Wl,--build-id=none", "-lgcc", "-o", str(out_elf),
        ], "firmware", env, cwd=snap, stop_event=stop_event)
        validate_arm_elf(out_elf, require_static=False)
        _check_stop(stop_event)
        elf_sha = _sha256_file(out_elf)
        ename = f"firmware.{elf_sha[:16]}.elf"
        res = BareFirmwareResult(cdir / ename, cdir / "manifest.json", key, False, source_kind, elf_sha)
        publish_cache_dir(cdir, {ename: out_elf}, {"manifest.json": json.dumps(res.to_manifest_dict(), indent=2) + "\n"})
        return res

    return _cached_build(cache_root, key, rebuild, stop_event, _load_bare(key, source_kind), _build_bare)


def _ensure_cached_user_init(cache_root: Path, musl_gcc: Path, musl_ver: str, init_bytes: bytes,
                             env: dict[str, str], *, rebuild: bool = False, stop_event: Any = None) -> bytes:
    init_key = _key_hash({"schema": "user-init-v1", "init_sha256": _sha256_bytes(init_bytes), "musl_ver": musl_ver})[:24]
    init_root = cache_root / "_init"
    init_bin = init_root / f"init.{init_key}"
    if not rebuild and init_bin.is_file() and not init_bin.is_symlink():
        try:
            return init_bin.read_bytes()
        except OSError:
            pass
    cancel = (lambda: _check_stop(stop_event)) if stop_event is not None else None
    with file_lock(init_root / f".lock-init-{init_key[:16]}", cancel_check=cancel):
        if not rebuild and init_bin.is_file() and not init_bin.is_symlink():
            return init_bin.read_bytes()
        tmp = init_root / f".tmp-{init_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp.mkdir(parents=True, exist_ok=False)
        try:
            cfile, obin = tmp / "user_init.c", tmp / "init"
            cfile.write_bytes(init_bytes)
            _run([str(musl_gcc), "-static", "-Os", "-g", "-std=c11", "-Wall", "-Wextra", "-Werror",
                  "-mcpu=cortex-a9", "-mfpu=neon", f"-ffile-prefix-map={tmp}=/vzlab-linux-app",
                  "-Wl,--build-id=none", str(cfile), "-o", str(obin)], "linux-init", env, cwd=tmp, stop_event=stop_event)
            raw = obin.read_bytes()
            _write_atomic(init_bin, raw, mode=0o755)
            return raw
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


def _compile_user_boot_elf(arm_gcc: Path, tmp: Path, env: dict[str, str], boot_srcs: dict[str, bytes], stop_event: Any = None) -> Path:
    bdir = tmp / "boot"
    bdir.mkdir(parents=True, exist_ok=True)
    for n, b in boot_srcs.items():
        (bdir / n).write_bytes(b)
    out = tmp / "user_boot.elf"
    _run([str(arm_gcc), "-mcpu=cortex-a9", "-marm", "-mfloat-abi=soft", "-Os", "-g", "-ffreestanding",
          "-fno-builtin", "-nostdlib", "-Wall", "-Wextra", "-Werror", f"-fdebug-prefix-map={bdir}=/vzlab-source/guest/linux",
          str(bdir / "boot.S"), str(bdir / "user_boot.c"), "-T", str(bdir / "boot.ld"), "-Wl,--build-id=none", "-o", str(out)],
         "linux-boot", env, cwd=bdir, stop_event=stop_event)
    validate_arm_elf(out, require_static=False)
    return out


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
    is_c = app.suffix.lower() == ".c" and app_bytes[:4] != _ELF_MAGIC
    app_kind = "c" if is_c else "elf"
    if not is_c:
        validate_arm_elf_bytes(app_bytes, str(app), require_static=True)

    env = _clean_env()
    musl_gcc, dtc = _find_musl_gcc("linux-app"), _find_dtc("linux-dtb")
    musl_ver, dtc_ver = _tool_ver(musl_gcc, env), _tool_ver(dtc, env)
    arm_gcc = _find_arm_gcc("linux-boot") if custom_rtl else None
    init_bytes, dts_bytes = (GUEST_LINUX_DIR / "user_init.c").read_bytes(), GUEST_DTS.read_bytes()
    boot_srcs = {n: (GUEST_LINUX_DIR / n).read_bytes() for n in ("boot.S", "user_boot.c", "boot.ld")} if custom_rtl else {}
    payload: dict[str, object] = {
        "schema": "user-linux-app-v1", "app_kind": app_kind, "app_name": app.name,
        "app_sha256": _sha256_bytes(app_bytes), "user_init_sha256": _sha256_bytes(init_bytes),
        "guest_dts_sha256": _sha256_bytes(dts_bytes), "custom_rtl": custom_rtl,
        "musl_gcc_version": musl_ver, "dtc_version": dtc_ver, "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    }
    if custom_rtl:
        assert arm_gcc is not None
        payload.update(boot_S_sha256=_sha256_bytes(boot_srcs["boot.S"]), user_boot_c_sha256=_sha256_bytes(boot_srcs["user_boot.c"]),
                       boot_ld_sha256=_sha256_bytes(boot_srcs["boot.ld"]), arm_gcc_version=_tool_ver(arm_gcc, env))
    key = _key_hash(payload)
    if "," in str(cache_root / key):
        raise UserFirmwareError("linux-path", f"resolved cache directory contains ',': {cache_root / key}")

    def _load(cdir: Path) -> LinuxAppResult | None:
        if (c := _load_manifest(cdir, key)) is None:
            return None
        ir = _verify_cached_file(cdir, c.get("initramfs_name"), c.get("initramfs_sha256"))
        dtb = _verify_cached_file(cdir, c.get("dtb_name"), c.get("dtb_sha256"))
        if ir is None or dtb is None:
            return None
        boot_p, boot_s = None, None
        if custom_rtl:
            if (boot_p := _verify_cached_file(cdir, c.get("boot_elf_name"), c.get("boot_elf_sha256"))) is None:
                return None
            boot_s = str(c["boot_elf_sha256"]).lower()
        return LinuxAppResult(ir, dtb, boot_p, cdir / "manifest.json", key, True, str(c.get("app_kind") or app_kind),
                              str(c["initramfs_sha256"]).lower(), str(c["dtb_sha256"]).lower(), boot_s)

    def _build(cdir: Path, tmp: Path) -> LinuxAppResult:
        init_bin = _ensure_cached_user_init(cache_root, musl_gcc, musl_ver, init_bytes, env, rebuild=rebuild, stop_event=stop_event)
        _check_stop(stop_event)
        if is_c:
            cfile, abin = tmp / "user_app.c", tmp / "user_app"
            cfile.write_bytes(app_bytes)
            _run([str(musl_gcc), "-static", "-Os", "-g", "-std=c11", "-Wall", "-Wextra", "-mcpu=cortex-a9",
                  "-mfpu=neon", f"-ffile-prefix-map={tmp}=/vzlab-linux-app", "-Wl,--build-id=none", str(cfile), "-o", str(abin)],
                 "linux-app", env, cwd=tmp, stop_event=stop_event)
            validate_arm_elf(abin, require_static=True)
            uapp = abin.read_bytes()
        else:
            uapp = app_bytes
        gz = gzip.compress(_cpio_newc([("dev", 0o040755, b""), ("proc", 0o040755, b""), ("sys", 0o040755, b""),
                                       ("init", 0o100755, init_bin), ("user_app", 0o100755, uapp)]), mtime=0)
        if len(gz) >= _INITRD_MAX_SIZE:
            raise UserFirmwareError("linux-initramfs", f"compressed initramfs size {len(gz)} bytes exceeds 16 MiB budget ({_INITRD_MAX_SIZE})")
        initrd_end = _INITRD_BASE + len(gz)
        if initrd_end >= _INITRD_BASE + _INITRD_MAX_SIZE:
            raise UserFirmwareError("linux-initramfs", f"initrd_end=0x{initrd_end:08x} exceeds 0x05000000 boundary")
        staged_ir, staged_dts, staged_dtb = tmp / "initramfs.cpio.gz", tmp / "guest.dts", tmp / "guest.dtb"
        staged_ir.write_bytes(gz)
        orig_dts, ph = dts_bytes.decode("utf-8"), "linux,initrd-end = <0x04100000>;"
        if ph not in orig_dts:
            raise UserFirmwareError("linux-dtb", f"placeholder {ph!r} not found in {GUEST_DTS}")
        staged_dts.write_text(orig_dts.replace(ph, f"linux,initrd-end = <0x{initrd_end:08x}>;", 1), encoding="utf-8")
        _run([str(dtc), "-I", "dts", "-O", "dtb", "-o", str(staged_dtb), str(staged_dts)], "linux-dtb", env, stop_event=stop_event)
        ir_sha, dtb_sha = _sha256_bytes(gz), _sha256_file(staged_dtb)
        ir_name, dtb_name = f"initramfs.{ir_sha[:16]}.cpio.gz", f"guest.{dtb_sha[:16]}.dtb"
        staged: dict[str, Path] = {ir_name: staged_ir, dtb_name: staged_dtb}
        boot_p, boot_s = None, None
        if custom_rtl:
            assert arm_gcc is not None
            sb = _compile_user_boot_elf(arm_gcc, tmp, env, boot_srcs, stop_event=stop_event)
            boot_s = _sha256_file(sb)
            bname = f"user_boot.{boot_s[:16]}.elf"
            staged[bname] = sb
            boot_p = cdir / bname
        _check_stop(stop_event)
        res = LinuxAppResult(cdir / ir_name, cdir / dtb_name, boot_p, cdir / "manifest.json", key, False, app_kind, ir_sha, dtb_sha, boot_s)
        publish_cache_dir(cdir, staged, {"manifest.json": json.dumps(res.to_manifest_dict(), indent=2) + "\n"})
        return res

    return _cached_build(cache_root, key, rebuild, stop_event, _load, _build)


def prepare_linux_custom_pl_boot(build_dir: Path | str, *, rebuild: bool = False, stop_event: Any = None) -> Path:
    """Build and cache standalone user_boot.elf for --profile linux --rtl without --linux-app."""
    _check_stop(stop_event)
    cache_root, env = Path(build_dir).resolve() / "user-linux-cache", _clean_env()
    arm_gcc = _find_arm_gcc("linux-boot")
    boot_srcs = {n: (GUEST_LINUX_DIR / n).read_bytes() for n in ("boot.S", "user_boot.c", "boot.ld")}
    key = _key_hash({
        "schema": "user-linux-boot-v1", "boot_S_sha256": _sha256_bytes(boot_srcs["boot.S"]),
        "user_boot_c_sha256": _sha256_bytes(boot_srcs["user_boot.c"]), "boot_ld_sha256": _sha256_bytes(boot_srcs["boot.ld"]),
        "arm_gcc_version": _tool_ver(arm_gcc, env), "user_firmware_py_sha256": _sha256_file(Path(__file__).resolve()),
    })

    def _load(cdir: Path) -> Path | None:
        c = _load_manifest(cdir, key)
        return _verify_cached_file(cdir, c.get("boot_elf_name"), c.get("boot_elf_sha256")) if c else None

    def _build(cdir: Path, tmp: Path) -> Path:
        _check_stop(stop_event)
        sb = _compile_user_boot_elf(arm_gcc, tmp, env, boot_srcs, stop_event=stop_event)
        _check_stop(stop_event)
        bsha = _sha256_file(sb)
        bname = f"user_boot.{bsha[:16]}.elf"
        manifest = json.dumps({"schema": 1, "cache_key": key, "boot_elf_name": bname,
                               "boot_elf_sha256": bsha, "boot_elf_path": str(cdir / bname)}, indent=2) + "\n"
        publish_cache_dir(cdir, {bname: sb}, {"manifest.json": manifest})
        return cdir / bname

    return _cached_build(cache_root, key, rebuild, stop_event, _load, _build)


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--build", type=Path, required=True, help="Build directory for caches")
    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument("--firmware", type=Path, help="Bare-metal ELF/C/ASM path or directory")
    g.add_argument("--linux-app", type=Path, help="Linux user-space self-contained C file or non-PIE static ARM32 ET_EXEC ELF")
    g.add_argument("--linux-custom-boot", action="store_true", help="Build standalone user_boot.elf")
    p.add_argument("--custom-rtl", action="store_true", help="Include custom-PL boot shim with --linux-app")
    p.add_argument("--rebuild", action="store_true", help="Bypass cache and rebuild")
    a = p.parse_args(argv)
    try:
        if a.firmware is not None:
            r = prepare_bare_firmware(a.firmware, a.build, rebuild=a.rebuild)
            print(json.dumps({**r.to_manifest_dict(), "cache_hit": r.cache_hit}, indent=2))
        elif a.linux_app is not None:
            r2 = prepare_linux_app(a.linux_app, a.build, custom_rtl=a.custom_rtl, rebuild=a.rebuild)
            print(json.dumps({**r2.to_manifest_dict(), "cache_hit": r2.cache_hit}, indent=2))
        else:
            print(json.dumps({"boot_elf_path": str(prepare_linux_custom_pl_boot(a.build, rebuild=a.rebuild))}, indent=2))
        return 0
    except UserFirmwareError as exc:
        print(str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
