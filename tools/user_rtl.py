#!/usr/bin/env python3
"""Compile custom Verilog / SystemVerilog / VHDL user RTL into a VZLAB model DSO."""
from __future__ import annotations

import argparse
from collections.abc import Callable
from concurrent.futures import ThreadPoolExecutor
from dataclasses import asdict, dataclass, replace
import fcntl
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
import time

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))

from tools._build_common import (  # noqa: E402
    clean_env as _base_clean_env,
    file_lock,
    host_arch_fingerprint,
    is_ccache_wrapper as _is_ccache_wrapper,
    is_safe_cache_filename as _is_safe_cache_filename,
    probe_tool_version,
    run_bounded,
    sha256_bytes as _sha256_bytes,
    sha256_file as _sha256_file,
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
_DIRECTIVE_IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_$]*")
_TOP_IDENT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")

BINDINGS_TSV_NAME = "bindings.tsv"
BINDINGS_TSV_HEADER = "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted"
_UNBOUND_PREFIX = "Unbound (held low): "
_NONE_UNBOUND = "(none)"
_DEAD_CLOCK_PREFIX = "WARNING: probable dead clock: "
_CLOCK_PORT = re.compile(r"(?:i_)?(?:g|sys_?|fpga_?|board_?)?(?:clk|clock)(?:_?(?:i|in|100|100_?mhz))?", re.I)
_MAX_UNBOUND_NOTES = 64

VERILATOR_LINT = [
    "-Wno-fatal",
    "-Werror-MULTIDRIVEN",
    "-Wwarn-MULTIDRIVENPROC",
    "-Werror-MULTIDRIVENPROC",
    "-Wno-DECLFILENAME",
    "-Wno-UNUSEDSIGNAL",
    "-Wno-SYNCASYNCNET",
    "-Wno-PINCONNECTEMPTY",
    "-Wno-ASCRANGE",
]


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
        lo, hi = min(self.left, self.right), max(self.left, self.right)
        if bit_index < lo or bit_index > hi:
            raise UserRtlError(
                f"{context_msg}: bit index {bit_index} out of range for '{self.orig_name}[{self.left}:{self.right}]'"
            )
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
            "binding_report": self.binding_report,
            "pmod_ssd_hint": self.pmod_ssd_hint,
            "has_pmod": self.has_pmod,
            "has_vga": self.has_vga,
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
    for port in ports:
        if port.direction != "INPUT":
            continue
        for offset in range(port.width):
            name = port.orig_name + (f"[{port.source_index(offset)}]" if port.is_vector else "")
            pin = pins.get((port.cxx_name, offset))
            if pin:
                source = pin.ball or ("Y9" if pin.signal == "clk" else f"{pin.signal}[{pin.index}]")
                driven.append(f"{name}<-{source}" + (" (inverted)" if pin.inverted else ""))
            else:
                unbound.append(name)
            looks_like_clock = re.match(r"(?:g?clk|clock)", port.orig_name, re.I) or (
                not has_clock and port.width == 1 and re.search(r"clk|clock", port.orig_name, re.I)
            )
            if looks_like_clock and (not pin or pin.signal != "clk"):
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
    text = str(value)
    for ch in ("\t", "\r", "\n", "\x00"):
        text = text.replace(ch, " ")
    return text.strip() or "-"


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
            _tsv_field(b.ball or "-"),
            _tsv_field(b.signal),
            str(int(b.index)),
            _tsv_field(b.port_orig),
            str(int(b.source_bit if b.source_bit is not None else b.port_bit)),
            _tsv_field(b.direction),
            "1" if b.inverted else "0",
        )))
    return "\n".join(lines) + "\n"


def _ensure_bindings_tsv(cache_dir: Path, payload: str) -> Path | None:
    path = cache_dir / BINDINGS_TSV_NAME
    encoded = payload.encode("utf-8")
    try:
        if not os.path.islink(path) and path.is_file():
            fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
            with os.fdopen(fd, "rb") as fh:
                if fh.read(len(encoded) + 1) == encoded:
                    return path
        _write_atomic(path, encoded, mode=0o644)
        return path
    except OSError:
        return None


def _clean_env(verilator_root: Path | None = None) -> dict[str, str]:
    env = _base_clean_env()
    entries = [p for p in env.get("PATH", "").split(os.pathsep) if p]
    for fb in ("/usr/bin", "/bin", "/usr/local/bin"):
        if fb not in entries and Path(fb).is_dir():
            entries.append(fb)
    env["PATH"] = os.pathsep.join(entries)
    if verilator_root is not None:
        env["VERILATOR_ROOT"] = str(verilator_root)
    return env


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
    env_path = _clean_env()["PATH"]
    for name in ("c++", "g++", "clang++"):
        found = shutil.which(name, path=env_path)
        if found and not _is_ccache_wrapper(Path(found)):
            return Path(found)
    for direct in (Path("/usr/bin/c++"), Path("/usr/bin/g++"), Path("/usr/bin/clang++")):
        if direct.is_file() and os.access(direct, os.X_OK) and not _is_ccache_wrapper(direct):
            return direct
    raise UserRtlError("[stage: tool] non-ccache C++20 compiler not found")


def _run(
    cmd: list[str],
    stage: str,
    env: dict[str, str],
    cwd: Path | None = None,
    timeout: float = 120,
    *,
    cancel_check: Callable[[], None] | None = None,
    stdout_path: Path | None = None,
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
    lines = [
        re.sub(r"^\s+: \.\.\. ", "    ", line).rstrip()
        for line in text.splitlines()
        if not any(n in line for n in ("description see https://verilator", "verilator lint_off",
                                       "... See the manual at", "%Error: Exiting due to"))
    ]
    return "\n".join(lines)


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
            raise UserRtlError(
                f"[stage: input] unsupported RTL file extension {ext!r} for {rtl_path} "
                f"(expected one of {sorted(SUPPORTED_EXTS)})"
            )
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
    out: list[str] = []
    i, n = 0, len(text)
    while i < n:
        ch = text[i]
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            nl = text.find("\n", i + 2)
            i = n if nl == -1 else nl
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            end = text.find("*/", i + 2)
            chunk = text[i + 2 : n if end == -1 else end]
            out.append("\n" * chunk.count("\n"))
            i = n if end == -1 else end + 2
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
    i, n = 0, len(text)
    while i < n:
        ch = text[i]
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            nl = text.find("\n", i + 2)
            i = n if nl == -1 else nl
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            end = text.find("*/", i + 2)
            i = n if end == -1 else end + 2
            continue
        if ch == '"':
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] in ('"', "\n"):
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


def _rewrite_verilog_includes(
    text: str,
    file_includes: dict[str, str],
    source_path: Path,
    spans: list[tuple[int, int, str]] | None = None,
) -> str:
    if spans is None:
        spans = _find_verilog_includes(text, source_path)
    if not spans:
        return text
    parts: list[str] = []
    pos = 0
    for start, end, inc_name in spans:
        parts.append(text[pos:start])
        resolved_key = file_includes.get(inc_name)
        parts.append(text[start:end] if resolved_key is None else f'`include "{resolved_key}"')
        pos = end
    parts.append(text[pos:])
    return "".join(parts)


def _snapshot_inputs(
    rtl_path: Path,
    verilog_files: list[Path],
    vhdl_files: list[Path],
    xdc_path: Path | None,
    project: VivadoProject | None = None,
) -> tuple[dict[str, bytes], list[str], list[str], dict[str, dict[str, str]], dict[str, list[tuple[int, int, str]]], bytes | None]:
    """Read HDL sources, resolved Verilog includes (scanned once), and optional XDC into memory."""
    base_dir = (rtl_path if rtl_path.is_dir() else rtl_path.parent).resolve()
    cwd = Path.cwd().resolve()
    snap: dict[str, bytes] = {}
    verilog_keys: list[str] = []
    vhdl_keys: list[str] = []
    include_map: dict[str, dict[str, str]] = {}
    include_spans: dict[str, list[tuple[int, int, str]]] = {}
    visited_includes: set[Path] = set()
    archive = project.archive_root.resolve() if (project and project.archive_root) else None
    headers = [p for p in verilog_files if p.suffix.lower() in {".vh", ".svh"}]

    def _read_bytes(p: Path) -> bytes:
        try:
            return p.read_bytes()
        except OSError as exc:
            raise UserRtlError(f"[stage: input] cannot read {p}: {exc}") from exc

    def _key_for(p: Path, prefix: str) -> str:
        if archive:
            return f"{prefix}/{p.relative_to(archive).as_posix()}"
        if p.is_relative_to(base_dir):
            return f"{prefix}/{p.relative_to(base_dir).as_posix()}"
        if p.is_relative_to(cwd):
            return f"cwd/{p.relative_to(cwd).as_posix()}"
        return f"ext/{hashlib.sha256(str(p).encode('utf-8')).hexdigest()[:12]}/{p.name}"

    def _scan_includes(source_path: Path, source_key: str, raw_bytes: bytes) -> None:
        text = raw_bytes.decode("utf-8", errors="surrogateescape")
        spans = _find_verilog_includes(text, source_path)
        if spans:
            include_spans[source_key] = spans
        per_file = include_map.setdefault(source_key, {})
        for _, _, inc_name in spans:
            norm = inc_name.replace("\\", "/")
            relative = Path(norm)
            if relative.is_absolute() or PureWindowsPath(inc_name).drive or "\x00" in inc_name:
                if archive:
                    raise UserRtlError(f"unsafe archive include: {inc_name}")
                raise UserRtlError(f"[stage: verilog-include] {source_path}: unsafe absolute include path: {inc_name!r}")

            if archive:
                # Try sibling/header dirs inside archive first before rejecting relative .. climbs.
                cand_list = [
                    source_path.parent / relative,
                    base_dir / relative,
                    *(h.parent / relative for h in headers),
                    archive / relative,
                ]
                resolved: Path | None = None
                for cand in cand_list:
                    rcand = cand.resolve()
                    if rcand.is_relative_to(archive) and rcand.is_file():
                        resolved = rcand
                        break
                if resolved is None:
                    # Reject any unresolved include that would escape the archive root.
                    if not (source_path.parent / relative).resolve().is_relative_to(archive):
                        raise UserRtlError(f"unsafe archive include: {inc_name}")
                    continue
            else:
                cand_list = [
                    source_path.parent / relative,
                    base_dir / relative,
                    *(h.parent / relative for h in headers),
                    cwd / relative,
                ]
                resolved = None
                escaped_hit = False
                for cand in cand_list:
                    rcand = cand.resolve()
                    contained = rcand.is_relative_to(base_dir) or rcand.is_relative_to(cwd)
                    if rcand.is_file():
                        if contained:
                            resolved = rcand
                            break
                        escaped_hit = True
                if resolved is None:
                    if escaped_hit or (
                        ".." in relative.parts
                        and not (source_path.parent / relative).resolve().is_relative_to(base_dir)
                        and not (source_path.parent / relative).resolve().is_relative_to(cwd)
                    ):
                        raise UserRtlError(
                            f"[stage: verilog-include] {source_path}: include path escapes project root: {inc_name!r}"
                        )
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

    for vp in verilog_files:
        raw = _read_bytes(vp)
        key = _key_for(vp, "src")
        snap[key] = raw
        if vp not in headers:
            verilog_keys.append(key)
        _scan_includes(vp, key, raw)

    for hp in vhdl_files:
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

    return snap, verilog_keys, vhdl_keys, include_map, include_spans, xdc_bytes


