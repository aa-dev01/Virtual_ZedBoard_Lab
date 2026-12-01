#!/usr/bin/env python3
"""Compile custom Verilog / SystemVerilog / VHDL user RTL into a VZLAB model DSO."""

from __future__ import annotations

import argparse
from collections.abc import Callable
from concurrent.futures import ThreadPoolExecutor
from dataclasses import asdict, dataclass
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.zedboard_xdc import XdcBinding, XdcParseError, parse_xdc

SUPPORTED_VERILOG_EXTS = {".v", ".sv"}
SUPPORTED_VHDL_EXTS = {".vhd", ".vhdl"}
SUPPORTED_EXTS = SUPPORTED_VERILOG_EXTS | SUPPORTED_VHDL_EXTS
VHDL_STDS = ("08", "93", "93c")
RTL_MODES = ("pl", "arm")

_ACTIVE_LOW_RESETS = {"reset_n", "rst_n", "aresetn", "nreset", "nrst"}
_ACTIVE_HIGH_RESETS = {"reset", "rst", "areset"}
_RESET_NAMES = _ACTIVE_LOW_RESETS | _ACTIVE_HIGH_RESETS
_DIRECTIVE_IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_$]*")


class UserRtlError(RuntimeError):
    """Raised on any user RTL ingestion, parsing, or compilation failure."""


@dataclass(frozen=True)
class RtlPort:
    cxx_name: str
    orig_name: str
    direction: str  # "INPUT" or "OUTPUT"
    width: int
    left: int
    right: int
    is_vector: bool

    def bit_offset(self, bit_index: int | None, context_msg: str) -> int:
        if not self.is_vector:
            if bit_index is not None and bit_index != 0:
                raise UserRtlError(
                    f"{context_msg}: scalar port '{self.orig_name}' does not support bit index [{bit_index}]"
                )
            return 0
        if bit_index is None:
            if self.width == 1:
                return 0
            raise UserRtlError(
                f"{context_msg}: vector port '{self.orig_name}[{self.left}:{self.right}]' requires an explicit bit index"
            )
        lo = min(self.left, self.right)
        hi = max(self.left, self.right)
        if bit_index < lo or bit_index > hi:
            raise UserRtlError(
                f"{context_msg}: bit index {bit_index} out of range for '{self.orig_name}[{self.left}:{self.right}]'"
            )
        if self.left >= self.right:
            return bit_index - self.right
        return self.right - bit_index


@dataclass(frozen=True)
class PinBinding:
    signal: str
    index: int
    port_cxx: str
    port_orig: str
    port_bit: int
    direction: str
    inverted: bool = False
    ball: str | None = None


@dataclass(frozen=True)
class UserRtlResult:
    so_path: Path
    manifest_path: Path
    cache_key: str
    cache_hit: bool
    top_module: str
    language: str
    vhdl_std: str
    bindings: list[PinBinding]
    pmod_ssd_hint: str | None
    has_pmod: bool
    has_vga: bool
    so_sha256: str
    mode: str = "pl"

    def to_manifest_dict(self) -> dict[str, object]:
        return {
            "schema": 1,
            "mode": self.mode,
            "cache_key": self.cache_key,
            "so_name": self.so_path.name,
            "so_sha256": self.so_sha256,
            "so_path": str(self.so_path),
            "top_module": self.top_module,
            "language": self.language,
            "vhdl_std": self.vhdl_std,
            "bindings": [asdict(b) for b in self.bindings],
            "pmod_ssd_hint": self.pmod_ssd_hint,
            "has_pmod": self.has_pmod,
            "has_vga": self.has_vga,
        }


def _clean_env(verilator_root: Path | None = None) -> dict[str, str]:
    env = os.environ.copy()
    raw_path = env.get("PATH", "/usr/bin:/bin:/usr/local/bin")
    filtered = [
        p
        for p in raw_path.split(os.pathsep)
        if p and "ccache" not in p.lower()
    ]
    for fallback in ("/usr/bin", "/bin", "/usr/local/bin"):
        if fallback not in filtered and Path(fallback).is_dir():
            filtered.append(fallback)
    env["PATH"] = os.pathsep.join(filtered)
    if verilator_root is not None:
        env["VERILATOR_ROOT"] = str(verilator_root)
    return env


def _is_ccache_wrapper(path: Path) -> bool:
    try:
        resolved = path.resolve()
    except OSError:
        return True
    return "ccache" in path.name.lower() or "ccache" in resolved.name.lower() or "ccache" in str(resolved).lower()


def _find_verilator() -> tuple[Path, Path]:
    pinned = ROOT / ".deps/install/verilator/bin/verilator"
    if pinned.is_file() and os.access(pinned, os.X_OK):
        vroot = ROOT / ".deps/install/verilator/share/verilator"
        if vroot.is_dir():
            return pinned, vroot
    found = shutil.which("verilator", path=_clean_env()["PATH"])
    if not found:
        raise UserRtlError("[stage: tool] Verilator binary not found")
    vbin = Path(found).resolve()
    for cand in (vbin.parent.parent / "share/verilator", Path(os.environ.get("VERILATOR_ROOT", ""))):
        if cand and cand.is_dir() and (cand / "include/verilated.cpp").is_file():
            return vbin, cand
    raise UserRtlError("[stage: tool] VERILATOR_ROOT containing include/verilated.cpp not found")


def _find_ghdl() -> Path:
    pinned = ROOT / ".deps/install/ghdl/bin/ghdl"
    if pinned.is_file() and os.access(pinned, os.X_OK):
        return pinned
    found = shutil.which("ghdl", path=_clean_env()["PATH"])
    if not found:
        raise UserRtlError("[stage: tool] GHDL binary not found")
    return Path(found).resolve()


def _find_cxx() -> Path:
    env = _clean_env()
    for name in ("c++", "g++", "clang++"):
        found = shutil.which(name, path=env["PATH"])
        if found:
            cand = Path(found)
            if not _is_ccache_wrapper(cand):
                return cand
    for direct in (Path("/usr/bin/c++"), Path("/usr/bin/g++"), Path("/usr/bin/clang++")):
        if direct.is_file() and os.access(direct, os.X_OK) and not _is_ccache_wrapper(direct):
            return direct
    raise UserRtlError("[stage: tool] non-ccache C++20 compiler not found")


def _run(
    cmd: list[str],
    stage: str,
    env: dict[str, str],
    cwd: Path | None = None,
    timeout: int = 120,
) -> subprocess.CompletedProcess[str]:
    try:
        proc = subprocess.run(
            cmd,
            cwd=str(cwd) if cwd else None,
            env=env,
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        raise UserRtlError(f"[stage: {stage}] command timed out after {timeout}s: {cmd[0]}") from exc
    except OSError as exc:
        raise UserRtlError(f"[stage: {stage}] failed to launch {cmd[0]}: {exc}") from exc

    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or f"exit status {proc.returncode}").strip()
        if len(detail) > 2500:
            detail = detail[-2500:]
        raise UserRtlError(f"[stage: {stage}] {detail}")
    return proc


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(65536):
            h.update(chunk)
    return h.hexdigest()


def _discover_rtl_files(rtl_path: Path, exclude_dirs: set[Path] | None = None) -> tuple[list[Path], list[Path]]:
    if not rtl_path.exists():
        raise UserRtlError(f"[stage: input] RTL path does not exist: {rtl_path}")
    if rtl_path.is_file():
        ext = rtl_path.suffix.lower()
        if ext not in SUPPORTED_EXTS:
            raise UserRtlError(
                f"[stage: input] unsupported RTL file extension {ext!r} for {rtl_path} "
                f"(expected one of {sorted(SUPPORTED_EXTS)})"
            )
        if ext in SUPPORTED_VHDL_EXTS:
            return [], [rtl_path]
        return [rtl_path], []

    if not rtl_path.is_dir():
        raise UserRtlError(f"[stage: input] RTL path is neither a file nor directory: {rtl_path}")

    excluded = [d.resolve() for d in (exclude_dirs or set())]
    verilog_files: list[Path] = []
    vhdl_files: list[Path] = []
    for p in sorted(rtl_path.rglob("*")):
        if not p.is_file():
            continue
        rp = p.resolve()
        if any(rp == ex or rp.is_relative_to(ex) for ex in excluded) or "user-rtl-cache" in rp.parts:
            continue
        ext = p.suffix.lower()
        if ext in SUPPORTED_VERILOG_EXTS:
            verilog_files.append(p)
        elif ext in SUPPORTED_VHDL_EXTS:
            vhdl_files.append(p)

    if not verilog_files and not vhdl_files:
        raise UserRtlError(
            f"[stage: input] no Verilog/SystemVerilog/VHDL files found under {rtl_path}"
        )
    return verilog_files, vhdl_files


def _strip_verilog_comments(text: str) -> str:
    """Strip Verilog // and /* ... */ comments while respecting string literals."""
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i < n:
                if text[i] == "*" and i + 1 < n and text[i + 1] == "/":
                    i += 2
                    break
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            continue
        if ch == '"':
            out.append(" ")
            i += 1
            while i < n:
                if text[i] == "\\":
                    if i + 1 < n and text[i + 1] == "\n":
                        out.append("\n")
                    i += 2
                    continue
                if text[i] == '"':
                    i += 1
                    break
                if text[i] == "\n":
                    out.append("\n")
                    i += 1
                    break
                i += 1
            out.append(" ")
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def _find_verilog_includes(text: str, source_path: Path) -> list[tuple[int, int, str]]:
    """Locate literal quoted `include directives outside comments and string literals."""
    spans: list[tuple[int, int, str]] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i < n:
                if text[i] == "*" and i + 1 < n and text[i + 1] == "/":
                    i += 2
                    break
                i += 1
            continue
        if ch == '"':
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == '"':
                    i += 1
                    break
                if text[i] == "\n":
                    i += 1
                    break
                i += 1
            continue
        if ch == "\\" and i + 1 < n and not text[i + 1].isspace():
            i += 1
            while i < n and not text[i].isspace():
                i += 1
            continue
        if ch == "`":
            m_dir = _DIRECTIVE_IDENT_RE.match(text, i + 1)
            if m_dir and m_dir.group(0) == "include":
                p = m_dir.end()
                while p < n and text[p] in (" ", "\t"):
                    p += 1
                if p < n and text[p] == '"':
                    q = text.find('"', p + 1)
                    nl = text.find("\n", p + 1)
                    if q != -1 and (nl == -1 or q < nl):
                        inc_name = text[p + 1 : q]
                        if not inc_name:
                            raise UserRtlError(
                                f"[stage: verilog-include] {source_path}: empty `include path is unsupported; "
                                'use literal quoted `include "path"'
                            )
                        spans.append((i, q + 1, inc_name))
                        i = q + 1
                        continue
                raise UserRtlError(
                    f"[stage: verilog-include] {source_path}: macro-named or angle-bracket `include directive "
                    'is unsupported; use literal quoted `include "path"'
                )
            if m_dir:
                i = m_dir.end()
                continue
        i += 1
    return spans


