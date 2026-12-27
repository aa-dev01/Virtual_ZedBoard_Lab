#!/usr/bin/env python3
"""Compile custom Verilog / SystemVerilog / VHDL user RTL into a VZLAB model DSO."""
from __future__ import annotations

import argparse
from collections.abc import Callable
from concurrent.futures import ThreadPoolExecutor
from dataclasses import asdict, dataclass, replace
import hashlib
import json
import os
from pathlib import Path, PureWindowsPath
import re
import secrets
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
for _p in (str(ROOT), str(ROOT / "tools")):
    if _p not in sys.path:
        sys.path.insert(0, _p)

from tools._build_common import (  # noqa: E402
    clean_env as _base_clean_env,
    file_lock,
    host_arch_fingerprint,
    is_ccache_wrapper as _is_ccache_wrapper,
    is_safe_cache_filename as _is_safe_cache_filename,
    probe_tool_version,
    publish_cache_dir,
    run_bounded,
    sha256_bytes as _sha256_bytes,
    sha256_file as _sha256_file,
    verify_cached_file,
    write_atomic as _write_atomic,
)
from tools.vivado_xpr import VivadoProject, open_vivado_project  # noqa: E402
from tools.zedboard_xdc import XdcBinding, XdcParseError, parse_xdc  # noqa: E402

SUPPORTED_VERILOG_EXTS = {".v", ".sv"}
SUPPORTED_VHDL_EXTS = {".vhd", ".vhdl"}
SUPPORTED_EXTS = SUPPORTED_VERILOG_EXTS | SUPPORTED_VHDL_EXTS
VHDL_STDS = ("08", "93", "93c")
RTL_MODES = ("pl", "arm")

_ACTIVE_LOW_RESETS = {"reset_n", "rst_n", "aresetn", "nreset", "nrst"}
_ACTIVE_HIGH_RESETS = {"reset", "rst", "areset"}
_RESET_NAMES = _ACTIVE_LOW_RESETS | _ACTIVE_HIGH_RESETS
_TOP_IDENT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")

BINDINGS_TSV_NAME = "bindings.tsv"
BINDINGS_TSV_HEADER = "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted"
_UNBOUND_PREFIX = "Unbound (held low): "
_NONE_UNBOUND = "(none)"
_DEAD_CLOCK_PREFIX = "WARNING: probable dead clock: "
_CLOCK_PORT = re.compile(r"(?:i_)?(?:g|sys_?|fpga_?|board_?)?(?:clk|clock)(?:_?(?:i|in|100|100_?mhz))?", re.I)
_MAX_UNBOUND_NOTES = 64

VERILATOR_LINT = [
    "-Wno-fatal", "-Werror-MULTIDRIVEN", "-Wwarn-MULTIDRIVENPROC", "-Werror-MULTIDRIVENPROC",
    "-Wno-DECLFILENAME", "-Wno-UNUSEDSIGNAL", "-Wno-SYNCASYNCNET", "-Wno-PINCONNECTEMPTY", "-Wno-ASCRANGE",
]

_V_LEX_RE = re.compile(r'//[^\n]*|/\*[\s\S]*?(?:\*/|\Z)|"(?:\\[\s\S]|[^"\\\n])*(?:"|\n|\Z)')
_V_INC_SCAN_RE = re.compile(
    r'//[^\n]*|/\*[\s\S]*?(?:\*/|\Z)|"(?:\\[\s\S]|[^"\\\n])*(?:"|\n|\Z)|\\\S+|`([A-Za-z_][A-Za-z0-9_$]*)'
)
_VHDL_STRIP_RE = re.compile(r"--[^\n]*|'.'|\"(?:\"\"|[^\"\n])*(?:\"|\Z)")
_C_BRACE_RE = re.compile(r'//[^\n]*|/\*[\s\S]*?(?:\*/|\Z)|"(?:\\[\s\S]|[^"\\])*"|\'(?:\\[\s\S]|[^\'\\])*\'|[{}]')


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

    def source_index(self, offset: int) -> int:
        return self.right + offset if self.left >= self.right else self.right - offset

    def bit_offset(self, bit_index: int | None, context_msg: str) -> int:
        if not self.is_vector:
            if bit_index is not None and bit_index != 0:
                raise UserRtlError(f"{context_msg}: scalar port '{self.orig_name}' does not support bit index [{bit_index}]")
            return 0
        if bit_index is None:
            if self.width == 1:
                return 0
            raise UserRtlError(f"{context_msg}: vector port '{self.orig_name}[{self.left}:{self.right}]' requires an explicit bit index")
        lo, hi = min(self.left, self.right), max(self.left, self.right)
        if not (lo <= bit_index <= hi):
            raise UserRtlError(f"{context_msg}: bit index {bit_index} out of range for '{self.orig_name}[{self.left}:{self.right}]'")
        return (bit_index - self.right) if self.left >= self.right else (self.right - bit_index)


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
    source_bit: int | None = None
    range_direction: str | None = None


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
    batch_tier: str | None = None
    bindings_tsv_path: Path | None = None
    binding_report: str = ""

    def to_manifest_dict(self) -> dict[str, object]:
        return {
            "schema": 1, "mode": self.mode, "cache_key": self.cache_key,
            "so_name": self.so_path.name, "so_sha256": self.so_sha256, "so_path": str(self.so_path),
            "top_module": self.top_module, "language": self.language, "vhdl_std": self.vhdl_std,
            "bindings": [asdict(b) for b in self.bindings], "binding_report": self.binding_report,
            "pmod_ssd_hint": self.pmod_ssd_hint, "has_pmod": self.has_pmod, "has_vga": self.has_vga,
            "batch_tier": self.batch_tier,
            "bindings_tsv": str(self.bindings_tsv_path) if self.bindings_tsv_path else None,
        }


def _source_bindings(ports: list[RtlPort], bindings: list[PinBinding]) -> list[PinBinding]:
    by_name = {p.cxx_name: p for p in ports}
    return [
        replace(
            b,
            source_bit=by_name[b.port_cxx].source_index(b.port_bit),
            range_direction=(("to" if by_name[b.port_cxx].left < by_name[b.port_cxx].right else "downto")
                             if by_name[b.port_cxx].is_vector else None),
        )
        for b in bindings
    ]


def _binding_report(ports: list[RtlPort], bindings: list[PinBinding], ignored_clocks: int) -> str:
    pins = {(b.port_cxx, b.port_bit): b for b in bindings}
    driven, unbound, clocks = [], [], []
    has_clock = any(b.signal == "clk" for b in bindings)
    for port in (p for p in ports if p.direction == "INPUT"):
        for offset in range(port.width):
            name = port.orig_name + (f"[{port.source_index(offset)}]" if port.is_vector else "")
            pin = pins.get((port.cxx_name, offset))
            if pin:
                src = pin.ball or ("Y9" if pin.signal == "clk" else f"{pin.signal}[{pin.index}]")
                driven.append(f"{name}<-{src}" + (" (inverted)" if pin.inverted else ""))
            else:
                unbound.append(name)
            looks_clk = re.match(r"(?:g?clk|clock)", port.orig_name, re.I) or (
                not has_clock and port.width == 1 and re.search(r"clk|clock", port.orig_name, re.I)
            )
            if looks_clk and (not pin or pin.signal != "clk"):
                clocks.append(name)
    lines = [
        "RTL inputs (fixed 100 MHz clock on Y9)",
        "Driven: " + (", ".join(driven) or "none"),
        _UNBOUND_PREFIX + (", ".join(unbound) or _NONE_UNBOUND),
    ]
    if clocks:
        lines.append(_DEAD_CLOCK_PREFIX + ", ".join(clocks) + " not bound to Y9")
    if ignored_clocks:
        lines.append(f"Ignored {ignored_clocks} XDC create_clock directive(s). Simulation clock is fixed at 100 MHz.")
    return "\n".join(lines)


def _tsv_field(value: object) -> str:
    return re.sub(r"[\t\r\n\x00]", " ", str(value)).strip() or "-"


def render_bindings_tsv(bindings: list[PinBinding], top_module: str, report: str = "") -> str:
    """Pin bindings as the bench3d `--rtl-bindings` TSV (sanitized; `ball` is `-` when unbound)."""
    lines = [f"# vzlab-rtl-bindings v1 top={_tsv_field(top_module)}", BINDINGS_TSV_HEADER]
    ranges = {b.port_orig: b.range_direction for b in bindings if b.range_direction}
    lines.extend(f"# range\t{_tsv_field(name)}\t{direction}" for name, direction in ranges.items())
    for line in report.splitlines():
        if line.startswith(_UNBOUND_PREFIX) and line != _UNBOUND_PREFIX + _NONE_UNBOUND:
            names = line[len(_UNBOUND_PREFIX):].split(", ")
            lines.extend(f"# unbound\t{_tsv_field(name)}" for name in names[:_MAX_UNBOUND_NOTES])
        elif line.startswith(_DEAD_CLOCK_PREFIX):
            names = line[len(_DEAD_CLOCK_PREFIX):].removesuffix(" not bound to Y9").split(", ")
            lines.append(f"# deadclock\t{_tsv_field(names[0])}")
    for b in bindings:
        lines.append("\t".join((
            _tsv_field(b.ball or "-"), _tsv_field(b.signal), str(int(b.index)), _tsv_field(b.port_orig),
            str(int(b.source_bit if b.source_bit is not None else b.port_bit)), _tsv_field(b.direction),
            "1" if b.inverted else "0",
        )))
    return "\n".join(lines) + "\n"


def _ensure_bindings_tsv(cache_dir: Path, payload: str) -> Path | None:
    path, encoded = cache_dir / BINDINGS_TSV_NAME, payload.encode("utf-8")
    try:
        if not os.path.islink(path) and path.is_file():
            with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC), "rb") as fh:
                if fh.read(len(encoded) + 1) == encoded:
                    return path
        _write_atomic(path, encoded, mode=0o644)
        return path
    except OSError:
        return None


def _clean_env(verilator_root: Path | None = None) -> dict[str, str]:
    return _base_clean_env({"VERILATOR_ROOT": str(verilator_root)} if verilator_root is not None else None)


def _find_verilator() -> tuple[Path, Path]:
    pinned = ROOT / ".deps/install/verilator/bin/verilator"
    vroot = ROOT / ".deps/install/verilator/share/verilator"
    if pinned.is_file() and os.access(pinned, os.X_OK) and vroot.is_dir():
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
    env_path = _clean_env()["PATH"]
    cands = [Path(f) for n in ("c++", "g++", "clang++") if (f := shutil.which(n, path=env_path))]
    cands.extend(Path(f"/usr/bin/{n}") for n in ("c++", "g++", "clang++"))
    for p in cands:
        if p.is_file() and os.access(p, os.X_OK) and not _is_ccache_wrapper(p):
            return p
    raise UserRtlError("[stage: tool] non-ccache C++20 compiler not found")


def _run(
    cmd: list[str], stage: str, env: dict[str, str], cwd: Path | None = None, timeout: float = 120,
    *, cancel_check: Callable[[], None] | None = None, stdout_path: Path | None = None,
) -> subprocess.CompletedProcess[str]:
    """Drain pipes non-blockingly with bounded 16 KiB head+tail capture and strict process-group teardown."""
    if os.environ.get("VZLAB_PROGRESS") == "1":
        print(f"VZLAB_PROGRESS {stage}", flush=True)
    try:
        rc, stdout, stderr, timed_out = run_bounded(
            cmd, env=env, cwd=cwd, timeout=timeout, cancel_check=cancel_check,
            stdout_path=stdout_path, head_tail_half=8192,
        )
    except OSError as exc:
        raise UserRtlError(f"[stage: {stage}] failed to run {cmd[0]}: {exc}") from exc
    if timed_out:
        raise UserRtlError(f"[stage: {stage}] command timed out after {timeout}s: {cmd[0]}")
    if rc:
        detail = (stderr or stdout or f"exit status {rc}").strip()
        if len(detail) > 6000:
            detail = f"{detail[:4500]}\n[...]\n{detail[-1200:]}"
        raise UserRtlError(f"[stage: {stage}] {detail}")
    return subprocess.CompletedProcess(cmd, rc, stdout, stderr)


def _user_paths(text: str, snapshot_root: Path, base_dir: Path | None) -> str:
    text = text.replace(f"{snapshot_root}/src/", f"{base_dir}/" if base_dir else "")
    text = text.replace(f"{snapshot_root}/cwd/", f"{Path.cwd().resolve()}/")
    text = re.sub(re.escape(str(snapshot_root)) + r"/ext/[0-9a-f]{12}/", "", text)
    skip = ("description see https://verilator", "verilator lint_off", "... See the manual at", "%Error: Exiting due to")
    return "\n".join(re.sub(r"^\s+: \.\.\. ", "    ", l).rstrip() for l in text.splitlines() if not any(n in l for n in skip))


def _design_notes(stderr: str, limit: int = 12) -> list[str]:
    notes: list[str] = []
    for m in re.finditer(r"^%Warning-(\w+): (.+?):(\d+):\d+: (.+)$", stderr, re.M):
        note = f"{m[2]}:{m[3]}: {m[4]} [{m[1]}]"
        if note not in notes:
            notes.append(note)
    return [*notes[:limit], f"... and {len(notes) - limit} more"] if len(notes) > limit else notes