def _compute_effective_sources(
    snapshot: dict[str, bytes],
    vhdl_keys: list[str],
    include_map: dict[str, dict[str, str]],
    include_spans: dict[str, list[tuple[int, int, str]]] | None = None,
) -> dict[str, bytes]:
    """Compute rewritten source bytes after Verilog `include path resolution."""
    vhdl_set = set(vhdl_keys)
    effective: dict[str, bytes] = {}
    for rel, raw in snapshot.items():
        file_includes = include_map.get(rel)
        if file_includes and rel not in vhdl_set:
            text = raw.decode("utf-8", errors="surrogateescape")
            spans = include_spans.get(rel) if include_spans is not None else None
            rewritten = _rewrite_verilog_includes(text, file_includes, Path(rel), spans=spans)
            effective[rel] = rewritten.encode("utf-8", errors="surrogateescape")
        else:
            effective[rel] = raw
    return effective


def _strip_vhdl_comments(text: str) -> str:
    """Strip VHDL -- comments and blank out string/char literals in one pass, preserving line positions."""
    n = len(text)
    chars = list(text)
    i = 0
    while i < n:
        ch = text[i]
        if ch == "-" and i + 1 < n and text[i + 1] == "-":
            while i < n and text[i] != "\n":
                chars[i] = " "
                i += 1
            continue
        if ch == "'" and i + 2 < n and text[i + 2] == "'":
            chars[i] = chars[i + 1] = chars[i + 2] = " "
            i += 3
            continue
        if ch == '"':
            chars[i] = " "
            i += 1
            while i < n:
                if text[i] == '"':
                    chars[i] = " "
                    if i + 1 < n and text[i + 1] == '"':
                        chars[i + 1] = " "
                        i += 2
                        continue
                    i += 1
                    break
                if text[i] != "\n":
                    chars[i] = " "
                i += 1
            continue
        i += 1
    return "".join(chars)


_VHDL_ENTITY_RE = re.compile(r"\bentity\s+([A-Za-z][A-Za-z0-9_]*)\s+is\b", re.IGNORECASE)
_VHDL_STD_LIBRARIES = frozenset({"ieee", "std", "work"})
_VHDL_LIB_CLAUSE_RE = re.compile(
    r"\blibrary\s+([A-Za-z][A-Za-z0-9_]*(?:\s*,\s*[A-Za-z][A-Za-z0-9_]*)*)\s*;",
    re.IGNORECASE,
)


def _discover_vhdl_entities(vhdl_files: list[Path], stripped_cache: dict[Path, str]) -> list[str]:
    entities: list[str] = []
    seen_lower: set[str] = set()
    for p in vhdl_files:
        for m in _VHDL_ENTITY_RE.finditer(stripped_cache[p]):
            name = m.group(1)
            if name.lower() not in seen_lower:
                seen_lower.add(name.lower())
                entities.append(name)
    return entities


def _find_root_vhdl_entities(vhdl_files: list[Path], entities: list[str], stripped_cache: dict[Path, str]) -> list[str]:
    """Identify VHDL entities not instantiated as sub-components (avoids false-matching signal/port types)."""
    if len(entities) <= 1:
        return entities
    all_text = "\n".join(stripped_cache[p] for p in vhdl_files)
    instantiated: set[str] = set()
    for ent in entities:
        e = re.escape(ent)
        # Match direct `entity lib.ent` OR `label : [component] ent [generic|port] map (`
        # while excluding declaration keywords (`signal/variable/constant/type/subtype/alias/file/attribute/shared`).
        direct_pat = re.compile(rf"\bentity\s+\w+\.{e}\b", re.IGNORECASE)
        comp_pat = re.compile(
            rf"(?<!\bsignal\s)(?<!\bvariable\s)(?<!\bconstant\s)(?<!\bsubtype\s)(?<!\btype\s)(?<!\balias\s)"
            rf"\b(?!signal\b|variable\b|constant\b|shared\b|file\b|alias\b|type\b|subtype\b|attribute\b|generic\b|port\b)"
            rf"\w+\s*:\s*(?:component\s+)?{e}\s+(?:generic|port)\s+map\b",
            re.IGNORECASE,
        )
        if direct_pat.search(all_text) or comp_pat.search(all_text):
            instantiated.add(ent.lower())
    return [e for e in entities if e.lower() not in instantiated] or entities


def _vhdl_std_flags(vhdl_std: str) -> list[str]:
    if vhdl_std == "08":
        return ["--std=08"]
    if vhdl_std == "93":
        return ["--std=93"]
    if vhdl_std == "93c":
        return ["--std=93c", "-fsynopsys", "-frelaxed-rules", "-fexplicit"]
    raise UserRtlError(f"[stage: input] unsupported VHDL standard {vhdl_std!r} (expected 08, 93, or 93c)")


def _sanitize_unused_vhdl_libraries(vhdl_files: list[Path]) -> dict[Path, str]:
    """Read & strip all VHDL files ONCE, commenting out unused non-standard libraries on staged copies."""
    if not vhdl_files:
        return {}
    raw_map: dict[Path, str] = {}
    masked_map: dict[Path, str] = {}
    for p in vhdl_files:
        raw = p.read_text(encoding="utf-8", errors="replace")
        raw_map[p] = raw
        masked_map[p] = _strip_vhdl_comments(raw)
    all_cleaned = "\n".join(masked_map[p] for p in vhdl_files)

    def _is_used(lib_name: str) -> bool:
        if lib_name.lower() in _VHDL_STD_LIBRARIES:
            return True
        return bool(re.search(
            rf"\b{re.escape(lib_name)}\s*\.\s*(?:[A-Za-z][A-Za-z0-9_]*|\\[^\\\n]+\\)",
            all_cleaned,
            re.IGNORECASE,
        ))

    for path in vhdl_files:
        raw = raw_map[path]
        masked = masked_map[path]
        n = len(raw)
        out_parts: list[str] = []
        pos = 0
        changed = False
        for match in _VHDL_LIB_CLAUSE_RE.finditer(masked):
            start, end = match.span()
            libs = [tok.strip() for tok in match.group(1).split(",") if tok.strip()]
            kept = [lib for lib in libs if _is_used(lib)]
            omitted = [lib for lib in libs if not _is_used(lib)]
            if not omitted:
                continue
            changed = True
            out_parts.append(raw[pos:start])
            nl_count = raw[start:end].count("\n")
            nl_pos = raw.find("\n", end)
            has_trailing = bool(masked[end : n if nl_pos == -1 else nl_pos].strip())
            omitted_str = ", ".join(omitted)
            if not kept:
                if not has_trailing:
                    repl = f"-- [vzlab] omitted unused library {omitted_str};"
                    if nl_count > 0:
                        repl += "\n-- [vzlab] omitted unused library (continued)" * nl_count
                else:
                    repl = " " if nl_count == 0 else ("\n" * nl_count)
            else:
                if not has_trailing:
                    repl = f"library {', '.join(kept)}; -- [vzlab] omitted unused library {omitted_str}"
                    if nl_count > 0:
                        repl += "\n-- [vzlab] omitted unused library (continued)" * nl_count
                else:
                    repl = f"library {', '.join(kept)};" + ("\n" * nl_count)
            out_parts.append(repl)
            pos = end
        if changed:
            out_parts.append(raw[pos:])
            new_text = "".join(out_parts)
            path.write_text(new_text, encoding="utf-8")
            masked_map[path] = _strip_vhdl_comments(new_text)
    return masked_map


def _ingest_vhdl(
    ghdl: Path,
    vhdl_files: list[Path],
    verilog_files: list[Path],
    rtl_path: Path,
    top: str | None,
    vhdl_std: str,
    work_dir: Path,
    env: dict[str, str],
    cancel_check: Callable[[], None] | None = None,
    libraries: list[str] | None = None,
    top_lib: str | None = None,
) -> tuple[list[Path], str | None, str | None, dict[Path, str]]:
    """Import VHDL in dependency-agnostic order, elaborate, and synthesize to Verilog."""
    work_dir.mkdir(parents=True, exist_ok=True)
    stripped_cache = _sanitize_unused_vhdl_libraries(vhdl_files)
    flags = [*_vhdl_std_flags(vhdl_std), "--workdir=.", "-P."]

    groups: dict[str, list[Path]] = {}
    for file, lib in zip(vhdl_files, libraries or ["work"] * len(vhdl_files), strict=True):
        groups.setdefault(lib, []).append(file)

    aliases: dict[Path, str] = {}
    for idx, file in enumerate(vhdl_files):
        aliases[file] = f"vzlab_src_{idx}.vhd"
        (work_dir / aliases[file]).symlink_to(file.resolve())

    def run_ghdl(args: list[str], stage: str, stdout_path: Path | None = None) -> None:
        try:
            _run([str(ghdl), *args], stage=stage, env=env, cwd=work_dir,
                 cancel_check=cancel_check, stdout_path=stdout_path)
        except UserRtlError as exc:
            raise UserRtlError(
                re.sub(r"vzlab_src_(\d+)\.vhd", lambda m: str(vhdl_files[int(m[1])]), str(exc))
            ) from exc

    entity_libs: dict[str, list[str]] = {}
    for lib, files in groups.items():
        run_ghdl(["-i", *flags, f"--work={lib}", *(aliases[f] for f in files)], "ghdl-analyze")
        for entity in _discover_vhdl_entities(files, stripped_cache):
            entity_libs.setdefault(entity.lower(), []).append(lib)

    def unit_library(unit: str) -> str:
        candidates = entity_libs.get(unit.lower(), ["work"])
        selected = candidates[-1]
        if top_lib and (not top or unit.lower() == top.lower()):
            selected = next((lib for lib in candidates if lib.lower() == top_lib.lower()), selected)
        return selected

    def unit_flags(unit: str) -> list[str]:
        return [*flags, "--work=" + unit_library(unit)]

    entities = _discover_vhdl_entities(vhdl_files, stripped_cache)
    if not verilog_files:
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
        run_ghdl(["-m", *unit_flags(vhdl_top), vhdl_top], "ghdl-analyze")
        synth_v = work_dir / "ghdl_synth.v"
        run_ghdl(["--synth", *unit_flags(vhdl_top), "--out=verilog", vhdl_top], "ghdl-synth", synth_v)
        return [synth_v], vhdl_top, unit_library(vhdl_top), stripped_cache

    if not entities:
        raise UserRtlError("[stage: ghdl-synth] no VHDL entity declaration found in mixed RTL sources")

    matched_vhdl_top = next((e for e in entities if top and e.lower() == top.lower()), None)
    if matched_vhdl_top is not None:
        units_to_synth = [matched_vhdl_top]
        verilator_top: str | None = matched_vhdl_top
    else:
        verilog_text = "\n".join(
            _strip_verilog_comments(p.read_text(encoding="utf-8", errors="replace")) for p in verilog_files
        )
        referenced = [
            ent for ent in entities
            if re.search(rf"\b{re.escape(ent)}\s*(?:#\s*\([^;]*\))?\s*\w+\s*\(", verilog_text, re.IGNORECASE)
        ]
        units_to_synth = referenced or _find_root_vhdl_entities(vhdl_files, entities, stripped_cache)
        verilator_top = top

    synth_files: list[Path] = []
    for idx, unit in enumerate(units_to_synth):
        run_ghdl(["-m", *unit_flags(unit), unit], "ghdl-analyze")
        synth_v = work_dir / f"ghdl_synth_{idx}.v"
        run_ghdl(["--synth", *unit_flags(unit), "--out=verilog", unit], "ghdl-synth", synth_v)
        synth_files.append(synth_v)
    return synth_files, verilator_top, (unit_library(matched_vhdl_top) if matched_vhdl_top else None), stripped_cache