def _rewrite_verilog_includes(text: str, file_includes: dict[str, str], source_path: Path) -> str:
    spans = _find_verilog_includes(text, source_path)
    if not spans:
        return text
    parts: list[str] = []
    pos = 0
    for start, end, inc_name in spans:
        parts.append(text[pos:start])
        resolved_key = file_includes.get(inc_name)
        if resolved_key is None:
            parts.append(text[start:end])
        else:
            parts.append(f'`include "{resolved_key}"')
        pos = end
    parts.append(text[pos:])
    return "".join(parts)


def _snapshot_inputs(
    rtl_path: Path,
    verilog_files: list[Path],
    vhdl_files: list[Path],
    xdc_path: Path | None,
) -> tuple[dict[str, bytes], list[str], list[str], dict[str, dict[str, str]], bytes | None]:
    """Read all HDL sources, per-file resolved Verilog includes, and optional XDC once into memory."""
    base_dir = rtl_path if rtl_path.is_dir() else rtl_path.parent
    cwd = Path.cwd().resolve()
    snap: dict[str, bytes] = {}
    verilog_keys: list[str] = []
    vhdl_keys: list[str] = []
    include_map: dict[str, dict[str, str]] = {}
    visited_includes: set[Path] = set()

    def _read_bytes(p: Path) -> bytes:
        try:
            return p.read_bytes()
        except OSError as exc:
            raise UserRtlError(f"[stage: input] cannot read {p}: {exc}") from exc

    def _key_for(p: Path, prefix: str) -> str:
        if p.is_relative_to(base_dir):
            return f"{prefix}/{p.relative_to(base_dir).as_posix()}"
        if p.is_relative_to(cwd):
            return f"cwd/{p.relative_to(cwd).as_posix()}"
        digest = hashlib.sha256(str(p).encode("utf-8")).hexdigest()[:12]
        return f"ext/{digest}/{p.name}"

    def _scan_includes(source_path: Path, source_key: str, raw_bytes: bytes) -> None:
        text = raw_bytes.decode("utf-8", errors="surrogateescape")
        per_file = include_map.setdefault(source_key, {})
        for _, _, inc_name in _find_verilog_includes(text, source_path):
            inc_candidates = [
                source_path.parent / inc_name,
                base_dir / inc_name,
                cwd / inc_name,
            ]
            resolved: Path | None = None
            for cand in inc_candidates:
                if cand.is_file():
                    resolved = cand.resolve()
                    break
            if resolved is None:
                continue
            inc_key = _key_for(resolved, "src")
            per_file[inc_name] = inc_key
            if resolved in visited_includes:
                continue
            visited_includes.add(resolved)
            inc_bytes = _read_bytes(resolved)
            if inc_key not in snap:
                snap[inc_key] = inc_bytes
            _scan_includes(resolved, inc_key, inc_bytes)

    for vp in sorted(verilog_files):
        raw = _read_bytes(vp)
        key = _key_for(vp, "src")
        snap[key] = raw
        verilog_keys.append(key)
        _scan_includes(vp, key, raw)

    for hp in sorted(vhdl_files):
        raw = _read_bytes(hp)
        key = _key_for(hp, "src")
        snap[key] = raw
        vhdl_keys.append(key)

    xdc_bytes: bytes | None = None
    if xdc_path is not None:
        try:
            xdc_bytes = xdc_path.read_bytes()
        except OSError as exc:
            raise UserRtlError(f"[stage: xdc-parse] {xdc_path}:1: cannot read file: {exc}") from exc

    return snap, verilog_keys, vhdl_keys, include_map, xdc_bytes


def _strip_vhdl_comments(text: str) -> str:
    """Strip VHDL -- comments and blank out "..." string literals in one pass."""
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "-" and i + 1 < n and text[i + 1] == "-":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "'" and i + 2 < n and text[i + 2] == "'":
            out.append(text[i : i + 3])
            i += 3
            continue
        if ch == '"':
            out.append(" ")
            i += 1
            while i < n:
                if text[i] == '"':
                    if i + 1 < n and text[i + 1] == '"':
                        out.append("  ")
                        i += 2
                        continue
                    out.append(" ")
                    i += 1
                    break
                out.append("\n" if text[i] == "\n" else " ")
                i += 1
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def _discover_vhdl_entities(vhdl_files: list[Path]) -> list[str]:
    pattern = re.compile(r"\bentity\s+([A-Za-z][A-Za-z0-9_]*)\s+is\b", re.IGNORECASE)
    entities: list[str] = []
    seen_lower: set[str] = set()
    for p in vhdl_files:
        cleaned = _strip_vhdl_comments(p.read_text(encoding="utf-8", errors="replace"))
        for match in pattern.finditer(cleaned):
            name = match.group(1)
            if name.lower() not in seen_lower:
                seen_lower.add(name.lower())
                entities.append(name)
    return entities


def _find_root_vhdl_entities(vhdl_files: list[Path], entities: list[str]) -> list[str]:
    if len(entities) <= 1:
        return entities
    instantiated: set[str] = set()
    all_text = "\n".join(
        _strip_vhdl_comments(p.read_text(encoding="utf-8", errors="replace")) for p in vhdl_files
    )
    for ent in entities:
        # Match direct entity instantiation or component instantiation inside architectures.
        pat = re.compile(
            rf"(?:\bentity\s+\w+\.{re.escape(ent)}\b|\b\w+\s*:\s*(?:component\s+)?{re.escape(ent)}\b)",
            re.IGNORECASE,
        )
        if pat.search(all_text):
            instantiated.add(ent.lower())
    roots = [e for e in entities if e.lower() not in instantiated]
    return roots or entities


def _vhdl_std_flags(vhdl_std: str) -> list[str]:
    if vhdl_std == "08":
        return ["--std=08"]
    if vhdl_std == "93":
        return ["--std=93"]
    if vhdl_std == "93c":
        return ["--std=93c", "-fsynopsys", "-frelaxed-rules", "-fexplicit"]
    raise UserRtlError(f"[stage: input] unsupported VHDL standard {vhdl_std!r} (expected 08, 93, or 93c)")


def _ingest_vhdl(
    ghdl: Path,
    vhdl_files: list[Path],
    verilog_files: list[Path],
    rtl_path: Path,
    top: str | None,
    vhdl_std: str,
    work_dir: Path,
    env: dict[str, str],
) -> tuple[list[Path], str | None]:
    """Import VHDL in dependency-agnostic order, elaborate, and synthesize to Verilog."""
    work_dir.mkdir(parents=True, exist_ok=True)
    flags = _vhdl_std_flags(vhdl_std)

    # `ghdl -i` imports declarations regardless of file ordering; `ghdl -m` elaborates in dependency order.
    _run(
        [str(ghdl), "-i", *flags, f"--workdir={work_dir}", *[str(p) for p in vhdl_files]],
        stage="ghdl-analyze",
        env=env,
        cwd=work_dir,
    )

    entities = _discover_vhdl_entities(vhdl_files)
    is_mixed = bool(verilog_files)

    if not is_mixed:
        vhdl_top = top
        if not vhdl_top:
            if not entities:
                raise UserRtlError("[stage: ghdl-synth] no VHDL entity declaration found in input sources")
            if len(entities) == 1:
                vhdl_top = entities[0]
            else:
                stem = rtl_path.stem.lower()
                stem_matches = [e for e in entities if e.lower() == stem]
                if len(stem_matches) == 1:
                    vhdl_top = stem_matches[0]
                else:
                    raise UserRtlError(
                        f"[stage: ghdl-synth] multiple VHDL entities discovered ({', '.join(entities)}); specify --top"
                    )

        _run(
            [str(ghdl), "-m", *flags, f"--workdir={work_dir}", vhdl_top],
            stage="ghdl-analyze",
            env=env,
            cwd=work_dir,
        )
        synth_v = work_dir / "ghdl_synth.v"
        proc = _run(
            [str(ghdl), "--synth", *flags, f"--workdir={work_dir}", "--out=verilog", vhdl_top],
            stage="ghdl-synth",
            env=env,
            cwd=work_dir,
        )
        synth_v.write_text(proc.stdout, encoding="utf-8")
        return [synth_v], vhdl_top

    # Mixed VHDL + Verilog/SV: if `--top` names a VHDL entity, synthesize only it;
    # if `--top` names a Verilog module (or is omitted), synthesize VHDL units required by Verilog.
    if not entities:
        raise UserRtlError("[stage: ghdl-synth] no VHDL entity declaration found in mixed RTL sources")

    matched_vhdl_top = None
    if top:
        for ent in entities:
            if ent.lower() == top.lower():
                matched_vhdl_top = ent
                break

    if matched_vhdl_top is not None:
        units_to_synth = [matched_vhdl_top]
        verilator_top: str | None = matched_vhdl_top
    else:
        verilog_text = "\n".join(
            _strip_verilog_comments(p.read_text(encoding="utf-8", errors="replace")) for p in verilog_files
        )
        referenced = [
            ent
            for ent in entities
            if re.search(rf"\b{re.escape(ent)}\s*(?:#\s*\([^;]*\))?\s*\w+\s*\(", verilog_text, re.IGNORECASE)
        ]
        units_to_synth = referenced or _find_root_vhdl_entities(vhdl_files, entities)
        verilator_top = top

    synth_files: list[Path] = []
    for idx, unit in enumerate(units_to_synth):
        _run(
            [str(ghdl), "-m", *flags, f"--workdir={work_dir}", unit],
            stage="ghdl-analyze",
            env=env,
            cwd=work_dir,
        )
        synth_v = work_dir / f"ghdl_synth_{idx}.v"
        proc = _run(
            [str(ghdl), "--synth", *flags, f"--workdir={work_dir}", "--out=verilog", unit],
            stage="ghdl-synth",
            env=env,
            cwd=work_dir,
        )
        synth_v.write_text(proc.stdout, encoding="utf-8")
        synth_files.append(synth_v)
    return synth_files, verilator_top