def _discover_rtl_files(rtl_path: Path, exclude_dirs: set[Path] | None = None) -> tuple[list[Path], list[Path]]:
    if not rtl_path.exists():
        raise UserRtlError(f"[stage: input] RTL path does not exist: {rtl_path}")
    if rtl_path.is_file():
        ext = rtl_path.suffix.lower()
        if ext not in SUPPORTED_EXTS:
            raise UserRtlError(f"[stage: input] unsupported RTL file extension {ext!r} for {rtl_path} (expected one of {sorted(SUPPORTED_EXTS)})")
        return ([], [rtl_path]) if ext in SUPPORTED_VHDL_EXTS else ([rtl_path], [])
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
        raise UserRtlError(f"[stage: input] no Verilog/SystemVerilog/VHDL files found under {rtl_path}")
    return verilog_files, vhdl_files


def _strip_verilog_comments(text: str) -> str:
    """Strip // and /* ... */ comments while respecting string literals."""
    def _repl(m: re.Match[str]) -> str:
        tok = m.group(0)
        if tok.startswith("//"):
            return ""
        nl = "\n" * tok.count("\n")
        return f" {nl} " if tok.startswith('"') else nl
    return _V_LEX_RE.sub(_repl, text)


def _find_verilog_includes(text: str, source_path: Path) -> list[tuple[int, int, str]]:
    """Locate literal quoted `include directives outside comments and string literals."""
    spans: list[tuple[int, int, str]] = []
    pos, n = 0, len(text)
    while m := _V_INC_SCAN_RE.search(text, pos):
        pos = m.end()
        if m.group(1) != "include":
            continue
        p = pos
        while p < n and text[p] in (" ", "\t"):
            p += 1
        if p < n and text[p] == '"':
            q, nl = text.find('"', p + 1), text.find("\n", p + 1)
            if q != -1 and (nl == -1 or q < nl):
                inc = text[p + 1 : q]
                if not inc:
                    raise UserRtlError(f'[stage: verilog-include] {source_path}: empty `include path is unsupported; use literal quoted `include "path"')
                spans.append((m.start(), q + 1, inc))
                pos = q + 1
                continue
        raise UserRtlError(f'[stage: verilog-include] {source_path}: macro-named or angle-bracket `include directive is unsupported; use literal quoted `include "path"')
    return spans


def _rewrite_verilog_includes(
    text: str, file_includes: dict[str, str], source_path: Path, spans: list[tuple[int, int, str]] | None = None,
) -> str:
    spans = _find_verilog_includes(text, source_path) if spans is None else spans
    if not spans:
        return text
    parts: list[str] = []
    pos = 0
    for start, end, inc in spans:
        key = file_includes.get(inc)
        parts.extend((text[pos:start], text[start:end] if key is None else f'`include "{key}"'))
        pos = end
    parts.append(text[pos:])
    return "".join(parts)


def _snapshot_inputs(
    rtl_path: Path, verilog_files: list[Path], vhdl_files: list[Path], xdc_path: Path | None,
    project: VivadoProject | None = None,
) -> tuple[dict[str, bytes], list[str], list[str], dict[str, dict[str, str]], dict[str, list[tuple[int, int, str]]], bytes | None]:
    """Read HDL sources, resolved Verilog includes (scanned once), and optional XDC into memory."""
    base_dir = (rtl_path if rtl_path.is_dir() else rtl_path.parent).resolve()
    cwd = Path.cwd().resolve()
    archive = project.archive_root.resolve() if (project and project.archive_root) else None
    allowed_roots = (archive,) if archive else (base_dir, cwd)
    headers = [p for p in verilog_files if p.suffix.lower() in {".vh", ".svh"}]
    snap: dict[str, bytes] = {}
    verilog_keys: list[str] = []
    vhdl_keys: list[str] = []
    include_map: dict[str, dict[str, str]] = {}
    include_spans: dict[str, list[tuple[int, int, str]]] = {}
    visited: set[Path] = set()

    def _read_bytes(p: Path) -> bytes:
        try:
            return p.read_bytes()
        except OSError as exc:
            raise UserRtlError(f"[stage: input] cannot read {p}: {exc}") from exc

    def _key_for(p: Path) -> str:
        if archive:
            return f"src/{p.relative_to(archive).as_posix()}"
        if p.is_relative_to(base_dir):
            return f"src/{p.relative_to(base_dir).as_posix()}"
        if p.is_relative_to(cwd):
            return f"cwd/{p.relative_to(cwd).as_posix()}"
        return f"ext/{hashlib.sha256(str(p).encode('utf-8')).hexdigest()[:12]}/{p.name}"

    def _scan_includes(source_path: Path, source_key: str, raw_bytes: bytes) -> None:
        spans = _find_verilog_includes(raw_bytes.decode("utf-8", errors="surrogateescape"), source_path)
        if spans:
            include_spans[source_key] = spans
        per_file = include_map.setdefault(source_key, {})
        for _, _, inc_name in spans:
            rel = Path(inc_name.replace("\\", "/"))
            if rel.is_absolute() or PureWindowsPath(inc_name).drive or "\x00" in inc_name:
                if archive:
                    raise UserRtlError(f"unsafe archive include: {inc_name}")
                raise UserRtlError(f"[stage: verilog-include] {source_path}: unsafe absolute include path: {inc_name!r}")

            cands = [source_path.parent / rel, base_dir / rel, *(h.parent / rel for h in headers), (archive or cwd) / rel]
            resolved: Path | None = None
            escaped_hit = False
            for cand in cands:
                rcand = cand.resolve()
                contained = any(rcand.is_relative_to(r) for r in allowed_roots)
                if rcand.is_file():
                    if contained:
                        resolved = rcand
                        break
                    escaped_hit = True
            if resolved is None:
                direct_ok = any((source_path.parent / rel).resolve().is_relative_to(r) for r in allowed_roots)
                if archive and not direct_ok:
                    raise UserRtlError(f"unsafe archive include: {inc_name}")
                if not archive and (escaped_hit or (".." in rel.parts and not direct_ok)):
                    raise UserRtlError(f"[stage: verilog-include] {source_path}: include path escapes project root: {inc_name!r}")
                continue

            inc_key = _key_for(resolved)
            per_file[inc_name] = inc_key
            if resolved not in visited:
                visited.add(resolved)
                inc_bytes = _read_bytes(resolved)
                snap.setdefault(inc_key, inc_bytes)
                _scan_includes(resolved, inc_key, inc_bytes)

    for vp in verilog_files:
        raw, key = _read_bytes(vp), _key_for(vp)
        snap[key] = raw
        if vp not in headers:
            verilog_keys.append(key)
        _scan_includes(vp, key, raw)
    for hp in vhdl_files:
        key = _key_for(hp)
        snap[key] = _read_bytes(hp)
        vhdl_keys.append(key)

    xdc_bytes: bytes | None = None
    if xdc_path is not None:
        try:
            xdc_bytes = xdc_path.read_bytes()
        except OSError as exc:
            raise UserRtlError(f"[stage: xdc-parse] {xdc_path}:1: cannot read file: {exc}") from exc
    return snap, verilog_keys, vhdl_keys, include_map, include_spans, xdc_bytes


def _compute_effective_sources(
    snapshot: dict[str, bytes], vhdl_keys: list[str], include_map: dict[str, dict[str, str]],
    include_spans: dict[str, list[tuple[int, int, str]]] | None = None,
) -> dict[str, bytes]:
    """Compute rewritten source bytes after Verilog `include path resolution."""
    vhdl_set = set(vhdl_keys)
    effective: dict[str, bytes] = {}
    for rel, raw in snapshot.items():
        if (file_inc := include_map.get(rel)) and rel not in vhdl_set:
            text = raw.decode("utf-8", errors="surrogateescape")
            spans = include_spans.get(rel) if include_spans is not None else None
            effective[rel] = _rewrite_verilog_includes(text, file_inc, Path(rel), spans=spans).encode("utf-8", errors="surrogateescape")
        else:
            effective[rel] = raw
    return effective


def _strip_vhdl_comments(text: str) -> str:
    return _VHDL_STRIP_RE.sub(lambda m: " " * len(m.group(0)), text)


_VHDL_ENTITY_RE = re.compile(r"\bentity\s+([A-Za-z][A-Za-z0-9_]*)\s+is\b", re.I)
_VHDL_STD_LIBRARIES = frozenset({"ieee", "std", "work"})
_VHDL_LIB_CLAUSE_RE = re.compile(r"\blibrary\s+([A-Za-z][A-Za-z0-9_]*(?:\s*,\s*[A-Za-z][A-Za-z0-9_]*)*)\s*;", re.I)
_VHDL_STD_FLAGS = {"08": ["--std=08"], "93": ["--std=93"], "93c": ["--std=93c", "-fsynopsys", "-frelaxed-rules", "-fexplicit"]}


def _discover_vhdl_entities(vhdl_files: list[Path], stripped_cache: dict[Path, str]) -> list[str]:
    entities, seen = [], set()
    for p in vhdl_files:
        for m in _VHDL_ENTITY_RE.finditer(stripped_cache[p]):
            if m[1].lower() not in seen:
                seen.add(m[1].lower())
                entities.append(m[1])
    return entities


def _find_root_vhdl_entities(vhdl_files: list[Path], entities: list[str], stripped_cache: dict[Path, str]) -> list[str]:
    if len(entities) <= 1:
        return entities
    all_text = "\n".join(stripped_cache[p] for p in vhdl_files)
    instantiated = {
        ent.lower() for ent in entities
        if re.search(rf"\bentity\s+\w+\.{re.escape(ent)}\b", all_text, re.I) or re.search(
            rf"(?<!\bsignal\s)(?<!\bvariable\s)(?<!\bconstant\s)(?<!\bsubtype\s)(?<!\btype\s)(?<!\balias\s)"
            rf"\b(?!signal\b|variable\b|constant\b|shared\b|file\b|alias\b|type\b|subtype\b|attribute\b|generic\b|port\b)"
            rf"\w+\s*:\s*(?:component\s+)?{re.escape(ent)}\s+(?:generic|port)\s+map\b",
            all_text, re.I,
        )
    }
    return [e for e in entities if e.lower() not in instantiated] or entities


def _sanitize_unused_vhdl_libraries(vhdl_files: list[Path]) -> dict[Path, str]:
    """Read & strip all VHDL files ONCE, commenting out unused non-standard libraries on staged copies."""
    if not vhdl_files:
        return {}
    raw_map = {p: p.read_text(encoding="utf-8", errors="replace") for p in vhdl_files}
    masked_map = {p: _strip_vhdl_comments(raw) for p, raw in raw_map.items()}
    all_cleaned = "\n".join(masked_map[p] for p in vhdl_files)

    def _is_used(lib: str) -> bool:
        return lib.lower() in _VHDL_STD_LIBRARIES or bool(
            re.search(rf"\b{re.escape(lib)}\s*\.\s*(?:[A-Za-z][A-Za-z0-9_]*|\\[^\\\n]+\\)", all_cleaned, re.I)
        )

    for path in vhdl_files:
        raw, masked = raw_map[path], masked_map[path]
        out_parts, pos, changed = [], 0, False
        for m in _VHDL_LIB_CLAUSE_RE.finditer(masked):
            start, end = m.span()
            libs = [t.strip() for t in m.group(1).split(",") if t.strip()]
            kept, omitted = [l for l in libs if _is_used(l)], [l for l in libs if not _is_used(l)]
            if not omitted:
                continue
            changed = True
            out_parts.append(raw[pos:start])
            nl_count = raw[start:end].count("\n")
            nl_pos = raw.find("\n", end)
            has_trailing = bool(masked[end : len(raw) if nl_pos == -1 else nl_pos].strip())
            if has_trailing:
                repl = (f"library {', '.join(kept)};" if kept else (" " if nl_count == 0 else "")) + ("\n" * nl_count)
            else:
                prefix = f"library {', '.join(kept)}; " if kept else ""
                repl = f"{prefix}-- [vzlab] omitted unused library {', '.join(omitted)}" + ("" if kept else ";")
                repl += "\n-- [vzlab] omitted unused library (continued)" * nl_count
            out_parts.append(repl)
            pos = end
        if changed:
            new_text = "".join((*out_parts, raw[pos:]))
            path.write_text(new_text, encoding="utf-8")
            masked_map[path] = _strip_vhdl_comments(new_text)
    return masked_map