def _restore_vhdl_ranges(
    files: list[Path],
    libraries: list[str],
    top_lib: str,
    top: str,
    ports: list[RtlPort],
    stripped_cache: dict[Path, str],
) -> list[RtlPort]:
    entity = re.compile(rf"\bentity\s+{re.escape(top)}\s+is\b(.*?)\bend\b", re.I | re.S)
    declaration = re.compile(
        r"\b(\w+(?:\s*,\s*\w+)*)\s*:\s*(?:(?:in|out|inout|buffer)\s+)?"
        r"(?:std_(?:u)?logic_vector|bit_vector|signed|unsigned)\s*"
        r"\(\s*(\d+)\s+(to|downto)\s+(\d+)\s*\)",
        re.I,
    )
    for path, library in zip(files, libraries, strict=True):
        if library.lower() != top_lib.lower():
            continue
        match = entity.search(stripped_cache[path])
        if not match:
            continue
        bounds = {
            name.strip().lower(): (int(left), int(right))
            for names, left, _, right in declaration.findall(match[1])
            for name in names.split(",")
        }
        return [
            replace(port, left=lim[0], right=lim[1], is_vector=True)
            if (lim := bounds.get(port.orig_name.lower())) and abs(lim[0] - lim[1]) + 1 == port.width
            else port
            for port in ports
        ]
    return ports


# ---------------------------------------------------------------------------
# Verilator AST port discovery & pin mapping
# ---------------------------------------------------------------------------
def _const_int(node: dict[str, object]) -> int | None:
    if node.get("type") != "CONST":
        return None
    name = str(node.get("name", "")).strip()
    m = re.match(r"^(?:(\d+))?'s?h([0-9a-fA-F_]+)$", name)
    if m:
        width_s, hex_s = m.groups()
        val = int(hex_s.replace("_", ""), 16)
        if width_s:
            w = int(width_s)
            if w > 0 and (val & (1 << (w - 1))):
                val -= 1 << w
        return val
    return int(name) if name.lstrip("-").isdigit() else None


def _extract_node_range(node: dict[str, object]) -> tuple[int, int] | None:
    rng = node.get("range")
    if isinstance(rng, str) and ":" in rng:
        try:
            ls, rs = rng.split(":", 1)
            return int(ls.strip()), int(rs.strip())
        except ValueError:
            pass
    rangep = node.get("rangep")
    if isinstance(rangep, list) and rangep and isinstance(rangep[0], dict):
        ln, rn = rangep[0].get("leftp"), rangep[0].get("rightp")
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
    if ntype == "REFDTYPE":
        target = str(node.get("refDTypep") or node.get("dtypep") or "")
        if target and target != "UNLINKED":
            return _resolve_dtype(target, dtype_map, seen)
    if ntype in ("UNPACKARRAYDTYPE", "NODEARRAYDTYPE"):
        raise UserRtlError(f"[stage: verilator-ast] unpacked array port type '{ntype}' is not supported at top-level")
    if ntype in ("STRUCTDTYPE", "UNIONDTYPE"):
        raise UserRtlError(
            "[stage: verilator-ast] packed/unpacked struct or union port types are not supported; "
            "top-level board ports must be scalar or 1D packed vectors"
        )
    if ntype == "PACKARRAYDTYPE":
        sub = str(node.get("subDTypep") or node.get("refDTypep") or "")
        if sub and sub != addr and sub != "UNLINKED":
            if _resolve_dtype(sub, dtype_map, set(seen))[3]:
                raise UserRtlError(
                    "[stage: verilator-ast] multi-dimensional packed array port is not supported; "
                    "top-level board ports must be scalar or 1D packed vectors"
                )
    if ntype in ("BASICDTYPE", "PACKARRAYDTYPE"):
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
    cancel_check: Callable[[], None] | None = None,
) -> tuple[str, list[RtlPort]]:
    ast_mdir.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(verilator), "--json-only", "--Mdir", str(ast_mdir), "--json-only-output", str(ast_json),
        *VERILATOR_LINT, *(f"-I{inc}" for inc in include_dirs),
    ]
    if top:
        cmd.extend(["--top-module", top])
    cmd.extend(str(p) for p in verilog_files)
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
        selected = next((m for m in modules if m.get("name") == top or m.get("origName") == top), None)
        if selected is None:
            selected = next(
                (m for m in modules if str(m.get("name", "")).lower() == top.lower() or str(m.get("origName", "")).lower() == top.lower()),
                None,
            )
    if selected is None:
        top_level = [m for m in modules if m.get("level") == 1]
        if len(top_level) == 1:
            selected = top_level[0]
        elif len(top_level) > 1:
            names = ", ".join(str(m.get("name")) for m in top_level)
            raise UserRtlError(f"[stage: verilator-ast] multiple top-level modules found ({names}); specify --top")
    if selected is None:
        raise UserRtlError("[stage: verilator-ast] could not identify top-level module in AST")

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
            raise UserRtlError(f"[stage: verilator-ast] port '{orig_name}' has unsupported direction {direction!r}")
        width, left, right, is_vector = _resolve_dtype(str(stmt.get("dtypep", "")), dtype_map)
        if width < 1 or width > 64:
            raise UserRtlError(f"[stage: verilator-ast] port '{orig_name}' width {width} exceeds supported range [1..64]")
        ports.append(RtlPort(cxx_name, orig_name, direction, width, left, right, is_vector))
    return str(selected["name"]), ports


def _find_port_for_xdc(ports: list[RtlPort], port_name: str, xdc_path: Path, line: int) -> RtlPort:
    exact = [p for p in ports if p.orig_name == port_name or p.cxx_name == port_name]
    if len(exact) == 1:
        return exact[0]
    lower = [p for p in ports if p.orig_name.lower() == port_name.lower() or p.cxx_name.lower() == port_name.lower()]
    if len(lower) == 1:
        return lower[0]
    if len(lower) > 1:
        raise UserRtlError(f"[stage: xdc-parse] {xdc_path}:{line}: ambiguous case-insensitive match for port '{port_name}'")
    avail = ", ".join(p.orig_name for p in ports)
    raise UserRtlError(f"[stage: xdc-parse] {xdc_path}:{line}: RTL port '{port_name}' not found in top module (available: {avail})")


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
        if xb.signal in ("clk", "switches", "buttons") and port.direction != "INPUT":
            raise UserRtlError(f"{ctx}: ZedBoard signal '{xb.signal}' (ball {xb.ball}) requires INPUT port, got {port.direction} '{port.orig_name}'")
        if xb.signal in ("leds", "vga_r", "vga_g", "vga_b", "vga_hs", "vga_vs") and port.direction != "OUTPUT":
            raise UserRtlError(f"{ctx}: ZedBoard signal '{xb.signal}' (ball {xb.ball}) requires OUTPUT port, got {port.direction} '{port.orig_name}'")
        inverted = xb.signal == "reset_n" and port.orig_name.lower() in _ACTIVE_HIGH_RESETS
        bound_bits.add((port.cxx_name, bit_offset))
        bindings.append(PinBinding(xb.signal, xb.index, port.cxx_name, port.orig_name, bit_offset, port.direction, inverted, xb.ball))

    for port in ports:
        if port.direction == "INPUT" and port.width == 1:
            lname = port.orig_name.lower()
            if lname in _RESET_NAMES and (port.cxx_name, 0) not in bound_bits:
                bindings.append(PinBinding("reset_n", 0, port.cxx_name, port.orig_name, 0, "INPUT", lname in _ACTIVE_HIGH_RESETS, None))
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
    one_bit_inputs = [p for p in ports if p.direction == "INPUT" and p.width == 1]
    clock_like = [p for p in one_bit_inputs if _CLOCK_PORT.fullmatch(p.orig_name)]
    if any(p.orig_name.lower() in ("clk", "gclk", "clock") for p in one_bit_inputs) or len(clock_like) != 1:
        clock_like = []
    pmod_bases = {"ja": 0, "jb": 8, "jc": 16, "jd": 24, "pmod": 0}

    for port in ports:
        lname = port.orig_name.lower()
        if port.direction == "INPUT":
            if (lname in ("clk", "gclk", "clock") and port.width == 1) or port in clock_like:
                bind_bit("clk", 0, port, 0)
            elif lname in _ACTIVE_LOW_RESETS and port.width == 1:
                bind_bit("reset_n", 0, port, 0, False)
            elif lname in _ACTIVE_HIGH_RESETS and port.width == 1:
                bind_bit("reset_n", 0, port, 0, True)
            elif lname in ("sw", "switches"):
                for bit in range(min(port.width, 8)):
                    bind_bit("switches", bit, port, bit)
            elif lname in ("btn", "buttons", "btns"):
                for bit in range(min(port.width, 5)):
                    bind_bit("buttons", bit, port, bit)
            elif lname.replace("_", "") in single_btn and port.width == 1:
                bind_bit("buttons", single_btn[lname.replace("_", "")], port, 0)
            elif lname in pmod_bases:
                base, limit = pmod_bases[lname], (32 if lname == "pmod" else 8)
                for bit in range(min(port.width, limit)):
                    bind_bit("pmod", base + bit, port, bit)
        elif port.direction == "OUTPUT":
            if lname in ("led", "leds"):
                for bit in range(min(port.width, 8)):
                    bind_bit("leds", bit, port, bit)
            elif lname in pmod_bases:
                base, limit = pmod_bases[lname], (32 if lname == "pmod" else 8)
                for bit in range(min(port.width, limit)):
                    bind_bit("pmod", base + bit, port, bit)
            elif lname in ("vga_r", "vga_g", "vga_b"):
                for bit in range(min(port.width, 4)):
                    bind_bit(lname, bit, port, bit)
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
        n_bits = port.width if sig in ("switches", "buttons", "gpio") else 1
        for bit in range(n_bits):
            bindings.append(PinBinding(sig, bit, port.cxx_name, port.orig_name, bit, port.direction, False, None))

    missing: list[str] = []
    for name, req_dir, req_width in _ARM_MANDATORY_PORTS:
        port = by_lower.get(name)
        if port is None:
            missing.append(f"{name}:{req_dir.lower()}[{req_width}]")
            continue
        if port.direction != req_dir:
            raise UserRtlError(f"[stage: arm-ports] top module '{top_module}' port '{port.orig_name}' must be {req_dir}, got {port.direction}")
        if port.width != req_width:
            raise UserRtlError(f"[stage: arm-ports] top module '{top_module}' port '{port.orig_name}' must have width {req_width}, got {port.width}")
        _bind(name, port)
    if missing:
        raise UserRtlError(f"[stage: arm-ports] top module '{top_module}' is missing required AXI4-Lite/clock/reset ports: {', '.join(missing)}")

    for opt_name, req_dir, min_w, max_w in (
        ("switches", "INPUT", 1, 32), ("buttons", "INPUT", 1, 32),
        ("count_observed", "OUTPUT", 1, 32), ("ticks_observed", "OUTPUT", 1, 32), ("irq", "OUTPUT", 1, 1),
    ):
        port = by_lower.get(opt_name)
        if port is None:
            continue
        if port.direction != req_dir:
            raise UserRtlError(f"[stage: arm-ports] optional port '{port.orig_name}' must be {req_dir}, got {port.direction}")
        if not (min_w <= port.width <= max_w):
            raise UserRtlError(f"[stage: arm-ports] optional port '{port.orig_name}' width {port.width} out of range [{min_w}..{max_w}]")
        _bind({"count_observed": "count", "ticks_observed": "ticks"}.get(opt_name, opt_name), port)

    gpio_aliases = [by_lower[n] for n in ("gpio_observed", "leds", "led") if n in by_lower]
    if len(gpio_aliases) > 1:
        raise UserRtlError(
            f"[stage: arm-ports] conflicting GPIO/LED output ports ({', '.join(p.orig_name for p in gpio_aliases)}); "
            "provide at most one of gpio_observed, leds, or led"
        )
    if gpio_aliases:
        gp = gpio_aliases[0]
        if gp.direction != "OUTPUT":
            raise UserRtlError(f"[stage: arm-ports] optional port '{gp.orig_name}' must be OUTPUT, got {gp.direction}")
        if not (1 <= gp.width <= 32):
            raise UserRtlError(f"[stage: arm-ports] optional port '{gp.orig_name}' width {gp.width} out of range [1..32]")
        _bind("gpio", gp)

    for sig, names, max_w in (
        ("vga_r", ("vga_r",), 4), ("vga_g", ("vga_g",), 4), ("vga_b", ("vga_b",), 4),
        ("vga_hs", ("vga_hs", "vga_hsync"), 1), ("vga_vs", ("vga_vs", "vga_vsync"), 1),
    ):
        found = [by_lower[n] for n in names if n in by_lower and by_lower[n].direction == "OUTPUT"]
        if not found:
            continue
        if len(found) > 1:
            raise UserRtlError(
                f"[stage: arm-ports] conflicting VGA output ports ({', '.join(p.orig_name for p in found)}); "
                f"provide at most one of {', '.join(names)}"
            )
        vp = found[0]
        if not (1 <= vp.width <= max_w):
            raise UserRtlError(f"[stage: arm-ports] optional port '{vp.orig_name}' width {vp.width} out of range [1..{max_w}]")
        mapped[sig] = vp
        for bit in range(vp.width):
            bindings.append(PinBinding(sig, bit, vp.cxx_name, vp.orig_name, bit, vp.direction, False, None))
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
    r"\s*(?:"
    r"(vlSelfRef\.[A-Za-z_][A-Za-z0-9_]*)"
    r"|(0[xX][0-9a-fA-F]+(?:ULL|UL|LL|U|L)?)"
    r"|([0-9]+(?:ULL|UL|LL|U|L)?)"
    r"|([A-Za-z_][A-Za-z0-9_]*)"
    r"|(<<|>>|!=|==|<=|>=|&&|\|\|)"
    r"|([()~!&|^+\-?:<>])"
    r")"
)
_C_CAST_MASKS = {
    "CData": 0xFF, "uint8_t": 0xFF, "SData": 0xFFFF, "uint16_t": 0xFFFF,
    "IData": 0xFFFFFFFF, "uint32_t": 0xFFFFFFFF, "QData": 0xFFFFFFFFFFFFFFFF, "uint64_t": 0xFFFFFFFFFFFFFFFF,
}
_U64_MASK = 0xFFFFFFFFFFFFFFFF