def _parse_range_str(range_str: str) -> tuple[int, int] | None:
    if ":" not in range_str:
        return None
    left_s, right_s = range_str.split(":", 1)
    try:
        return int(left_s.strip()), int(right_s.strip())
    except ValueError:
        return None


def _const_int(node: dict[str, object]) -> int | None:
    if node.get("type") != "CONST":
        return None
    name = str(node.get("name", "")).strip()
    m = re.match(r"^(?:(\d+))?'s?h([0-9a-fA-F_]+)$", name)
    if m:
        width_s, hex_s = m.groups()
        val = int(hex_s.replace("_", ""), 16)
        if width_s:
            width = int(width_s)
            if width > 0 and (val & (1 << (width - 1))):
                val -= 1 << width
        return val
    if name.lstrip("-").isdigit():
        return int(name)
    return None


def _extract_node_range(node: dict[str, object]) -> tuple[int, int] | None:
    if "range" in node and isinstance(node["range"], str):
        parsed = _parse_range_str(node["range"])
        if parsed is not None:
            return parsed
    rangep = node.get("rangep")
    if isinstance(rangep, list) and rangep:
        r0 = rangep[0]
        if isinstance(r0, dict):
            l_nodes = r0.get("leftp")
            r_nodes = r0.get("rightp")
            if isinstance(l_nodes, list) and l_nodes and isinstance(r_nodes, list) and r_nodes:
                l_val = _const_int(l_nodes[0])
                r_val = _const_int(r_nodes[0])
                if l_val is not None and r_val is not None:
                    return l_val, r_val
    return None


def _resolve_dtype(
    addr: str,
    dtype_map: dict[str, dict[str, object]],
    seen: set[str] | None = None,
) -> tuple[int, int, int, bool]:
    if seen is None:
        seen = set()
    if addr in seen or addr not in dtype_map:
        return 1, 0, 0, False
    seen.add(addr)
    node = dtype_map[addr]
    ntype = str(node.get("type", ""))

    if ntype == "REFDTYPE":
        target = str(node.get("refDTypep") or node.get("dtypep") or "")
        if target and target != "UNLINKED":
            return _resolve_dtype(target, dtype_map, seen)

    if ntype in ("UNPACKARRAYDTYPE", "NODEARRAYDTYPE"):
        raise UserRtlError(
            f"[stage: verilator-ast] unpacked array port type '{ntype}' is not supported at top-level"
        )

    if ntype in ("STRUCTDTYPE", "UNIONDTYPE"):
        raise UserRtlError(
            "[stage: verilator-ast] packed/unpacked struct or union port types are not supported; "
            "top-level board ports must be scalar or 1D packed vectors"
        )

    if ntype == "BASICDTYPE":
        rng = _extract_node_range(node)
        if rng is not None:
            left, right = rng
            return abs(left - right) + 1, left, right, True
        return 1, 0, 0, False

    if ntype == "PACKARRAYDTYPE":
        sub = str(node.get("subDTypep") or node.get("refDTypep") or "")
        if sub and sub != addr and sub != "UNLINKED":
            _, _, _, child_is_vec = _resolve_dtype(sub, dtype_map, set(seen))
            if child_is_vec:
                raise UserRtlError(
                    "[stage: verilator-ast] multi-dimensional packed array port is not supported; "
                    "top-level board ports must be scalar or 1D packed vectors"
                )
        rng = _extract_node_range(node)
        if rng is not None:
            left, right = rng
            return abs(left - right) + 1, left, right, True
        return 1, 0, 0, False

    sub = str(node.get("subDTypep") or node.get("refDTypep") or node.get("dtypep") or "")
    if sub and sub != addr and sub != "UNLINKED":
        return _resolve_dtype(sub, dtype_map, seen)
    return 1, 0, 0, False


def _discover_ports_ast(
    verilator: Path,
    verilog_files: list[Path],
    top: str | None,
    ast_mdir: Path,
    ast_json: Path,
    include_dirs: list[Path],
    env: dict[str, str],
) -> tuple[str, list[RtlPort]]:
    ast_mdir.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(verilator),
        "--json-only",
        "--Mdir",
        str(ast_mdir),
        "--json-only-output",
        str(ast_json),
        "-Wno-DECLFILENAME",
        "-Wno-UNUSEDSIGNAL",
        "-Wno-SYNCASYNCNET",
        "-Wno-PINCONNECTEMPTY",
        "-Wno-ASCRANGE",
    ]
    for inc in include_dirs:
        cmd.append(f"-I{inc}")
    if top:
        cmd.extend(["--top-module", top])
    cmd.extend(str(p) for p in verilog_files)
    _run(cmd, stage="verilator-ast", env=env)

    data = json.loads(ast_json.read_text(encoding="utf-8"))
    dtype_map: dict[str, dict[str, object]] = {}
    for misc in data.get("miscsp", []):
        if misc.get("type") == "TYPETABLE":
            for t in misc.get("typesp", []):
                if "addr" in t:
                    dtype_map[str(t["addr"])] = t

    modules = [m for m in data.get("modulesp", []) if m.get("type") == "MODULE"]
    selected = None
    if top:
        for m in modules:
            if m.get("name") == top or m.get("origName") == top:
                selected = m
                break
        if selected is None:
            for m in modules:
                if (
                    str(m.get("name", "")).lower() == top.lower()
                    or str(m.get("origName", "")).lower() == top.lower()
                ):
                    selected = m
                    break
    if selected is None:
        top_level = [m for m in modules if m.get("level") == 1]
        if len(top_level) == 1:
            selected = top_level[0]
        elif len(top_level) > 1:
            names = ", ".join(str(m.get("name")) for m in top_level)
            raise UserRtlError(
                f"[stage: verilator-ast] multiple top-level modules found ({names}); specify --top"
            )
    if selected is None:
        raise UserRtlError("[stage: verilator-ast] could not identify top-level module in AST")

    top_name = str(selected["name"])
    ports: list[RtlPort] = []
    for stmt in selected.get("stmtsp", []):
        if stmt.get("type") != "VAR" or not (stmt.get("isPrimaryIO") or stmt.get("varType") == "PORT"):
            continue
        cxx_name = str(stmt["name"])
        orig_name = str(stmt.get("origName") or cxx_name)
        direction = str(stmt.get("direction", "")).upper()
        if direction == "INOUT":
            raise UserRtlError(
                f"[stage: verilator-ast] port '{orig_name}' has direction 'inout'; "
                "Virtual ZedBoard Lab models directional pmod_in/pmod_out/pmod_oe signals rather than Verilog inout ports"
            )
        if direction not in ("INPUT", "OUTPUT"):
            raise UserRtlError(
                f"[stage: verilator-ast] port '{orig_name}' has unsupported direction {direction!r}"
            )
        width, left, right, is_vector = _resolve_dtype(str(stmt.get("dtypep", "")), dtype_map)
        if width < 1 or width > 64:
            raise UserRtlError(
                f"[stage: verilator-ast] port '{orig_name}' width {width} exceeds supported range [1..64]"
            )
        ports.append(
            RtlPort(
                cxx_name=cxx_name,
                orig_name=orig_name,
                direction=direction,
                width=width,
                left=left,
                right=right,
                is_vector=is_vector,
            )
        )
    return top_name, ports


def _find_port_for_xdc(ports: list[RtlPort], port_name: str, xdc_path: Path, line: int) -> RtlPort:
    exact = [p for p in ports if p.orig_name == port_name or p.cxx_name == port_name]
    if len(exact) == 1:
        return exact[0]
    lower = [
        p
        for p in ports
        if p.orig_name.lower() == port_name.lower() or p.cxx_name.lower() == port_name.lower()
    ]
    if len(lower) == 1:
        return lower[0]
    if len(lower) > 1:
        raise UserRtlError(
            f"[stage: xdc-parse] {xdc_path}:{line}: ambiguous case-insensitive match for port '{port_name}'"
        )
    avail = ", ".join(p.orig_name for p in ports)
    raise UserRtlError(
        f"[stage: xdc-parse] {xdc_path}:{line}: RTL port '{port_name}' not found in top module (available: {avail})"
    )