def _ingest_vhdl(
    ghdl: Path, vhdl_files: list[Path], verilog_files: list[Path], rtl_path: Path, top: str | None,
    vhdl_std: str, work_dir: Path, env: dict[str, str], cancel_check: Callable[[], None] | None = None,
    libraries: list[str] | None = None, top_lib: str | None = None,
) -> tuple[list[Path], str | None, str | None, dict[Path, str]]:
    """Import VHDL in dependency-agnostic order, elaborate, and synthesize to Verilog."""
    work_dir.mkdir(parents=True, exist_ok=True)
    stripped_cache = _sanitize_unused_vhdl_libraries(vhdl_files)
    if vhdl_std not in _VHDL_STD_FLAGS:
        raise UserRtlError(f"[stage: input] unsupported VHDL standard {vhdl_std!r} (expected 08, 93, or 93c)")
    flags = [*_VHDL_STD_FLAGS[vhdl_std], "--workdir=.", "-P."]

    groups: dict[str, list[Path]] = {}
    for file, lib in zip(vhdl_files, libraries or ["work"] * len(vhdl_files), strict=True):
        groups.setdefault(lib, []).append(file)
    aliases = {f: f"vzlab_src_{idx}.vhd" for idx, f in enumerate(vhdl_files)}
    for f, alias in aliases.items():
        (work_dir / alias).symlink_to(f.resolve())

    def run_ghdl(args: list[str], stage: str, stdout_path: Path | None = None) -> None:
        try:
            _run([str(ghdl), *args], stage=stage, env=env, cwd=work_dir, cancel_check=cancel_check, stdout_path=stdout_path)
        except UserRtlError as exc:
            raise UserRtlError(re.sub(r"vzlab_src_(\d+)\.vhd", lambda m: str(vhdl_files[int(m[1])]), str(exc))) from exc

    entity_libs: dict[str, list[str]] = {}
    for lib, files in groups.items():
        run_ghdl(["-i", *flags, f"--work={lib}", *(aliases[f] for f in files)], "ghdl-analyze")
        for entity in _discover_vhdl_entities(files, stripped_cache):
            entity_libs.setdefault(entity.lower(), []).append(lib)

    def unit_library(unit: str) -> str:
        cands = entity_libs.get(unit.lower(), ["work"])
        if top_lib and (not top or unit.lower() == top.lower()):
            return next((lib for lib in cands if lib.lower() == top_lib.lower()), cands[-1])
        return cands[-1]

    def synth_unit(unit: str, out_name: str) -> Path:
        uflags = [*flags, f"--work={unit_library(unit)}"]
        run_ghdl(["-m", *uflags, unit], "ghdl-analyze")
        out = work_dir / out_name
        run_ghdl(["--synth", *uflags, "--out=verilog", unit], "ghdl-synth", out)
        return out

    entities = _discover_vhdl_entities(vhdl_files, stripped_cache)
    if not verilog_files:
        vhdl_top = top
        if not vhdl_top:
            if not entities:
                raise UserRtlError("[stage: ghdl-synth] no VHDL entity declaration found in input sources")
            stem_matches = [e for e in entities if e.lower() == rtl_path.stem.lower()]
            if len(entities) == 1:
                vhdl_top = entities[0]
            elif len(stem_matches) == 1:
                vhdl_top = stem_matches[0]
            else:
                raise UserRtlError(f"[stage: ghdl-synth] multiple VHDL entities discovered ({', '.join(entities)}); specify --top")
        return [synth_unit(vhdl_top, "ghdl_synth.v")], vhdl_top, unit_library(vhdl_top), stripped_cache

    if not entities:
        raise UserRtlError("[stage: ghdl-synth] no VHDL entity declaration found in mixed RTL sources")
    matched = next((e for e in entities if top and e.lower() == top.lower()), None)
    if matched is not None:
        units, verilator_top = [matched], matched
    else:
        vtext = "\n".join(_strip_verilog_comments(p.read_text(encoding="utf-8", errors="replace")) for p in verilog_files)
        referenced = [e for e in entities if re.search(rf"\b{re.escape(e)}\s*(?:#\s*\([^;]*\))?\s*\w+\s*\(", vtext, re.I)]
        units, verilator_top = referenced or _find_root_vhdl_entities(vhdl_files, entities, stripped_cache), top
    return [synth_unit(u, f"ghdl_synth_{i}.v") for i, u in enumerate(units)], verilator_top, (unit_library(matched) if matched else None), stripped_cache


def _restore_vhdl_ranges(
    files: list[Path], libraries: list[str], top_lib: str, top: str, ports: list[RtlPort], stripped_cache: dict[Path, str],
) -> list[RtlPort]:
    ent_re = re.compile(rf"\bentity\s+{re.escape(top)}\s+is\b(.*?)\bend\b", re.I | re.S)
    decl_re = re.compile(
        r"\b(\w+(?:\s*,\s*\w+)*)\s*:\s*(?:(?:in|out|inout|buffer)\s+)?"
        r"(?:std_(?:u)?logic_vector|bit_vector|signed|unsigned)\s*\(\s*(\d+)\s+(?:to|downto)\s+(\d+)\s*\)",
        re.I,
    )
    for path, lib in zip(files, libraries, strict=True):
        if lib.lower() == top_lib.lower() and (m := ent_re.search(stripped_cache[path])):
            bounds = {n.strip().lower(): (int(l), int(r)) for ns, l, r in decl_re.findall(m[1]) for n in ns.split(",")}
            return [
                replace(p, left=lim[0], right=lim[1], is_vector=True)
                if (lim := bounds.get(p.orig_name.lower())) and abs(lim[0] - lim[1]) + 1 == p.width else p
                for p in ports
            ]
    return ports


# ---------------------------------------------------------------------------
# Verilator AST port discovery & pin mapping
# ---------------------------------------------------------------------------
def _const_int(node: dict[str, object]) -> int | None:
    if node.get("type") != "CONST":
        return None
    name = str(node.get("name", "")).strip()
    if m := re.match(r"^(?:(\d+))?'s?h([0-9a-fA-F_]+)$", name):
        val = int(m[2].replace("_", ""), 16)
        if m[1] and (w := int(m[1])) > 0 and (val & (1 << (w - 1))):
            val -= 1 << w
        return val
    return int(name) if name.lstrip("-").isdigit() else None


def _extract_node_range(node: dict[str, object]) -> tuple[int, int] | None:
    if isinstance(rng := node.get("range"), str) and ":" in rng:
        try:
            ls, rs = rng.split(":", 1)
            return int(ls.strip()), int(rs.strip())
        except ValueError:
            pass
    if isinstance(rp := node.get("rangep"), list) and rp and isinstance(rp[0], dict):
        ln, rn = rp[0].get("leftp"), rp[0].get("rightp")
        if isinstance(ln, list) and ln and isinstance(rn, list) and rn:
            lv, rv = _const_int(ln[0]), _const_int(rn[0])
            if lv is not None and rv is not None:
                return lv, rv
    return None


def _resolve_dtype(addr: str, dtype_map: dict[str, dict[str, object]], seen: set[str] | None = None) -> tuple[int, int, int, bool]:
    seen = set() if seen is None else seen
    if addr in seen or addr not in dtype_map:
        return 1, 0, 0, False
    seen.add(addr)
    node = dtype_map[addr]
    ntype = str(node.get("type", ""))
    if ntype in ("UNPACKARRAYDTYPE", "NODEARRAYDTYPE"):
        raise UserRtlError(f"[stage: verilator-ast] unpacked array port type '{ntype}' is not supported at top-level")
    if ntype in ("STRUCTDTYPE", "UNIONDTYPE"):
        raise UserRtlError("[stage: verilator-ast] packed/unpacked struct or union port types are not supported; top-level board ports must be scalar or 1D packed vectors")
    if ntype == "PACKARRAYDTYPE":
        sub = str(node.get("subDTypep") or node.get("refDTypep") or "")
        if sub and sub not in (addr, "UNLINKED") and _resolve_dtype(sub, dtype_map, set(seen))[3]:
            raise UserRtlError("[stage: verilator-ast] multi-dimensional packed array port is not supported; top-level board ports must be scalar or 1D packed vectors")
    if ntype in ("BASICDTYPE", "PACKARRAYDTYPE"):
        if (rng := _extract_node_range(node)) is not None:
            return abs(rng[0] - rng[1]) + 1, rng[0], rng[1], True
        return 1, 0, 0, False
    sub = str(node.get("subDTypep") or node.get("refDTypep") or node.get("dtypep") or "")
    return _resolve_dtype(sub, dtype_map, seen) if (sub and sub not in (addr, "UNLINKED")) else (1, 0, 0, False)


def _discover_ports_ast(
    verilator: Path, verilog_files: list[Path], top: str | None, ast_mdir: Path, ast_json: Path,
    include_dirs: list[Path], env: dict[str, str], cancel_check: Callable[[], None] | None = None,
) -> tuple[str, list[RtlPort]]:
    ast_mdir.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(verilator), "--json-only", "--Mdir", str(ast_mdir), "--json-only-output", str(ast_json),
        *VERILATOR_LINT, *(f"-I{inc}" for inc in include_dirs), *(["--top-module", top] if top else []),
        *(str(p) for p in verilog_files),
    ]
    _run(cmd, stage="verilator-ast", cwd=ast_mdir, env=env, cancel_check=cancel_check)

    data = json.loads(ast_json.read_text(encoding="utf-8"))
    dtype_map = {
        str(t["addr"]): t
        for misc in data.get("miscsp", []) if misc.get("type") == "TYPETABLE"
        for t in misc.get("typesp", []) if "addr" in t
    }
    modules = [m for m in data.get("modulesp", []) if m.get("type") == "MODULE"]
    selected = None
    if top:
        selected = next((m for m in modules if top in (m.get("name"), m.get("origName"))), None) or next(
            (m for m in modules if top.lower() in (str(m.get("name", "")).lower(), str(m.get("origName", "")).lower())), None
        )
    if selected is None:
        top_level = [m for m in modules if m.get("level") == 1]
        if len(top_level) == 1:
            selected = top_level[0]
        elif len(top_level) > 1:
            raise UserRtlError(f"[stage: verilator-ast] multiple top-level modules found ({', '.join(str(m.get('name')) for m in top_level)}); specify --top")
    if selected is None:
        raise UserRtlError("[stage: verilator-ast] could not identify top-level module in AST")

    ports: list[RtlPort] = []
    for stmt in selected.get("stmtsp", []):
        if stmt.get("type") != "VAR" or not (stmt.get("isPrimaryIO") or stmt.get("varType") == "PORT"):
            continue
        cxx_name, orig_name = str(stmt["name"]), str(stmt.get("origName") or stmt["name"])
        direction = str(stmt.get("direction", "")).upper()
        if direction == "INOUT":
            raise UserRtlError(f"[stage: verilator-ast] port '{orig_name}' has direction 'inout'; Virtual ZedBoard Lab models directional pmod_in/pmod_out/pmod_oe signals rather than Verilog inout ports")
        if direction not in ("INPUT", "OUTPUT"):
            raise UserRtlError(f"[stage: verilator-ast] port '{orig_name}' has unsupported direction {direction!r}")
        width, left, right, is_vector = _resolve_dtype(str(stmt.get("dtypep", "")), dtype_map)
        if not (1 <= width <= 64):
            raise UserRtlError(f"[stage: verilator-ast] port '{orig_name}' width {width} exceeds supported range [1..64]")
        ports.append(RtlPort(cxx_name, orig_name, direction, width, left, right, is_vector))
    return str(selected["name"]), ports


def _find_port_for_xdc(ports: list[RtlPort], port_name: str, xdc_path: Path, line: int) -> RtlPort:
    if len(exact := [p for p in ports if port_name in (p.orig_name, p.cxx_name)]) == 1:
        return exact[0]
    lower = [p for p in ports if port_name.lower() in (p.orig_name.lower(), p.cxx_name.lower())]
    if len(lower) == 1:
        return lower[0]
    if len(lower) > 1:
        raise UserRtlError(f"[stage: xdc-parse] {xdc_path}:{line}: ambiguous case-insensitive match for port '{port_name}'")
    raise UserRtlError(f"[stage: xdc-parse] {xdc_path}:{line}: RTL port '{port_name}' not found in top module (available: {', '.join(p.orig_name for p in ports)})")


def _map_ports_with_xdc(ports: list[RtlPort], xdc_bindings: list[XdcBinding], xdc_display_path: Path) -> list[PinBinding]:
    if not xdc_bindings:
        raise UserRtlError(f"[stage: xdc-parse] {xdc_display_path}:1: no PACKAGE_PIN constraints found")
    bindings: list[PinBinding] = []
    bound_bits: set[tuple[str, int]] = set()
    for xb in xdc_bindings:
        port = _find_port_for_xdc(ports, xb.port_name, xdc_display_path, xb.line)
        ctx = f"[stage: xdc-parse] {xdc_display_path}:{xb.line}"
        bit_offset = port.bit_offset(xb.bit_index, ctx)
        if (port.cxx_name, bit_offset) in bound_bits:
            raise UserRtlError(f"{ctx}: RTL port '{port.orig_name}' bit {bit_offset} bound multiple times")
        req_dir = ("INPUT" if xb.signal in ("clk", "switches", "buttons")
                   else "OUTPUT" if xb.signal in ("leds", "vga_r", "vga_g", "vga_b", "vga_hs", "vga_vs") else None)
        if req_dir and port.direction != req_dir:
            raise UserRtlError(f"{ctx}: ZedBoard signal '{xb.signal}' (ball {xb.ball}) requires {req_dir} port, got {port.direction} '{port.orig_name}'")
        bound_bits.add((port.cxx_name, bit_offset))
        bindings.append(PinBinding(xb.signal, xb.index, port.cxx_name, port.orig_name, bit_offset, port.direction,
                                   xb.signal == "reset_n" and port.orig_name.lower() in _ACTIVE_HIGH_RESETS, xb.ball))
    for port in ports:
        if port.direction == "INPUT" and port.width == 1 and (ln := port.orig_name.lower()) in _RESET_NAMES and (port.cxx_name, 0) not in bound_bits:
            bindings.append(PinBinding("reset_n", 0, port.cxx_name, port.orig_name, 0, "INPUT", ln in _ACTIVE_HIGH_RESETS, None))
            break
    return _source_bindings(ports, bindings)