def _strip_ifdef_vl_debug(text: str) -> str:
    out: list[str] = []
    skip_depth = 0
    for line in text.splitlines(keepends=True):
        s = line.strip()
        if skip_depth == 0:
            if re.match(r"^#\s*ifdef\s+VL_DEBUG\b", s):
                skip_depth = 1
                continue
            out.append(line)
        else:
            if re.match(r"^#\s*if(?:def|ndef)?\b", s):
                skip_depth += 1
            elif re.match(r"^#\s*endif\b", s):
                skip_depth -= 1
    return "".join(out)


def _extract_brace_block(text: str, open_idx: int) -> tuple[str, int] | None:
    n = len(text)
    if open_idx < 0 or open_idx >= n or text[open_idx] != "{":
        return None
    depth = 0
    i = open_idx
    while i < n:
        ch = text[i]
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            nl = text.find("\n", i + 2)
            i = n if nl == -1 else nl
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            end = text.find("*/", i + 2)
            i = n if end == -1 else end + 2
            continue
        if ch in ('"', "'"):
            q = ch
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == q:
                    i += 1
                    break
                i += 1
            continue
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[open_idx + 1 : i], i
        i += 1
    return None


def _extract_cxx_function_body(text: str, func_name: str) -> str | None:
    m = re.search(
        rf"(?:^|\n)\s*(?:VL_ATTR_[A-Z_]+\s+)*(?:void|bool|CData(?:/\*[^*]*\*/)?)\s+{re.escape(func_name)}\s*\([^;{{}}]*\)\s*\{{",
        text, re.MULTILINE,
    )
    if not m:
        return None
    blk = _extract_brace_block(text, m.end() - 1)
    return blk[0] if blk is not None else None