def _map_ports_with_xdc(
    ports: list[RtlPort],
    xdc_bindings: list[XdcBinding],
    xdc_display_path: Path,
) -> list[PinBinding]:
    if not xdc_bindings:
        raise UserRtlError(
            f"[stage: xdc-parse] {xdc_display_path}:1: no PACKAGE_PIN constraints found"
        )

    bindings: list[PinBinding] = []
    bound_bits: set[tuple[str, int]] = set()

    for xb in xdc_bindings:
        port = _find_port_for_xdc(ports, xb.port_name, xdc_display_path, xb.line)
        ctx = f"[stage: xdc-parse] {xdc_display_path}:{xb.line}"
        bit_offset = port.bit_offset(xb.bit_index, ctx)

        if (port.cxx_name, bit_offset) in bound_bits:
            raise UserRtlError(
                f"{ctx}: RTL port '{port.orig_name}' bit {bit_offset} bound multiple times"
            )

        if xb.signal in ("clk", "switches", "buttons") and port.direction != "INPUT":
            raise UserRtlError(
                f"{ctx}: ZedBoard signal '{xb.signal}' (ball {xb.ball}) requires INPUT port, got {port.direction} '{port.orig_name}'"
            )
        if xb.signal in ("leds", "vga_r", "vga_g", "vga_b", "vga_hs", "vga_vs") and port.direction != "OUTPUT":
            raise UserRtlError(
                f"{ctx}: ZedBoard signal '{xb.signal}' (ball {xb.ball}) requires OUTPUT port, got {port.direction} '{port.orig_name}'"
            )

        inverted = xb.signal == "reset_n" and port.orig_name.lower() in _ACTIVE_HIGH_RESETS
        bound_bits.add((port.cxx_name, bit_offset))
        bindings.append(
            PinBinding(
                signal=xb.signal,
                index=xb.index,
                port_cxx=port.cxx_name,
                port_orig=port.orig_name,
                port_bit=bit_offset,
                direction=port.direction,
                inverted=inverted,
                ball=xb.ball,
            )
        )

    # Auto-bind an unmapped standard reset port to in->reset_n unless already bound.
    for port in ports:
        if port.direction != "INPUT" or port.width != 1:
            continue
        lname = port.orig_name.lower()
        if lname in _RESET_NAMES and (port.cxx_name, 0) not in bound_bits:
            bindings.append(
                PinBinding(
                    signal="reset_n",
                    index=0,
                    port_cxx=port.cxx_name,
                    port_orig=port.orig_name,
                    port_bit=0,
                    direction="INPUT",
                    inverted=lname in _ACTIVE_HIGH_RESETS,
                    ball=None,
                )
            )
            bound_bits.add((port.cxx_name, 0))
            break

    return bindings


def _map_ports_conventional(ports: list[RtlPort], top_module: str) -> list[PinBinding]:
    bindings: list[PinBinding] = []
    bound_bits: set[tuple[str, int]] = set()
    bound_outputs: dict[tuple[str, int], PinBinding] = {}

    def bind_bit(
        signal: str,
        index: int,
        port: RtlPort,
        port_bit: int,
        inverted: bool = False,
    ) -> None:
        if (port.cxx_name, port_bit) in bound_bits:
            return
        if port.direction == "OUTPUT":
            dest = (signal, index)
            if dest in bound_outputs:
                prev = bound_outputs[dest]
                raise UserRtlError(
                    f"[stage: pin-map] conflicting conventional output mapping for {signal}[{index}]: "
                    f"'{prev.port_orig}' and '{port.orig_name}' both match; specify --xdc to assign pins explicitly"
                )
        binding = PinBinding(
            signal=signal,
            index=index,
            port_cxx=port.cxx_name,
            port_orig=port.orig_name,
            port_bit=port_bit,
            direction=port.direction,
            inverted=inverted,
            ball=None,
        )
        bound_bits.add((port.cxx_name, port_bit))
        if port.direction == "OUTPUT":
            bound_outputs[(signal, index)] = binding
        bindings.append(binding)

    single_btn = {"btnc": 0, "btnd": 1, "btnl": 2, "btnr": 3, "btnu": 4}
    pmod_bases = {"ja": 0, "jb": 8, "jc": 16, "jd": 24, "pmod": 0}

    for port in ports:
        lname = port.orig_name.lower()
        if port.direction == "INPUT":
            if lname in ("clk", "gclk", "clock") and port.width == 1:
                bind_bit("clk", 0, port, 0)
            elif lname in _ACTIVE_LOW_RESETS and port.width == 1:
                bind_bit("reset_n", 0, port, 0, inverted=False)
            elif lname in _ACTIVE_HIGH_RESETS and port.width == 1:
                bind_bit("reset_n", 0, port, 0, inverted=True)
            elif lname in ("sw", "switches"):
                for bit in range(min(port.width, 8)):
                    bind_bit("switches", bit, port, bit)
            elif lname in ("btn", "buttons", "btns"):
                for bit in range(min(port.width, 5)):
                    bind_bit("buttons", bit, port, bit)
            elif lname in single_btn and port.width == 1:
                bind_bit("buttons", single_btn[lname], port, 0)
            elif lname in pmod_bases:
                base = pmod_bases[lname]
                limit = 32 if lname == "pmod" else 8
                for bit in range(min(port.width, limit)):
                    bind_bit("pmod", base + bit, port, bit)
        elif port.direction == "OUTPUT":
            if lname in ("led", "leds"):
                for bit in range(min(port.width, 8)):
                    bind_bit("leds", bit, port, bit)
            elif lname in pmod_bases:
                base = pmod_bases[lname]
                limit = 32 if lname == "pmod" else 8
                for bit in range(min(port.width, limit)):
                    bind_bit("pmod", base + bit, port, bit)
            elif lname == "vga_r":
                for bit in range(min(port.width, 4)):
                    bind_bit("vga_r", bit, port, bit)
            elif lname == "vga_g":
                for bit in range(min(port.width, 4)):
                    bind_bit("vga_g", bit, port, bit)
            elif lname == "vga_b":
                for bit in range(min(port.width, 4)):
                    bind_bit("vga_b", bit, port, bit)
            elif lname in ("vga_hs", "vga_hsync") and port.width == 1:
                bind_bit("vga_hs", 0, port, 0)
            elif lname in ("vga_vs", "vga_vsync") and port.width == 1:
                bind_bit("vga_vs", 0, port, 0)

    if not bindings:
        avail = ", ".join(f"{p.orig_name}:{p.direction.lower()}[{p.width}]" for p in ports)
        raise UserRtlError(
            f"[stage: pin-map] top module '{top_module}' has no recognizable ZedBoard ports ({avail}); "
            "supply --xdc or use standard names (clk, reset_n, sw, btn, led, ja..jd, vga_*)"
        )
    return bindings


_ARM_MANDATORY_PORTS: tuple[tuple[str, str, int], ...] = (
    ("clk", "INPUT", 1),
    ("reset_n", "INPUT", 1),
    ("awvalid", "INPUT", 1),
    ("awready", "OUTPUT", 1),
    ("awaddr", "INPUT", 32),
    ("wvalid", "INPUT", 1),
    ("wready", "OUTPUT", 1),
    ("wdata", "INPUT", 32),
    ("wstrb", "INPUT", 4),
    ("bvalid", "OUTPUT", 1),
    ("bready", "INPUT", 1),
    ("bresp", "OUTPUT", 2),
    ("arvalid", "INPUT", 1),
    ("arready", "OUTPUT", 1),
    ("araddr", "INPUT", 32),
    ("rvalid", "OUTPUT", 1),
    ("rready", "INPUT", 1),
    ("rdata", "OUTPUT", 32),
    ("rresp", "OUTPUT", 2),
)


def _map_ports_arm(ports: list[RtlPort], top_module: str) -> tuple[dict[str, RtlPort], list[PinBinding]]:
    by_lower: dict[str, RtlPort] = {}
    for port in ports:
        lname = port.orig_name.lower()
        if lname in by_lower:
            raise UserRtlError(
                f"[stage: arm-ports] top module '{top_module}' has ambiguous case-insensitive ports "
                f"'{by_lower[lname].orig_name}' and '{port.orig_name}'"
            )
        by_lower[lname] = port

    mapped: dict[str, RtlPort] = {}
    bindings: list[PinBinding] = []

    def _bind(sig: str, port: RtlPort) -> None:
        mapped[sig] = port
        width = port.width if sig in ("switches", "buttons", "gpio", "count", "ticks") else 1
        for bit in range(width if sig in ("switches", "buttons", "gpio") else 1):
            bindings.append(
                PinBinding(
                    signal=sig,
                    index=bit,
                    port_cxx=port.cxx_name,
                    port_orig=port.orig_name,
                    port_bit=bit,
                    direction=port.direction,
                    inverted=False,
                    ball=None,
                )
            )

    missing: list[str] = []
    for name, req_dir, req_width in _ARM_MANDATORY_PORTS:
        port = by_lower.get(name)
        if port is None:
            missing.append(f"{name}:{req_dir.lower()}[{req_width}]")
            continue
        if port.direction != req_dir:
            raise UserRtlError(
                f"[stage: arm-ports] top module '{top_module}' port '{port.orig_name}' must be {req_dir}, "
                f"got {port.direction}"
            )
        if port.width != req_width:
            raise UserRtlError(
                f"[stage: arm-ports] top module '{top_module}' port '{port.orig_name}' must have width {req_width}, "
                f"got {port.width}"
            )
        _bind(name, port)

    if missing:
        raise UserRtlError(
            f"[stage: arm-ports] top module '{top_module}' is missing required AXI4-Lite/clock/reset ports: "
            f"{', '.join(missing)}"
        )

    for opt_name, req_dir, min_w, max_w in (
        ("switches", "INPUT", 1, 32),
        ("buttons", "INPUT", 1, 32),
        ("count_observed", "OUTPUT", 1, 32),
        ("ticks_observed", "OUTPUT", 1, 32),
        ("irq", "OUTPUT", 1, 1),
    ):
        port = by_lower.get(opt_name)
        if port is None:
            continue
        if port.direction != req_dir:
            raise UserRtlError(
                f"[stage: arm-ports] optional port '{port.orig_name}' must be {req_dir}, got {port.direction}"
            )
        if port.width < min_w or port.width > max_w:
            raise UserRtlError(
                f"[stage: arm-ports] optional port '{port.orig_name}' width {port.width} out of range [{min_w}..{max_w}]"
            )
        sig_key = {"count_observed": "count", "ticks_observed": "ticks"}.get(opt_name, opt_name)
        _bind(sig_key, port)

    gpio_aliases = [by_lower[n] for n in ("gpio_observed", "leds", "led") if n in by_lower]
    if len(gpio_aliases) > 1:
        names = ", ".join(p.orig_name for p in gpio_aliases)
        raise UserRtlError(
            f"[stage: arm-ports] conflicting GPIO/LED output ports ({names}); provide at most one of gpio_observed, leds, or led"
        )
    if gpio_aliases:
        gpio_port = gpio_aliases[0]
        if gpio_port.direction != "OUTPUT":
            raise UserRtlError(
                f"[stage: arm-ports] optional port '{gpio_port.orig_name}' must be OUTPUT, got {gpio_port.direction}"
            )
        if gpio_port.width < 1 or gpio_port.width > 32:
            raise UserRtlError(
                f"[stage: arm-ports] optional port '{gpio_port.orig_name}' width {gpio_port.width} out of range [1..32]"
            )
        _bind("gpio", gpio_port)

    # Optional conventional VGA outputs (Phase 7 M4): vga_r/g/b[1..4], vga_hs|vga_hsync, vga_vs|vga_vsync.
    for sig, names, max_w in (
        ("vga_r", ("vga_r",), 4),
        ("vga_g", ("vga_g",), 4),
        ("vga_b", ("vga_b",), 4),
        ("vga_hs", ("vga_hs", "vga_hsync"), 1),
        ("vga_vs", ("vga_vs", "vga_vsync"), 1),
    ):
        found = [by_lower[n] for n in names if n in by_lower]
        if not found:
            continue
        if len(found) > 1:
            raise UserRtlError(
                f"[stage: arm-ports] conflicting VGA output ports ({', '.join(p.orig_name for p in found)}); "
                f"provide at most one of {', '.join(names)}"
            )
        vport = found[0]
        if vport.direction != "OUTPUT":
            raise UserRtlError(
                f"[stage: arm-ports] optional port '{vport.orig_name}' must be OUTPUT, got {vport.direction}"
            )
        if vport.width < 1 or vport.width > max_w:
            raise UserRtlError(
                f"[stage: arm-ports] optional port '{vport.orig_name}' width {vport.width} out of range [1..{max_w}]"
            )
        mapped[sig] = vport
        for bit in range(vport.width):
            bindings.append(
                PinBinding(
                    signal=sig,
                    index=bit,
                    port_cxx=vport.cxx_name,
                    port_orig=vport.orig_name,
                    port_bit=bit,
                    direction=vport.direction,
                    inverted=False,
                    ball=None,
                )
            )

    return mapped, bindings