def _map_ports_conventional(ports: list[RtlPort], top_module: str) -> list[PinBinding]:
    bindings: list[PinBinding] = []
    bound_bits: set[tuple[str, int]] = set()
    bound_outputs: dict[tuple[str, int], PinBinding] = {}

    def bind_bit(sig: str, idx: int, port: RtlPort, port_bit: int, inverted: bool = False) -> None:
        if (port.cxx_name, port_bit) in bound_bits:
            return
        if port.direction == "OUTPUT" and (sig, idx) in bound_outputs:
            prev = bound_outputs[(sig, idx)]
            raise UserRtlError(
                f"[stage: pin-map] conflicting conventional output mapping for {sig}[{idx}]: "
                f"'{prev.port_orig}' and '{port.orig_name}' both match; specify --xdc to assign pins explicitly"
            )
        b = PinBinding(sig, idx, port.cxx_name, port.orig_name, port_bit, port.direction, inverted, None)
        bound_bits.add((port.cxx_name, port_bit))
        if port.direction == "OUTPUT":
            bound_outputs[(sig, idx)] = b
        bindings.append(b)

    single_btn = {"btnc": 0, "btnd": 1, "btnl": 2, "btnr": 3, "btnu": 4,
                  "btncenter": 0, "btndown": 1, "btnleft": 2, "btnright": 3, "btnup": 4}
    one_bit_in = [p for p in ports if p.direction == "INPUT" and p.width == 1]
    clock_like = [p for p in one_bit_in if _CLOCK_PORT.fullmatch(p.orig_name)]
    if any(p.orig_name.lower() in ("clk", "gclk", "clock") for p in one_bit_in) or len(clock_like) != 1:
        clock_like = []
    pmod_bases = {"ja": 0, "jb": 8, "jc": 16, "jd": 24, "pmod": 0}

    for port in ports:
        ln = port.orig_name.lower()
        if port.direction == "INPUT":
            if (ln in ("clk", "gclk", "clock") and port.width == 1) or port in clock_like:
                bind_bit("clk", 0, port, 0)
            elif ln in _RESET_NAMES and port.width == 1:
                bind_bit("reset_n", 0, port, 0, ln in _ACTIVE_HIGH_RESETS)
            elif ln in ("sw", "switches"):
                for bit in range(min(port.width, 8)): bind_bit("switches", bit, port, bit)
            elif ln in ("btn", "buttons", "btns"):
                for bit in range(min(port.width, 5)): bind_bit("buttons", bit, port, bit)
            elif (btn_idx := single_btn.get(ln.replace("_", ""))) is not None and port.width == 1:
                bind_bit("buttons", btn_idx, port, 0)
            elif ln in pmod_bases:
                base, lim = pmod_bases[ln], (32 if ln == "pmod" else 8)
                for bit in range(min(port.width, lim)): bind_bit("pmod", base + bit, port, bit)
        elif port.direction == "OUTPUT":
            if ln in ("led", "leds"):
                for bit in range(min(port.width, 8)): bind_bit("leds", bit, port, bit)
            elif ln in pmod_bases:
                base, lim = pmod_bases[ln], (32 if ln == "pmod" else 8)
                for bit in range(min(port.width, lim)): bind_bit("pmod", base + bit, port, bit)
            elif ln in ("vga_r", "vga_g", "vga_b"):
                for bit in range(min(port.width, 4)): bind_bit(ln, bit, port, bit)
            elif ln in ("vga_hs", "vga_hsync") and port.width == 1:
                bind_bit("vga_hs", 0, port, 0)
            elif ln in ("vga_vs", "vga_vsync") and port.width == 1:
                bind_bit("vga_vs", 0, port, 0)

    if not bindings:
        avail = ", ".join(f"{p.orig_name}:{p.direction.lower()}[{p.width}]" for p in ports)
        raise UserRtlError(f"[stage: pin-map] top module '{top_module}' has no recognizable ZedBoard ports ({avail}); supply --xdc or use standard names (clk, reset_n, sw, btn, led, ja..jd, vga_*)")
    return _source_bindings(ports, bindings)


_ARM_MANDATORY_PORTS: tuple[tuple[str, str, int], ...] = (
    ("clk", "INPUT", 1), ("reset_n", "INPUT", 1), ("awvalid", "INPUT", 1), ("awready", "OUTPUT", 1),
    ("awaddr", "INPUT", 32), ("wvalid", "INPUT", 1), ("wready", "OUTPUT", 1), ("wdata", "INPUT", 32),
    ("wstrb", "INPUT", 4), ("bvalid", "OUTPUT", 1), ("bready", "INPUT", 1), ("bresp", "OUTPUT", 2),
    ("arvalid", "INPUT", 1), ("arready", "OUTPUT", 1), ("araddr", "INPUT", 32), ("rvalid", "OUTPUT", 1),
    ("rready", "INPUT", 1), ("rdata", "OUTPUT", 32), ("rresp", "OUTPUT", 2),
)


def _map_ports_arm(ports: list[RtlPort], top_module: str) -> tuple[dict[str, RtlPort], list[PinBinding]]:
    by_lower: dict[str, RtlPort] = {}
    for port in ports:
        ln = port.orig_name.lower()
        if ln in by_lower:
            raise UserRtlError(f"[stage: arm-ports] top module '{top_module}' has ambiguous case-insensitive ports '{by_lower[ln].orig_name}' and '{port.orig_name}'")
        by_lower[ln] = port

    mapped: dict[str, RtlPort] = {}
    bindings: list[PinBinding] = []

    def _bind(sig: str, port: RtlPort, multi: bool = False) -> None:
        mapped[sig] = port
        for bit in range(port.width if multi else 1):
            bindings.append(PinBinding(sig, bit, port.cxx_name, port.orig_name, bit, port.direction, False, None))

    missing: list[str] = []
    for name, req_dir, req_w in _ARM_MANDATORY_PORTS:
        if (port := by_lower.get(name)) is None:
            missing.append(f"{name}:{req_dir.lower()}[{req_w}]")
            continue
        if port.direction != req_dir:
            raise UserRtlError(f"[stage: arm-ports] top module '{top_module}' port '{port.orig_name}' must be {req_dir}, got {port.direction}")
        if port.width != req_w:
            raise UserRtlError(f"[stage: arm-ports] top module '{top_module}' port '{port.orig_name}' must have width {req_w}, got {port.width}")
        _bind(name, port)
    if missing:
        raise UserRtlError(f"[stage: arm-ports] top module '{top_module}' is missing required AXI4-Lite/clock/reset ports: {', '.join(missing)}")

    for opt_name, sig, req_dir, max_w, multi in (
        ("switches", "switches", "INPUT", 32, True), ("buttons", "buttons", "INPUT", 32, True),
        ("count_observed", "count", "OUTPUT", 32, False), ("ticks_observed", "ticks", "OUTPUT", 32, False),
        ("irq", "irq", "OUTPUT", 1, False),
    ):
        if (port := by_lower.get(opt_name)) is None:
            continue
        if port.direction != req_dir:
            raise UserRtlError(f"[stage: arm-ports] optional port '{port.orig_name}' must be {req_dir}, got {port.direction}")
        if not (1 <= port.width <= max_w):
            raise UserRtlError(f"[stage: arm-ports] optional port '{port.orig_name}' width {port.width} out of range [1..{max_w}]")
        _bind(sig, port, multi=multi)

    for sig, names, max_w, filter_out, label in (
        ("gpio", ("gpio_observed", "leds", "led"), 32, False, "GPIO/LED"),
        ("vga_r", ("vga_r",), 4, True, "VGA"), ("vga_g", ("vga_g",), 4, True, "VGA"),
        ("vga_b", ("vga_b",), 4, True, "VGA"), ("vga_hs", ("vga_hs", "vga_hsync"), 1, True, "VGA"),
        ("vga_vs", ("vga_vs", "vga_vsync"), 1, True, "VGA"),
    ):
        found = [by_lower[n] for n in names if n in by_lower and (not filter_out or by_lower[n].direction == "OUTPUT")]
        if not found:
            continue
        if len(found) > 1:
            raise UserRtlError(f"[stage: arm-ports] conflicting {label} output ports ({', '.join(p.orig_name for p in found)}); provide at most one of {', '.join(names)}")
        p = found[0]
        if p.direction != "OUTPUT":
            raise UserRtlError(f"[stage: arm-ports] optional port '{p.orig_name}' must be OUTPUT, got {p.direction}")
        if not (1 <= p.width <= max_w):
            raise UserRtlError(f"[stage: arm-ports] optional port '{p.orig_name}' width {p.width} out of range [1..{max_w}]")
        _bind(sig, p, multi=True)
    return mapped, _source_bindings(ports, bindings)


# ---------------------------------------------------------------------------
# Verilated root analyzer (proves Tier 3b / 3a / 1.5 / 1 batch eligibility)
# ---------------------------------------------------------------------------
@dataclass(frozen=True)
class BatchCodegenPlan:
    tier_name: str
    tier_code: int
    clk_port_cxx: str | None
    nba_mask: int
    sra_fields: tuple[str, ...]
    clk_trig_prev_fields: tuple[str, ...]
    reason: str


_VERILATOR_FORBIDDEN_HOT_RE = re.compile(
    r"\b(?:VL_FATAL(?:_MT)?|VL_FINISH(?:_MT)?|VL_STOP(?:_MT)?|vl_fatal|vl_finish|vl_stop|"
    r"VL_WRITEF(?:_NX)?|VL_SFORMAT(?:F|X)?|VL_PRINTF|VL_TIME_UNITED_[A-Z]+|"
    r"VL_MT_START|__Vm_deleter|__Vm_evalMsgQp)\b|_vm_contextp__->time\s*\(|contextp\s*\(\s*\)\s*->\s*time\s*\("
)
_C_EXPR_TOKEN_RE = re.compile(
    r"\s*(?:(vlSelfRef\.[A-Za-z_][A-Za-z0-9_]*)|(0[xX][0-9a-fA-F]+(?:ULL|UL|LL|U|L)?)|([0-9]+(?:ULL|UL|LL|U|L)?)"
    r"|([A-Za-z_][A-Za-z0-9_]*)|(<<|>>|!=|==|<=|>=|&&|\|\|)|([()~!&|^+\-?:<>]))"
)
_C_CAST_MASKS = {
    "CData": 0xFF, "uint8_t": 0xFF, "SData": 0xFFFF, "uint16_t": 0xFFFF,
    "IData": 0xFFFFFFFF, "uint32_t": 0xFFFFFFFF, "QData": 0xFFFFFFFFFFFFFFFF, "uint64_t": 0xFFFFFFFFFFFFFFFF,
}
_U64_MASK = 0xFFFFFFFFFFFFFFFF
_BIN_PREC: tuple[dict[str, Callable[[int, int], int]], ...] = (
    {"||": lambda a, b: int(bool(a or b))},
    {"&&": lambda a, b: int(bool(a and b))},
    {"|": lambda a, b: (a | b) & _U64_MASK},
    {"^": lambda a, b: (a ^ b) & _U64_MASK},
    {"&": lambda a, b: (a & b) & _U64_MASK},
    {"==": lambda a, b: int(a == b), "!=": lambda a, b: int(a != b)},
    {"<=": lambda a, b: int(a <= b), ">=": lambda a, b: int(a >= b), "<": lambda a, b: int(a < b), ">": lambda a, b: int(a > b)},
    {"<<": lambda a, b: 0 if b >= 64 else ((a << b) & _U64_MASK), ">>": lambda a, b: 0 if b >= 64 else ((a >> b) & _U64_MASK)},
    {"+": lambda a, b: (a + b) & _U64_MASK, "-": lambda a, b: (a - b) & _U64_MASK},
)


def _strip_ifdef_vl_debug(text: str) -> str:
    out, depth = [], 0
    for line in text.splitlines(keepends=True):
        s = line.strip()
        if depth == 0:
            if re.match(r"^#\s*ifdef\s+VL_DEBUG\b", s):
                depth = 1
            else:
                out.append(line)
        elif re.match(r"^#\s*if(?:def|ndef)?\b", s):
            depth += 1
        elif re.match(r"^#\s*endif\b", s):
            depth -= 1
    return "".join(out)


def _extract_brace_block(text: str, open_idx: int) -> tuple[str, int] | None:
    if not (0 <= open_idx < len(text)) or text[open_idx] != "{":
        return None
    depth = 0
    for m in _C_BRACE_RE.finditer(text, open_idx):
        tok = m.group(0)
        if tok == "{":
            depth += 1
        elif tok == "}":
            depth -= 1
            if depth == 0:
                return text[open_idx + 1 : m.start()], m.start()
    return None