def _is_empty_verilator_eval(body: str | None, expect_return_zero: bool) -> bool:
    if body is None:
        return False
    c = _strip_verilog_comments(body)
    c = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", c)
    c = re.sub(r"Vvzlab_user__Syms\s*\*[^;]*;", "", c)
    c = re.sub(r"auto\s*&\s*vlSelfRef\s*=\s*std::ref\s*\(\s*\*\s*vlSelf\s*\)\s*\.get\s*\(\s*\)\s*;", "", c).strip()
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
        if m.group(1) is not None:
            tokens.append(("VAR", m.group(1)[10:]))
        elif m.group(2) is not None or m.group(3) is not None:
            tokens.append(("NUM", m.group(2) or m.group(3)))
        elif m.group(4) is not None:
            tokens.append(("IDENT", m.group(4)))
        else:
            tokens.append(("OP", m.group(5) or m.group(6)))

    idx = 0
    peek = lambda: tokens[idx] if idx < len(tokens) else None

    def consume() -> tuple[str, str]:
        nonlocal idx
        tok = tokens[idx]
        idx += 1
        return tok

    def p_tern() -> int:
        val = p_lor()
        if peek() == ("OP", "?"):
            consume()
            tv = p_tern()
            if peek() != ("OP", ":"):
                raise ValueError("expected ':' in ternary")
            consume()
            fv = p_tern()
            return tv if val != 0 else fv
        return val

    def p_lor() -> int:
        val = p_land()
        while peek() == ("OP", "||"):
            consume()
            rhs = p_land()
            val = 1 if (val != 0 or rhs != 0) else 0
        return val

    def p_land() -> int:
        val = p_bor()
        while peek() == ("OP", "&&"):
            consume()
            rhs = p_bor()
            val = 1 if (val != 0 and rhs != 0) else 0
        return val

    def p_bor() -> int:
        val = p_bxor()
        while peek() == ("OP", "|"):
            consume()
            val = (val | p_bxor()) & _U64_MASK
        return val

    def p_bxor() -> int:
        val = p_band()
        while peek() == ("OP", "^"):
            consume()
            val = (val ^ p_band()) & _U64_MASK
        return val

    def p_band() -> int:
        val = p_eq()
        while peek() == ("OP", "&"):
            consume()
            val = (val & p_eq()) & _U64_MASK
        return val

    def p_eq() -> int:
        val = p_rel()
        while peek() in (("OP", "=="), ("OP", "!=")):
            op = consume()[1]
            rhs = p_rel()
            val = int(val == rhs) if op == "==" else int(val != rhs)
        return val

    def p_rel() -> int:
        val = p_shift()
        while peek() in (("OP", "<="), ("OP", ">="), ("OP", "<"), ("OP", ">")):
            op = consume()[1]
            rhs = p_shift()
            if op == "<=":
                val = int(val <= rhs)
            elif op == ">=":
                val = int(val >= rhs)
            elif op == "<":
                val = int(val < rhs)
            else:
                val = int(val > rhs)
        return val

    def p_shift() -> int:
        val = p_add()
        while peek() in (("OP", "<<"), ("OP", ">>")):
            op = consume()[1]
            rhs = p_add()
            val = 0 if rhs >= 64 else (((val << rhs) if op == "<<" else (val >> rhs)) & _U64_MASK)
        return val

    def p_add() -> int:
        val = p_unary()
        while peek() in (("OP", "+"), ("OP", "-")):
            op = consume()[1]
            rhs = p_unary()
            val = ((val + rhs) if op == "+" else (val - rhs)) & _U64_MASK
        return val

    def p_unary() -> int:
        tok = peek()
        if tok is None:
            raise ValueError("unexpected end of expression")
        if tok == ("OP", "~"):
            consume()
            return (~p_unary()) & _U64_MASK
        if tok == ("OP", "!"):
            consume()
            return 1 if p_unary() == 0 else 0
        if tok == ("OP", "-"):
            consume()
            return (-p_unary()) & _U64_MASK
        if tok == ("OP", "+"):
            consume()
            return p_unary()
        if (
            tok == ("OP", "(")
            and idx + 2 < len(tokens)
            and tokens[idx + 1][0] == "IDENT"
            and tokens[idx + 1][1] in _C_CAST_MASKS
            and tokens[idx + 2] == ("OP", ")")
        ):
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
    if not re.search(
        r"Vvzlab_user___024root___trigger_orInto__act_vec_vec\s*\(\s*vlSelfRef\.__VnbaTriggered\s*,\s*vlSelfRef\.__VactTriggered\s*\)\s*;\s*return\s*\(\s*0U?\s*\)\s*;\s*$",
        cleaned,
    ):
        return None
    for m_idx in re.finditer(r"vlSelfRef\.__VactTriggered\s*\[\s*([^\]]+)\s*\]", cleaned):
        if m_idx.group(1).strip() not in ("0", "0U", "0u"):
            return None
    trig_matches = list(re.finditer(r"vlSelfRef\.__VactTriggered\s*\[\s*0U?\s*\]\s*=\s*([^;]+);", cleaned))
    if len(trig_matches) != 1:
        return None
    trig_expr = trig_matches[0].group(1).strip()
    after_trig = cleaned[trig_matches[0].end():]
    prev_updates = {
        m.group(1): m.group(2).strip()
        for m in re.finditer(r"vlSelfRef\.(__Vtrigprevexpr[A-Za-z0-9_]*)\s*=\s*([^;]+);", after_trig)
    }
    referenced = set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", trig_expr))
    if clk_port_cxx not in referenced:
        return None

    non_clk_inputs, clk_prev_vars, other_prev_vars = [], [], []
    for var in sorted(referenced):
        if var == clk_port_cxx:
            continue
        if var in input_port_widths:
            non_clk_inputs.append(var)
        elif var in prev_updates:
            upd_refs = set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", prev_updates[var]))
            if not upd_refs or not all(r in input_port_widths for r in upd_refs):
                return None
            if upd_refs == {clk_port_cxx}:
                clk_prev_vars.append(var)
            elif clk_port_cxx in upd_refs:
                return None
            else:
                other_prev_vars.append(var)
        else:
            return None
    if not clk_prev_vars:
        return None
    covered = set()
    for pv in other_prev_vars:
        covered.update(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", prev_updates[pv]))
    if not set(non_clk_inputs).issubset(covered) or len(non_clk_inputs) > 6:
        return None
    if any(input_port_widths[inp] > 8 for inp in non_clk_inputs):
        return None

    combos: list[dict[str, int]] = [{}]
    for inp in non_clk_inputs:
        w = input_port_widths[inp]
        vals = [0, 1] if w == 1 else sorted(set([0, (1 << w) - 1, *(1 << b for b in range(w))]))
        combos = [{**c, inp: v} for c in combos for v in vals]
        if len(combos) > 128:
            return None

    nba_mask: int | None = None
    try:
        for base_env in combos:
            steady = dict(base_env)
            for pv in other_prev_vars:
                steady[pv] = _eval_c_u64_expr(prev_updates[pv], base_env)
            for clk_cur, clk_prev, expect_zero in ((0, 1, True), (0, 0, True), (1, 1, True), (1, 0, False)):
                ev = {**steady, clk_port_cxx: clk_cur}
                for cpv in clk_prev_vars:
                    ev[cpv] = _eval_c_u64_expr(prev_updates[cpv], {**base_env, clk_port_cxx: clk_prev})
                val = _eval_c_u64_expr(trig_expr, ev)
                if expect_zero:
                    if val != 0:
                        return None
                else:
                    if val == 0 or (nba_mask is not None and nba_mask != val):
                        return None
                    nba_mask = val
    except ValueError:
        return None
    return nba_mask


def _prove_ico_clk_unused(ico_body: str, clk_port_cxx: str, input_port_widths: dict[str, int]) -> bool:
    cleaned = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", _strip_verilog_comments(ico_body))
    if "__VicoExecute" not in cleaned and re.search(r"return\s*\(\s*0U?\s*\)\s*;\s*$", cleaned):
        return True
    m_exec = re.search(r"\bif\s*\(\s*__VicoExecute\s*\)\s*\{", cleaned)
    if not m_exec:
        return False
    exec_blk = _extract_brace_block(cleaned, m_exec.end() - 1)
    if exec_blk is None or re.search(r"__VicoTriggered\s*\[\s*1U?\s*\]", exec_blk[0]):
        return False
    if not re.search(rf"\bvlSelfRef\.{re.escape(clk_port_cxx)}\b", cleaned):
        return True
    m_trig = re.search(r"vlSelfRef\.__VicoTriggered\s*\[\s*0U?\s*\]\s*=\s*([^;]+);", cleaned[: m_exec.start()])
    if not m_trig:
        return False
    trig_expr = m_trig.group(1).strip()
    env: dict[str, int] = {}
    for var in set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", trig_expr)):
        if var == clk_port_cxx:
            env[var] = 1
        elif var in input_port_widths or var.startswith("__Vtrigprevexpr"):
            env[var] = 0
        else:
            return False
    try:
        clk_ico_mask = _eval_c_u64_expr(trig_expr, env)
    except ValueError:
        return False
    if clk_ico_mask == 0:
        return True

    body_cur = exec_blk[0].strip()
    while body_cur.startswith("{"):
        unwrapped = _extract_brace_block(body_cur, 0)
        if unwrapped is None or unwrapped[1] != len(body_cur) - 1:
            break
        body_cur = unwrapped[0].strip()

    pos, n = 0, len(body_cur)
    guard_re = re.compile(
        r"\s*if\s*\(\s*\(\s*(0[xX][0-9a-fA-F]+|[0-9]+)(?:ULL|UL|LL|U|L)?\s*&\s*vlSelfRef\.__VicoTriggered\s*\[\s*0U?\s*\]\s*\)\s*\)\s*\{"
    )
    saw_any = False
    while pos < n:
        while pos < n and body_cur[pos].isspace():
            pos += 1
        if pos >= n:
            break
        m_if = guard_re.match(body_cur, pos)
        if not m_if or (int(m_if.group(1), 0) & clk_ico_mask) != 0:
            return False
        blk = _extract_brace_block(body_cur, m_if.end() - 1)
        if blk is None:
            return False
        pos = blk[1] + 1
        if re.match(r"\s*else\b", body_cur[pos:]):
            return False
        saw_any = True
    return saw_any


def _analyze_verilated_root(mdir: Path, ports: list[RtlPort], bindings: list[PinBinding]) -> BatchCodegenPlan:
    clk_bindings = [b for b in bindings if b.signal == "clk" and b.direction == "INPUT"]
    port_by_cxx = {p.cxx_name: p for p in ports}
    if (
        len(clk_bindings) != 1 or clk_bindings[0].port_bit != 0 or clk_bindings[0].inverted
        or clk_bindings[0].port_cxx not in port_by_cxx or port_by_cxx[clk_bindings[0].port_cxx].width != 1
    ):
        return BatchCodegenPlan("tier1", 10, None, 0, (), (), "no single 1-bit clk input")

    clk_cxx = clk_bindings[0].port_cxx
    root_h = mdir / "Vvzlab_user___024root.h"
    hot_cpps = sorted(p for p in mdir.glob("Vvzlab_user___024root__*.cpp") if not p.name.endswith("__Slow.cpp"))
    if not root_h.is_file() or not hot_cpps:
        return BatchCodegenPlan("tier1", 10, clk_cxx, 0, (), (), "missing root header or hot cpp")

    root_h_text = root_h.read_text(encoding="utf-8", errors="replace")
    hot_nodebug = _strip_ifdef_vl_debug("\n".join(p.read_text(encoding="utf-8", errors="replace") for p in hot_cpps))
    if _VERILATOR_FORBIDDEN_HOT_RE.search(_strip_verilog_comments(hot_nodebug)):
        return BatchCodegenPlan("tier1", 10, clk_cxx, 0, (), (), "fatal/display/time/mt construct in root eval")

    bodies = {
        k: _extract_cxx_function_body(hot_nodebug, f"Vvzlab_user___024root___eval_{k}")
        for k in ("sample", "inact", "obs", "react", "postponed", "ico", "act", "nba")
    }
    if not (
        _is_empty_verilator_eval(bodies["sample"], False)
        and _is_empty_verilator_eval(bodies["inact"], True)
        and _is_empty_verilator_eval(bodies["obs"], True)
        and _is_empty_verilator_eval(bodies["react"], True)
        and _is_empty_verilator_eval(bodies["postponed"], False)
        and bodies["ico"] is not None and bodies["act"] is not None and bodies["nba"] is not None
    ):
        return BatchCodegenPlan("tier1", 10, clk_cxx, 0, (), (), "non-empty aux eval phases")

    m_state = re.search(
        r"//\s*DESIGN SPECIFIC STATE\s*\n(.*?)(?://\s*(?:INTERNAL VARIABLES|CONSTRUCTORS)\b)",
        root_h_text, re.DOTALL,
    )
    if not m_state:
        return BatchCodegenPlan("tier1.5", 15, clk_cxx, 0, (), (), "unrecognized root state section")

    sra_eligible = bool(re.search(
        r"\bVvzlab_user___024root\s*\(\s*Vvzlab_user__Syms\s*\*\s*\w+\s*,\s*const\s+char\s*\*\s*\w+\s*\)\s*;",
        root_h_text,
    ))
    sra_fields: list[str] = []
    clk_trig_prev: list[str] = []
    sra_bytes = act_words = nba_words = 0
    vl_io_re = re.compile(r"^VL_(?:IN|OUT)(8|16|64|)\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*,[^)]*\)\s*;$")
    scalar_re = re.compile(r"^(CData|SData|IData|QData)(?:/\*[^*]*\*/)?\s+([A-Za-z_][A-Za-z0-9_]*)\s*;$")
    trig_re = re.compile(r"^VlUnpacked<\s*QData(?:/\*[^*]*\*/)?\s*,\s*(\d+)\s*>\s+(__V(?:stl|ico|act|nba)Triggered)\s*;$")
    sizes = {"8": 1, "16": 2, "": 4, "64": 8, "CData": 1, "SData": 2, "IData": 4, "QData": 8}
    bookkeeping = frozenset({"__VstlDidInit", "__VicoDidInit", "__VactDidInit", "__VstlFirstIteration", "__VicoFirstIteration"})

    for raw_line in m_state.group(1).splitlines():
        line = re.sub(r"//.*$", "", raw_line).strip()
        if not line or line in ("struct {", "};"):
            continue
        if m := vl_io_re.match(line):
            sra_bytes += sizes[m.group(1)]
            sra_fields.append(m.group(2))
        elif m := scalar_re.match(line):
            ctype, fname = m.group(1), m.group(2)
            if fname.startswith(f"__Vtrigprevexpr___TOP__{clk_cxx}__"):
                clk_trig_prev.append(fname)
            elif not fname.startswith("__Vtrigprevexpr") and fname not in bookkeeping:
                sra_bytes += sizes[ctype]
                sra_fields.append(fname)
        elif m := trig_re.match(line):
            if m.group(2) == "__VactTriggered":
                act_words = int(m.group(1))
            elif m.group(2) == "__VnbaTriggered":
                nba_words = int(m.group(1))
        else:
            sra_eligible = False

    if sra_bytes > 4096 or not sra_fields:
        sra_eligible = False
    if act_words != 1 or nba_words != 1:
        return BatchCodegenPlan("tier1.5", 15, clk_cxx, 0, (), tuple(clk_trig_prev), "multi-word act/nba triggers")
    in_widths = {p.cxx_name: p.width for p in ports if p.direction == "INPUT"}
    nba_mask = _prove_act_pure_posedge_clk(bodies["act"], clk_cxx, in_widths)
    if nba_mask is None:
        return BatchCodegenPlan("tier1.5", 15, clk_cxx, 0, (), tuple(clk_trig_prev), "act not provably pure posedge clk")
    if not _prove_ico_clk_unused(bodies["ico"], clk_cxx, in_widths):
        return BatchCodegenPlan("tier1.5", 15, clk_cxx, 0, (), tuple(clk_trig_prev), "clk used in eval_ico")

    if sra_eligible:
        return BatchCodegenPlan("tier3b", 31, clk_cxx, nba_mask, tuple(sra_fields), tuple(clk_trig_prev),
                                f"pure posedge {clk_cxx} (mask=0x{nba_mask:x}), scalar root {sra_bytes}B <= 4096B")
    return BatchCodegenPlan("tier3a", 30, clk_cxx, nba_mask, (), tuple(clk_trig_prev),
                            f"pure posedge {clk_cxx} (mask=0x{nba_mask:x}), non-scalar or >4KiB root")


# ---------------------------------------------------------------------------
# Ultra-lean C++20 Policy Glue Generators (powered by user_rtl_shim_common.hpp)
# ---------------------------------------------------------------------------
def _width_mask_u32(width: int) -> str:
    return "0xFFFFFFFFu" if width >= 32 else f"0x{(1 << width) - 1:X}u"


def _emit_shim_cpp(
    top_module: str,
    ports: list[RtlPort],
    bindings: list[PinBinding],
    has_pmod: bool,
    has_vga: bool,
    plan: BatchCodegenPlan,
    unity_header: str,
) -> str:
    in_by_port: dict[str, list[PinBinding]] = {}
    for b in bindings:
        if b.direction == "INPUT":
            in_by_port.setdefault(b.port_cxx, []).append(b)

    in_lines: list[str] = []
    for port in (p for p in ports if p.direction == "INPUT"):
        pb = in_by_port.get(port.cxx_name)
        if not pb:
            in_lines.append(f"        r.{port.cxx_name} = 0;")
            continue
        in_lines.append("        { uint64_t acc = 0ULL;")
        for b in pb:
            if b.signal == "clk":
                expr = "static_cast<uint64_t>(in->clk & 1u)"
            elif b.signal == "reset_n":
                expr = "static_cast<uint64_t>((in->reset_n & 1u) ^ 1u)" if b.inverted else "static_cast<uint64_t>(in->reset_n & 1u)"
            elif b.signal == "switches":
                expr = f"static_cast<uint64_t>((in->switches >> {b.index}u) & 1u)"
            elif b.signal == "buttons":
                expr = f"static_cast<uint64_t>((in->buttons >> {b.index}u) & 1u)"
            elif b.signal == "pmod":
                expr = f"static_cast<uint64_t>(ext_in ? ((ext_in->pmod_in >> {b.index}u) & 1u) : 0u)"
            else:
                expr = "0ULL"
            in_lines.append(f"          acc |= ({expr} << {b.port_bit}u);")
        in_lines.append(f"          r.{port.cxx_name} = static_cast<std::decay_t<decltype(r.{port.cxx_name})>>(acc); }}")

    led_lines, pmod_lines, rgb_lines, hs_lines, vs_lines = [], [], [], [], []
    pmod_oe_mask = 0
    for b in bindings:
        if b.direction != "OUTPUT":
            continue
        bit = f"((static_cast<uint64_t>(s.{b.port_cxx}) >> {b.port_bit}u) & 1ULL)"
        if b.signal == "leds":
            led_lines.append(f"        val = static_cast<uint8_t>(val | ({bit} << {b.index}u));")
        elif b.signal == "pmod":
            pmod_lines.append(f"        val |= static_cast<uint32_t>({bit} << {b.index}u);")
            pmod_oe_mask |= 1 << b.index
        elif b.signal == "vga_r":
            rgb_lines.append(f"        val |= static_cast<uint32_t>({bit} << {8 + b.index}u);")
        elif b.signal == "vga_g":
            rgb_lines.append(f"        val |= static_cast<uint32_t>({bit} << {4 + b.index}u);")
        elif b.signal == "vga_b":
            rgb_lines.append(f"        val |= static_cast<uint32_t>({bit} << {b.index}u);")
        elif b.signal == "vga_hs":
            hs_lines.append(f"        val = static_cast<uint8_t>({bit});")
        elif b.signal == "vga_vs":
            vs_lines.append(f"        val = static_cast<uint8_t>({bit});")

    identity = f"{top_module}/user-rtl/verilator-5.052/private-v2".replace("\\", "\\\\").replace('"', '\\"')
    clk = plan.clk_port_cxx
    tier = plan.tier_code
    if tier in (31, 30, 15) and clk is None:
        raise UserRtlError(f"[stage: shim] internal error: tier {tier} requires a clock port")

    extra_hooks: list[str] = []
    if clk is not None:
        extra_hooks.append(f"    VZLAB_ALWAYS_INLINE static void set_clk(RootT& s, uint8_t v) noexcept {{ s.{clk} = v; }}")
        extra_hooks.append(f"    VZLAB_ALWAYS_INLINE static void set_top_clk(TopT& r, uint8_t v) noexcept {{ r.{clk} = v; }}")
    else:
        extra_hooks.append("    VZLAB_ALWAYS_INLINE static void set_top_clk(TopT&, uint8_t) noexcept {}")

    if tier in (31, 30):
        extra_hooks.append(
            f"    VZLAB_ALWAYS_INLINE static void step_nba(RootT& s) noexcept "
            f"{{ s.__VnbaTriggered[0U] = 0x{plan.nba_mask:X}ULL; Vvzlab_user___024root___eval_nba(&s); }}"
        )
        if tier == 31:
            copies = " ".join(f"dst.{f} = src.{f};" for f in plan.sra_fields)
            extra_hooks.append(f"    VZLAB_ALWAYS_INLINE static void copy_sra_state(RootT& dst, const RootT& src) noexcept {{ {copies} }}")
        prev_resets = " ".join(f"rp->{tp} = 0u;" for tp in plan.clk_trig_prev_fields)
        extra_hooks.append(
            f"    VZLAB_ALWAYS_INLINE static void sync_tier3_exit(RootT* const rp) noexcept "
            f"{{ rp->{clk} = 0u; {prev_resets} rp->__VnbaTriggered[0U] = 0ULL; rp->__VactTriggered[0U] = 0ULL; }}"
        )
    elif tier == 15:
        extra_hooks.extend([
            "    VZLAB_ALWAYS_INLINE static void direct_eval_edge(RootT* const __restrict rp) {",
            "        uint32_t ico = 0u;",
            "        while (Vvzlab_user___024root___eval_ico(rp, static_cast<CData>(++ico == 1u))) {",
            '            if (VL_UNLIKELY(ico > 10000u)) throw std::runtime_error("ICO evaluation did not converge");',
            "        }",
            "        uint32_t nba_iter = 0u;",
            "        do {",
            "            uint32_t act_iter = 0u;",
            "            while (Vvzlab_user___024root___eval_act(rp)) {",
            '                if (VL_UNLIKELY(++act_iter > 10000u)) throw std::runtime_error("ACT evaluation did not converge");',
            "            }",
            '            if (VL_UNLIKELY(++nba_iter > 10000u)) throw std::runtime_error("NBA evaluation did not converge");',
            "        } while (Vvzlab_user___024root___eval_nba(rp));",
            "    }",
        ])

    return "\n".join([
        f'#include "{unity_header}"',
        "#define VZLAB_SHIM_DEFINE_VL_FATAL 1",
        '#include "model/user_rtl_shim_common.hpp"',
        "",
        f"// VZLAB batch codegen: {plan.tier_name} (code={tier}): {plan.reason}",
        "namespace {",
        "struct DesignPolicy {",
        "    using ContextT = VerilatedContext;",
        "    using TopT = Vvzlab_user;",
        "    using RootT = Vvzlab_user___024root;",
        f"    static constexpr uint32_t kTier = {tier}u;",
        f"    static constexpr bool kHasLeds = {'true' if led_lines else 'false'};",
        f"    static constexpr bool kHasPmod = {'true' if has_pmod else 'false'};",
        f"    static constexpr bool kHasPmodOut = {'true' if pmod_lines else 'false'};",
        f"    static constexpr bool kHasVga = {'true' if has_vga else 'false'};",
        f"    static constexpr uint32_t kPmodOeMask = 0x{pmod_oe_mask:08X}u;",
        "    template <typename S> VZLAB_ALWAYS_INLINE static uint8_t read_leds(const S& s) noexcept {",
        "        (void)s; uint8_t val = 0u;", *led_lines, "        return val; }",
        "    template <typename S> VZLAB_ALWAYS_INLINE static uint32_t read_pmod_out(const S& s) noexcept {",
        "        (void)s; uint32_t val = 0u;", *pmod_lines, "        return val; }",
        "    template <typename S> VZLAB_ALWAYS_INLINE static uint32_t read_vga_rgb(const S& s) noexcept {",
        "        (void)s; uint32_t val = 0u;", *rgb_lines, "        return val; }",
        "    template <typename S> VZLAB_ALWAYS_INLINE static uint8_t read_vga_hs(const S& s) noexcept {",
        "        (void)s; uint8_t val = 0u;", *hs_lines, "        return val; }",
        "    template <typename S> VZLAB_ALWAYS_INLINE static uint8_t read_vga_vs(const S& s) noexcept {",
        "        (void)s; uint8_t val = 0u;", *vs_lines, "        return val; }",
        "    VZLAB_ALWAYS_INLINE static void apply_inputs(Vvzlab_user& r, const vzlab_model_inputs* in, const vzlab_model_ext_inputs* ext_in) noexcept {",
        "        (void)r; (void)in; (void)ext_in;", *in_lines, "    }",
        *extra_hooks,
        "};",
        "using Shim = vzlab::user_shim::PlShim<DesignPolicy>;",
        "} // namespace",
        "",
        f'extern "C" __attribute__((visibility("default"))) const vzlab_model_api* vzlab_model_entry_v1(void) {{ return Shim::model_api("{identity}"); }}',
        'extern "C" __attribute__((visibility("default"))) const vzlab_model_ext_api* vzlab_model_ext_entry_v1(void) { return Shim::ext_api(); }',
        'extern "C" __attribute__((visibility("default"))) const vzlab_model_batch_api* vzlab_model_batch_entry_v1(void) { return Shim::batch_api(); }',
        "",
    ])


def _emit_arm_shim_cpp(ports: list[RtlPort], port_map: dict[str, RtlPort]) -> str:
    bound_inputs = {p.cxx_name for p in port_map.values() if p.direction == "INPUT"}
    in_lines = [
        f"        r.{port_map[sig].cxx_name} = static_cast<std::decay_t<decltype(r.{port_map[sig].cxx_name})>>(static_cast<uint32_t>(in->{sig}) & {_width_mask_u32(port_map[sig].width)});"
        for sig in ("clk", "reset_n", "awvalid", "awaddr", "wvalid", "wdata", "wstrb", "bready", "arvalid", "araddr", "rready")
    ]
    for sig in ("switches", "buttons"):
        if (p := port_map.get(sig)) is not None:
            in_lines.append(f"        r.{p.cxx_name} = static_cast<std::decay_t<decltype(r.{p.cxx_name})>>(in->{sig} & {_width_mask_u32(p.width)});")
    for p in ports:
        if p.direction == "INPUT" and p.cxx_name not in bound_inputs:
            in_lines.append(f"        r.{p.cxx_name} = 0;")

    def _out_u32(sig: str) -> str:
        p = port_map.get(sig)
        return "0u" if p is None else f"(static_cast<uint32_t>(r.{p.cxx_name}) & {_width_mask_u32(p.width)})"

    def _out_u8(sig: str) -> str:
        p = port_map.get(sig)
        return "0u" if p is None else f"static_cast<uint8_t>(static_cast<uint32_t>(r.{p.cxx_name}) & {_width_mask_u32(p.width)})"

    has_vga = any(sig in port_map for sig in ("vga_r", "vga_g", "vga_b", "vga_hs", "vga_vs"))
    vga_method: list[str] = []
    vga_export: list[str] = []
    if has_vga:
        rgb_terms = [
            f"((static_cast<uint32_t>(r.{port_map[s].cxx_name}) & {_width_mask_u32(port_map[s].width)}) << {sh}u)"
            for s, sh in (("vga_r", 8), ("vga_g", 4), ("vga_b", 0)) if s in port_map
        ]
        rgb_expr = " | ".join(rgb_terms) if rgb_terms else "0u"
        vga_method = [
            "    VZLAB_ALWAYS_INLINE static void read_vga_values(const Vvzlab_user& r, vzlab_arm_vga_values* out) noexcept {",
            f"        out->rgb12 = ({rgb_expr}) & 0xFFFu;",
            f"        out->hsync = {_out_u8('vga_hs')};",
            f"        out->vsync = {_out_u8('vga_vs')};",
            "    }",
        ]
        vga_export = [
            'extern "C" __attribute__((visibility("default"))) const vzlab_arm_ext_api* vzlab_arm_model_ext_entry_v1() { return Shim::arm_ext_api(); }'
        ]

    return "\n".join([
        '#include "Vvzlab_user.h"',
        '#include "verilated.h"',
        "#define VZLAB_SHIM_DEFINE_VL_FATAL 1",
        '#include "model/user_rtl_shim_common.hpp"',
        "",
        "namespace {",
        "struct ArmPolicy {",
        "    using ContextT = VerilatedContext;",
        "    using TopT = Vvzlab_user;",
        "    VZLAB_ALWAYS_INLINE static void apply_inputs(Vvzlab_user& r, const vzlab_arm_pins* in) noexcept {",
        *in_lines,
        "    }",
        "    VZLAB_ALWAYS_INLINE static void read_outputs(const Vvzlab_user& r, vzlab_arm_values* out) noexcept {",
        f"        *out = {{{_out_u32('rdata')}, {_out_u32('gpio')}, {_out_u32('count')}, {_out_u32('ticks')}, "
        f"{_out_u8('awready')}, {_out_u8('wready')}, {_out_u8('bvalid')}, {_out_u8('bresp')}, "
        f"{_out_u8('arready')}, {_out_u8('rvalid')}, {_out_u8('rresp')}, {_out_u8('irq')}}};",
        "    }",
        *vga_method,
        "};",
        "using Shim = vzlab::user_shim::ArmShim<ArmPolicy>;",
        "} // namespace",
        "",
        'extern "C" __attribute__((visibility("default"))) const vzlab_arm_api* vzlab_arm_model_entry_v1() { return Shim::arm_api(); }',
        *vga_export,
        "",
    ])


# ---------------------------------------------------------------------------
# Compiler profile, Global Shared Verilator Runtime Cache & Build Cache
# ---------------------------------------------------------------------------
def _detect_cxx_profile(cxx: Path, env: dict[str, str]) -> tuple[str, bool]:
    ver_out = probe_tool_version(cxx, ("--version",), env=env)
    ver_line = ver_out.splitlines()[0].strip() if ver_out else str(cxx)
    return ver_line, ("clang" in ver_out.lower())


def _cxx_opt_flags(is_clang: bool) -> list[str]:
    # Single-TU unity PL shims are already fully inlined at -O3; omitting -flto=auto avoids
    # GCC LTO fork/WPA latency while preserving >= 800 Mcyc/s scalarized Tier-3b throughput.
    flags = ["-std=c++20", "-O3", "-march=native", "-fno-plt"]
    if not is_clang:
        flags.extend(["-fno-store-merging", "-fno-tree-slp-vectorize"])
    return flags


def _global_rt_cache_root(fallback_root: Path) -> Path:
    """Return user-private global Verilator runtime object cache directory."""
    env_dir = os.environ.get("VZLAB_RTL_RT_CACHE", "").strip()
    cand = Path(env_dir) if env_dir else (Path(tempfile.gettempdir()) / f"vzlab-verilator-rt-{os.getuid()}")
    try:
        cand.mkdir(mode=0o700, parents=True, exist_ok=True)
        st = cand.lstat()
        if st.st_uid == os.getuid() and not cand.is_symlink():
            return cand
    except OSError:
        pass
    return fallback_root / "_runtime"


def _ensure_cached_verilator_runtime(
    cache_root: Path,
    cxx: Path,
    cxx_ver: str,
    verilator_ver: str,
    verilator_root: Path,
    rt_compile_flags: list[str],
    env: dict[str, str],
    cancel_check: Callable[[], None] | None = None,
) -> list[Path]:
    """Compile and cache verilated.o + verilated_threads.o in a global flock-protected cache."""
    rt_srcs = [verilator_root / "include/verilated.cpp", verilator_root / "include/verilated_threads.cpp"]
    rt_payload = {
        "schema": "verilator-rt-v2",
        "arch": host_arch_fingerprint(),
        "verilator_version": verilator_ver.strip(),
        "cxx_version": cxx_ver.strip(),
        "flags": rt_compile_flags,
        "sources": [[p.name, _sha256_file(p)] for p in rt_srcs],
    }
    rt_key = hashlib.sha256(json.dumps(rt_payload, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest()[:24]
    rt_root = _global_rt_cache_root(cache_root)
    rt_root.mkdir(parents=True, exist_ok=True)
    rt_dir = rt_root / rt_key
    expected_objs = [rt_dir / "verilated.o", rt_dir / "verilated_threads.o"]
    if all(o.is_file() for o in expected_objs):
        return expected_objs

    lock_path = rt_root / f".lock-{rt_key[:16]}"
    with lock_path.open("a+b") as lock_fh:
        while True:
            if cancel_check is not None:
                cancel_check()
            try:
                fcntl.flock(lock_fh.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                time.sleep(0.05)
        try:
            if all(o.is_file() for o in expected_objs):
                return expected_objs
            tmp_rt = rt_root / f".tmp-{rt_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
            tmp_rt.mkdir(parents=True, exist_ok=False)
            try:
                jobs = [(rt_srcs[0], tmp_rt / "verilated.o"), (rt_srcs[1], tmp_rt / "verilated_threads.o")]

                def _build_rt(job: tuple[Path, Path]) -> None:
                    src, obj = job
                    _run([str(cxx), *rt_compile_flags, "-c", str(src), "-o", str(obj)],
                         stage="cxx-compile", cancel_check=cancel_check, env=env)

                with ThreadPoolExecutor(max_workers=2) as pool:
                    list(pool.map(_build_rt, jobs))

                if not rt_dir.exists():
                    os.replace(tmp_rt, rt_dir)
                else:
                    for _, tmp_obj in jobs:
                        final_obj = rt_dir / tmp_obj.name
                        stage_obj = rt_dir / f".{tmp_obj.name}.tmp.{os.getpid()}.{secrets.token_hex(6)}"
                        try:
                            shutil.copy2(tmp_obj, stage_obj)
                            os.replace(stage_obj, final_obj)
                        finally:
                            stage_obj.unlink(missing_ok=True)
                return expected_objs
            finally:
                if tmp_rt.exists():
                    shutil.rmtree(tmp_rt, ignore_errors=True)
        finally:
            fcntl.flock(lock_fh.fileno(), fcntl.LOCK_UN)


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
    cxx_version: str,
    opt_flags: list[str],
    project: VivadoProject | None = None,
) -> str:
    payload = {
        **({"top_lib": project.top_lib} if project and project.top_lib else {}),
        "schema": "user-rtl-v3",
        "arch": host_arch_fingerprint(),
        "vivado": [(project.label(f.path), f.library, f.vhdl_2008) for f in project.sources] if project else None,
        "mode": mode,
        "files": [[k, _sha256_bytes(v)] for k, v in sorted(effective_sources.items())],
        "verilog_units": verilog_keys,
        "vhdl_units": vhdl_keys,
        "include_map": {k: dict(sorted(v.items())) for k, v in sorted(include_map.items())},
        "top": top or "",
        "implicit_vhdl_stem": implicit_vhdl_stem,
        "xdc_sha256": _sha256_bytes(xdc_bytes) if xdc_bytes is not None else None,
        "vhdl_std": vhdl_std,
        "verilator_version": verilator_version.strip(),
        "ghdl_version": ghdl_version.strip(),
        "cxx_version": cxx_version.strip(),
        "opt_flags": opt_flags,
        "user_rtl_py_sha256": _sha256_file(Path(__file__).resolve()),
        "zedboard_xdc_py_sha256": _sha256_file(Path(__file__).resolve().with_name("zedboard_xdc.py")),
        "shim_common_hpp_sha256": _sha256_file(ROOT / "src/model/user_rtl_shim_common.hpp"),
        "private_abi_sha256": _sha256_file(ROOT / "src/model/private_abi.h"),
        "arm_model_abi_sha256": _sha256_file(ROOT / "src/arm/model_abi.h"),
    }
    return hashlib.sha256(json.dumps(payload, sort_keys=True, separators=(",", ":")).encode("utf-8")).hexdigest()


def _is_safe_cache_filename(name: object) -> bool:
    return (
        isinstance(name, str) and bool(name) and name not in (".", "..")
        and "/" not in name and "\\" not in name and "\x00" not in name and ".." not in name
        and Path(name).name == name
    )


def _try_load_cached(cache_key: str, cache_dir: Path, final_manifest: Path, mode: str) -> UserRtlResult | None:
    if not final_manifest.is_file():
        return None
    try:
        cached = json.loads(final_manifest.read_text(encoding="utf-8"))
        if cached.get("schema") != 1 or cached.get("cache_key") != cache_key or str(cached.get("mode") or "pl") != mode:
            return None
        so_name, so_sha = cached.get("so_name"), cached.get("so_sha256")
        if not _is_safe_cache_filename(so_name) or not isinstance(so_sha, str) or len(so_sha) != 64:
            return None
        so_sha_norm = so_sha.lower()
        if not all(c in "0123456789abcdef" for c in so_sha_norm):
            return None
        so_path = cache_dir / str(so_name)
        if not so_path.is_file() or so_path.is_symlink() or so_path.parent.resolve() != cache_dir.resolve():
            return None
        if _sha256_file(so_path) != so_sha_norm:
            return None
        bindings = [PinBinding(**item) for item in cached["bindings"]]
        bindings_tsv = _ensure_bindings_tsv(
            cache_dir, render_bindings_tsv(bindings, str(cached["top_module"]), str(cached.get("binding_report") or "")),
        )
        return UserRtlResult(
            so_path=so_path, manifest_path=final_manifest, cache_key=cache_key, cache_hit=True,
            top_module=str(cached["top_module"]), language=str(cached["language"]), vhdl_std=str(cached["vhdl_std"]),
            bindings=bindings, pmod_ssd_hint=cached.get("pmod_ssd_hint"),
            has_pmod=bool(cached.get("has_pmod")), has_vga=bool(cached.get("has_vga")),
            so_sha256=so_sha_norm, mode=mode, batch_tier=cached.get("batch_tier"),
            bindings_tsv_path=bindings_tsv, binding_report=cached.get("binding_report", ""),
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
    for rel, content in effective_sources.items():
        dest = snapshot_root / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(content)
    staged_xdc: Path | None = None
    if xdc_bytes is not None:
        staged_xdc = snapshot_root / "constraints.xdc"
        staged_xdc.write_bytes(xdc_bytes)
    return [snapshot_root / k for k in verilog_keys], [snapshot_root / k for k in vhdl_keys], [snapshot_root], staged_xdc


def build_vivado_rtl(
    path: Path, build_dir: Path, *, top=None, xdc_path=None, vhdl_std=None, mode="pl", rebuild=False, cancel_check=None,
) -> UserRtlResult:
    try:
        with open_vivado_project(path, load_constraints=mode == "pl" and not xdc_path) as project:
            top = top or project.top
            xdcs = str(xdc_path) if xdc_path else ", ".join(project.label(p) for p in project.constraints)
            print(
                f"Vivado {project.path.stem}: SrcSet={project.src_set} ConstrsSet={project.constrs_set} "
                f"top={top or 'auto'} sources={len(project.sources)} XDC={xdcs or 'none'}",
                file=sys.stderr, flush=True,
            )
            if ((project.part and not project.part.lower().startswith("xc7z020"))
                    or (project.board_part and "zedboard" not in project.board_part.lower())):
                print(f"Warning: expected ZedBoard xc7z020, got {project.part} {project.board_part}", file=sys.stderr)
            if vhdl_std is None and any(f.vhdl_2008 for f in project.sources):
                vhdl_std = "08"
            return build_user_rtl(
                project.path, build_dir, top=top, xdc_path=xdc_path, vhdl_std=vhdl_std,
                mode=mode, rebuild=rebuild, cancel_check=cancel_check, project=project,
            )
    except (ValueError, OSError) as exc:
        raise UserRtlError(f"[stage: vivado] {exc}") from exc


def build_user_rtl(
    rtl_path: Path | str,
    build_dir: Path | str,
    *,
    top: str | None = None,
    xdc_path: Path | str | None = None,
    vhdl_std: str | None = None,
    mode: str = "pl",
    rebuild: bool = False,
    cancel_check: Callable[[], None] | None = None,
    project: VivadoProject | None = None,
) -> UserRtlResult:
    """Compile (or hit cache for) user Verilog/SV/VHDL RTL into a loadable .so."""
    if mode not in RTL_MODES:
        raise UserRtlError(f"[stage: input] unsupported --mode {mode!r} (expected pl or arm)")
    if top is not None and not _TOP_IDENT_RE.fullmatch(top):
        raise UserRtlError(f"[stage: input] invalid --top identifier {top!r} (expected [A-Za-z_][A-Za-z0-9_]*)")

    rtl = Path(rtl_path).resolve()
    build = Path(build_dir).resolve()
    xdc = Path(xdc_path).resolve() if xdc_path is not None else None
    if mode == "arm" and xdc is not None:
        raise UserRtlError("[stage: arm-ports] --xdc cannot be used with --mode arm")
    if xdc is not None and not xdc.is_file():
        raise UserRtlError(f"[stage: xdc-parse] {xdc}:1: file not found")
    vhdl_std = "08" if vhdl_std is None else vhdl_std
    if vhdl_std not in VHDL_STDS:
        raise UserRtlError(f"[stage: input] unsupported --vhdl-std {vhdl_std!r} (expected 08, 93, or 93c)")

    cache_root = build / "user-rtl-cache"
    exclude_dirs = {cache_root}
    search_root = rtl if rtl.is_dir() else rtl.parent
    if build != search_root and search_root in build.parents:
        exclude_dirs.add(build)
    if project:
        verilog_files, vhdl_files, libraries = [], [], []
        for source in project.sources:
            if source.path.suffix.lower() in SUPPORTED_VHDL_EXTS:
                vhdl_files.append(source.path)
                libraries.append(source.library)
            else:
                verilog_files.append(source.path)
        if not vhdl_files and not any(p.suffix.lower() in SUPPORTED_VERILOG_EXTS for p in verilog_files):
            raise UserRtlError("Vivado project contains only headers")
    else:
        verilog_files, vhdl_files = _discover_rtl_files(rtl, exclude_dirs=exclude_dirs)
        libraries = ["work"] * len(vhdl_files)

    language = (
        "mixed" if (vhdl_files and verilog_files)
        else "vhdl" if vhdl_files
        else "systemverilog" if any(p.suffix.lower() == ".sv" for p in verilog_files)
        else "verilog"
    )

    verilator, verilator_root = _find_verilator()
    cxx = _find_cxx()
    env = _clean_env(verilator_root)
    try:
        verilator_ver = probe_tool_version(verilator, ("--version",), env=env).splitlines()[0]
        cxx_ver, is_clang = _detect_cxx_profile(cxx, env)
        ghdl_path: Path | None = None
        ghdl_ver = ""
        if vhdl_files:
            ghdl_path = _find_ghdl()
            ghdl_ver = probe_tool_version(ghdl_path, ("--version",), env=env).splitlines()[0]
    except (OSError, subprocess.SubprocessError) as exc:
        raise UserRtlError(f"[stage: tool] failed to probe compiler/simulator version: {exc}") from exc
    opt_flags = _cxx_opt_flags(is_clang)

    snapshot, verilog_keys, vhdl_keys, include_map, include_spans, xdc_bytes = _snapshot_inputs(
        rtl, verilog_files, vhdl_files, xdc, project
    )
    if project and project.constraints and xdc is None:
        xdc = project.path.with_suffix(".merged.xdc")
        xdc_bytes = b"".join(
            f"# Source: {json.dumps(project.label(p))}\n".encode() + p.read_bytes() + b"\n"
            for p in project.constraints
        )
    effective_sources = _compute_effective_sources(snapshot, vhdl_keys, include_map, include_spans=include_spans)
    implicit_vhdl_stem = rtl.stem.lower() if (vhdl_files and not verilog_files and not top) else ""
    cache_key = _compute_cache_key(
        effective_sources, verilog_keys, vhdl_keys, include_map, top, implicit_vhdl_stem,
        xdc_bytes, vhdl_std, mode, verilator_ver, ghdl_ver, cxx_ver, opt_flags, project,
    )
    cache_root.mkdir(parents=True, exist_ok=True)
    cache_dir = cache_root / cache_key
    final_manifest = cache_dir / "manifest.json"
    lock_path = cache_root / f".lock-{cache_key[:16]}"

    # Fast shared-locked cache read (prevents torn manifest/.so reads during concurrent --rebuild).
    if not rebuild and final_manifest.is_file():
        with lock_path.open("a+b") as lock_fh:
            fcntl.flock(lock_fh.fileno(), fcntl.LOCK_SH)
            try:
                hit = _try_load_cached(cache_key, cache_dir, final_manifest, mode)
                if hit is not None:
                    return hit
            finally:
                fcntl.flock(lock_fh.fileno(), fcntl.LOCK_UN)

    with lock_path.open("a+b") as lock_fh:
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

            tmp_dir = cache_root / f".tmp-{cache_key[:12]}-{os.getpid()}-{secrets.token_hex(6)}"
            tmp_dir.mkdir(parents=True, exist_ok=False)
            user_dir = None if project and project.archive_root else search_root
            try:
                staged_verilog, staged_vhdl, inc_dirs, staged_xdc = _materialize_snapshot(
                    tmp_dir / "snapshot", effective_sources, verilog_keys, vhdl_keys, xdc_bytes
                )
                xdc_res = None
                if staged_xdc is not None:
                    if xdc is None:
                        raise UserRtlError("[stage: xdc-parse] internal error: xdc path missing")
                    try:
                        xdc_res = parse_xdc(staged_xdc)
                    except XdcParseError as exc:
                        raise UserRtlError(str(exc).replace(str(staged_xdc), str(xdc))) from exc

                all_verilog = list(staged_verilog)
                ast_top = top
                selected_library: str | None = None
                vhdl_stripped: dict[Path, str] = {}
                if staged_vhdl:
                    if ghdl_path is None:
                        raise UserRtlError("[stage: tool] GHDL path missing for VHDL sources")
                    synth_files, vhdl_selected_top, selected_library, vhdl_stripped = _ingest_vhdl(
                        ghdl_path, staged_vhdl, staged_verilog, rtl, top, vhdl_std,
                        tmp_dir / "ghdl_work", env, cancel_check, libraries, project.top_lib if project else None,
                    )
                    all_verilog = [*synth_files, *all_verilog]
                    ast_top = vhdl_selected_top

                top_module, ports = _discover_ports_ast(
                    verilator, all_verilog, ast_top, tmp_dir / "ast_mdir", tmp_dir / "ast.json", inc_dirs, env, cancel_check,
                )
                if selected_library and ast_top and top_module.lower() == ast_top.lower():
                    ports = _restore_vhdl_ranges(staged_vhdl, libraries, selected_library, top_module, ports, vhdl_stripped)

                arm_port_map: dict[str, RtlPort] | None = None
                if mode == "arm":
                    arm_port_map, bindings = _map_ports_arm(ports, top_module)
                    pmod_ssd_hint, has_pmod = None, False
                    has_vga = any(b.signal.startswith("vga_") for b in bindings)
                else:
                    if xdc_res is not None:
                        if xdc is None:
                            raise UserRtlError("[stage: xdc-parse] internal error: xdc path missing")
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
                    str(verilator), "--cc", "--Mdir", str(mdir), "--prefix", "Vvzlab_user",
                    "--top-module", top_module, "--assert", "--threads", "1", "--no-timing",
                    "--output-split", "0", "-O3", "--x-assign", "fast", "--x-initial", "unique",
                    *VERILATOR_LINT, *(f"-I{inc}" for inc in inc_dirs), *(str(p) for p in all_verilog),
                ]
                lint = _run(verilator_cc_cmd, stage="verilator-cc", cwd=mdir, env=env, cancel_check=cancel_check)
                for note in _design_notes(_user_paths(lint.stderr, tmp_dir / "snapshot", user_dir)):
                    print(f"Design note: {note}", file=sys.stderr, flush=True)

                verilated_srcs = [p for p in sorted(mdir.glob("Vvzlab_user*.cpp")) if p.name != "Vvzlab_user__ALL.cpp"]
                unity_header_name = "Vvzlab_user__vzlab_unity.hpp"
                (mdir / unity_header_name).write_text(
                    "\n".join([
                        "#pragma once", "#pragma GCC system_header",
                        '#include "Vvzlab_user.h"', '#include "Vvzlab_user___024root.h"',
                        '#include "Vvzlab_user__Syms.h"', '#include "verilated.h"',
                        *(f'#include "{p.name}"' for p in verilated_srcs), "",
                    ]),
                    encoding="utf-8",
                )

                exports_map = tmp_dir / "user_exports.map"
                fixture_cpp = tmp_dir / "user_fixture.cpp"
                batch_tier: str | None = None
                if mode == "arm":
                    if arm_port_map is None:
                        raise UserRtlError("[stage: arm-ports] internal error: arm port map missing")
                    arm_exports = "vzlab_arm_model_entry_v1; vzlab_arm_model_ext_entry_v1;" if has_vga else "vzlab_arm_model_entry_v1;"
                    exports_map.write_text(f"{{ global: {arm_exports} local: *; }};\n", encoding="utf-8")
                    fixture_cpp.write_text(_emit_arm_shim_cpp(ports, arm_port_map), encoding="utf-8")
                else:
                    plan = _analyze_verilated_root(mdir, ports, bindings)
                    batch_tier = plan.tier_name
                    exports_map.write_text(
                        "{ global: vzlab_model_entry_v1; vzlab_model_ext_entry_v1; vzlab_model_batch_entry_v1; local: *; };\n",
                        encoding="utf-8",
                    )
                    fixture_cpp.write_text(
                        _emit_shim_cpp(top_module, ports, bindings, has_pmod, has_vga, plan, unity_header_name),
                        encoding="utf-8",
                    )

                rt_compile_flags = [
                    *opt_flags, "-fPIC", "-fvisibility=hidden", "-fvisibility-inlines-hidden",
                    "-DVM_COVERAGE=0", "-DVM_SC=0", "-DVM_TRACE=0", "-DVM_TRACE_FST=0",
                    "-DVM_TRACE_SAIF=0", "-DVM_TRACE_VCD=0", "-DVL_USER_FATAL",
                    "-isystem", str(verilator_root / "include"),
                    "-isystem", str(verilator_root / "include/vltstd"),
                ]
                rt_objs = _ensure_cached_verilator_runtime(
                    cache_root, cxx, cxx_ver, verilator_ver, verilator_root, rt_compile_flags, env, cancel_check=cancel_check,
                )

                common_flags = [*rt_compile_flags, f"-I{ROOT / 'src'}", "-isystem", str(mdir)]
                obj_dir = tmp_dir / "obj"
                obj_dir.mkdir(parents=True, exist_ok=True)
                compile_jobs: list[tuple[Path, Path, bool]] = [(fixture_cpp, obj_dir / "user_fixture.o", True)]
                if mode == "arm":
                    compile_jobs.extend((src, obj_dir / f"v_{idx}_{src.stem}.o", False) for idx, src in enumerate(verilated_srcs))

                def _compile_one(job: tuple[Path, Path, bool]) -> None:
                    src, obj, strict = job
                    flags = [*common_flags, *(["-Wall", "-Wextra", "-Wpedantic", "-Werror"] if strict else [])]
                    _run([str(cxx), *flags, "-c", str(src), "-o", str(obj)], stage="cxx-compile", cancel_check=cancel_check, env=env)

                if len(compile_jobs) == 1:
                    _compile_one(compile_jobs[0])
                else:
                    with ThreadPoolExecutor(max_workers=min(4, len(compile_jobs))) as pool:
                        list(pool.map(_compile_one, compile_jobs))

                tmp_so = tmp_dir / "libvzlab_user_model.so"
                _run(
                    [
                        str(cxx), *opt_flags, "-fPIC", "-shared", "-Wl,-Bsymbolic",
                        f"-Wl,--version-script={exports_map}",
                        *(str(j[1]) for j in compile_jobs), *(str(o) for o in rt_objs), "-o", str(tmp_so),
                    ],
                    stage="cxx-link", cancel_check=cancel_check, env=env,
                )

                so_sha256 = _sha256_file(tmp_so)
                so_name = f"libvzlab_user_model.{so_sha256[:16]}.so"
                final_so = cache_dir / so_name
                result = UserRtlResult(
                    so_path=final_so, manifest_path=final_manifest, cache_key=cache_key, cache_hit=False,
                    top_module=top_module, language=language, vhdl_std=vhdl_std, bindings=bindings,
                    pmod_ssd_hint=pmod_ssd_hint, has_pmod=has_pmod, has_vga=has_vga, so_sha256=so_sha256,
                    mode=mode, batch_tier=batch_tier, bindings_tsv_path=cache_dir / BINDINGS_TSV_NAME,
                    binding_report=_binding_report(ports, bindings, xdc_res.ignored_clocks if xdc_res else 0) if mode == "pl" else "",
                )
                manifest_payload = json.dumps(result.to_manifest_dict(), indent=2) + "\n"
                bindings_payload = render_bindings_tsv(bindings, top_module, result.binding_report)
                if not cache_dir.exists():
                    os.replace(tmp_so, tmp_dir / so_name)
                    _write_atomic(tmp_dir / "manifest.json", manifest_payload)
                    _write_atomic(tmp_dir / BINDINGS_TSV_NAME, bindings_payload)
                    os.replace(tmp_dir, cache_dir)
                else:
                    stage_so = cache_dir / f".{so_name}.tmp.{os.getpid()}.{secrets.token_hex(6)}"
                    try:
                        shutil.copy2(tmp_so, stage_so)
                        os.replace(stage_so, final_so)
                        _write_atomic(cache_dir / BINDINGS_TSV_NAME, bindings_payload)
                        _write_atomic(final_manifest, manifest_payload)
                    finally:
                        stage_so.unlink(missing_ok=True)
                return result
            except UserRtlError as exc:
                raise UserRtlError(_user_paths(str(exc), tmp_dir / "snapshot", user_dir)) from exc
            finally:
                if tmp_dir.exists():
                    shutil.rmtree(tmp_dir, ignore_errors=True)
        finally:
            fcntl.flock(lock_fh.fileno(), fcntl.LOCK_UN)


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
        builder = build_vivado_rtl if args.xpr else build_user_rtl
        res = builder(
            args.xpr or args.rtl, args.build, top=args.top, xdc_path=args.xdc,
            vhdl_std=args.vhdl_std, mode=args.mode, rebuild=args.rebuild,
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