def _emit_shim_cpp(
    top_module: str,
    ports: list[RtlPort],
    bindings: list[PinBinding],
    has_pmod: bool,
    has_vga: bool,
) -> str:
    input_ports = [p for p in ports if p.direction == "INPUT"]
    in_by_port: dict[str, list[PinBinding]] = {}
    for b in bindings:
        if b.direction == "INPUT":
            in_by_port.setdefault(b.port_cxx, []).append(b)

    in_lines: list[str] = []
    for port in input_ports:
        p_bindings = in_by_port.get(port.cxx_name)
        if not p_bindings:
            in_lines.append(f"        r.{port.cxx_name} = 0;")
            continue
        in_lines.append("        {")
        in_lines.append("            uint64_t acc = 0ULL;")
        for b in p_bindings:
            if b.signal == "clk":
                expr = "static_cast<uint64_t>(in->clk & 1u)"
            elif b.signal == "reset_n":
                expr = (
                    "static_cast<uint64_t>((in->reset_n & 1u) ^ 1u)"
                    if b.inverted
                    else "static_cast<uint64_t>(in->reset_n & 1u)"
                )
            elif b.signal == "switches":
                expr = f"static_cast<uint64_t>((in->switches >> {b.index}u) & 1u)"
            elif b.signal == "buttons":
                expr = f"static_cast<uint64_t>((in->buttons >> {b.index}u) & 1u)"
            elif b.signal == "pmod":
                expr = f"static_cast<uint64_t>((ext_in ? ((ext_in->pmod_in >> {b.index}u) & 1u) : 0u))"
            else:
                expr = "0ULL"
            in_lines.append(f"            acc |= ({expr} << {b.port_bit}u);")
        in_lines.append(f"            r.{port.cxx_name} = static_cast<std::decay_t<decltype(r.{port.cxx_name})>>(acc);")
        in_lines.append("        }")

    led_lines: list[str] = []
    pmod_lines: list[str] = []
    vga_rgb_lines: list[str] = []
    vga_hs_lines: list[str] = []
    vga_vs_lines: list[str] = []

    for b in bindings:
        if b.direction != "OUTPUT":
            continue
        bit_expr = f"((static_cast<uint64_t>(r.{b.port_cxx}) >> {b.port_bit}u) & 1ULL)"
        if b.signal == "leds":
            led_lines.append(f"        leds_val = static_cast<uint8_t>(leds_val | ({bit_expr} << {b.index}u));")
        elif b.signal == "pmod":
            pmod_lines.append(f"            pmod_out_val |= static_cast<uint32_t>({bit_expr} << {b.index}u);")
            pmod_lines.append(f"            pmod_oe_val |= (1u << {b.index}u);")
        elif b.signal == "vga_r":
            vga_rgb_lines.append(f"            vga_rgb_val |= static_cast<uint32_t>({bit_expr} << {8 + b.index}u);")
        elif b.signal == "vga_g":
            vga_rgb_lines.append(f"            vga_rgb_val |= static_cast<uint32_t>({bit_expr} << {4 + b.index}u);")
        elif b.signal == "vga_b":
            vga_rgb_lines.append(f"            vga_rgb_val |= static_cast<uint32_t>({bit_expr} << {b.index}u);")
        elif b.signal == "vga_hs":
            vga_hs_lines.append(f"            vga_hs_val = static_cast<uint8_t>({bit_expr});")
        elif b.signal == "vga_vs":
            vga_vs_lines.append(f"            vga_vs_val = static_cast<uint8_t>({bit_expr});")

    caps: list[str] = []
    if has_pmod:
        caps.append("VZLAB_MODEL_CAP_PMOD")
    if has_vga:
        caps.append("VZLAB_MODEL_CAP_VGA")
    cap_expr = " | ".join(caps) if caps else "0u"

    identity = f"{top_module}/user-rtl/verilator-5.052/private-v2"
    identity_escaped = identity.replace("\\", "\\\\").replace('"', '\\"')

    lines = [
        '#include "model/private_abi.h"',
        '#include "Vvzlab_user.h"',
        '#include "verilated.h"',
        "#include <cstdint>",
        "#include <cstdio>",
        "#include <cstring>",
        "#include <exception>",
        "#include <memory>",
        "#include <stdexcept>",
        "#include <string>",
        "#include <type_traits>",
        "",
        '__attribute__((visibility("hidden")))',
        "void vl_fatal(const char* filename, int linenum, const char* hier, const char* msg) VL_MT_UNSAFE {",
        "    (void)hier;",
        "    if (VerilatedContext* ctx = Verilated::threadContextp()) {",
        "        ctx->gotError(true);",
        "        ctx->gotFinish(true);",
        "    }",
        "    Verilated::runFlushCallbacks();",
        '    const char* file_s = (filename != nullptr && filename[0] != \'\\0\') ? filename : "<rtl>";',
        '    const char* msg_s = (msg != nullptr && msg[0] != \'\\0\') ? msg : "Verilog $fatal";',
        '    throw std::runtime_error(std::string(file_s) + ":" + std::to_string(linenum) + ": " + msg_s);',
        "}",
        "",
        "namespace {",
        "struct Model {",
        "    VerilatedContext context;",
        "    std::unique_ptr<Vvzlab_user> rtl;",
        "    explicit Model(uint32_t mode = 1u, uint32_t seed = 1u) {",
        "        context.threads(1);",
        "        context.randReset(static_cast<int>(mode));",
        "        context.randSeed(static_cast<int>(seed));",
        "        rtl = std::make_unique<Vvzlab_user>(&context);",
        "    }",
        "    ~Model() {",
        "        try {",
        "            if (rtl) {",
        "                rtl->final();",
        "            }",
        "        } catch (...) {",
        "        }",
        "    }",
        "};",
        "",
        "void write_msg(char* out, size_t n, const char* text) noexcept {",
        "    if (out != nullptr && n > 0u) {",
        '        std::snprintf(out, n, "%s", text);',
        "    }",
        "}",
        "",
        "void* create(char* error, size_t n) {",
        "    try { return new Model; }",
        "    catch (const std::exception& e) { write_msg(error, n, e.what()); return nullptr; }",
        '    catch (...) { write_msg(error, n, "unknown model construction failure"); return nullptr; }',
        "}",
        "",
        "void* create_seeded(uint32_t mode, uint32_t seed, char* error, size_t n) {",
        "    try {",
        "        if (mode > 2u || seed > static_cast<uint32_t>(INT32_MAX)) {",
        '            write_msg(error, n, "invalid initialization mode/seed");',
        "            return nullptr;",
        "        }",
        "        return new Model(mode, seed);",
        "    } catch (const std::exception& e) { write_msg(error, n, e.what()); return nullptr; }",
        '    catch (...) { write_msg(error, n, "unknown seeded model construction failure"); return nullptr; }',
        "}",
        "",
        "void destroy(void* opaque) { delete static_cast<Model*>(opaque); }",
        "",
        "void eval_common(Model& m,",
        "                 uint64_t t,",
        "                 const vzlab_model_inputs* in,",
        "                 const vzlab_model_ext_inputs* ext_in,",
        "                 vzlab_model_outputs* out,",
        "                 vzlab_model_ext_outputs* ext_out) {",
        "    if (VL_UNLIKELY(m.context.gotError())) {",
        '        throw std::runtime_error("model is in fatal error state");',
        "    }",
        "    auto& r = *m.rtl;",
        "    m.context.time(t);",
        "    (void)in;",
        "    (void)ext_in;",
        *in_lines,
        "    r.eval();",
        "    std::memset(out, 0, sizeof(*out));",
        "    uint8_t leds_val = 0u;",
        *led_lines,
        "    out->leds = leds_val;",
        "    if (ext_out != nullptr) {",
        "        std::memset(ext_out, 0, sizeof(*ext_out));",
        "        uint32_t pmod_out_val = 0u;",
        "        uint32_t pmod_oe_val = 0u;",
        *pmod_lines,
        "        uint32_t vga_rgb_val = 0u;",
        *vga_rgb_lines,
        "        uint8_t vga_hs_val = 0u;",
        *vga_hs_lines,
        "        uint8_t vga_vs_val = 0u;",
        *vga_vs_lines,
        "        ext_out->pmod_out = pmod_out_val;",
        "        ext_out->pmod_oe = pmod_oe_val;",
        "        ext_out->vga_rgb = vga_rgb_val;",
        "        ext_out->vga_hsync = vga_hs_val;",
        "        ext_out->vga_vsync = vga_vs_val;",
        f"        ext_out->has_pmod = {1 if has_pmod else 0}u;",
        f"        ext_out->has_vga = {1 if has_vga else 0}u;",
        "    }",
        "}",
        "",
        "int eval(void* opaque,",
        "         uint64_t t,",
        "         const vzlab_model_inputs* in,",
        "         vzlab_model_outputs* out,",
        "         char* error,",
        "         size_t n) {",
        "    try {",
        "        if (opaque == nullptr || in == nullptr || out == nullptr) {",
        '            write_msg(error, n, "null model pointer");',
        "            return -1;",
        "        }",
        "        eval_common(*static_cast<Model*>(opaque), t, in, nullptr, out, nullptr);",
        "        return 0;",
        "    } catch (const std::exception& e) {",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        "        write_msg(error, n, e.what());",
        "        return -1;",
        "    } catch (...) {",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        '        write_msg(error, n, "unknown model evaluation failure");',
        "        return -1;",
        "    }",
        "}",
        "",
        "int eval_ext(void* opaque,",
        "             uint64_t t,",
        "             const vzlab_model_inputs* in,",
        "             const vzlab_model_ext_inputs* ext_in,",
        "             vzlab_model_outputs* out,",
        "             vzlab_model_ext_outputs* ext_out,",
        "             char* error,",
        "             size_t capacity) {",
        "    try {",
        "        if (opaque == nullptr || in == nullptr || out == nullptr) {",
        '            write_msg(error, capacity, "null model pointer");',
        "            return -1;",
        "        }",
        "        eval_common(*static_cast<Model*>(opaque), t, in, ext_in, out, ext_out);",
        "        return 0;",
        "    } catch (const std::exception& e) {",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        "        if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));",
        "        write_msg(error, capacity, e.what());",
        "        return -1;",
        "    } catch (...) {",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        "        if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));",
        '        write_msg(error, capacity, "unknown model evaluation failure");',
        "        return -1;",
        "    }",
        "}",
        "",
        f'const vzlab_model_api api{{2u, sizeof(vzlab_model_api), "{identity_escaped}", create, destroy, eval, create_seeded}};',
        f"const vzlab_model_ext_api ext_api{{VZLAB_MODEL_EXT_ABI_MAJOR, sizeof(vzlab_model_ext_api), {cap_expr}, 0u, eval_ext}};",
        "} // namespace",
        "",
        'extern "C" __attribute__((visibility("default"))) const vzlab_model_api* vzlab_model_entry_v1(void) {',
        "    return &api;",
        "}",
        "",
        'extern "C" __attribute__((visibility("default"))) const vzlab_model_ext_api* vzlab_model_ext_entry_v1(void) {',
        "    return &ext_api;",
        "}",
        "",
    ]
    return "\n".join(lines)