def _extract_cxx_function_body(text: str, func_name: str) -> str | None:
    m = re.search(
        rf"(?:^|\n)\s*(?:VL_ATTR_[A-Z_]+\s+)*(?:void|bool|CData(?:/\*[^*]*\*/)?)\s+{re.escape(func_name)}\s*\([^;{{}}]*\)\s*\{{",
        text, re.M,
    )
    return blk[0] if (m and (blk := _extract_brace_block(text, m.end() - 1)) is not None) else None


def _is_empty_verilator_eval(body: str | None, expect_return_zero: bool) -> bool:
    if body is None:
        return False
    c = _strip_verilog_comments(body)
    for pat in (r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", r"Vvzlab_user__Syms\s*\*[^;]*;",
                r"auto\s*&\s*vlSelfRef\s*=\s*std::ref\s*\(\s*\*\s*vlSelf\s*\)\s*\.get\s*\(\s*\)\s*;"):
        c = re.sub(pat, "", c)
    c = c.strip()
    return bool(re.fullmatch(r"return\s*\(?\s*(?:0U?|false)\s*\)?\s*;", c)) if expect_return_zero else (c == "")


def _eval_c_u64_expr(expr: str, env: dict[str, int]) -> int:
    """Parse and evaluate a Verilator C integer trigger expression in 64-bit unsigned arithmetic."""
    tokens: list[tuple[str, str]] = []
    pos, n = 0, len(expr)
    while pos < n:
        if expr[pos].isspace():
            pos += 1
            continue
        m = _C_EXPR_TOKEN_RE.match(expr, pos)
        if not m:
            raise ValueError(f"unsupported token at {expr[pos:pos + 24]!r}")
        pos = m.end()
        if m[1] is not None: tokens.append(("VAR", m[1][10:]))
        elif m[2] or m[3]: tokens.append(("NUM", m[2] or m[3]))
        elif m[4] is not None: tokens.append(("IDENT", m[4]))
        else: tokens.append(("OP", m[5] or m[6]))

    idx = 0
    def peek() -> tuple[str, str] | None:
        return tokens[idx] if idx < len(tokens) else None

    def consume() -> tuple[str, str]:
        nonlocal idx
        tok = tokens[idx]; idx += 1
        return tok

    def p_tern() -> int:
        val = p_bin(0)
        if peek() == ("OP", "?"):
            consume()
            tv = p_tern()
            if peek() != ("OP", ":"):
                raise ValueError("expected ':' in ternary")
            consume()
            fv = p_tern()
            return tv if val != 0 else fv
        return val

    def p_bin(lvl: int) -> int:
        if lvl == len(_BIN_PREC):
            return p_unary()
        ops = _BIN_PREC[lvl]
        val = p_bin(lvl + 1)
        while (tok := peek()) and tok[0] == "OP" and tok[1] in ops:
            op = consume()[1]
            val = ops[op](val, p_bin(lvl + 1))
        return val

    def p_unary() -> int:
        tok = peek()
        if tok is None:
            raise ValueError("unexpected end of expression")
        if tok == ("OP", "~"): consume(); return (~p_unary()) & _U64_MASK
        if tok == ("OP", "!"): consume(); return int(p_unary() == 0)
        if tok == ("OP", "-"): consume(); return (-p_unary()) & _U64_MASK
        if tok == ("OP", "+"): consume(); return p_unary()
        if tok == ("OP", "(") and idx + 2 < len(tokens) and tokens[idx + 1][0] == "IDENT" and tokens[idx + 1][1] in _C_CAST_MASKS and tokens[idx + 2] == ("OP", ")"):
            ct = tokens[idx + 1][1]
            consume(); consume(); consume()
            return p_unary() & _C_CAST_MASKS[ct]
        kind, tv = tok
        if kind == "NUM":
            consume()
            return int(re.sub(r"(?:ULL|UL|LL|U|L)$", "", tv, flags=re.I), 0) & _U64_MASK
        if kind == "VAR":
            consume()
            if tv not in env:
                raise ValueError(f"unknown root variable {tv!r}")
            return env[tv] & _U64_MASK
        if tok == ("OP", "("):
            consume()
            val = p_tern()
            if peek() != ("OP", ")"):
                raise ValueError("missing ')'")
            consume()
            return val
        raise ValueError(f"unexpected token {tok!r}")

    res = p_tern()
    if idx != len(tokens):
        raise ValueError(f"trailing tokens: {tokens[idx:]!r}")
    return res & _U64_MASK