def _width_mask_u32(width: int) -> str:
    if width >= 32:
        return "0xFFFFFFFFu"
    return f"0x{(1 << width) - 1:X}u"


def _emit_arm_shim_cpp(
    ports: list[RtlPort],
    port_map: dict[str, RtlPort],
) -> str:
    in_lines: list[str] = []
    bound_inputs = {p.cxx_name for k, p in port_map.items() if p.direction == "INPUT"}
    for sig in ("clk", "reset_n", "awvalid", "awaddr", "wvalid", "wdata", "wstrb", "bready", "arvalid", "araddr", "rready"):
        p = port_map[sig]
        mask = _width_mask_u32(p.width)
        in_lines.append(
            f"        r.{p.cxx_name} = static_cast<std::decay_t<decltype(r.{p.cxx_name})>>(static_cast<uint32_t>(in->{sig}) & {mask});"
        )
    for sig in ("switches", "buttons"):
        p = port_map.get(sig)
        if p is not None:
            mask = _width_mask_u32(p.width)
            in_lines.append(
                f"        r.{p.cxx_name} = static_cast<std::decay_t<decltype(r.{p.cxx_name})>>(in->{sig} & {mask});"
            )
    for p in ports:
        if p.direction == "INPUT" and p.cxx_name not in bound_inputs:
            in_lines.append(f"        r.{p.cxx_name} = 0;")

    def _out_u32(sig: str) -> str:
        p = port_map.get(sig)
        if p is None:
            return "0u"
        return f"(static_cast<uint32_t>(r.{p.cxx_name}) & {_width_mask_u32(p.width)})"

    def _out_u8(sig: str) -> str:
        p = port_map.get(sig)
        if p is None:
            return "0u"
        return f"static_cast<uint8_t>(static_cast<uint32_t>(r.{p.cxx_name}) & {_width_mask_u32(p.width)})"

    has_vga = any(sig in port_map for sig in ("vga_r", "vga_g", "vga_b", "vga_hs", "vga_vs"))
    vga_lines: list[str] = []
    if has_vga:
        rgb_terms: list[str] = []
        for sig, shift in (("vga_r", 8), ("vga_g", 4), ("vga_b", 0)):
            p = port_map.get(sig)
            if p is not None:
                rgb_terms.append(f"((static_cast<uint32_t>(r.{p.cxx_name}) & {_width_mask_u32(p.width)}) << {shift}u)")
        rgb_expr = " | ".join(rgb_terms) if rgb_terms else "0u"
        vga_lines = [
            "",
            "int read_vga(void* p, vzlab_arm_vga_values* out) {",
            "    if (p == nullptr || out == nullptr) {",
            "        return -1;",
            "    }",
            "    auto& r = *static_cast<Model*>(p)->rtl;",
            "    *out = vzlab_arm_vga_values{};",
            f"    out->rgb12 = ({rgb_expr}) & 0xFFFu;",
            f"    out->hsync = {_out_u8('vga_hs')};",
            f"    out->vsync = {_out_u8('vga_vs')};",
            "    return 0;",
            "}",
            "",
            "const vzlab_arm_ext_api ext_api{VZLAB_ARM_EXT_VERSION, sizeof(vzlab_arm_ext_api), VZLAB_ARM_CAP_VGA, 0u, read_vga};",
        ]
    vga_export = (
        [
            "",
            'extern "C" __attribute__((visibility("default"))) const vzlab_arm_ext_api* vzlab_arm_model_ext_entry_v1() {',
            "    return &ext_api;",
            "}",
        ]
        if has_vga
        else []
    )

    lines = [
        '#include "arm/model_abi.h"',
        '#include "Vvzlab_user.h"',
        '#include "verilated.h"',
        "#include <climits>",
        "#include <cstdint>",
        "#include <cstdio>",
        "#include <cstring>",
        "#include <exception>",
        "#include <memory>",
        "#include <stdexcept>",
        "#include <string>",
        "#include <type_traits>",
        "",
        '__attribute__((visibility("hidden")))',
        "void vl_fatal(const char* filename, int linenum, const char* hier, const char* msg) VL_MT_UNSAFE {",
        "    (void)hier;",
        "    if (VerilatedContext* ctx = Verilated::threadContextp()) {",
        "        ctx->gotError(true);",
        "        ctx->gotFinish(true);",
        "    }",
        "    Verilated::runFlushCallbacks();",
        '    const char* file_s = (filename != nullptr && filename[0] != \'\\0\') ? filename : "<rtl>";',
        '    const char* msg_s = (msg != nullptr && msg[0] != \'\\0\') ? msg : "Verilog $fatal";',
        '    throw std::runtime_error(std::string(file_s) + ":" + std::to_string(linenum) + ": " + msg_s);',
        "}",
        "",
        "namespace {",
        "struct Model {",
        "    VerilatedContext context;",
        "    std::unique_ptr<Vvzlab_user> rtl;",
        "    Model(uint32_t mode, uint32_t seed) {",
        "        context.threads(1);",
        "        context.randReset(static_cast<int>(mode));",
        "        context.randSeed(static_cast<int>(seed));",
        "        rtl = std::make_unique<Vvzlab_user>(&context);",
        "    }",
        "    ~Model() {",
        "        try {",
        "            if (rtl) {",
        "                rtl->final();",
        "            }",
        "        } catch (...) {",
        "        }",
        "    }",
        "};",
        "",
        "void write_msg(char* out, size_t n, const char* text) noexcept {",
        "    if (out != nullptr && n > 0u) {",
        '        std::snprintf(out, n, "%s", text);',
        "    }",
        "}",
        "",
        "void* create(uint32_t mode, uint32_t seed) {",
        "    try {",
        "        if (mode > 2u || seed > static_cast<uint32_t>(INT32_MAX)) {",
        "            return nullptr;",
        "        }",
        "        return new Model(mode, seed);",
        "    } catch (...) {",
        "        return nullptr;",
        "    }",
        "}",
        "",
        "void destroy(void* p) { delete static_cast<Model*>(p); }",
        "",
        "int eval(void* p, uint64_t time, const vzlab_arm_pins* in, vzlab_arm_values* out, char* error, size_t size) {",
        "    try {",
        "        if (p == nullptr || in == nullptr || out == nullptr) {",
        '            write_msg(error, size, "null arm model pointer");',
        "            return -1;",
        "        }",
        "        auto& m = *static_cast<Model*>(p);",
        "        if (VL_UNLIKELY(m.context.gotError())) {",
        '            write_msg(error, size, "model is in fatal error state");',
        "            return -1;",
        "        }",
        "        auto& r = *m.rtl;",
        "        m.context.time(time);",
        *in_lines,
        "        r.eval();",
        f"        *out = {{",
        f"            {_out_u32('rdata')},",
        f"            {_out_u32('gpio')},",
        f"            {_out_u32('count')},",
        f"            {_out_u32('ticks')},",
        f"            {_out_u8('awready')},",
        f"            {_out_u8('wready')},",
        f"            {_out_u8('bvalid')},",
        f"            {_out_u8('bresp')},",
        f"            {_out_u8('arready')},",
        f"            {_out_u8('rvalid')},",
        f"            {_out_u8('rresp')},",
        f"            {_out_u8('irq')}",
        "        };",
        "        return 0;",
        "    } catch (const std::exception& e) {",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        "        write_msg(error, size, e.what());",
        "        return -1;",
        "    } catch (...) {",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        '        write_msg(error, size, "arm model exception");',
        "        return -1;",
        "    }",
        "}",
        "",
        "const vzlab_arm_api api{1u, sizeof(vzlab_arm_api), create, destroy, eval};",
        *vga_lines,
        "} // namespace",
        "",
        'extern "C" __attribute__((visibility("default"))) const vzlab_arm_api* vzlab_arm_model_entry_v1() {',
        "    return &api;",
        "}",
        *vga_export,
        "",
    ]
    return "\n".join(lines)


def _compute_effective_sources(
    snapshot: dict[str, bytes],
    vhdl_keys: list[str],
    include_map: dict[str, dict[str, str]],
) -> dict[str, bytes]:
    """Compute rewritten source bytes after Verilog `include path resolution."""
    vhdl_set = set(vhdl_keys)
    effective: dict[str, bytes] = {}
    for rel, raw in snapshot.items():
        file_includes = include_map.get(rel)
        if file_includes and rel not in vhdl_set:
            text = raw.decode("utf-8", errors="surrogateescape")
            rewritten = _rewrite_verilog_includes(text, file_includes, Path(rel))
            effective[rel] = rewritten.encode("utf-8", errors="surrogateescape")
        else:
            effective[rel] = raw
    return effective


def _compute_cache_key(
    effective_sources: dict[str, bytes],
    verilog_keys: list[str],
    vhdl_keys: list[str],
    include_map: dict[str, dict[str, str]],
    top: str | None,
    implicit_vhdl_stem: str,
    xdc_bytes: bytes | None,
    vhdl_std: str,
    mode: str,
    verilator_version: str,
    ghdl_version: str,
) -> str:
    file_entries = [[k, _sha256_bytes(v)] for k, v in sorted(effective_sources.items())]
    sorted_include_map = {k: dict(sorted(v.items())) for k, v in sorted(include_map.items())}
    payload = {
        "schema": "user-rtl-v1",
        "mode": mode,
        "files": file_entries,
        "verilog_units": verilog_keys,
        "vhdl_units": vhdl_keys,
        "include_map": sorted_include_map,
        "top": top or "",
        "implicit_vhdl_stem": implicit_vhdl_stem,
        "xdc_sha256": _sha256_bytes(xdc_bytes) if xdc_bytes is not None else None,
        "vhdl_std": vhdl_std,
        "verilator_version": verilator_version.strip(),
        "ghdl_version": ghdl_version.strip(),
        "user_rtl_py_sha256": _sha256_file(Path(__file__).resolve()),
        "zedboard_xdc_py_sha256": _sha256_file(Path(__file__).resolve().with_name("zedboard_xdc.py")),
        "private_abi_sha256": _sha256_file(ROOT / "src/model/private_abi.h"),
        "arm_model_abi_sha256": _sha256_file(ROOT / "src/arm/model_abi.h"),
    }
    encoded = json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(encoded).hexdigest()


def _is_safe_cache_filename(name: object) -> bool:
    if not isinstance(name, str) or not name or name in (".", ".."):
        return False
    if "/" in name or "\\" in name or "\x00" in name or ".." in name:
        return False
    return Path(name).name == name


def _try_load_cached(cache_key: str, cache_dir: Path, final_manifest: Path, mode: str) -> UserRtlResult | None:
    if not final_manifest.is_file():
        return None
    try:
        cached = json.loads(final_manifest.read_text(encoding="utf-8"))
        if cached.get("schema") != 1 or cached.get("cache_key") != cache_key:
            return None
        if str(cached.get("mode") or "pl") != mode:
            return None
        so_name = cached.get("so_name")
        so_sha256 = cached.get("so_sha256")
        if not _is_safe_cache_filename(so_name):
            return None
        if not isinstance(so_sha256, str) or len(so_sha256) != 64:
            return None
        so_sha256_norm = so_sha256.lower()
        if not all(c in "0123456789abcdef" for c in so_sha256_norm):
            return None
        so_path = cache_dir / str(so_name)
        if not so_path.is_file() or so_path.is_symlink():
            return None
        if so_path.parent.resolve() != cache_dir.resolve():
            return None
        if _sha256_file(so_path) != so_sha256_norm:
            return None
        bindings = [PinBinding(**item) for item in cached["bindings"]]
        return UserRtlResult(
            so_path=so_path,
            manifest_path=final_manifest,
            cache_key=cache_key,
            cache_hit=True,
            top_module=str(cached["top_module"]),
            language=str(cached["language"]),
            vhdl_std=str(cached["vhdl_std"]),
            bindings=bindings,
            pmod_ssd_hint=cached.get("pmod_ssd_hint"),
            has_pmod=bool(cached.get("has_pmod")),
            has_vga=bool(cached.get("has_vga")),
            so_sha256=so_sha256_norm,
            mode=mode,
        )
    except Exception:
        return None


def _materialize_snapshot(
    snapshot_root: Path,
    effective_sources: dict[str, bytes],
    verilog_keys: list[str],
    vhdl_keys: list[str],
    xdc_bytes: bytes | None,
) -> tuple[list[Path], list[Path], list[Path], Path | None]:
    snapshot_root.mkdir(parents=True, exist_ok=True)
    inc_dirs: list[Path] = [snapshot_root]

    for rel, content in effective_sources.items():
        dest = snapshot_root / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(content)

    staged_verilog = [snapshot_root / k for k in verilog_keys]
    staged_vhdl = [snapshot_root / k for k in vhdl_keys]

    staged_xdc: Path | None = None
    if xdc_bytes is not None:
        staged_xdc = snapshot_root / "constraints.xdc"
        staged_xdc.write_bytes(xdc_bytes)

    return staged_verilog, staged_vhdl, inc_dirs, staged_xdc