def _prove_act_pure_posedge_clk(act_body: str, clk_port_cxx: str, input_port_widths: dict[str, int]) -> int | None:
    cleaned = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", _strip_verilog_comments(act_body))
    if re.search(r"\b(?:if|for|while|switch|goto|__VactDidInit|__VactExecute)\b", cleaned):
        return None
    if not re.search(r"Vvzlab_user___024root___trigger_orInto__act_vec_vec\s*\(\s*vlSelfRef\.__VnbaTriggered\s*,\s*vlSelfRef\.__VactTriggered\s*\)\s*;\s*return\s*\(\s*0U?\s*\)\s*;\s*$", cleaned):
        return None
    if any(m[1].strip() not in ("0", "0U", "0u") for m in re.finditer(r"vlSelfRef\.__VactTriggered\s*\[\s*([^\]]+)\s*\]", cleaned)):
        return None
    trigs = list(re.finditer(r"vlSelfRef\.__VactTriggered\s*\[\s*0U?\s*\]\s*=\s*([^;]+);", cleaned))
    if len(trigs) != 1:
        return None
    trig_expr = trigs[0][1].strip()
    prev_updates = {m[1]: m[2].strip() for m in re.finditer(r"vlSelfRef\.(__Vtrigprevexpr[A-Za-z0-9_]*)\s*=\s*([^;]+);", cleaned[trigs[0].end():])}
    referenced = set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", trig_expr))
    if clk_port_cxx not in referenced:
        return None

    non_clk, clk_prev, other_prev = [], [], []
    for var in sorted(referenced - {clk_port_cxx}):
        if var in input_port_widths:
            non_clk.append(var)
        elif var in prev_updates:
            refs = set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", prev_updates[var]))
            if not refs or not refs.issubset(input_port_widths):
                return None
            if refs == {clk_port_cxx}: clk_prev.append(var)
            elif clk_port_cxx in refs: return None
            else: other_prev.append(var)
        else:
            return None
    covered = {r for pv in other_prev for r in re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", prev_updates[pv])}
    if not clk_prev or not set(non_clk).issubset(covered) or len(non_clk) > 6 or any(input_port_widths[i] > 8 for i in non_clk):
        return None

    combos: list[dict[str, int]] = [{}]
    for inp in non_clk:
        w = input_port_widths[inp]
        vals = [0, 1] if w == 1 else sorted({0, (1 << w) - 1, *(1 << b for b in range(w))})
        combos = [{**c, inp: v} for c in combos for v in vals]
        if len(combos) > 128:
            return None

    nba_mask: int | None = None
    try:
        for base in combos:
            steady = {**base, **{pv: _eval_c_u64_expr(prev_updates[pv], base) for pv in other_prev}}
            for clk_cur, clk_p, exp_zero in ((0, 1, True), (0, 0, True), (1, 1, True), (1, 0, False)):
                ev = {**steady, clk_port_cxx: clk_cur, **{cp: _eval_c_u64_expr(prev_updates[cp], {**base, clk_port_cxx: clk_p}) for cp in clk_prev}}
                val = _eval_c_u64_expr(trig_expr, ev)
                if exp_zero:
                    if val != 0: return None
                else:
                    if val == 0 or (nba_mask is not None and nba_mask != val): return None
                    nba_mask = val
    except ValueError:
        return None
    return nba_mask


def _prove_ico_clk_unused(ico_body: str, clk_port_cxx: str, input_port_widths: dict[str, int]) -> bool:
    cleaned = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", _strip_verilog_comments(ico_body))
    if "__VicoExecute" not in cleaned and re.search(r"return\s*\(\s*0U?\s*\)\s*;\s*$", cleaned):
        return True
    m_exec = re.search(r"\bif\s*\(\s*__VicoExecute\s*\)\s*\{", cleaned)
    if not m_exec or (exec_blk := _extract_brace_block(cleaned, m_exec.end() - 1)) is None or re.search(r"__VicoTriggered\s*\[\s*1U?\s*\]", exec_blk[0]):
        return False
    if not re.search(rf"\bvlSelfRef\.{re.escape(clk_port_cxx)}\b", cleaned):
        return True
    if not (m_trig := re.search(r"vlSelfRef\.__VicoTriggered\s*\[\s*0U?\s*\]\s*=\s*([^;]+);", cleaned[: m_exec.start()])):
        return False
    env: dict[str, int] = {}
    for var in set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", m_trig[1].strip())):
        if var == clk_port_cxx: env[var] = 1
        elif var in input_port_widths or var.startswith("__Vtrigprevexpr"): env[var] = 0
        else: return False
    try:
        clk_ico_mask = _eval_c_u64_expr(m_trig[1].strip(), env)
    except ValueError:
        return False
    if clk_ico_mask == 0:
        return True

    body = exec_blk[0].strip()
    while body.startswith("{") and (unw := _extract_brace_block(body, 0)) and unw[1] == len(body) - 1:
        body = unw[0].strip()
    guard_re = re.compile(r"\s*if\s*\(\s*\(\s*(0[xX][0-9a-fA-F]+|[0-9]+)(?:ULL|UL|LL|U|L)?\s*&\s*vlSelfRef\.__VicoTriggered\s*\[\s*0U?\s*\]\s*\)\s*\)\s*\{")
    pos, n, saw = 0, len(body), False
    while pos < n:
        while pos < n and body[pos].isspace():
            pos += 1
        if pos >= n:
            break
        m_if = guard_re.match(body, pos)
        if not m_if or (int(m_if[1], 0) & clk_ico_mask) != 0 or (blk := _extract_brace_block(body, m_if.end() - 1)) is None:
            return False
        pos = blk[1] + 1
        if re.match(r"\s*else\b", body[pos:]):
            return False
        saw = True
    return saw


def _analyze_verilated_root(mdir: Path, ports: list[RtlPort], bindings: list[PinBinding]) -> BatchCodegenPlan:
    clk_b = [b for b in bindings if b.signal == "clk" and b.direction == "INPUT"]
    by_cxx = {p.cxx_name: p for p in ports}
    if len(clk_b) != 1 or clk_b[0].port_bit != 0 or clk_b[0].inverted or clk_b[0].port_cxx not in by_cxx or by_cxx[clk_b[0].port_cxx].width != 1:
        return BatchCodegenPlan("tier1", 10, None, 0, (), (), "no single 1-bit clk input")

    clk = clk_b[0].port_cxx
    root_h = mdir / "Vvzlab_user___024root.h"
    hot_cpps = sorted(p for p in mdir.glob("Vvzlab_user___024root__*.cpp") if not p.name.endswith("__Slow.cpp"))
    if not root_h.is_file() or not hot_cpps:
        return BatchCodegenPlan("tier1", 10, clk, 0, (), (), "missing root header or hot cpp")

    root_h_text = root_h.read_text(encoding="utf-8", errors="replace")
    hot_nodebug = _strip_ifdef_vl_debug("\n".join(p.read_text(encoding="utf-8", errors="replace") for p in hot_cpps))
    if _VERILATOR_FORBIDDEN_HOT_RE.search(_strip_verilog_comments(hot_nodebug)):
        return BatchCodegenPlan("tier1", 10, clk, 0, (), (), "fatal/display/time/mt construct in root eval")

    bodies = {k: _extract_cxx_function_body(hot_nodebug, f"Vvzlab_user___024root___eval_{k}")
              for k in ("sample", "inact", "obs", "react", "postponed", "ico", "act", "nba")}
    if not (all(_is_empty_verilator_eval(bodies[k], z) for k, z in (("sample", False), ("inact", True), ("obs", True), ("react", True), ("postponed", False)))
            and all(bodies[k] is not None for k in ("ico", "act", "nba"))):
        return BatchCodegenPlan("tier1", 10, clk, 0, (), (), "non-empty aux eval phases")

    m_state = re.search(r"//\s*DESIGN SPECIFIC STATE\s*\n(.*?)(?://\s*(?:INTERNAL VARIABLES|CONSTRUCTORS)\b)", root_h_text, re.S)
    if not m_state:
        return BatchCodegenPlan("tier1.5", 15, clk, 0, (), (), "unrecognized root state section")

    sra_ok = bool(re.search(r"\bVvzlab_user___024root\s*\(\s*Vvzlab_user__Syms\s*\*\s*\w+\s*,\s*const\s+char\s*\*\s*\w+\s*\)\s*;", root_h_text))
    sra_fields, clk_prev, sra_bytes, act_w, nba_w = [], [], 0, 0, 0
    vl_io_re = re.compile(r"^VL_(?:IN|OUT)(8|16|64|)\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*,[^)]*\)\s*;$")
    scalar_re = re.compile(r"^(CData|SData|IData|QData)(?:/\*[^*]*\*/)?\s+([A-Za-z_][A-Za-z0-9_]*)\s*;$")
    trig_re = re.compile(r"^VlUnpacked<\s*QData(?:/\*[^*]*\*/)?\s*,\s*(\d+)\s*>\s+(__V(?:stl|ico|act|nba)Triggered)\s*;$")
    sizes = {"8": 1, "16": 2, "": 4, "64": 8, "CData": 1, "SData": 2, "IData": 4, "QData": 8}
    bookkeeping = frozenset({"__VstlDidInit", "__VicoDidInit", "__VactDidInit", "__VstlFirstIteration", "__VicoFirstIteration"})

    for raw in m_state[1].splitlines():
        line = re.sub(r"//.*$", "", raw).strip()
        if not line or line in ("struct {", "};"):
            continue
        if m := vl_io_re.match(line):
            sra_bytes += sizes[m[1]]; sra_fields.append(m[2])
        elif m := scalar_re.match(line):
            if m[2].startswith(f"__Vtrigprevexpr___TOP__{clk}__"): clk_prev.append(m[2])
            elif not m[2].startswith("__Vtrigprevexpr") and m[2] not in bookkeeping: sra_bytes += sizes[m[1]]; sra_fields.append(m[2])
        elif m := trig_re.match(line):
            if m[2] == "__VactTriggered": act_w = int(m[1])
            elif m[2] == "__VnbaTriggered": nba_w = int(m[1])
        else:
            sra_ok = False

    sra_ok = sra_ok and bool(sra_fields) and sra_bytes <= 4096
    in_w = {p.cxx_name: p.width for p in ports if p.direction == "INPUT"}
    if act_w != 1 or nba_w != 1:
        return BatchCodegenPlan("tier1.5", 15, clk, 0, (), tuple(clk_prev), "multi-word act/nba triggers")
    if (nba_mask := _prove_act_pure_posedge_clk(bodies["act"], clk, in_w)) is None:
        return BatchCodegenPlan("tier1.5", 15, clk, 0, (), tuple(clk_prev), "act not provably pure posedge clk")
    if not _prove_ico_clk_unused(bodies["ico"], clk, in_w):
        return BatchCodegenPlan("tier1.5", 15, clk, 0, (), tuple(clk_prev), "clk used in eval_ico")
    if sra_ok:
        return BatchCodegenPlan("tier3b", 31, clk, nba_mask, tuple(sra_fields), tuple(clk_prev), f"pure posedge {clk} (mask=0x{nba_mask:x}), scalar root {sra_bytes}B <= 4096B")
    return BatchCodegenPlan("tier3a", 30, clk, nba_mask, (), tuple(clk_prev), f"pure posedge {clk} (mask=0x{nba_mask:x}), non-scalar or >4KiB root")


# ---------------------------------------------------------------------------
# Ultra-lean C++20 Policy Glue Generators (powered by user_rtl_shim_common.hpp)
# ---------------------------------------------------------------------------
def _width_mask_u32(width: int) -> str:
    return "0xFFFFFFFFu" if width >= 32 else f"0x{(1 << width) - 1:X}u"


def _coalesce_bit_runs(items: list[tuple[str, int, int]]) -> list[tuple[str, int, int, int]]:
    """Merge consecutive (key, src_bit, dst_bit) triples into (key, src_lo, dst_lo, width) runs."""
    runs: list[tuple[str, int, int, int]] = []
    for key, sb, db in sorted(items, key=lambda x: (x[0], x[2], x[1])):
        if runs and runs[-1][0] == key and runs[-1][1] + runs[-1][3] == sb and runs[-1][2] + runs[-1][3] == db:
            k, slo, dlo, w = runs[-1]
            runs[-1] = (k, slo, dlo, w + 1)
        else:
            runs.append((key, sb, db, 1))
    return runs


def _emit_shim_cpp(
    top_module: str, ports: list[RtlPort], bindings: list[PinBinding], has_pmod: bool, has_vga: bool,
    plan: BatchCodegenPlan, unity_header: str,
) -> str:
    in_by_port: dict[str, list[PinBinding]] = {}
    for b in bindings:
        if b.direction == "INPUT":
            in_by_port.setdefault(b.port_cxx, []).append(b)

    in_lines: list[str] = []
    for port in (p for p in ports if p.direction == "INPUT"):
        if not (pb := in_by_port.get(port.cxx_name)):
            in_lines.append(f"        r.{port.cxx_name} = 0;")
        else:
            runs = _coalesce_bit_runs([(f"{b.signal}:{int(b.inverted)}", b.index, b.port_bit) for b in pb])
            terms: list[str] = []
            for tag, src_lo, dst_lo, width in runs:
                sig, inv = tag.split(":", 1)
                mask_hex = f"0x{(1 << width) - 1:X}ULL"
                if sig == "clk":
                    term = "(static_cast<uint64_t>(in->clk) & 1ULL)"
                elif sig == "reset_n":
                    term = f"((static_cast<uint64_t>(in->reset_n) & 1ULL){' ^ 1ULL' if inv == '1' else ''})"
                elif sig in ("switches", "buttons"):
                    src = f"(static_cast<uint64_t>(in->{sig}) >> {src_lo}u)" if src_lo else f"static_cast<uint64_t>(in->{sig})"
                    term = f"({src} & {mask_hex})"
                elif sig == "pmod":
                    src = f"(static_cast<uint64_t>(ext_in->pmod_in) >> {src_lo}u)" if src_lo else "static_cast<uint64_t>(ext_in->pmod_in)"
                    term = f"(ext_in ? ({src} & {mask_hex}) : 0ULL)"
                else:
                    term = "0ULL"
                terms.append(f"({term} << {dst_lo}u)" if dst_lo else term)
            expr = " | ".join(terms) if terms else "0ULL"
            in_lines.append(f"        r.{port.cxx_name} = static_cast<std::decay_t<decltype(r.{port.cxx_name})>>({expr});")

    out_bits: dict[str, list[tuple[str, int, int]]] = {k: [] for k in ("leds", "pmod", "rgb", "hs", "vs")}
    rgb_shift = {"vga_r": 8, "vga_g": 4, "vga_b": 0}
    pmod_oe_mask = 0
    for b in (x for x in bindings if x.direction == "OUTPUT"):
        if b.signal == "leds":
            out_bits["leds"].append((b.port_cxx, b.port_bit, b.index))
        elif b.signal == "pmod":
            out_bits["pmod"].append((b.port_cxx, b.port_bit, b.index))
            pmod_oe_mask |= 1 << b.index
        elif b.signal in rgb_shift:
            out_bits["rgb"].append((b.port_cxx, b.port_bit, rgb_shift[b.signal] + b.index))
        elif b.signal == "vga_hs":
            out_bits["hs"].append((b.port_cxx, b.port_bit, 0))
        elif b.signal == "vga_vs":
            out_bits["vs"].append((b.port_cxx, b.port_bit, 0))

    identity = f"{top_module}/user-rtl/verilator-5.052/private-v2".replace("\\", "\\\\").replace('"', '\\"')
    clk, tier = plan.clk_port_cxx, plan.tier_code
    if tier in (31, 30, 15) and clk is None:
        raise UserRtlError(f"[stage: shim] internal error: tier {tier} requires a clock port")

    hooks = (
        [f"    VZLAB_ALWAYS_INLINE static void set_clk(RootT& s, uint8_t v) noexcept {{ s.{clk} = v; }}",
         f"    VZLAB_ALWAYS_INLINE static void set_top_clk(TopT& r, uint8_t v) noexcept {{ r.{clk} = v; }}"]
        if clk is not None else ["    VZLAB_ALWAYS_INLINE static void set_top_clk(TopT&, uint8_t) noexcept {}"]
    )
    if tier in (31, 30):
        hooks.append(f"    VZLAB_ALWAYS_INLINE static void step_nba(RootT& s) noexcept {{ s.__VnbaTriggered[0U] = 0x{plan.nba_mask:X}ULL; Vvzlab_user___024root___eval_nba(&s); }}")
        if tier == 31:
            hooks.append(f"    VZLAB_ALWAYS_INLINE static void copy_sra_state(RootT& dst, const RootT& src) noexcept {{ {' '.join(f'dst.{f} = src.{f};' for f in plan.sra_fields)} }}")
            snap_fields = " ".join(f"std::decay_t<decltype(RootT::{f})> {f};" for f in plan.sra_fields)
            hooks.append(f"    struct SraSnap {{ {snap_fields} }};")
            hooks.append(f"    VZLAB_ALWAYS_INLINE static void save_sra(SraSnap& dst, const RootT& src) noexcept {{ {' '.join(f'dst.{f} = src.{f};' for f in plan.sra_fields)} }}")
            hooks.append(f"    VZLAB_ALWAYS_INLINE static void load_sra(RootT& dst, const SraSnap& src) noexcept {{ {' '.join(f'dst.{f} = src.{f};' for f in plan.sra_fields)} }}")
        prev_rst = " ".join(f"rp->{tp} = 0u;" for tp in plan.clk_trig_prev_fields)
        hooks.append(f"    VZLAB_ALWAYS_INLINE static void sync_tier3_exit(RootT* const rp) noexcept {{ rp->{clk} = 0u; {prev_rst} rp->__VnbaTriggered[0U] = 0ULL; rp->__VactTriggered[0U] = 0ULL; }}")
    elif tier == 15:
        hooks.append(
            "    VZLAB_ALWAYS_INLINE static void direct_eval_edge(RootT* const __restrict rp) {\n"
            "        uint32_t ico = 0u;\n"
            '        while (Vvzlab_user___024root___eval_ico(rp, static_cast<CData>(++ico == 1u))) if (VL_UNLIKELY(ico > 10000u)) throw std::runtime_error("ICO evaluation did not converge");\n'
            "        uint32_t nba_iter = 0u;\n"
            "        do {\n"
            "            uint32_t act_iter = 0u;\n"
            '            while (Vvzlab_user___024root___eval_act(rp)) if (VL_UNLIKELY(++act_iter > 10000u)) throw std::runtime_error("ACT evaluation did not converge");\n'
            '            if (VL_UNLIKELY(++nba_iter > 10000u)) throw std::runtime_error("NBA evaluation did not converge");\n'
            "        } while (Vvzlab_user___024root___eval_nba(rp));\n"
            "    }"
        )

    def _reader(name: str, ret: str, items: list[tuple[str, int, int]]) -> list[str]:
        if not items:
            return [f"    template <typename S> VZLAB_ALWAYS_INLINE static {ret} {name}(const S& s) noexcept {{ (void)s; return 0u; }}"]
        terms: list[str] = []
        for port_cxx, src_lo, dst_lo, width in _coalesce_bit_runs(items):
            mask_hex = f"0x{(1 << width) - 1:X}ULL"
            base = f"static_cast<uint64_t>(s.{port_cxx})"
            shifted = f"({base} >> {src_lo}u)" if src_lo else base
            masked = f"({shifted} & {mask_hex})"
            terms.append(f"({masked} << {dst_lo}u)" if dst_lo else masked)
        return [f"    template <typename S> VZLAB_ALWAYS_INLINE static {ret} {name}(const S& s) noexcept {{",
                f"        (void)s; return static_cast<{ret}>({' | '.join(terms)}); }}"]

    return "\n".join([
        f'#include "{unity_header}"', "#define VZLAB_SHIM_DEFINE_VL_FATAL 1", '#include "model/user_rtl_shim_common.hpp"', "",
        f"// VZLAB batch codegen: {plan.tier_name} (code={tier}): {plan.reason}",
        "namespace {", "struct DesignPolicy {",
        "    using ContextT = VerilatedContext; using TopT = Vvzlab_user; using RootT = Vvzlab_user___024root;",
        f"    static constexpr uint32_t kTier = {tier}u, kPmodOeMask = 0x{pmod_oe_mask:08X}u;",
        f"    static constexpr bool kHasLeds = {str(bool(out_bits['leds'])).lower()}, kHasPmod = {str(has_pmod).lower()}, kHasPmodOut = {str(bool(out_bits['pmod'])).lower()}, kHasVga = {str(has_vga).lower()};",
        *_reader("read_leds", "uint8_t", out_bits["leds"]),
        *_reader("read_pmod_out", "uint32_t", out_bits["pmod"]),
        *_reader("read_vga_rgb", "uint32_t", out_bits["rgb"]),
        *_reader("read_vga_hs", "uint8_t", out_bits["hs"]),
        *_reader("read_vga_vs", "uint8_t", out_bits["vs"]),
        "    VZLAB_ALWAYS_INLINE static void apply_inputs(Vvzlab_user& r, const vzlab_model_inputs* in, const vzlab_model_ext_inputs* ext_in) noexcept {",
        "        (void)r; (void)in; (void)ext_in;", *in_lines, "    }",
        *hooks, "};", "using Shim = vzlab::user_shim::PlShim<DesignPolicy>;", "} // namespace", "",
        f'extern "C" __attribute__((visibility("default"))) const vzlab_model_api* vzlab_model_entry_v1(void) {{ return Shim::model_api("{identity}"); }}',
        'extern "C" __attribute__((visibility("default"))) const vzlab_model_ext_api* vzlab_model_ext_entry_v1(void) { return Shim::ext_api(); }',
        'extern "C" __attribute__((visibility("default"))) const vzlab_model_batch_api* vzlab_model_batch_entry_v1(void) { return Shim::batch_api(); }', "",
    ])


def _emit_arm_shim_cpp(ports: list[RtlPort], port_map: dict[str, RtlPort], unity_header: str) -> str:
    bound_in = {p.cxx_name for p in port_map.values() if p.direction == "INPUT"}
    in_lines = [
        f"        r.{port_map[s].cxx_name} = static_cast<std::decay_t<decltype(r.{port_map[s].cxx_name})>>(static_cast<uint32_t>(in->{s}) & {_width_mask_u32(port_map[s].width)});"
        for s in ("clk", "reset_n", "awvalid", "awaddr", "wvalid", "wdata", "wstrb", "bready", "arvalid", "araddr", "rready", "switches", "buttons")
        if s in port_map
    ] + [f"        r.{p.cxx_name} = 0;" for p in ports if p.direction == "INPUT" and p.cxx_name not in bound_in]

    def _out(sig: str, cast: str = "") -> str:
        p = port_map.get(sig)
        if p is None:
            return "0u"
        expr = f"(static_cast<uint32_t>(r.{p.cxx_name}) & {_width_mask_u32(p.width)})"
        return f"static_cast<{cast}>{expr}" if cast else expr

    has_vga = any(s in port_map for s in ("vga_r", "vga_g", "vga_b", "vga_hs", "vga_vs"))
    vga_method, vga_export = [], []
    if has_vga:
        rgb = " | ".join(f"({_out(s)} << {sh}u)" for s, sh in (("vga_r", 8), ("vga_g", 4), ("vga_b", 0)) if s in port_map) or "0u"
        vga_method = [
            "    VZLAB_ALWAYS_INLINE static void read_vga_values(const Vvzlab_user& r, vzlab_arm_vga_values* out) noexcept {",
            f"        out->rgb12 = ({rgb}) & 0xFFFu; out->hsync = {_out('vga_hs', 'uint8_t')}; out->vsync = {_out('vga_vs', 'uint8_t')};", "    }",
        ]
        vga_export = ['extern "C" __attribute__((visibility("default"))) const vzlab_arm_ext_api* vzlab_arm_model_ext_entry_v1() { return Shim::arm_ext_api(); }']

    u32_f = ", ".join(_out(s) for s in ("rdata", "gpio", "count", "ticks"))
    u8_f = ", ".join(_out(s, "uint8_t") for s in ("awready", "wready", "bvalid", "bresp", "arready", "rvalid", "rresp", "irq"))
    return "\n".join([
        f'#include "{unity_header}"', "#define VZLAB_SHIM_DEFINE_VL_FATAL 1",
        '#include "model/user_rtl_shim_common.hpp"', "", "namespace {", "struct ArmPolicy {",
        "    using ContextT = VerilatedContext; using TopT = Vvzlab_user;",
        "    VZLAB_ALWAYS_INLINE static void apply_inputs(Vvzlab_user& r, const vzlab_arm_pins* in) noexcept {", *in_lines, "    }",
        f"    VZLAB_ALWAYS_INLINE static void read_outputs(const Vvzlab_user& r, vzlab_arm_values* out) noexcept {{ *out = {{{u32_f}, {u8_f}}}; }}",
        *vga_method, "};", "using Shim = vzlab::user_shim::ArmShim<ArmPolicy>;", "} // namespace", "",
        'extern "C" __attribute__((visibility("default"))) const vzlab_arm_api* vzlab_arm_model_entry_v1() { return Shim::arm_api(); }',
        *vga_export, "",
    ])


# ---------------------------------------------------------------------------
# Compiler profile, Global Shared Verilator Runtime Cache & Build Cache
# ---------------------------------------------------------------------------
def _detect_cxx_profile(cxx: Path, env: dict[str, str]) -> tuple[str, bool]:
    ver_out = probe_tool_version(cxx, ("--version",), env=env)
    return (ver_out.splitlines()[0].strip() if ver_out else str(cxx)), ("clang" in ver_out.lower())


def _cxx_opt_flags(is_clang: bool) -> list[str]:
    flags = ["-std=c++20", "-O3", "-march=native", "-fno-plt"]
    return flags if is_clang else [*flags, "-fno-store-merging", "-fno-tree-slp-vectorize", "-falign-loops=32"]


def _global_rt_cache_root(fallback_root: Path) -> Path:
    env_dir = os.environ.get("VZLAB_RTL_RT_CACHE", "").strip()
    cand = Path(env_dir) if env_dir else (Path(tempfile.gettempdir()) / f"vzlab-verilator-rt-{os.getuid()}")
    try:
        cand.mkdir(mode=0o700, parents=True, exist_ok=True)
        if cand.lstat().st_uid == os.getuid() and not cand.is_symlink():
            return cand
    except OSError:
        pass
    return fallback_root / "_runtime"


def _ensure_cached_verilator_runtime(
    cache_root: Path, cxx: Path, cxx_ver: str, verilator_ver: str, verilator_root: Path,
    rt_compile_flags: list[str], env: dict[str, str], cancel_check: Callable[[], None] | None = None,
) -> list[Path]:
    rt_srcs = [verilator_root / "include/verilated.cpp", verilator_root / "include/verilated_threads.cpp"]
    rt_payload = {
        "schema": "verilator-rt-v2", "arch": host_arch_fingerprint(),
        "verilator_version": verilator_ver.strip(), "cxx_version": cxx_ver.strip(),
        "flags": rt_compile_flags, "sources": [[p.name, _sha256_file(p)] for p in rt_srcs],
    }
    rt_key = hashlib.sha256(json.dumps(rt_payload, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest()[:24]
    rt_root = _global_rt_cache_root(cache_root)
    rt_root.mkdir(parents=True, exist_ok=True)
    rt_dir = rt_root / rt_key
    expected_objs = [rt_dir / "verilated.o", rt_dir / "verilated_threads.o"]
    if all(o.is_file() for o in expected_objs):
        return expected_objs

    with file_lock(rt_root / f".lock-{rt_key[:16]}", cancel_check=cancel_check):
        if all(o.is_file() for o in expected_objs):
            return expected_objs
        tmp_rt = rt_root / f".tmp-{rt_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp_rt.mkdir(parents=True, exist_ok=False)
        try:
            jobs = [(rt_srcs[0], tmp_rt / "verilated.o"), (rt_srcs[1], tmp_rt / "verilated_threads.o")]
            with ThreadPoolExecutor(max_workers=2) as pool:
                list(pool.map(lambda j: _run([str(cxx), *rt_compile_flags, "-c", str(j[0]), "-o", str(j[1])],
                                             stage="cxx-compile", cancel_check=cancel_check, env=env), jobs))
            publish_cache_dir(rt_dir, {o.name: o for _, o in jobs}, {})
            return expected_objs
        finally:
            shutil.rmtree(tmp_rt, ignore_errors=True)


def _compute_cache_key(
    effective_sources: dict[str, bytes], verilog_keys: list[str], vhdl_keys: list[str],
    include_map: dict[str, dict[str, str]], top: str | None, implicit_vhdl_stem: str,
    xdc_bytes: bytes | None, vhdl_std: str, mode: str, verilator_version: str,
    ghdl_version: str, cxx_version: str, opt_flags: list[str], project: VivadoProject | None = None,
) -> str:
    payload = {
        **({"top_lib": project.top_lib} if project and project.top_lib else {}),
        "schema": "user-rtl-v3", "arch": host_arch_fingerprint(),
        "vivado": [(project.label(f.path), f.library, f.vhdl_2008) for f in project.sources] if project else None,
        "mode": mode, "files": [[k, _sha256_bytes(v)] for k, v in sorted(effective_sources.items())],
        "verilog_units": verilog_keys, "vhdl_units": vhdl_keys,
        "include_map": {k: dict(sorted(v.items())) for k, v in sorted(include_map.items())},
        "top": top or "", "implicit_vhdl_stem": implicit_vhdl_stem,
        "xdc_sha256": _sha256_bytes(xdc_bytes) if xdc_bytes is not None else None,
        "vhdl_std": vhdl_std, "verilator_version": verilator_version.strip(),
        "ghdl_version": ghdl_version.strip(), "cxx_version": cxx_version.strip(), "opt_flags": opt_flags,
        "user_rtl_py_sha256": _sha256_file(Path(__file__).resolve()),
        "zedboard_xdc_py_sha256": _sha256_file(Path(__file__).resolve().with_name("zedboard_xdc.py")),
        "shim_common_hpp_sha256": _sha256_file(ROOT / "src/model/user_rtl_shim_common.hpp"),
        "private_abi_sha256": _sha256_file(ROOT / "src/model/private_abi.h"),
        "arm_model_abi_sha256": _sha256_file(ROOT / "src/arm/model_abi.h"),
    }
    return hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest()


def _try_load_cached(cache_key: str, cache_dir: Path, final_manifest: Path, mode: str) -> UserRtlResult | None:
    if not final_manifest.is_file():
        return None
    try:
        cached = json.loads(final_manifest.read_text(encoding="utf-8"))
        if cached.get("schema") != 1 or cached.get("cache_key") != cache_key or str(cached.get("mode") or "pl") != mode:
            return None
        if (so_path := verify_cached_file(cache_dir, cached.get("so_name"), cached.get("so_sha256"))) is None:
            return None
        bindings = [PinBinding(**item) for item in cached["bindings"]]
        bindings_tsv = _ensure_bindings_tsv(cache_dir, render_bindings_tsv(bindings, str(cached["top_module"]), str(cached.get("binding_report") or "")))
        return UserRtlResult(
            so_path=so_path, manifest_path=final_manifest, cache_key=cache_key, cache_hit=True,
            top_module=str(cached["top_module"]), language=str(cached["language"]), vhdl_std=str(cached["vhdl_std"]),
            bindings=bindings, pmod_ssd_hint=cached.get("pmod_ssd_hint"), has_pmod=bool(cached.get("has_pmod")),
            has_vga=bool(cached.get("has_vga")), so_sha256=str(cached["so_sha256"]).lower(), mode=mode,
            batch_tier=cached.get("batch_tier"), bindings_tsv_path=bindings_tsv, binding_report=cached.get("binding_report", ""),
        )
    except Exception:
        return None


def _materialize_snapshot(
    snapshot_root: Path, effective_sources: dict[str, bytes], verilog_keys: list[str], vhdl_keys: list[str], xdc_bytes: bytes | None,
) -> tuple[list[Path], list[Path], list[Path], Path | None]:
    snapshot_root.mkdir(parents=True, exist_ok=True)
    for rel, content in effective_sources.items():
        dest = snapshot_root / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(content)
    staged_xdc = (snapshot_root / "constraints.xdc") if xdc_bytes is not None else None
    if staged_xdc is not None and xdc_bytes is not None:
        staged_xdc.write_bytes(xdc_bytes)
    return [snapshot_root / k for k in verilog_keys], [snapshot_root / k for k in vhdl_keys], [snapshot_root], staged_xdc


def build_vivado_rtl(
    path: Path, build_dir: Path, *, top=None, xdc_path=None, vhdl_std=None, mode="pl", rebuild=False, cancel_check=None,
) -> UserRtlResult:
    try:
        with open_vivado_project(path, load_constraints=mode == "pl" and not xdc_path) as project:
            top = top or project.top
            xdcs = str(xdc_path) if xdc_path else ", ".join(project.label(p) for p in project.constraints)
            print(f"Vivado {project.path.stem}: SrcSet={project.src_set} ConstrsSet={project.constrs_set} top={top or 'auto'} sources={len(project.sources)} XDC={xdcs or 'none'}", file=sys.stderr, flush=True)
            if (project.part and not project.part.lower().startswith("xc7z020")) or (project.board_part and "zedboard" not in project.board_part.lower()):
                print(f"Warning: expected ZedBoard xc7z020, got {project.part} {project.board_part}", file=sys.stderr)
            if vhdl_std is None and any(f.vhdl_2008 for f in project.sources):
                vhdl_std = "08"
            return build_user_rtl(project.path, build_dir, top=top, xdc_path=xdc_path, vhdl_std=vhdl_std, mode=mode, rebuild=rebuild, cancel_check=cancel_check, project=project)
    except (ValueError, OSError) as exc:
        raise UserRtlError(f"[stage: vivado] {exc}") from exc


def build_user_rtl(
    rtl_path: Path | str, build_dir: Path | str, *, top: str | None = None, xdc_path: Path | str | None = None,
    vhdl_std: str | None = None, mode: str = "pl", rebuild: bool = False,
    cancel_check: Callable[[], None] | None = None, project: VivadoProject | None = None,
) -> UserRtlResult:
    """Compile (or hit cache for) user Verilog/SV/VHDL RTL into a loadable .so."""
    if mode not in RTL_MODES:
        raise UserRtlError(f"[stage: input] unsupported --mode {mode!r} (expected pl or arm)")
    if top is not None and not _TOP_IDENT_RE.fullmatch(top):
        raise UserRtlError(f"[stage: input] invalid --top identifier {top!r} (expected [A-Za-z_][A-Za-z0-9_]*)")

    rtl, build = Path(rtl_path).resolve(), Path(build_dir).resolve()
    xdc = Path(xdc_path).resolve() if xdc_path is not None else None
    if mode == "arm" and xdc is not None:
        raise UserRtlError("[stage: arm-ports] --xdc cannot be used with --mode arm")
    if xdc is not None and not xdc.is_file():
        raise UserRtlError(f"[stage: xdc-parse] {xdc}:1: file not found")
    vhdl_std = "08" if vhdl_std is None else vhdl_std
    if vhdl_std not in VHDL_STDS:
        raise UserRtlError(f"[stage: input] unsupported --vhdl-std {vhdl_std!r} (expected 08, 93, or 93c)")

    cache_root = build / "user-rtl-cache"
    search_root = rtl if rtl.is_dir() else rtl.parent
    exclude_dirs = {cache_root} | ({build} if build != search_root and search_root in build.parents else set())
    if project:
        vhdl_files = [s.path for s in project.sources if s.path.suffix.lower() in SUPPORTED_VHDL_EXTS]
        libraries = [s.library for s in project.sources if s.path.suffix.lower() in SUPPORTED_VHDL_EXTS]
        verilog_files = [s.path for s in project.sources if s.path.suffix.lower() not in SUPPORTED_VHDL_EXTS]
        if not vhdl_files and not any(p.suffix.lower() in SUPPORTED_VERILOG_EXTS for p in verilog_files):
            raise UserRtlError("Vivado project contains only headers")
    else:
        verilog_files, vhdl_files = _discover_rtl_files(rtl, exclude_dirs=exclude_dirs)
        libraries = ["work"] * len(vhdl_files)

    language = ("mixed" if (vhdl_files and verilog_files) else "vhdl" if vhdl_files
                else "systemverilog" if any(p.suffix.lower() == ".sv" for p in verilog_files) else "verilog")

    verilator, verilator_root = _find_verilator()
    cxx, env = _find_cxx(), _clean_env(verilator_root)
    try:
        verilator_ver = probe_tool_version(verilator, ("--version",), env=env).splitlines()[0]
        cxx_ver, is_clang = _detect_cxx_profile(cxx, env)
        ghdl_path = _find_ghdl() if vhdl_files else None
        ghdl_ver = probe_tool_version(ghdl_path, ("--version",), env=env).splitlines()[0] if ghdl_path else ""
    except (OSError, subprocess.SubprocessError) as exc:
        raise UserRtlError(f"[stage: tool] failed to probe compiler/simulator version: {exc}") from exc
    opt_flags = _cxx_opt_flags(is_clang)

    snapshot, verilog_keys, vhdl_keys, include_map, include_spans, xdc_bytes = _snapshot_inputs(rtl, verilog_files, vhdl_files, xdc, project)
    if project and project.constraints and xdc is None:
        xdc = project.path.with_suffix(".merged.xdc")
        xdc_bytes = b"".join(f"# Source: {json.dumps(project.label(p))}\n".encode() + p.read_bytes() + b"\n" for p in project.constraints)
    effective = _compute_effective_sources(snapshot, vhdl_keys, include_map, include_spans=include_spans)
    cache_key = _compute_cache_key(
        effective, verilog_keys, vhdl_keys, include_map, top,
        rtl.stem.lower() if (vhdl_files and not verilog_files and not top) else "",
        xdc_bytes, vhdl_std, mode, verilator_ver, ghdl_ver, cxx_ver, opt_flags, project,
    )
    cache_root.mkdir(parents=True, exist_ok=True)
    cache_dir, final_manifest, lock_path = cache_root / cache_key, cache_root / cache_key / "manifest.json", cache_root / f".lock-{cache_key[:16]}"

    if not rebuild and final_manifest.is_file():
        with file_lock(lock_path, shared=True):
            if (hit := _try_load_cached(cache_key, cache_dir, final_manifest, mode)) is not None:
                return hit

    with file_lock(lock_path, cancel_check=cancel_check):
        if not rebuild and (hit := _try_load_cached(cache_key, cache_dir, final_manifest, mode)) is not None:
            return hit

        tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
        tmp_dir.mkdir(parents=True, exist_ok=False)
        user_dir = None if project and project.archive_root else search_root
        try:
            staged_v, staged_vhdl, inc_dirs, staged_xdc = _materialize_snapshot(tmp_dir / "snapshot", effective, verilog_keys, vhdl_keys, xdc_bytes)
            xdc_res = None
            if staged_xdc is not None:
                if xdc is None:
                    raise UserRtlError("[stage: xdc-parse] internal error: xdc path missing")
                try:
                    xdc_res = parse_xdc(staged_xdc)
                except XdcParseError as exc:
                    raise UserRtlError(str(exc).replace(str(staged_xdc), str(xdc))) from exc

            all_v, ast_top, sel_lib, vhdl_stripped = list(staged_v), top, None, {}
            if staged_vhdl:
                if ghdl_path is None:
                    raise UserRtlError("[stage: tool] GHDL path missing for VHDL sources")
                synth, vhdl_top, sel_lib, vhdl_stripped = _ingest_vhdl(
                    ghdl_path, staged_vhdl, staged_v, rtl, top, vhdl_std, tmp_dir / "ghdl_work", env,
                    cancel_check, libraries, project.top_lib if project else None,
                )
                all_v, ast_top = [*synth, *all_v], vhdl_top

            top_module, ports = _discover_ports_ast(verilator, all_v, ast_top, tmp_dir / "ast_mdir", tmp_dir / "ast.json", inc_dirs, env, cancel_check)
            if sel_lib and ast_top and top_module.lower() == ast_top.lower():
                ports = _restore_vhdl_ranges(staged_vhdl, libraries, sel_lib, top_module, ports, vhdl_stripped)

            arm_port_map: dict[str, RtlPort] | None = None
            if mode == "arm":
                arm_port_map, bindings = _map_ports_arm(ports, top_module)
                pmod_ssd_hint, has_pmod = None, False
            else:
                if xdc_res is not None:
                    assert xdc is not None
                    bindings, pmod_ssd_hint = _map_ports_with_xdc(ports, xdc_res.bindings, xdc), xdc_res.pmod_ssd_hint
                else:
                    bindings, pmod_ssd_hint = _map_ports_conventional(ports, top_module), None
                has_pmod = any(b.signal == "pmod" for b in bindings)
            has_vga = any(b.signal.startswith("vga_") for b in bindings)

            mdir = tmp_dir / "mdir"
            mdir.mkdir(parents=True, exist_ok=True)
            lint = _run([
                str(verilator), "--cc", "--Mdir", str(mdir), "--prefix", "Vvzlab_user", "--top-module", top_module,
                "--assert", "--threads", "1", "--no-timing", "--output-split", "0", "-O3", "--x-assign", "fast",
                "--x-initial", "unique", *VERILATOR_LINT, *(f"-I{i}" for i in inc_dirs), *(str(p) for p in all_v),
            ], stage="verilator-cc", cwd=mdir, env=env, cancel_check=cancel_check)
            for note in _design_notes(_user_paths(lint.stderr, tmp_dir / "snapshot", user_dir)):
                print(f"Design note: {note}", file=sys.stderr, flush=True)

            verilated_srcs = [p for p in sorted(mdir.glob("Vvzlab_user*.cpp")) if p.name != "Vvzlab_user__ALL.cpp"]
            unity_h = "Vvzlab_user__vzlab_unity.hpp"
            (mdir / unity_h).write_text("\n".join([
                "#pragma once", "#pragma GCC system_header", '#include "Vvzlab_user.h"', '#include "Vvzlab_user___024root.h"',
                '#include "Vvzlab_user__Syms.h"', '#include "verilated.h"', *(f'#include "{p.name}"' for p in verilated_srcs), "",
            ]), encoding="utf-8")

            exports_map, fixture_cpp, batch_tier = tmp_dir / "user_exports.map", tmp_dir / "user_fixture.cpp", None
            if mode == "arm":
                assert arm_port_map is not None
                arm_exp = "vzlab_arm_model_entry_v1; vzlab_arm_model_ext_entry_v1;" if has_vga else "vzlab_arm_model_entry_v1;"
                exports_map.write_text(f"{{ global: {arm_exp} local: *; }};\n", encoding="utf-8")
                fixture_cpp.write_text(_emit_arm_shim_cpp(ports, arm_port_map, unity_h), encoding="utf-8")
            else:
                plan = _analyze_verilated_root(mdir, ports, bindings)
                batch_tier = plan.tier_name
                exports_map.write_text("{ global: vzlab_model_entry_v1; vzlab_model_ext_entry_v1; vzlab_model_batch_entry_v1; local: *; };\n", encoding="utf-8")
                fixture_cpp.write_text(_emit_shim_cpp(top_module, ports, bindings, has_pmod, has_vga, plan, unity_h), encoding="utf-8")

            rt_flags = [
                *opt_flags, "-fPIC", "-fvisibility=hidden", "-fvisibility-inlines-hidden",
                "-DVM_COVERAGE=0", "-DVM_SC=0", "-DVM_TRACE=0", "-DVM_TRACE_FST=0", "-DVM_TRACE_SAIF=0", "-DVM_TRACE_VCD=0",
                "-DVL_USER_FATAL", "-isystem", str(verilator_root / "include"), "-isystem", str(verilator_root / "include/vltstd"),
            ]
            rt_objs = _ensure_cached_verilator_runtime(cache_root, cxx, cxx_ver, verilator_ver, verilator_root, rt_flags, env, cancel_check=cancel_check)

            common_flags = [*rt_flags, f"-I{ROOT / 'src'}", "-isystem", str(mdir)]
            obj_dir = tmp_dir / "obj"
            obj_dir.mkdir(parents=True, exist_ok=True)
            jobs = [(fixture_cpp, obj_dir / "user_fixture.o", True)]

            def _compile_one(job: tuple[Path, Path, bool]) -> None:
                src, obj, strict = job
                _run([str(cxx), *common_flags, *(["-Wall", "-Wextra", "-Wpedantic", "-Werror"] if strict else []),
                      "-c", str(src), "-o", str(obj)], stage="cxx-compile", cancel_check=cancel_check, env=env)

            if len(jobs) == 1:
                _compile_one(jobs[0])
            else:
                with ThreadPoolExecutor(max_workers=min(4, len(jobs))) as pool:
                    list(pool.map(_compile_one, jobs))

            tmp_so = tmp_dir / "libvzlab_user_model.so"
            _run([str(cxx), *opt_flags, "-fPIC", "-shared", "-Wl,-Bsymbolic", f"-Wl,--version-script={exports_map}",
                  *(str(j[1]) for j in jobs), *(str(o) for o in rt_objs), "-o", str(tmp_so)],
                 stage="cxx-link", cancel_check=cancel_check, env=env)

            so_sha256 = _sha256_file(tmp_so)
            so_name = f"libvzlab_user_model.{so_sha256[:16]}.so"
            result = UserRtlResult(
                so_path=cache_dir / so_name, manifest_path=final_manifest, cache_key=cache_key, cache_hit=False,
                top_module=top_module, language=language, vhdl_std=vhdl_std, bindings=bindings,
                pmod_ssd_hint=pmod_ssd_hint, has_pmod=has_pmod, has_vga=has_vga, so_sha256=so_sha256, mode=mode,
                batch_tier=batch_tier, bindings_tsv_path=cache_dir / BINDINGS_TSV_NAME,
                binding_report=_binding_report(ports, bindings, xdc_res.ignored_clocks if xdc_res else 0) if mode == "pl" else "",
            )
            publish_cache_dir(
                cache_dir, {so_name: tmp_so},
                {BINDINGS_TSV_NAME: render_bindings_tsv(bindings, top_module, result.binding_report),
                 "manifest.json": json.dumps(result.to_manifest_dict(), indent=2) + "\n"},
            )
            return result
        except UserRtlError as exc:
            raise UserRtlError(_user_paths(str(exc), tmp_dir / "snapshot", user_dir)) from exc
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument("--xpr", type=Path, help="Vivado .xpr or archived .xpr.zip")
    inputs.add_argument("--rtl", type=Path, help="Path to user RTL file or directory")
    parser.add_argument("--build", type=Path, required=True, help="Build directory for user-rtl-cache")
    parser.add_argument("--top", help="Top module/entity name")
    parser.add_argument("--xdc", type=Path, help="Optional ZedBoard Rev D.2 .xdc constraints file")
    parser.add_argument("--vhdl-std", choices=VHDL_STDS, help="VHDL standard (08|93|93c)")
    parser.add_argument("--mode", choices=RTL_MODES, default="pl", help="Target ABI mode (pl|arm)")
    parser.add_argument("--rebuild", action="store_true", help="Force cache bypass and rebuild")
    args = parser.parse_args(argv)
    try:
        res = (build_vivado_rtl if args.xpr else build_user_rtl)(
            args.xpr or args.rtl, args.build, top=args.top, xdc_path=args.xdc,
            vhdl_std=args.vhdl_std, mode=args.mode, rebuild=args.rebuild,
        )
    except UserRtlError as exc:
        print(str(exc), file=sys.stderr)
        return 1
    print(json.dumps({**res.to_manifest_dict(), "cache_hit": res.cache_hit}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