def build_user_rtl(
    rtl_path: Path | str,
    build_dir: Path | str,
    *,
    top: str | None = None,
    xdc_path: Path | str | None = None,
    vhdl_std: str = "08",
    mode: str = "pl",
    rebuild: bool = False,
    cancel_check: Callable[[], None] | None = None,
) -> UserRtlResult:
    """Compile (or hit cache for) user Verilog/SV/VHDL RTL into a loadable .so."""
    if mode not in RTL_MODES:
        raise UserRtlError(f"[stage: input] unsupported --mode {mode!r} (expected pl or arm)")

    rtl = Path(rtl_path).resolve()
    build = Path(build_dir).resolve()
    xdc = Path(xdc_path).resolve() if xdc_path is not None else None
    if mode == "arm" and xdc is not None:
        raise UserRtlError("[stage: arm-ports] --xdc cannot be used with --mode arm")
    if xdc is not None and not xdc.is_file():
        raise UserRtlError(f"[stage: xdc-parse] {xdc}:1: file not found")

    if vhdl_std not in VHDL_STDS:
        raise UserRtlError(f"[stage: input] unsupported --vhdl-std {vhdl_std!r} (expected 08, 93, or 93c)")

    cache_root = build / "user-rtl-cache"
    exclude_dirs = {cache_root}
    search_root = rtl if rtl.is_dir() else rtl.parent
    if build != search_root and search_root in build.parents:
        exclude_dirs.add(build)
    verilog_files, vhdl_files = _discover_rtl_files(rtl, exclude_dirs=exclude_dirs)
    if vhdl_files and verilog_files:
        language = "mixed"
    elif vhdl_files:
        language = "vhdl"
    elif any(p.suffix.lower() == ".sv" for p in verilog_files):
        language = "systemverilog"
    else:
        language = "verilog"

    verilator, verilator_root = _find_verilator()
    cxx = _find_cxx()
    env = _clean_env(verilator_root)
    verilator_ver = _run([str(verilator), "--version"], stage="tool", env=env).stdout.splitlines()[0]
    ghdl_path: Path | None = None
    ghdl_ver = ""
    if vhdl_files:
        ghdl_path = _find_ghdl()
        ghdl_ver = _run([str(ghdl_path), "--version"], stage="tool", env=env).stdout.splitlines()[0]

    snapshot, verilog_keys, vhdl_keys, include_map, xdc_bytes = _snapshot_inputs(
        rtl, verilog_files, vhdl_files, xdc
    )
    effective_sources = _compute_effective_sources(snapshot, vhdl_keys, include_map)
    implicit_vhdl_stem = rtl.stem.lower() if (vhdl_files and not verilog_files and not top) else ""
    cache_key = _compute_cache_key(
        effective_sources,
        verilog_keys,
        vhdl_keys,
        include_map,
        top,
        implicit_vhdl_stem,
        xdc_bytes,
        vhdl_std,
        mode,
        verilator_ver,
        ghdl_ver,
    )
    cache_root.mkdir(parents=True, exist_ok=True)
    cache_dir = cache_root / cache_key
    final_manifest = cache_dir / "manifest.json"

    if not rebuild:
        hit = _try_load_cached(cache_key, cache_dir, final_manifest, mode)
        if hit is not None:
            return hit

    lock_path = cache_root / f".lock-{cache_key[:16]}"
    with lock_path.open("w", encoding="utf-8") as lock_fh:
        while True:
            if cancel_check is not None:
                cancel_check()
            try:
                fcntl.flock(lock_fh.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                time.sleep(0.05)
        try:
            if not rebuild:
                hit = _try_load_cached(cache_key, cache_dir, final_manifest, mode)
                if hit is not None:
                    return hit

            tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(4)}"
            tmp_dir.mkdir(parents=True, exist_ok=False)
            try:
                staged_verilog, staged_vhdl, inc_dirs, staged_xdc = _materialize_snapshot(
                    tmp_dir / "snapshot", effective_sources, verilog_keys, vhdl_keys, xdc_bytes
                )

                xdc_res = None
                if staged_xdc is not None:
                    try:
                        xdc_res = parse_xdc(staged_xdc)
                    except XdcParseError as exc:
                        assert xdc is not None
                        msg = str(exc).replace(str(staged_xdc), str(xdc))
                        raise UserRtlError(msg) from exc

                all_verilog = list(staged_verilog)
                ast_top = top
                if staged_vhdl:
                    assert ghdl_path is not None
                    synth_files, vhdl_selected_top = _ingest_vhdl(
                        ghdl_path,
                        staged_vhdl,
                        staged_verilog,
                        rtl,
                        top,
                        vhdl_std,
                        tmp_dir / "ghdl_work",
                        env,
                    )
                    all_verilog = [*synth_files, *all_verilog]
                    ast_top = vhdl_selected_top

                ast_json = tmp_dir / "ast.json"
                top_module, ports = _discover_ports_ast(
                    verilator,
                    all_verilog,
                    ast_top,
                    tmp_dir / "ast_mdir",
                    ast_json,
                    inc_dirs,
                    env,
                )

                arm_port_map: dict[str, RtlPort] | None = None
                if mode == "arm":
                    arm_port_map, bindings = _map_ports_arm(ports, top_module)
                    pmod_ssd_hint = None
                    has_pmod = False
                    has_vga = any(b.signal.startswith("vga_") for b in bindings)
                else:
                    if xdc_res is not None:
                        assert xdc is not None
                        bindings = _map_ports_with_xdc(ports, xdc_res.bindings, xdc)
                        pmod_ssd_hint = xdc_res.pmod_ssd_hint
                    else:
                        bindings = _map_ports_conventional(ports, top_module)
                        pmod_ssd_hint = None

                    has_pmod = any(b.signal == "pmod" for b in bindings)
                    has_vga = any(b.signal.startswith("vga_") for b in bindings)

                mdir = tmp_dir / "mdir"
                mdir.mkdir(parents=True, exist_ok=True)
                verilator_cc_cmd = [
                    str(verilator),
                    "--cc",
                    "--Mdir",
                    str(mdir),
                    "--prefix",
                    "Vvzlab_user",
                    "--top-module",
                    top_module,
                    "--assert",
                    "--threads",
                    "1",
                    "--x-assign",
                    "unique",
                    "--x-initial",
                    "unique",
                    "-Wall",
                    "-Wno-DECLFILENAME",
                    "-Wno-UNUSEDSIGNAL",
                    "-Wno-SYNCASYNCNET",
                    "-Wno-PINCONNECTEMPTY",
                    "-Wno-ASCRANGE",
                ]
                for inc in inc_dirs:
                    verilator_cc_cmd.append(f"-I{inc}")
                verilator_cc_cmd.extend(str(p) for p in all_verilog)
                _run(verilator_cc_cmd, stage="verilator-cc", env=env)

                exports_map = tmp_dir / "user_exports.map"
                fixture_cpp = tmp_dir / "user_fixture.cpp"
                if mode == "arm":
                    assert arm_port_map is not None
                    arm_exports = "vzlab_arm_model_entry_v1; vzlab_arm_model_ext_entry_v1;" if has_vga else "vzlab_arm_model_entry_v1;"
                    exports_map.write_text(
                        f"{{ global: {arm_exports} local: *; }};\n",
                        encoding="utf-8",
                    )
                    fixture_cpp.write_text(
                        _emit_arm_shim_cpp(ports, arm_port_map),
                        encoding="utf-8",
                    )
                else:
                    exports_map.write_text(
                        "{ global: vzlab_model_entry_v1; vzlab_model_ext_entry_v1; local: *; };\n",
                        encoding="utf-8",
                    )
                    fixture_cpp.write_text(
                        _emit_shim_cpp(top_module, ports, bindings, has_pmod, has_vga),
                        encoding="utf-8",
                    )

                common_flags = [
                    "-std=c++20",
                    "-O2",
                    "-fPIC",
                    "-fvisibility=hidden",
                    "-fvisibility-inlines-hidden",
                    "-DVM_COVERAGE=0",
                    "-DVM_SC=0",
                    "-DVM_TRACE=0",
                    "-DVM_TRACE_FST=0",
                    "-DVM_TRACE_SAIF=0",
                    "-DVM_TRACE_VCD=0",
                    "-DVL_USER_FATAL",
                    f"-I{ROOT / 'src'}",
                    "-isystem",
                    str(mdir),
                    "-isystem",
                    str(verilator_root / "include"),
                    "-isystem",
                    str(verilator_root / "include/vltstd"),
                ]

                obj_dir = tmp_dir / "obj"
                obj_dir.mkdir(parents=True, exist_ok=True)

                verilated_srcs = [
                    p
                    for p in sorted(mdir.glob("Vvzlab_user*.cpp"))
                    if p.name != "Vvzlab_user__ALL.cpp"
                ]
                verilated_srcs.extend(
                    [
                        verilator_root / "include/verilated.cpp",
                        verilator_root / "include/verilated_threads.cpp",
                    ]
                )

                compile_jobs: list[tuple[Path, Path, bool]] = [
                    (fixture_cpp, obj_dir / "user_fixture.o", True)
                ]
                for idx, src in enumerate(verilated_srcs):
                    compile_jobs.append((src, obj_dir / f"v_{idx}_{src.stem}.o", False))

                def _compile_one(job: tuple[Path, Path, bool]) -> None:
                    src, obj, strict = job
                    flags = [*common_flags]
                    if strict:
                        flags.extend(["-Wall", "-Wextra", "-Wpedantic", "-Werror"])
                    _run(
                        [str(cxx), *flags, "-c", str(src), "-o", str(obj)],
                        stage="cxx-compile",
                        env=env,
                    )

                with ThreadPoolExecutor(max_workers=min(4, len(compile_jobs))) as pool:
                    list(pool.map(_compile_one, compile_jobs))

                tmp_so = tmp_dir / "libvzlab_user_model.so"
                objs = [str(job[1]) for job in compile_jobs]
                _run(
                    [
                        str(cxx),
                        "-shared",
                        f"-Wl,--version-script={exports_map}",
                        *objs,
                        "-o",
                        str(tmp_so),
                    ],
                    stage="cxx-link",
                    env=env,
                )

                so_sha256 = _sha256_file(tmp_so)
                so_name = f"libvzlab_user_model.{so_sha256[:16]}.so"
                final_so = cache_dir / so_name
                result = UserRtlResult(
                    so_path=final_so,
                    manifest_path=final_manifest,
                    cache_key=cache_key,
                    cache_hit=False,
                    top_module=top_module,
                    language=language,
                    vhdl_std=vhdl_std,
                    bindings=bindings,
                    pmod_ssd_hint=pmod_ssd_hint,
                    has_pmod=has_pmod,
                    has_vga=has_vga,
                    so_sha256=so_sha256,
                    mode=mode,
                )

                manifest_payload = json.dumps(result.to_manifest_dict(), indent=2) + "\n"
                if not cache_dir.exists():
                    os.replace(tmp_so, tmp_dir / so_name)
                    (tmp_dir / "manifest.json").write_text(manifest_payload, encoding="utf-8")
                    os.replace(tmp_dir, cache_dir)
                else:
                    # Preserve existing inode mappings during --rebuild via content-addressed .so + manifest commit.
                    stage_so = cache_dir / f".{so_name}.tmp.{os.getpid()}"
                    stage_manifest = cache_dir / f".manifest.json.tmp.{os.getpid()}"
                    try:
                        shutil.copy2(tmp_so, stage_so)
                        os.replace(stage_so, final_so)
                        stage_manifest.write_text(manifest_payload, encoding="utf-8")
                        os.replace(stage_manifest, final_manifest)
                    finally:
                        stage_so.unlink(missing_ok=True)
                        stage_manifest.unlink(missing_ok=True)
                return result
            finally:
                if tmp_dir.exists():
                    shutil.rmtree(tmp_dir, ignore_errors=True)
        finally:
            fcntl.flock(lock_fh.fileno(), fcntl.LOCK_UN)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rtl", type=Path, required=True, help="Path to user RTL file or directory")
    parser.add_argument("--build", type=Path, required=True, help="Build directory for user-rtl-cache")
    parser.add_argument("--top", help="Top module/entity name")
    parser.add_argument("--xdc", type=Path, help="Optional ZedBoard Rev D.2 .xdc constraints file")
    parser.add_argument("--vhdl-std", choices=VHDL_STDS, default="08", help="VHDL standard (08|93|93c)")
    parser.add_argument("--mode", choices=RTL_MODES, default="pl", help="Target ABI mode (pl|arm)")
    parser.add_argument("--rebuild", action="store_true", help="Force cache bypass and rebuild")
    args = parser.parse_args(argv)
    try:
        res = build_user_rtl(
            args.rtl,
            args.build,
            top=args.top,
            xdc_path=args.xdc,
            vhdl_std=args.vhdl_std,
            mode=args.mode,
            rebuild=args.rebuild,
        )
    except UserRtlError as exc:
        print(str(exc), file=sys.stderr)
        return 1
    payload = res.to_manifest_dict()
    payload["cache_hit"] = res.cache_hit
    print(json.dumps(payload, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
