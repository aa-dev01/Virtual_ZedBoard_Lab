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
import selectors
import signal
from contextlib import ExitStack
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.vivado_xpr import VivadoProject, open_vivado_project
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
    port_bit: int  # packed C++ offset, always zero-based
    direction: str
    inverted: bool = False
    ball: str | None = None
    source_bit: int | None = None
    range_direction: str | None = None


def _source_bindings(ports: list[RtlPort], bindings: list[PinBinding]) -> list[PinBinding]:
    by_name = {port.cxx_name: port for port in ports}
    result = []
    for binding in bindings:
        port = by_name[binding.port_cxx]
        direction = ("to" if port.left < port.right else "downto") if port.is_vector else None
        result.append(replace(binding, source_bit=port.source_index(binding.port_bit), range_direction=direction))
    return result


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
                not has_clock and port.width == 1 and re.search(r"clk|clock", port.orig_name, re.I))
            if looks_like_clock and (not pin or pin.signal != "clk"):
                clocks.append(name)
    lines = ["RTL inputs (fixed 100 MHz clock on Y9)",
             "Driven: " + (", ".join(driven) or "none"),
             _UNBOUND_PREFIX + (", ".join(unbound) or _NONE_UNBOUND)]
    if clocks:
        lines.append(_DEAD_CLOCK_PREFIX + ", ".join(clocks) + " not bound to Y9")
    if ignored_clocks:
        lines.append(f"Ignored {ignored_clocks} XDC create_clock directive(s). Simulation clock is fixed at 100 MHz.")
    return "\n".join(lines)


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


BINDINGS_TSV_NAME = "bindings.tsv"
BINDINGS_TSV_HEADER = "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted"


def _tsv_field(value: object) -> str:
    text = str(value)
    for ch in ("\t", "\r", "\n", "\x00"):
        text = text.replace(ch, " ")
    return text.strip() or "-"


_UNBOUND_PREFIX = "Unbound (held low): "
_NONE_UNBOUND = "(none)"  # not a legal port name, unlike "none"
_DEAD_CLOCK_PREFIX = "WARNING: probable dead clock: "
_CLOCK_PORT = re.compile(r"(?:i_)?(?:g|sys_?|fpga_?|board_?)?(?:clk|clock)(?:_?(?:i|in|100|100_?mhz))?", re.I)
_MAX_UNBOUND_NOTES = 64


def render_bindings_tsv(bindings: list[PinBinding], top_module: str, report: str = "") -> str:
    """Pin bindings as the bench3d `--rtl-bindings` TSV (sanitized; `ball` is `-` when unbound)."""
    lines = [f"# vzlab-rtl-bindings v1 top={_tsv_field(top_module)}", BINDINGS_TSV_HEADER]
    # Keep the seven v1 columns. Older readers ignore per-port range comments.
    ranges = {b.port_orig: b.range_direction for b in bindings if b.range_direction}
    lines.extend(f"# range\t{_tsv_field(name)}\t{direction}" for name, direction in ranges.items())
    # Inputs nothing drives, as `_binding_report` listed them (the report is what a cache hit keeps).
    for line in report.splitlines():
        if line.startswith(_UNBOUND_PREFIX) and line != _UNBOUND_PREFIX + _NONE_UNBOUND:
            names = line[len(_UNBOUND_PREFIX):].split(", ")
            lines.extend(f"# unbound\t{_tsv_field(name)}" for name in names[:_MAX_UNBOUND_NOTES])
        elif line.startswith(_DEAD_CLOCK_PREFIX):
            names = line[len(_DEAD_CLOCK_PREFIX):].removesuffix(" not bound to Y9").split(", ")
            lines.append(f"# deadclock\t{_tsv_field(names[0])}")
    for b in bindings:
        lines.append(
            "\t".join(
                (
                    _tsv_field(b.ball or "-"),
                    _tsv_field(b.signal),
                    str(int(b.index)),
                    _tsv_field(b.port_orig),
                    str(int(b.source_bit if b.source_bit is not None else b.port_bit)),
                    _tsv_field(b.direction),
                    "1" if b.inverted else "0",
                )
            )
        )
    return "\n".join(lines) + "\n"


def _write_text_atomic(final_path: Path, payload: str, mode: int = 0o644) -> None:
    """Write via a private O_EXCL|O_NOFOLLOW temp file + os.replace (replaces a symlink, never follows it)."""
    tmp = final_path.parent / f".{final_path.name}.tmp.{os.getpid()}.{secrets.token_hex(4)}"
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC, mode)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as fh:
            fh.write(payload)
        os.chmod(tmp, mode)
        os.replace(tmp, final_path)
    finally:
        tmp.unlink(missing_ok=True)


def _ensure_bindings_tsv(cache_dir: Path, payload: str) -> Path | None:
    """Keep `<cache>/bindings.tsv` a regular file holding `payload` (old caches and symlinks are rewritten)."""
    path = cache_dir / BINDINGS_TSV_NAME
    try:
        if not os.path.islink(path) and path.is_file():
            fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
            with os.fdopen(fd, "rb") as fh:
                if fh.read(len(payload.encode("utf-8")) + 1) == payload.encode("utf-8"):
                    return path
        _write_text_atomic(path, payload)
        return path
    except OSError:
        return None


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
    timeout: float = 120,
    *,
    cancel_check: Callable[[], None] | None = None,
    stdout_path: Path | None = None,
) -> subprocess.CompletedProcess[str]:
    """Drain both pipes incrementally. Synthesis output is a file, not a diagnostic."""
    if os.environ.get("VZLAB_PROGRESS") == "1":  # followed by the studio's Open Project sheet
        print(f"VZLAB_PROGRESS {stage}", flush=True)
    tails = [bytearray(), bytearray()]
    deadline = time.monotonic() + timeout
    try:
        with ExitStack() as stack:
            selector = stack.enter_context(selectors.DefaultSelector())
            output = stack.enter_context(stdout_path.open("wb")) if stdout_path else subprocess.PIPE
            if cancel_check:
                cancel_check()
            child = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=output, stderr=subprocess.PIPE,
                                     start_new_session=True)
            try:
                for index, pipe in enumerate((child.stdout, child.stderr)):
                    if pipe is not None:
                        stack.enter_context(pipe)
                        selector.register(pipe, selectors.EVENT_READ, tails[index])
                while True:
                    if cancel_check:
                        cancel_check()
                    remaining = deadline - time.monotonic()
                    if remaining <= 0:
                        raise UserRtlError(f"[stage: {stage}] command timed out after {timeout}s: {cmd[0]}")
                    interval = min(remaining, 0.05)
                    if not selector.get_map():
                        try:
                            rc = child.wait(timeout=interval)
                            break
                        except subprocess.TimeoutExpired:
                            continue
                    for key, _ in selector.select(interval):
                        chunk = os.read(key.fd, 16384)
                        if not chunk:
                            selector.unregister(key.fileobj)
                            continue
                        key.data.extend(chunk)
                        # Keep both ends: the first error explains the rest, the last one the exit.
                        del key.data[8192:-8192]
            except BaseException:
                # The unreaped leader reserves the process group ID through teardown.
                if child.returncode is None:
                    try:
                        os.killpg(child.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    child.wait()
                raise
    except OSError as exc:
        raise UserRtlError(f"[stage: {stage}] failed to run {cmd[0]}: {exc}") from exc
    stdout, stderr = (data.decode(errors="replace") for data in tails)
    if rc:
        detail = (stderr or stdout or f"exit status {rc}").strip()
        if len(detail) > 6000:
            detail = f"{detail[:4500]}\n[...]\n{detail[-1200:]}"
        raise UserRtlError(f"[stage: {stage}] {detail}")
    return subprocess.CompletedProcess(cmd, rc, stdout, stderr)


# Vivado reports these as warnings and builds the design, so this lab does too: an initial value
# on a register, a truncated assignment or an incomplete case is ordinary student HDL. What Vivado
# rejects (syntax, unknown names, several drivers on one net) stays an error.
VERILATOR_LINT = [
    "-Wno-fatal",
    "-Werror-MULTIDRIVEN",
    "-Wwarn-MULTIDRIVENPROC",  # off by default: two blocks on the same clock edge
    "-Werror-MULTIDRIVENPROC",
    "-Wno-DECLFILENAME",
    "-Wno-UNUSEDSIGNAL",
    "-Wno-SYNCASYNCNET",
    "-Wno-PINCONNECTEMPTY",
    "-Wno-ASCRANGE",
]


def _user_paths(text: str, snapshot_root: Path, base_dir: Path | None) -> str:
    """Name the user's own files instead of the private snapshot, and drop tool boilerplate."""
    text = text.replace(f"{snapshot_root}/src/", f"{base_dir}/" if base_dir else "")
    text = text.replace(f"{snapshot_root}/cwd/", f"{Path.cwd().resolve()}/")
    text = re.sub(re.escape(str(snapshot_root)) + r"/ext/[0-9a-f]{12}/", "", text)
    lines = []
    for line in text.splitlines():
        if any(noise in line for noise in ("description see https://verilator", "verilator lint_off",
                                           "... See the manual at", "%Error: Exiting due to")):
            continue
        lines.append(re.sub(r"^\s+: \.\.\. ", "    ", line).rstrip())
    return "\n".join(lines)


def _design_notes(stderr: str, limit: int = 12) -> list[str]:
    """One line per distinct linter warning: 'counter.v:14: Operator ASSIGNW expects ...'."""
    notes: list[str] = []
    for match in re.finditer(r"^%Warning-(\w+): (.+?):(\d+):\d+: (.+)$", stderr, re.M):
        note = f"{match[2]}:{match[3]}: {match[4]} [{match[1]}]"
        if note not in notes:
            notes.append(note)
    if len(notes) > limit:
        notes = [*notes[:limit], f"... and {len(notes) - limit} more"]
    return notes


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
    project: VivadoProject | None = None,
) -> tuple[dict[str, bytes], list[str], list[str], dict[str, dict[str, str]], bytes | None]:
    """Read all HDL sources, per-file resolved Verilog includes, and optional XDC once into memory."""
    base_dir = rtl_path if rtl_path.is_dir() else rtl_path.parent
    cwd = Path.cwd().resolve()
    snap: dict[str, bytes] = {}
    verilog_keys: list[str] = []
    vhdl_keys: list[str] = []
    include_map: dict[str, dict[str, str]] = {}
    visited_includes: set[Path] = set()
    archive = project.archive_root if project else None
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
        digest = hashlib.sha256(str(p).encode("utf-8")).hexdigest()[:12]
        return f"ext/{digest}/{p.name}"

    def _scan_includes(source_path: Path, source_key: str, raw_bytes: bytes) -> None:
        text = raw_bytes.decode("utf-8", errors="surrogateescape")
        per_file = include_map.setdefault(source_key, {})
        for _, _, inc_name in _find_verilog_includes(text, source_path):
            if archive:
                relative = Path(inc_name.replace("\\", "/"))
                if (relative.is_absolute() or PureWindowsPath(inc_name).drive
                        or not (source_path.parent / relative).resolve().is_relative_to(archive)):
                    raise UserRtlError(f"unsafe archive include: {inc_name}")
            inc_candidates = [
                source_path.parent / inc_name,
                base_dir / inc_name,
                *(h.parent / inc_name for h in headers),
            ]
            if not archive:
                inc_candidates.append(cwd / inc_name)
            resolved: Path | None = None
            for cand in inc_candidates:
                if archive and not cand.resolve().is_relative_to(archive):
                    continue
                if cand.is_file():
                    resolved = cand.resolve()
                    break
            if resolved is None:
                # Only the preprocessor knows whether this directive is active.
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


_VHDL_STD_LIBRARIES = frozenset({"ieee", "std", "work"})
_VHDL_LIB_CLAUSE_RE = re.compile(
    r"\blibrary\s+([A-Za-z][A-Za-z0-9_]*(?:\s*,\s*[A-Za-z][A-Za-z0-9_]*)*)\s*;",
    re.IGNORECASE,
)


def _sanitize_unused_vhdl_libraries(vhdl_files: list[Path]) -> None:
    """Comment out declared non-standard VHDL libraries that have no <lib>.<ident> reference.

    Operates strictly on staged copies inside tmp_dir/snapshot and preserves line numbers.
    """
    if not vhdl_files:
        return
    all_cleaned = "\n".join(
        _strip_vhdl_comments(p.read_text(encoding="utf-8", errors="replace"))
        for p in vhdl_files
    )

    def _is_used(lib_name: str) -> bool:
        if lib_name.lower() in _VHDL_STD_LIBRARIES:
            return True
        return bool(
            re.search(
                rf"\b{re.escape(lib_name)}\s*\.\s*(?:[A-Za-z][A-Za-z0-9_]*|\\[^\\\n]+\\)",
                all_cleaned,
                re.IGNORECASE,
            )
        )

    for path in vhdl_files:
        raw = path.read_text(encoding="utf-8", errors="replace")
        # Build a parallel mask of code positions (outside -- comments, 'c' literals, and "..." strings).
        n = len(raw)
        code_chars = list(raw)
        i = 0
        while i < n:
            ch = raw[i]
            if ch == "-" and i + 1 < n and raw[i + 1] == "-":
                while i < n and raw[i] != "\n":
                    code_chars[i] = " "
                    i += 1
                continue
            if ch == "'" and i + 2 < n and raw[i + 2] == "'":
                code_chars[i] = " "
                code_chars[i + 1] = " "
                code_chars[i + 2] = " "
                i += 3
                continue
            if ch == '"':
                code_chars[i] = " "
                i += 1
                while i < n:
                    if raw[i] == '"':
                        code_chars[i] = " "
                        if i + 1 < n and raw[i + 1] == '"':
                            code_chars[i + 1] = " "
                            i += 2
                            continue
                        i += 1
                        break
                    if raw[i] != "\n":
                        code_chars[i] = " "
                    i += 1
                continue
            i += 1
        masked = "".join(code_chars)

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
            orig_span = raw[start:end]
            nl_count = orig_span.count("\n")
            nl_pos = raw.find("\n", end)
            rest_masked = masked[end : n if nl_pos == -1 else nl_pos].strip()
            has_trailing_code = bool(rest_masked)
            omitted_str = ", ".join(omitted)
            if not kept:
                if not has_trailing_code:
                    repl = f"-- [vzlab] omitted unused library {omitted_str};"
                    if nl_count > 0:
                        repl += "\n-- [vzlab] omitted unused library (continued)" * nl_count
                else:
                    repl = (" " if nl_count == 0 else "\n" * nl_count)
            else:
                if not has_trailing_code:
                    repl = f"library {', '.join(kept)}; -- [vzlab] omitted unused library {omitted_str}"
                    if nl_count > 0:
                        repl += "\n-- [vzlab] omitted unused library (continued)" * nl_count
                else:
                    repl = f"library {', '.join(kept)};" + ("\n" * nl_count)
            out_parts.append(repl)
            pos = end

        if changed:
            out_parts.append(raw[pos:])
            path.write_text("".join(out_parts), encoding="utf-8")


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
) -> tuple[list[Path], str | None, str | None]:
    """Import VHDL in dependency-agnostic order, elaborate, and synthesize to Verilog."""
    work_dir.mkdir(parents=True, exist_ok=True)
    _sanitize_unused_vhdl_libraries(vhdl_files)
    flags = _vhdl_std_flags(vhdl_std)

    # `ghdl -i` imports declarations regardless of file ordering; `ghdl -m` elaborates in dependency order.
    groups: dict[str, list[Path]] = {}
    for file, lib in zip(vhdl_files, libraries or ["work"] * len(vhdl_files), strict=True):
        groups.setdefault(lib, []).append(file)
    flags.extend(["--workdir=.", "-P."])  # relative to cwd=work_dir

    # GHDL writes file names into its library index and cannot read non-ASCII ones back ("Übung 1").
    # It gets plain names instead, and its messages are translated to the staged files.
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
                re.sub(r"vzlab_src_(\d+)\.vhd", lambda m: str(vhdl_files[int(m[1])]), str(exc))) from exc

    entity_libs: dict[str, list[str]] = {}
    for lib, files in groups.items():
        run_ghdl(["-i", *flags, f"--work={lib}", *(aliases[file] for file in files)], "ghdl-analyze")
        for entity in _discover_vhdl_entities(files):
            entity_libs.setdefault(entity.lower(), []).append(lib)

    def unit_library(unit: str) -> str:
        candidates = entity_libs.get(unit.lower(), ["work"])
        selected = candidates[-1]
        if top_lib and (not top or unit.lower() == top.lower()):
            selected = next((lib for lib in candidates if lib.lower() == top_lib.lower()), selected)
        return selected

    def unit_flags(unit: str) -> list[str]:
        return [*flags, "--work=" + unit_library(unit)]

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

        run_ghdl(["-m", *unit_flags(vhdl_top), vhdl_top], "ghdl-analyze")
        synth_v = work_dir / "ghdl_synth.v"
        run_ghdl(["--synth", *unit_flags(vhdl_top), "--out=verilog", vhdl_top], "ghdl-synth", synth_v)
        return [synth_v], vhdl_top, unit_library(vhdl_top)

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
        run_ghdl(["-m", *unit_flags(unit), unit], "ghdl-analyze")
        synth_v = work_dir / f"ghdl_synth_{idx}.v"
        run_ghdl(["--synth", *unit_flags(unit), "--out=verilog", unit], "ghdl-synth", synth_v)
        synth_files.append(synth_v)
    return synth_files, verilator_top, unit_library(matched_vhdl_top) if matched_vhdl_top else None


def _restore_vhdl_ranges(
    files: list[Path], libraries: list[str], top_lib: str, top: str, ports: list[RtlPort],
) -> list[RtlPort]:
    """GHDL emits normalized Verilog. Recover literal vector bounds on the selected entity."""
    entity = re.compile(rf"\bentity\s+{re.escape(top)}\s+is\b(.*?)\bend\b", re.I | re.S)
    declaration = re.compile(
        r"\b(\w+(?:\s*,\s*\w+)*)\s*:\s*(?:(?:in|out|inout|buffer)\s+)?"
        r"(?:std_(?:u)?logic_vector|bit_vector|signed|unsigned)\s*"
        r"\(\s*(\d+)\s+(to|downto)\s+(\d+)\s*\)", re.I)
    for path, library in zip(files, libraries, strict=True):
        if library.lower() != top_lib.lower():
            continue
        match = entity.search(_strip_vhdl_comments(path.read_text(encoding="utf-8", errors="replace")))
        if not match:
            continue
        bounds = {}
        for names, left, _, right in declaration.findall(match[1]):
            for name in names.split(","):
                bounds[name.strip().lower()] = (int(left), int(right))
        result = []
        for port in ports:
            limits = bounds.get(port.orig_name.lower())
            if limits and abs(limits[0] - limits[1]) + 1 == port.width:
                port = replace(port, left=limits[0], right=limits[1], is_vector=True)
            result.append(port)
        return result
    return ports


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
    cancel_check: Callable[[], None] | None = None,
) -> tuple[str, list[RtlPort]]:
    ast_mdir.mkdir(parents=True, exist_ok=True)
    cmd = [
        str(verilator),
        "--json-only",
        "--Mdir",
        str(ast_mdir),
        "--json-only-output",
        str(ast_json),
        *VERILATOR_LINT,
    ]
    for inc in include_dirs:
        cmd.append(f"-I{inc}")
    if top:
        cmd.extend(["--top-module", top])
    cmd.extend(str(p) for p in verilog_files)
    # Verilator also searches "." for includes. Keep both passes in private build directories.
    _run(cmd, stage="verilator-ast", cwd=ast_mdir, env=env, cancel_check=cancel_check)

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

    return _source_bindings(ports, bindings)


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

    single_btn = {"btnc": 0, "btnd": 1, "btnl": 2, "btnr": 3, "btnu": 4,
                  "btncenter": 0, "btndown": 1, "btnleft": 2, "btnright": 3, "btnup": 4}
    # Exact names win; otherwise a single clock-like input (clk_100, sysclk, clk_i, ...) is the clock.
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
                bind_bit("reset_n", 0, port, 0, inverted=False)
            elif lname in _ACTIVE_HIGH_RESETS and port.width == 1:
                bind_bit("reset_n", 0, port, 0, inverted=True)
            elif lname in ("sw", "switches"):
                for bit in range(min(port.width, 8)):
                    bind_bit("switches", bit, port, bit)
            elif lname in ("btn", "buttons", "btns"):
                for bit in range(min(port.width, 5)):
                    bind_bit("buttons", bit, port, bit)
            elif lname.replace("_", "") in single_btn and port.width == 1:
                bind_bit("buttons", single_btn[lname.replace("_", "")], port, 0)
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
    return _source_bindings(ports, bindings)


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
        found = [by_lower[n] for n in names if n in by_lower and by_lower[n].direction == "OUTPUT"]
        if not found:
            continue
        if len(found) > 1:
            raise UserRtlError(
                f"[stage: arm-ports] conflicting VGA output ports ({', '.join(p.orig_name for p in found)}); "
                f"provide at most one of {', '.join(names)}"
            )
        vport = found[0]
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

    return mapped, _source_bindings(ports, bindings)


@dataclass(frozen=True)
class BatchCodegenPlan:
    tier_name: str               # "tier3b", "tier3a", "tier1.5", "tier1"
    tier_code: int               # 31, 30, 15, 10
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


def _strip_ifdef_vl_debug(text: str) -> str:
    """Remove #ifdef VL_DEBUG ... #endif blocks (non-nested) from Verilator generated C++."""
    out: list[str] = []
    skip_depth = 0
    for line in text.splitlines(keepends=True):
        stripped = line.strip()
        if skip_depth == 0:
            if re.match(r"^#\s*ifdef\s+VL_DEBUG\b", stripped):
                skip_depth = 1
                continue
            out.append(line)
        else:
            if re.match(r"^#\s*if(?:def|ndef)?\b", stripped):
                skip_depth += 1
            elif re.match(r"^#\s*endif\b", stripped):
                skip_depth -= 1
    return "".join(out)


def _strip_cxx_comments(text: str) -> str:
    """Strip C++ // and /* ... */ comments while preserving string literals."""
    return _strip_verilog_comments(text)


def _extract_brace_block(text: str, open_brace_idx: int) -> tuple[str, int] | None:
    """Given index of '{', return (inner_text, close_brace_idx) or None if unbalanced."""
    n = len(text)
    if open_brace_idx < 0 or open_brace_idx >= n or text[open_brace_idx] != "{":
        return None
    depth = 0
    i = open_brace_idx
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
                i += 1
            continue
        if ch == "'":
            i += 1
            while i < n:
                if text[i] == "\\":
                    i += 2
                    continue
                if text[i] == "'":
                    i += 1
                    break
                i += 1
            continue
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[open_brace_idx + 1 : i], i
        i += 1
    return None


def _extract_cxx_function_body(text: str, func_name: str) -> str | None:
    """Extract the brace-delimited body of a Verilator root function definition."""
    pat = re.compile(
        rf"(?:^|\n)\s*(?:VL_ATTR_[A-Z_]+\s+)*(?:void|bool|CData(?:/\*[^*]*\*/)?)\s+{re.escape(func_name)}\s*\([^;{{}}]*\)\s*\{{",
        re.MULTILINE,
    )
    m = pat.search(text)
    if not m:
        return None
    extracted = _extract_brace_block(text, m.end() - 1)
    return extracted[0] if extracted is not None else None


def _is_empty_verilator_eval(body: str | None, expect_return_zero: bool) -> bool:
    if body is None:
        return False
    cleaned = _strip_cxx_comments(body)
    cleaned = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", cleaned)
    cleaned = re.sub(r"Vvzlab_user__Syms\s*\*[^;]*;", "", cleaned)
    cleaned = re.sub(r"auto\s*&\s*vlSelfRef\s*=\s*std::ref\s*\(\s*\*\s*vlSelf\s*\)\s*\.get\s*\(\s*\)\s*;", "", cleaned)
    cleaned = cleaned.strip()
    if expect_return_zero:
        return bool(re.fullmatch(r"return\s*\(?\s*(?:0U?|false)\s*\)?\s*;", cleaned))
    return cleaned == ""


_C_EXPR_TOKEN_RE = re.compile(
    r"\s*(?:"
    r"(vlSelfRef\.[A-Za-z_][A-Za-z0-9_]*)"
    r"|(0[xX][0-9a-fA-F]+(?:ULL|UL|LL|U|L)?)"
    r"|([0-9]+(?:ULL|UL|LL|U|L)?)"
    r"|([A-Za-z_][A-Za-z0-9_]*)"
    r"|(<<|>>|!=|==|<=|>=|&&|\|\|)"
    r"|([()~!&|^+\-?:])"
    r")"
)
_C_CAST_MASKS = {
    "CData": 0xFF,
    "uint8_t": 0xFF,
    "SData": 0xFFFF,
    "uint16_t": 0xFFFF,
    "IData": 0xFFFFFFFF,
    "uint32_t": 0xFFFFFFFF,
    "QData": 0xFFFFFFFFFFFFFFFF,
    "uint64_t": 0xFFFFFFFFFFFFFFFF,
}
_U64_MASK = 0xFFFFFFFFFFFFFFFF


def _eval_c_u64_expr(expr: str, env: dict[str, int]) -> int:
    """Safely parse and evaluate a Verilator C integer trigger expression in 64-bit unsigned arithmetic."""
    tokens: list[tuple[str, str]] = []
    pos = 0
    n = len(expr)
    while pos < n:
        if expr[pos].isspace():
            pos += 1
            continue
        m = _C_EXPR_TOKEN_RE.match(expr, pos)
        if not m:
            raise ValueError(f"unsupported token at {expr[pos:pos+24]!r}")
        pos = m.end()
        if m.group(1) is not None:
            tokens.append(("VAR", m.group(1)[len("vlSelfRef."):]))
        elif m.group(2) is not None:
            tokens.append(("NUM", m.group(2)))
        elif m.group(3) is not None:
            tokens.append(("NUM", m.group(3)))
        elif m.group(4) is not None:
            tokens.append(("IDENT", m.group(4)))
        elif m.group(5) is not None:
            tokens.append(("OP", m.group(5)))
        else:
            tokens.append(("OP", m.group(6)))

    idx = 0

    def peek() -> tuple[str, str] | None:
        return tokens[idx] if idx < len(tokens) else None

    def consume() -> tuple[str, str]:
        nonlocal idx
        tok = tokens[idx]
        idx += 1
        return tok

    def parse_ternary() -> int:
        val = parse_log_or()
        if peek() == ("OP", "?"):
            consume()
            t_val = parse_ternary()
            if peek() != ("OP", ":"):
                raise ValueError("expected ':' in ternary")
            consume()
            f_val = parse_ternary()
            return t_val if val != 0 else f_val
        return val

    def parse_log_or() -> int:
        val = parse_log_and()
        while peek() == ("OP", "||"):
            consume()
            rhs = parse_log_and()
            val = 1 if (val != 0 or rhs != 0) else 0
        return val

    def parse_log_and() -> int:
        val = parse_bit_or()
        while peek() == ("OP", "&&"):
            consume()
            rhs = parse_bit_or()
            val = 1 if (val != 0 and rhs != 0) else 0
        return val

    def parse_bit_or() -> int:
        val = parse_bit_xor()
        while peek() == ("OP", "|"):
            consume()
            val = (val | parse_bit_xor()) & _U64_MASK
        return val

    def parse_bit_xor() -> int:
        val = parse_bit_and()
        while peek() == ("OP", "^"):
            consume()
            val = (val ^ parse_bit_and()) & _U64_MASK
        return val

    def parse_bit_and() -> int:
        val = parse_eq()
        while peek() == ("OP", "&"):
            consume()
            val = (val & parse_eq()) & _U64_MASK
        return val

    def parse_eq() -> int:
        val = parse_rel()
        while peek() in (("OP", "=="), ("OP", "!=")):
            op = consume()[1]
            rhs = parse_rel()
            val = int(val == rhs) if op == "==" else int(val != rhs)
        return val

    def parse_rel() -> int:
        val = parse_shift()
        while peek() in (("OP", "<="), ("OP", ">=")):
            op = consume()[1]
            rhs = parse_shift()
            val = int(val <= rhs) if op == "<=" else int(val >= rhs)
        return val

    def parse_shift() -> int:
        val = parse_add()
        while peek() in (("OP", "<<"), ("OP", ">>")):
            op = consume()[1]
            rhs = parse_add()
            if rhs >= 64:
                val = 0
            elif op == "<<":
                val = (val << rhs) & _U64_MASK
            else:
                val = (val >> rhs) & _U64_MASK
        return val

    def parse_add() -> int:
        val = parse_unary()
        while peek() in (("OP", "+"), ("OP", "-")):
            op = consume()[1]
            rhs = parse_unary()
            val = ((val + rhs) if op == "+" else (val - rhs)) & _U64_MASK
        return val

    def parse_unary() -> int:
        tok = peek()
        if tok is None:
            raise ValueError("unexpected end of expression")
        if tok == ("OP", "~"):
            consume()
            return (~parse_unary()) & _U64_MASK
        if tok == ("OP", "!"):
            consume()
            return 1 if parse_unary() == 0 else 0
        if tok == ("OP", "-"):
            consume()
            return (-parse_unary()) & _U64_MASK
        if tok == ("OP", "+"):
            consume()
            return parse_unary()
        if (
            tok == ("OP", "(")
            and idx + 2 < len(tokens)
            and tokens[idx + 1][0] == "IDENT"
            and tokens[idx + 1][1] in _C_CAST_MASKS
            and tokens[idx + 2] == ("OP", ")")
        ):
            cast_type = tokens[idx + 1][1]
            consume()
            consume()
            consume()
            return parse_unary() & _C_CAST_MASKS[cast_type]
        return parse_primary()

    def parse_primary() -> int:
        tok = peek()
        if tok is None:
            raise ValueError("unexpected end of primary")
        kind, text_val = tok
        if kind == "NUM":
            consume()
            num_s = re.sub(r"(?:ULL|UL|LL|U|L)$", "", text_val, flags=re.IGNORECASE)
            return int(num_s, 0) & _U64_MASK
        if kind == "VAR":
            consume()
            if text_val not in env:
                raise ValueError(f"unknown root variable {text_val!r}")
            return env[text_val] & _U64_MASK
        if tok == ("OP", "("):
            consume()
            val = parse_ternary()
            if peek() != ("OP", ")"):
                raise ValueError("missing ')'")
            consume()
            return val
        raise ValueError(f"unexpected token {tok!r}")

    result = parse_ternary()
    if idx != len(tokens):
        raise ValueError(f"trailing tokens: {tokens[idx:]!r}")
    return result & _U64_MASK


def _prove_act_pure_posedge_clk(
    act_body: str,
    clk_port_cxx: str,
    input_port_widths: dict[str, int],
) -> int | None:
    """Return constant non-zero nba_mask if _eval_act is provably pure posedge clk, else None."""
    cleaned = _strip_cxx_comments(act_body)
    cleaned = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", cleaned)
    if re.search(r"\b(?:if|for|while|switch|goto|__VactDidInit|__VactExecute)\b", cleaned):
        return None
    if not re.search(
        r"Vvzlab_user___024root___trigger_orInto__act_vec_vec\s*\(\s*vlSelfRef\.__VnbaTriggered\s*,\s*vlSelfRef\.__VactTriggered\s*\)\s*;\s*return\s*\(\s*0U?\s*\)\s*;\s*$",
        cleaned,
    ):
        return None
    # Reject any non-zero trigger word assignment.
    for m_idx in re.finditer(r"vlSelfRef\.__VactTriggered\s*\[\s*([^\]]+)\s*\]", cleaned):
        if m_idx.group(1).strip() not in ("0", "0U", "0u"):
            return None

    trig_matches = list(
        re.finditer(r"vlSelfRef\.__VactTriggered\s*\[\s*0U?\s*\]\s*=\s*([^;]+);", cleaned)
    )
    if len(trig_matches) != 1:
        return None
    trig_expr = trig_matches[0].group(1).strip()
    after_trig = cleaned[trig_matches[0].end() :]

    # Extract prev-variable update assignments: vlSelfRef.__Vtrigprevexpr... = <expr>;
    prev_updates: dict[str, str] = {}
    for m_upd in re.finditer(r"vlSelfRef\.(__Vtrigprevexpr[A-Za-z0-9_]*)\s*=\s*([^;]+);", after_trig):
        prev_updates[m_upd.group(1)] = m_upd.group(2).strip()

    referenced_vars = set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", trig_expr))
    if clk_port_cxx not in referenced_vars:
        return None

    non_clk_inputs: list[str] = []
    clk_prev_vars: list[str] = []
    other_prev_vars: list[str] = []
    for var in sorted(referenced_vars):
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
            # Internal state/generated clock/unrecognized trigger source!
            return None

    if not clk_prev_vars:
        return None
    # Every non-clock input referenced in trig_expr must have an edge prev update (rejects level triggers).
    covered_inputs: set[str] = set()
    for pv in other_prev_vars:
        covered_inputs.update(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", prev_updates[pv]))
    if not set(non_clk_inputs).issubset(covered_inputs):
        return None
    # Cap combinatorial input space for exhaustive verification.
    if len(non_clk_inputs) > 6:
        return None
    for inp in non_clk_inputs:
        if input_port_widths[inp] > 8:
            return None

    # Build exhaustive (for 1-bit) / representative combinations of constant non-clock inputs.
    value_sets: list[list[int]] = []
    for inp in non_clk_inputs:
        w = input_port_widths[inp]
        if w == 1:
            value_sets.append([0, 1])
        else:
            mask = (1 << w) - 1
            vals = [0, mask] + [1 << b for b in range(w)]
            value_sets.append(sorted(set(vals)))

    combos: list[dict[str, int]] = [{}]
    for inp, vals in zip(non_clk_inputs, value_sets):
        combos = [{**c, inp: v} for c in combos for v in vals]
        if len(combos) > 128:
            return None

    nba_mask: int | None = None
    try:
        for base_env in combos:
            # Evaluate non-clock prev vars at their steady values.
            steady_env = dict(base_env)
            for pv in other_prev_vars:
                steady_env[pv] = _eval_c_u64_expr(prev_updates[pv], base_env)

            # 1. Falling edge (clk=0, prev_clk=1) must produce 0.
            fall_env = dict(steady_env)
            fall_env[clk_port_cxx] = 0
            for cpv in clk_prev_vars:
                fall_env[cpv] = _eval_c_u64_expr(prev_updates[cpv], {**base_env, clk_port_cxx: 1})
            if _eval_c_u64_expr(trig_expr, fall_env) != 0:
                return None

            # 2. Steady clock (0->0 and 1->1) must produce 0.
            for lvl in (0, 1):
                st_env = dict(steady_env)
                st_env[clk_port_cxx] = lvl
                for cpv in clk_prev_vars:
                    st_env[cpv] = _eval_c_u64_expr(prev_updates[cpv], {**base_env, clk_port_cxx: lvl})
                if _eval_c_u64_expr(trig_expr, st_env) != 0:
                    return None

            # 3. Rising edge (clk=1, prev_clk=0) must produce constant non-zero nba_mask.
            rise_env = dict(steady_env)
            rise_env[clk_port_cxx] = 1
            for cpv in clk_prev_vars:
                rise_env[cpv] = _eval_c_u64_expr(prev_updates[cpv], {**base_env, clk_port_cxx: 0})
            mask_val = _eval_c_u64_expr(trig_expr, rise_env)
            if mask_val == 0:
                return None
            if nba_mask is None:
                nba_mask = mask_val
            elif nba_mask != mask_val:
                return None
    except ValueError:
        return None

    return nba_mask


def _prove_ico_clk_unused(
    ico_body: str,
    clk_port_cxx: str,
    input_port_widths: dict[str, int],
) -> bool:
    """Return True iff toggling clk while other inputs stay constant executes zero ICO logic."""
    cleaned = _strip_cxx_comments(ico_body)
    cleaned = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", cleaned)

    # Fast case 1: _eval_ico has no execution body at all (returns 0U directly).
    if "__VicoExecute" not in cleaned and re.search(r"return\s*\(\s*0U?\s*\)\s*;\s*$", cleaned):
        return True

    # Locate `if (__VicoExecute) { ... }` block.
    m_exec = re.search(r"\bif\s*\(\s*__VicoExecute\s*\)\s*\{", cleaned)
    if not m_exec:
        return False
    exec_block = _extract_brace_block(cleaned, m_exec.end() - 1)
    if exec_block is None:
        return False
    exec_inner, _ = exec_block

    # Reject if firstIteration trigger word [1U] is tested inside _eval_body__ico.
    if re.search(r"__VicoTriggered\s*\[\s*1U?\s*\]", exec_inner):
        return False

    # Fast case 2: clk is not even mentioned in _eval_ico at all.
    if not re.search(rf"\bvlSelfRef\.{re.escape(clk_port_cxx)}\b", cleaned):
        return True

    # Find clk's ICO trigger bit in _eval_triggers_vec__ico.
    m_trig = re.search(r"vlSelfRef\.__VicoTriggered\s*\[\s*0U?\s*\]\s*=\s*([^;]+);", cleaned[: m_exec.start()])
    if not m_trig:
        return False
    ico_trig_expr = m_trig.group(1).strip()
    trig_vars = set(re.findall(r"vlSelfRef\.([A-Za-z_][A-Za-z0-9_]*)", ico_trig_expr))
    env: dict[str, int] = {}
    for var in trig_vars:
        if var == clk_port_cxx:
            env[var] = 1
        elif var.startswith(f"__Vtrigprevexpr___TOP__{clk_port_cxx}__"):
            env[var] = 0
        elif var in input_port_widths or var.startswith("__Vtrigprevexpr"):
            env[var] = 0
        else:
            return False
    try:
        clk_ico_mask = _eval_c_u64_expr(ico_trig_expr, env)
    except ValueError:
        return False
    if clk_ico_mask == 0:
        return True

    # Unwrap optional outer `{ ... }` block (Verilator's inlined `_eval_body__ico`).
    body_cur = exec_inner.strip()
    while body_cur.startswith("{"):
        unwrapped = _extract_brace_block(body_cur, 0)
        if unwrapped is None or unwrapped[1] != len(body_cur) - 1:
            break
        body_cur = unwrapped[0].strip()

    # Every top-level statement in _eval_body__ico must be `if ((<CONST> & vlSelfRef.__VicoTriggered[0U])) { ... }`
    # (with no `else`) whose mask does not intersect clk_ico_mask.
    pos = 0
    n = len(body_cur)
    if_guard_re = re.compile(
        r"\s*if\s*\(\s*\(\s*(0[xX][0-9a-fA-F]+|[0-9]+)(?:ULL|UL|LL|U|L)?\s*&\s*vlSelfRef\.__VicoTriggered\s*\[\s*0U?\s*\]\s*\)\s*\)\s*\{"
    )
    saw_any = False
    while pos < n:
        while pos < n and body_cur[pos].isspace():
            pos += 1
        if pos >= n:
            break
        m_if = if_guard_re.match(body_cur, pos)
        if not m_if:
            return False
        mask_val = int(m_if.group(1), 0)
        if (mask_val & clk_ico_mask) != 0:
            return False
        blk = _extract_brace_block(body_cur, m_if.end() - 1)
        if blk is None:
            return False
        pos = blk[1] + 1
        # Reject any attached `else` branch.
        if re.match(r"\s*else\b", body_cur[pos:]):
            return False
        saw_any = True
    return saw_any


def _analyze_verilated_root(
    mdir: Path,
    ports: list[RtlPort],
    bindings: list[PinBinding],
) -> BatchCodegenPlan:
    """Provably choose Tier 3b / Tier 3a / Tier 1.5 / Tier 1 from Verilator-generated root C++."""
    clk_bindings = [b for b in bindings if b.signal == "clk" and b.direction == "INPUT"]
    port_by_cxx = {p.cxx_name: p for p in ports}
    if (
        len(clk_bindings) != 1
        or clk_bindings[0].port_bit != 0
        or clk_bindings[0].inverted
        or clk_bindings[0].port_cxx not in port_by_cxx
        or port_by_cxx[clk_bindings[0].port_cxx].width != 1
    ):
        return BatchCodegenPlan("tier1", 10, None, 0, (), (), "no single 1-bit clk input")

    clk_port_cxx = clk_bindings[0].port_cxx
    root_h = mdir / "Vvzlab_user___024root.h"
    hot_cpps = sorted(
        p for p in mdir.glob("Vvzlab_user___024root__*.cpp") if not p.name.endswith("__Slow.cpp")
    )
    if not root_h.is_file() or not hot_cpps:
        return BatchCodegenPlan("tier1", 10, clk_port_cxx, 0, (), (), "missing root header or hot cpp")

    root_h_text = root_h.read_text(encoding="utf-8", errors="replace")
    hot_cpp_raw = "\n".join(p.read_text(encoding="utf-8", errors="replace") for p in hot_cpps)
    hot_cpp_nodebug = _strip_ifdef_vl_debug(hot_cpp_raw)
    hot_cpp_nocomment = _strip_cxx_comments(hot_cpp_nodebug)

    if _VERILATOR_FORBIDDEN_HOT_RE.search(hot_cpp_nocomment):
        return BatchCodegenPlan("tier1", 10, clk_port_cxx, 0, (), (), "fatal/display/time/mt construct in root eval")

    sample_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_sample")
    inact_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_inact")
    obs_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_obs")
    react_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_react")
    post_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_postponed")
    ico_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_ico")
    act_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_act")
    nba_body = _extract_cxx_function_body(hot_cpp_nodebug, "Vvzlab_user___024root___eval_nba")

    if not (
        _is_empty_verilator_eval(sample_body, False)
        and _is_empty_verilator_eval(inact_body, True)
        and _is_empty_verilator_eval(obs_body, True)
        and _is_empty_verilator_eval(react_body, True)
        and _is_empty_verilator_eval(post_body, False)
        and ico_body is not None
        and act_body is not None
        and nba_body is not None
    ):
        return BatchCodegenPlan("tier1", 10, clk_port_cxx, 0, (), (), "non-empty aux eval phases")

    # Parse DESIGN SPECIFIC STATE in Vvzlab_user___024root.h.
    m_state = re.search(
        r"//\s*DESIGN SPECIFIC STATE\s*\n(.*?)(?://\s*(?:INTERNAL VARIABLES|CONSTRUCTORS)\b)",
        root_h_text,
        re.DOTALL,
    )
    if not m_state:
        return BatchCodegenPlan("tier1.5", 15, clk_port_cxx, 0, (), (), "unrecognized root state section")

    has_expected_ctor = bool(
        re.search(r"\bVvzlab_user___024root\s*\(\s*Vvzlab_user__Syms\s*\*\s*\w+\s*,\s*const\s+char\s*\*\s*\w+\s*\)\s*;", root_h_text)
    )
    sra_eligible = has_expected_ctor
    sra_fields: list[str] = []
    clk_trig_prev_fields: list[str] = []
    sra_bytes = 0
    act_trig_words = 0
    nba_trig_words = 0

    vl_io_re = re.compile(r"^VL_(?:IN|OUT)(8|16|64|)\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*,[^)]*\)\s*;$")
    scalar_re = re.compile(r"^(CData|SData|IData|QData)(?:/\*[^*]*\*/)?\s+([A-Za-z_][A-Za-z0-9_]*)\s*;$")
    trig_arr_re = re.compile(
        r"^VlUnpacked<\s*QData(?:/\*[^*]*\*/)?\s*,\s*(\d+)\s*>\s+(__V(?:stl|ico|act|nba)Triggered)\s*;$"
    )
    io_size_map = {"8": 1, "16": 2, "": 4, "64": 8}
    scalar_size_map = {"CData": 1, "SData": 2, "IData": 4, "QData": 8}
    bookkeeping_names = frozenset(
        {"__VstlDidInit", "__VicoDidInit", "__VactDidInit", "__VstlFirstIteration", "__VicoFirstIteration"}
    )

    for raw_line in m_state.group(1).splitlines():
        line = re.sub(r"//.*$", "", raw_line).strip()
        if not line or line in ("struct {", "};"):
            continue
        m_io = vl_io_re.match(line)
        if m_io:
            sra_bytes += io_size_map[m_io.group(1)]
            sra_fields.append(m_io.group(2))
            continue
        m_sc = scalar_re.match(line)
        if m_sc:
            ctype, fname = m_sc.group(1), m_sc.group(2)
            if fname.startswith(f"__Vtrigprevexpr___TOP__{clk_port_cxx}__"):
                clk_trig_prev_fields.append(fname)
            elif fname.startswith("__Vtrigprevexpr") or fname in bookkeeping_names:
                pass
            else:
                sra_bytes += scalar_size_map[ctype]
                sra_fields.append(fname)
            continue
        m_ta = trig_arr_re.match(line)
        if m_ta:
            arr_len = int(m_ta.group(1))
            arr_name = m_ta.group(2)
            if arr_name == "__VactTriggered":
                act_trig_words = arr_len
            elif arr_name == "__VnbaTriggered":
                nba_trig_words = arr_len
            continue
        # Any VlUnpacked user array, VlWide, pointer, or unrecognized member disqualifies Tier 3b SRA.
        sra_eligible = False

    if sra_bytes > 4096 or not sra_fields:
        sra_eligible = False

    if act_trig_words != 1 or nba_trig_words != 1:
        return BatchCodegenPlan("tier1.5", 15, clk_port_cxx, 0, (), tuple(clk_trig_prev_fields), "multi-word act/nba triggers")

    input_port_widths = {p.cxx_name: p.width for p in ports if p.direction == "INPUT"}
    nba_mask = _prove_act_pure_posedge_clk(act_body, clk_port_cxx, input_port_widths)
    if nba_mask is None:
        return BatchCodegenPlan("tier1.5", 15, clk_port_cxx, 0, (), tuple(clk_trig_prev_fields), "act not provably pure posedge clk")

    if not _prove_ico_clk_unused(ico_body, clk_port_cxx, input_port_widths):
        return BatchCodegenPlan("tier1.5", 15, clk_port_cxx, 0, (), tuple(clk_trig_prev_fields), "clk used in eval_ico")

    if sra_eligible:
        return BatchCodegenPlan(
            "tier3b",
            31,
            clk_port_cxx,
            nba_mask,
            tuple(sra_fields),
            tuple(clk_trig_prev_fields),
            f"pure posedge {clk_port_cxx} (mask=0x{nba_mask:x}), scalar root {sra_bytes}B <= 4096B",
        )
    return BatchCodegenPlan(
        "tier3a",
        30,
        clk_port_cxx,
        nba_mask,
        (),
        tuple(clk_trig_prev_fields),
        f"pure posedge {clk_port_cxx} (mask=0x{nba_mask:x}), non-scalar or >4KiB root",
    )


def _emit_shim_cpp(
    top_module: str,
    ports: list[RtlPort],
    bindings: list[PinBinding],
    has_pmod: bool,
    has_vga: bool,
    plan: BatchCodegenPlan,
    unity_header: str,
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
            in_lines.append(f"    r.{port.cxx_name} = 0;")
            continue
        in_lines.append("    {")
        in_lines.append("        uint64_t acc = 0ULL;")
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
            in_lines.append(f"        acc |= ({expr} << {b.port_bit}u);")
        in_lines.append(f"        r.{port.cxx_name} = static_cast<std::decay_t<decltype(r.{port.cxx_name})>>(acc);")
        in_lines.append("    }")

    led_lines: list[str] = []
    pmod_out_lines: list[str] = []
    pmod_oe_mask = 0
    vga_rgb_lines: list[str] = []
    vga_hs_lines: list[str] = []
    vga_vs_lines: list[str] = []

    for b in bindings:
        if b.direction != "OUTPUT":
            continue
        bit_expr = f"((static_cast<uint64_t>(s.{b.port_cxx}) >> {b.port_bit}u) & 1ULL)"
        if b.signal == "leds":
            led_lines.append(f"    val = static_cast<uint8_t>(val | ({bit_expr} << {b.index}u));")
        elif b.signal == "pmod":
            pmod_out_lines.append(f"    val |= static_cast<uint32_t>({bit_expr} << {b.index}u);")
            pmod_oe_mask |= 1 << b.index
        elif b.signal == "vga_r":
            vga_rgb_lines.append(f"    val |= static_cast<uint32_t>({bit_expr} << {8 + b.index}u);")
        elif b.signal == "vga_g":
            vga_rgb_lines.append(f"    val |= static_cast<uint32_t>({bit_expr} << {4 + b.index}u);")
        elif b.signal == "vga_b":
            vga_rgb_lines.append(f"    val |= static_cast<uint32_t>({bit_expr} << {b.index}u);")
        elif b.signal == "vga_hs":
            vga_hs_lines.append(f"    val = static_cast<uint8_t>({bit_expr});")
        elif b.signal == "vga_vs":
            vga_vs_lines.append(f"    val = static_cast<uint8_t>({bit_expr});")

    has_leds = bool(led_lines)
    has_pmod_out = bool(pmod_out_lines)
    has_pmod_in = any(b.signal == "pmod" and b.direction == "INPUT" for b in bindings)

    caps: list[str] = []
    if has_pmod:
        caps.append("VZLAB_MODEL_CAP_PMOD")
    if has_vga:
        caps.append("VZLAB_MODEL_CAP_VGA")
    cap_expr = " | ".join(caps) if caps else "0u"

    identity = f"{top_module}/user-rtl/verilator-5.052/private-v2"
    identity_escaped = identity.replace("\\", "\\\\").replace('"', '\\"')

    tier = plan.tier_code
    clk_cxx = plan.clk_port_cxx

    def _emit_led_update_code(indent: str, state_var: str, is_t3: bool) -> list[str]:
        if not has_leds:
            return []
        return [
            f"{indent}{{",
            f"{indent}    const uint8_t cur_led = read_leds({state_var});",
            f"{indent}    if (break_on_led) {{",
            f"{indent}        if (VL_UNLIKELY(cur_led != initial_led)) {{",
            f"{indent}            last_led = cur_led;",
            f"{indent}            stop_reason = VZLAB_BATCH_STOP_LED;",
            f"{indent}            stopped = true;",
            f"{indent}        }}",
            f"{indent}    }} else {{",
            f"{indent}        if (VL_UNLIKELY(cur_led != run_led)) {{",
            f"{indent}            add_led_run(led_high, run_led, run_len);",
            f"{indent}            run_led = cur_led;",
            f"{indent}            run_len = 0u;",
            f"{indent}        }}",
            f"{indent}        ++run_len;",
            f"{indent}    }}",
            f"{indent}}}",
        ]

    # Build tier-specific batch helpers.
    batch_helpers: list[str] = []
    if tier in (31, 30):
        assert clk_cxx is not None
        if tier == 31:
            batch_helpers.append(
                "inline void copy_root_state(Vvzlab_user___024root& dst, const Vvzlab_user___024root& src) noexcept {"
            )
            for fname in plan.sra_fields:
                batch_helpers.append(f"    dst.{fname} = src.{fname};")
            batch_helpers.append("}")
            batch_helpers.append("")

        batch_helpers.append("inline void sync_tier3_exit(Vvzlab_user___024root* const rp) noexcept {")
        batch_helpers.append(f"    rp->{clk_cxx} = 0u;")
        for tp in plan.clk_trig_prev_fields:
            batch_helpers.append(f"    rp->{tp} = 0u;")
        batch_helpers.append("    rp->__VnbaTriggered[0U] = 0ULL;")
        batch_helpers.append("    rp->__VactTriggered[0U] = 0ULL;")
        batch_helpers.append("}")
        batch_helpers.append("")

        local_init = (
            [
                "    Vvzlab_user___024root local(rp->vlSymsp, \"\");",
                "    copy_root_state(local, *rp);",
                f"    local.{clk_cxx} = 1u;",
            ]
            if tier == 31
            else [
                "    Vvzlab_user___024root& local = *rp;",
                f"    local.{clk_cxx} = 1u;",
            ]
        )
        local_commit = ["    copy_root_state(*rp, local);"] if tier == 31 else []
        nba_mask_lit = f"0x{plan.nba_mask:X}ULL"

        # 1. Ultra-tight plain kernel (no VGA, no PMOD callback/break).
        batch_helpers.extend(
            [
                "__attribute__((noinline, flatten))",
                "uint64_t run_tier3_plain(Vvzlab_user___024root* const __restrict rp,",
                "                         uint64_t max_cycles,",
                "                         bool break_on_led,",
                "                         uint64_t (&led_high)[8],",
                "                         uint32_t& stop_reason) noexcept {",
                *local_init,
                "    uint64_t done = 0u;",
                "    stop_reason = VZLAB_BATCH_STOP_LIMIT;",
            ]
        )
        if not has_leds:
            batch_helpers.extend(
                [
                    "    (void)break_on_led;",
                    "    (void)led_high;",
                    "    for (uint64_t i = 0u; i < max_cycles; ++i) {",
                    f"        local.__VnbaTriggered[0U] = {nba_mask_lit};",
                    "        Vvzlab_user___024root___eval_nba(&local);",
                    "    }",
                    "    done = max_cycles;",
                ]
            )
        else:
            batch_helpers.extend(
                [
                    "    const uint8_t initial_led = read_leds(local);",
                    "    if (break_on_led) {",
                    "        uint8_t last_led = initial_led;",
                    "        for (uint64_t i = 0u; i < max_cycles; ++i) {",
                    f"            local.__VnbaTriggered[0U] = {nba_mask_lit};",
                    "            Vvzlab_user___024root___eval_nba(&local);",
                    "            done = i + 1u;",
                    "            last_led = read_leds(local);",
                    "            if (VL_UNLIKELY(last_led != initial_led)) {",
                    "                stop_reason = VZLAB_BATCH_STOP_LED;",
                    "                break;",
                    "            }",
                    "        }",
                    "        if (done > 0u && last_led != initial_led) {",
                    "            add_led_run(led_high, initial_led, done - 1u);",
                    "            add_led_run(led_high, last_led, 1u);",
                    "        } else {",
                    "            add_led_run(led_high, initial_led, done);",
                    "        }",
                    "    } else {",
                    "        uint8_t run_led = initial_led;",
                    "        uint64_t run_len = 0u;",
                    "        for (uint64_t i = 0u; i < max_cycles; ++i) {",
                    f"            local.__VnbaTriggered[0U] = {nba_mask_lit};",
                    "            Vvzlab_user___024root___eval_nba(&local);",
                    "            const uint8_t cur_led = read_leds(local);",
                    "            if (VL_UNLIKELY(cur_led != run_led)) {",
                    "                add_led_run(led_high, run_led, run_len);",
                    "                run_led = cur_led;",
                    "                run_len = 0u;",
                    "            }",
                    "            ++run_len;",
                    "        }",
                    "        add_led_run(led_high, run_led, run_len);",
                    "        done = max_cycles;",
                    "    }",
                ]
            )
        batch_helpers.extend(
            [
                *local_commit,
                "    return done;",
                "}",
                "",
            ]
        )

        # 2. PMOD-enabled kernel (when has_pmod_out and no VGA active).
        if has_pmod_out:
            batch_helpers.extend(
                [
                    "__attribute__((noinline, flatten))",
                    "uint64_t run_tier3_pmod(Vvzlab_user___024root* const __restrict rp,",
                    "                        uint64_t t_start_ps,",
                    "                        uint64_t half_period_ps,",
                    "                        uint64_t max_cycles,",
                    "                        uint32_t flags,",
                    "                        uint32_t& cur_pmod_in,",
                    "                        bool& pmod_in_changed,",
                    "                        vzlab_pmod_change_cb pmod_cb,",
                    "                        void* pmod_ctx,",
                    "                        uint64_t (&led_high)[8],",
                    "                        uint32_t& stop_reason) noexcept {",
                    *local_init,
                    "    const uint64_t cycle_ps = 2ULL * half_period_ps;",
                    "    const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;",
                    "    const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;",
                    "    (void)break_on_led;",
                    "    (void)led_high;",
                    "    uint32_t prev_pmod_out = read_pmod_out(local);",
                    "    uint64_t done = 0u;",
                    "    stop_reason = VZLAB_BATCH_STOP_LIMIT;",
                    "    pmod_in_changed = false;",
                    *(
                        [
                            "    const uint8_t initial_led = read_leds(local);",
                            "    uint8_t last_led = initial_led;",
                            "    uint8_t run_led = initial_led;",
                            "    uint64_t run_len = 0u;",
                        ]
                        if has_leds
                        else []
                    ),
                    "    for (uint64_t i = 0u; i < max_cycles; ++i) {",
                    f"        local.__VnbaTriggered[0U] = {nba_mask_lit};",
                    "        Vvzlab_user___024root___eval_nba(&local);",
                    "        const uint64_t rise_t = t_start_ps + i * cycle_ps + half_period_ps;",
                    "        done = i + 1u;",
                    "        bool stopped = false;",
                    *_emit_led_update_code("        ", "local", True),
                    "        const uint32_t cur_pmod_out = read_pmod_out(local);",
                    "        if (VL_UNLIKELY(cur_pmod_out != prev_pmod_out)) {",
                    "            prev_pmod_out = cur_pmod_out;",
                    "            if (pmod_cb != nullptr) {",
                    "                const uint32_t old_in = cur_pmod_in;",
                    "                const int cb_rc = pmod_cb(pmod_ctx, rise_t, cur_pmod_out, kPmodOeMask, &cur_pmod_in);",
                    "                if (cb_rc != 0) {",
                    "                    stop_reason = VZLAB_BATCH_STOP_PMOD;",
                    "                    stopped = true;",
                    "                } else if (cur_pmod_in != old_in) {",
                    "                    pmod_in_changed = true;",
                    "                    stopped = true;",
                    "                }",
                    "            }",
                    "            if (!stopped && break_on_pmod) {",
                    "                stop_reason = VZLAB_BATCH_STOP_PMOD;",
                    "                stopped = true;",
                    "            }",
                    "        }",
                    "        if (VL_UNLIKELY(stopped)) break;",
                    "    }",
                    *(
                        [
                            "    if (break_on_led) {",
                            "        if (done > 0u && last_led != initial_led) {",
                            "            add_led_run(led_high, initial_led, done - 1u);",
                            "            add_led_run(led_high, last_led, 1u);",
                            "        } else {",
                            "            add_led_run(led_high, initial_led, done);",
                            "        }",
                            "    } else {",
                            "        add_led_run(led_high, run_led, run_len);",
                            "    }",
                        ]
                        if has_leds
                        else []
                    ),
                    *local_commit,
                    "    return done;",
                    "}",
                    "",
                ]
            )

        # 3. VGA bulk + edge-callback kernel (emitted when has_vga).
        if has_vga:
            pmod_check_vga = (
                [
                    "                const uint32_t cur_pmod_out = read_pmod_out(local);",
                    "                if (VL_UNLIKELY(cur_pmod_out != prev_pmod_out)) {",
                    "                    prev_pmod_out = cur_pmod_out;",
                    "                    if (pmod_cb != nullptr) {",
                    "                        const uint32_t old_in = cur_pmod_in;",
                    "                        const uint64_t rise_t = t_start_ps + (done + steady - 1u) * cycle_ps + half_period_ps;",
                    "                        const int cb_rc = pmod_cb(pmod_ctx, rise_t, cur_pmod_out, kPmodOeMask, &cur_pmod_in);",
                    "                        if (cb_rc != 0) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                    "                        else if (cur_pmod_in != old_in) { pmod_in_changed = true; stopped = true; }",
                    "                    }",
                    "                    if (!stopped && break_on_pmod) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                    "                }",
                ]
                if has_pmod_out
                else []
            )
            pmod_check_vga_single = (
                [
                    "            const uint32_t cur_pmod_out = read_pmod_out(local);",
                    "            if (VL_UNLIKELY(cur_pmod_out != prev_pmod_out)) {",
                    "                prev_pmod_out = cur_pmod_out;",
                    "                if (pmod_cb != nullptr) {",
                    "                    const uint32_t old_in = cur_pmod_in;",
                    "                    const int cb_rc = pmod_cb(pmod_ctx, rise_t, cur_pmod_out, kPmodOeMask, &cur_pmod_in);",
                    "                    if (cb_rc != 0) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                    "                    else if (cur_pmod_in != old_in) { pmod_in_changed = true; stopped = true; }",
                    "                }",
                    "                if (!stopped && break_on_pmod) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                    "            }",
                ]
                if has_pmod_out
                else []
            )
            batch_helpers.extend(
                [
                    "__attribute__((noinline, flatten))",
                    "uint64_t run_tier3_vga(Vvzlab_user___024root* const __restrict rp,",
                    "                       uint64_t t_start_ps,",
                    "                       uint64_t half_period_ps,",
                    "                       uint64_t max_cycles,",
                    "                       uint32_t flags,",
                    "                       vzlab_vga_bulk_state* const __restrict vga_bulk,",
                    "                       vzlab_vga_edge_cb vga_cb,",
                    "                       void* vga_ctx,",
                    "                       uint32_t& cur_pmod_in,",
                    "                       bool& pmod_in_changed,",
                    "                       vzlab_pmod_change_cb pmod_cb,",
                    "                       void* pmod_ctx,",
                    "                       uint64_t (&led_high)[8],",
                    "                       uint32_t& stop_reason) noexcept {",
                    *local_init,
                    "    const uint64_t cycle_ps = 2ULL * half_period_ps;",
                    "    const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;",
                    "    const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;",
                    "    (void)break_on_led;",
                    "    (void)break_on_pmod;",
                    "    (void)cur_pmod_in;",
                    "    (void)pmod_cb;",
                    "    (void)pmod_ctx;",
                    "    (void)led_high;",
                    "    pmod_in_changed = false;",
                    "    uint64_t done = 0u;",
                    "    stop_reason = VZLAB_BATCH_STOP_LIMIT;",
                    *(["    uint32_t prev_pmod_out = read_pmod_out(local);"] if has_pmod_out else []),
                    *(
                        [
                            "    const uint8_t initial_led = read_leds(local);",
                            "    uint8_t last_led = initial_led;",
                            "    uint8_t run_led = initial_led;",
                            "    uint64_t run_len = 0u;",
                        ]
                        if has_leds
                        else []
                    ),
                    "    uint32_t standalone_rgb = read_vga_rgb(local);",
                    "    uint8_t standalone_hs = read_vga_hs(local);",
                    "    uint8_t standalone_vs = read_vga_vs(local);",
                    "    while (done < max_cycles) {",
                    "        if (vga_bulk != nullptr && vga_bulk->active != 0u) {",
                    "            uint16_t* const __restrict row_buf = vga_bulk->row_buf;",
                    "            const uint16_t* const __restrict sample_clks = vga_bulk->sample_clks;",
                    "            const uint32_t sample_count = vga_bulk->sample_count;",
                    "            uint32_t px_idx = vga_bulk->px_idx;",
                    "            uint32_t clk_in_line = vga_bulk->clk_in_line;",
                    "            const uint32_t max_clk = vga_bulk->max_clk_in_line;",
                    "            uint32_t next_sample = (row_buf != nullptr && sample_clks != nullptr && px_idx < sample_count)",
                    "                ? static_cast<uint32_t>(sample_clks[px_idx])",
                    "                : UINT32_MAX;",
                    "            uint32_t held_rgb = vga_bulk->held_rgb12;",
                    "            uint32_t prev_rgb = vga_bulk->prev_rgb12;",
                    "            uint8_t held_hs = vga_bulk->held_hs;",
                    "            uint8_t held_vs = vga_bulk->held_vs;",
                    "            const uint8_t exp_hs = vga_bulk->expected_hs;",
                    "            const uint8_t exp_vs = vga_bulk->expected_vs;",
                    "            uint8_t row_nb = vga_bulk->row_nonblack;",
                    "            uint64_t lim = max_cycles - done;",
                    "            const uint32_t clk_lim = (max_clk > clk_in_line) ? (max_clk - clk_in_line) : 0u;",
                    "            if (lim > static_cast<uint64_t>(clk_lim)) lim = static_cast<uint64_t>(clk_lim);",
                    "            uint64_t steady = 0u;",
                    "            bool stopped = false;",
                    "            while (steady < lim) {",
                    "                if (VL_UNLIKELY(held_hs != exp_hs || held_vs != exp_vs)) {",
                    "                    break;",
                    "                }",
                    f"                local.__VnbaTriggered[0U] = {nba_mask_lit};",
                    "                Vvzlab_user___024root___eval_nba(&local);",
                    "                const uint32_t post_rgb = read_vga_rgb(local);",
                    "                const uint8_t post_hs = read_vga_hs(local);",
                    "                const uint8_t post_vs = read_vga_vs(local);",
                    "                ++clk_in_line;",
                    "                if (VL_UNLIKELY(clk_in_line == next_sample)) {",
                    "                    row_buf[px_idx] = static_cast<uint16_t>(held_rgb);",
                    "                    if (held_rgb != 0u) row_nb = 1u;",
                    "                    ++px_idx;",
                    "                    next_sample = (px_idx < sample_count)",
                    "                        ? static_cast<uint32_t>(sample_clks[px_idx])",
                    "                        : UINT32_MAX;",
                    "                }",
                    "                prev_rgb = held_rgb;",
                    "                held_rgb = post_rgb;",
                    "                held_hs = post_hs;",
                    "                held_vs = post_vs;",
                    "                ++steady;",
                    *_emit_led_update_code("                ", "local", True),
                    *pmod_check_vga,
                    "                if (VL_UNLIKELY(stopped)) break;",
                    "            }",
                    "            done += steady;",
                    "            vga_bulk->px_idx = px_idx;",
                    "            vga_bulk->clk_in_line = clk_in_line;",
                    "            vga_bulk->held_rgb12 = held_rgb;",
                    "            vga_bulk->prev_rgb12 = prev_rgb;",
                    "            vga_bulk->held_hs = held_hs;",
                    "            vga_bulk->held_vs = held_vs;",
                    "            vga_bulk->row_nonblack = row_nb;",
                    "            if (VL_UNLIKELY(stopped) || done >= max_cycles) break;",
                    "            if (vga_cb == nullptr) {",
                    "                stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                    "                break;",
                    "            }",
                    "            // Sync edge or bulk limit: step 1 edge cycle and delegate to vga_cb.",
                    "            const uint32_t edge_rgb = held_rgb;",
                    "            const uint8_t edge_hs = held_hs;",
                    "            const uint8_t edge_vs = held_vs;",
                    f"            local.__VnbaTriggered[0U] = {nba_mask_lit};",
                    "            Vvzlab_user___024root___eval_nba(&local);",
                    "            const uint64_t rise_t = t_start_ps + done * cycle_ps + half_period_ps;",
                    "            ++done;",
                    "            vga_bulk->held_rgb12 = read_vga_rgb(local);",
                    "            vga_bulk->held_hs = read_vga_hs(local);",
                    "            vga_bulk->held_vs = read_vga_vs(local);",
                    "            if (vga_cb(vga_ctx, rise_t, edge_rgb, edge_hs, edge_vs) != 0) {",
                    "                stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                    "                stopped = true;",
                    "            }",
                    *_emit_led_update_code("            ", "local", True),
                    *pmod_check_vga_single,
                    "            if (VL_UNLIKELY(stopped)) break;",
                    "        } else if (vga_cb != nullptr) {",
                    "            const uint32_t edge_rgb = (vga_bulk != nullptr) ? vga_bulk->held_rgb12 : standalone_rgb;",
                    "            const uint8_t edge_hs = (vga_bulk != nullptr) ? vga_bulk->held_hs : standalone_hs;",
                    "            const uint8_t edge_vs = (vga_bulk != nullptr) ? vga_bulk->held_vs : standalone_vs;",
                    f"            local.__VnbaTriggered[0U] = {nba_mask_lit};",
                    "            Vvzlab_user___024root___eval_nba(&local);",
                    "            const uint64_t rise_t = t_start_ps + done * cycle_ps + half_period_ps;",
                    "            ++done;",
                    "            const uint32_t post_rgb = read_vga_rgb(local);",
                    "            const uint8_t post_hs = read_vga_hs(local);",
                    "            const uint8_t post_vs = read_vga_vs(local);",
                    "            if (vga_bulk != nullptr) {",
                    "                vga_bulk->held_rgb12 = post_rgb;",
                    "                vga_bulk->held_hs = post_hs;",
                    "                vga_bulk->held_vs = post_vs;",
                    "            } else {",
                    "                standalone_rgb = post_rgb;",
                    "                standalone_hs = post_hs;",
                    "                standalone_vs = post_vs;",
                    "            }",
                    "            bool stopped = false;",
                    "            if (vga_cb(vga_ctx, rise_t, edge_rgb, edge_hs, edge_vs) != 0) {",
                    "                stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                    "                stopped = true;",
                    "            }",
                    *_emit_led_update_code("            ", "local", True),
                    *pmod_check_vga_single,
                    "            if (VL_UNLIKELY(stopped)) break;",
                    "        } else {",
                    "            stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                    "            break;",
                    "        }",
                    "    }",
                    *(
                        [
                            "    if (break_on_led) {",
                            "        if (done > 0u && last_led != initial_led) {",
                            "            add_led_run(led_high, initial_led, done - 1u);",
                            "            add_led_run(led_high, last_led, 1u);",
                            "        } else {",
                            "            add_led_run(led_high, initial_led, done);",
                            "        }",
                            "    } else {",
                            "        add_led_run(led_high, run_led, run_len);",
                            "    }",
                        ]
                        if has_leds
                        else []
                    ),
                    *local_commit,
                    "    return done;",
                    "}",
                    "",
                ]
            )
    elif tier == 15:
        assert clk_cxx is not None
        batch_helpers.extend(
            [
                "inline void direct_eval_edge(Vvzlab_user___024root* const __restrict rp) {",
                "    uint32_t ico = 0u;",
                "    while (Vvzlab_user___024root___eval_ico(rp, static_cast<CData>(++ico == 1u))) {",
                '        if (VL_UNLIKELY(ico > 10000u)) throw std::runtime_error("ICO evaluation did not converge");',
                "    }",
                "    uint32_t nba_iter = 0u;",
                "    do {",
                "        uint32_t act_iter = 0u;",
                "        while (Vvzlab_user___024root___eval_act(rp)) {",
                '            if (VL_UNLIKELY(++act_iter > 10000u)) throw std::runtime_error("ACT evaluation did not converge");',
                "        }",
                '        if (VL_UNLIKELY(++nba_iter > 10000u)) throw std::runtime_error("NBA evaluation did not converge");',
                "    } while (Vvzlab_user___024root___eval_nba(rp));",
                "}",
                "",
                "__attribute__((noinline, flatten))",
                "uint64_t run_tier15(Vvzlab_user___024root* const __restrict rp,",
                "                    uint64_t t_start_ps,",
                "                    uint64_t half_period_ps,",
                "                    uint64_t max_cycles,",
                "                    uint32_t flags,",
                "                    vzlab_vga_bulk_state* const __restrict vga_bulk,",
                "                    vzlab_vga_edge_cb vga_cb,",
                "                    void* vga_ctx,",
                "                    uint32_t& cur_pmod_in,",
                "                    bool& pmod_in_changed,",
                "                    vzlab_pmod_change_cb pmod_cb,",
                "                    void* pmod_ctx,",
                "                    uint64_t (&led_high)[8],",
                "                    uint32_t& stop_reason) {",
                "    const uint64_t cycle_ps = 2ULL * half_period_ps;",
                "    const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;",
                "    const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;",
                "    (void)break_on_led;",
                "    (void)break_on_pmod;",
                "    (void)vga_bulk;",
                "    (void)vga_cb;",
                "    (void)vga_ctx;",
                "    (void)cur_pmod_in;",
                "    (void)pmod_cb;",
                "    (void)pmod_ctx;",
                "    (void)led_high;",
                "    pmod_in_changed = false;",
                "    uint64_t done = 0u;",
                "    stop_reason = VZLAB_BATCH_STOP_LIMIT;",
                *(["    uint32_t prev_pmod_out = read_pmod_out(*rp);"] if has_pmod_out else []),
                *(
                    [
                        "    const uint8_t initial_led = read_leds(*rp);",
                        "    uint8_t last_led = initial_led;",
                        "    uint8_t run_led = initial_led;",
                        "    uint64_t run_len = 0u;",
                    ]
                    if has_leds
                    else []
                ),
                *(
                    [
                        "    uint32_t held_rgb = (vga_bulk != nullptr) ? vga_bulk->held_rgb12 : read_vga_rgb(*rp);",
                        "    uint8_t held_hs = (vga_bulk != nullptr) ? vga_bulk->held_hs : read_vga_hs(*rp);",
                        "    uint8_t held_vs = (vga_bulk != nullptr) ? vga_bulk->held_vs : read_vga_vs(*rp);",
                    ]
                    if has_vga
                    else []
                ),
                "    for (uint64_t i = 0u; i < max_cycles; ++i) {",
                *(
                    [
                        "        if (vga_bulk != nullptr && vga_cb == nullptr &&",
                        "            (vga_bulk->active == 0u || held_hs != vga_bulk->expected_hs ||",
                        "             held_vs != vga_bulk->expected_vs ||",
                        "             vga_bulk->clk_in_line >= vga_bulk->max_clk_in_line)) {",
                        "            stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                        "            break;",
                        "        }",
                    ]
                    if has_vga
                    else []
                ),
                "        const uint64_t rise_t = t_start_ps + i * cycle_ps + half_period_ps;",
                "        const uint64_t fall_t = t_start_ps + (i + 1u) * cycle_ps;",
                "        (void)rise_t;",
                "        (void)fall_t;",
                f"        rp->{clk_cxx} = 1u;",
                "        direct_eval_edge(rp);",
                "        bool stopped = false;",
                *(
                    [
                        "        const uint32_t rise_pmod = read_pmod_out(*rp);",
                        "        if (VL_UNLIKELY(rise_pmod != prev_pmod_out)) {",
                        "            prev_pmod_out = rise_pmod;",
                        "            if (pmod_cb != nullptr) {",
                        "                const uint32_t old_in = cur_pmod_in;",
                        "                if (pmod_cb(pmod_ctx, rise_t, rise_pmod, kPmodOeMask, &cur_pmod_in) != 0) {",
                        "                    stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true;",
                        "                } else if (cur_pmod_in != old_in) { pmod_in_changed = true; stopped = true; }",
                        "            }",
                        "            if (!stopped && break_on_pmod) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                        "        }",
                    ]
                    if has_pmod_out
                    else []
                ),
                f"        rp->{clk_cxx} = 0u;",
                "        direct_eval_edge(rp);",
                "        done = i + 1u;",
                *(
                    [
                        "        const uint32_t post_rgb = read_vga_rgb(*rp);",
                        "        const uint8_t post_hs = read_vga_hs(*rp);",
                        "        const uint8_t post_vs = read_vga_vs(*rp);",
                        "        if (vga_bulk != nullptr && vga_bulk->active != 0u &&",
                        "            held_hs == vga_bulk->expected_hs && held_vs == vga_bulk->expected_vs &&",
                        "            vga_bulk->clk_in_line < vga_bulk->max_clk_in_line) {",
                        "            ++vga_bulk->clk_in_line;",
                        "            if (vga_bulk->row_buf != nullptr && vga_bulk->sample_clks != nullptr &&",
                        "                vga_bulk->px_idx < vga_bulk->sample_count &&",
                        "                vga_bulk->clk_in_line == static_cast<uint32_t>(vga_bulk->sample_clks[vga_bulk->px_idx])) {",
                        "                vga_bulk->row_buf[vga_bulk->px_idx] = static_cast<uint16_t>(held_rgb);",
                        "                if (held_rgb != 0u) vga_bulk->row_nonblack = 1u;",
                        "                ++vga_bulk->px_idx;",
                        "            }",
                        "            vga_bulk->prev_rgb12 = held_rgb;",
                        "            vga_bulk->held_rgb12 = post_rgb;",
                        "            vga_bulk->held_hs = post_hs;",
                        "            vga_bulk->held_vs = post_vs;",
                        "        } else if (vga_cb != nullptr) {",
                        "            if (vga_bulk != nullptr) {",
                        "                vga_bulk->held_rgb12 = post_rgb;",
                        "                vga_bulk->held_hs = post_hs;",
                        "                vga_bulk->held_vs = post_vs;",
                        "            }",
                        "            if (vga_cb(vga_ctx, rise_t, held_rgb, held_hs, held_vs) != 0) {",
                        "                stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                        "                stopped = true;",
                        "            }",
                        "        } else if (vga_bulk != nullptr) {",
                        "            vga_bulk->held_rgb12 = post_rgb;",
                        "            vga_bulk->held_hs = post_hs;",
                        "            vga_bulk->held_vs = post_vs;",
                        "            stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                        "            stopped = true;",
                        "        }",
                        "        held_rgb = post_rgb; held_hs = post_hs; held_vs = post_vs;",
                    ]
                    if has_vga
                    else []
                ),
                *_emit_led_update_code("        ", "*rp", False),
                *(
                    [
                        "        const uint32_t fall_pmod = read_pmod_out(*rp);",
                        "        if (VL_UNLIKELY(fall_pmod != prev_pmod_out)) {",
                        "            prev_pmod_out = fall_pmod;",
                        "            if (pmod_cb != nullptr) {",
                        "                const uint32_t old_in = cur_pmod_in;",
                        "                if (pmod_cb(pmod_ctx, fall_t, fall_pmod, kPmodOeMask, &cur_pmod_in) != 0) {",
                        "                    stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true;",
                        "                } else if (cur_pmod_in != old_in) { pmod_in_changed = true; stopped = true; }",
                        "            }",
                        "            if (!stopped && break_on_pmod) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                        "        }",
                    ]
                    if has_pmod_out
                    else []
                ),
                "        if (VL_UNLIKELY(stopped)) break;",
                "    }",
                *(
                    [
                        "    if (break_on_led) {",
                        "        if (done > 0u && last_led != initial_led) {",
                        "            add_led_run(led_high, initial_led, done - 1u);",
                        "            add_led_run(led_high, last_led, 1u);",
                        "        } else {",
                        "            add_led_run(led_high, initial_led, done);",
                        "        }",
                        "    } else {",
                        "        add_led_run(led_high, run_led, run_len);",
                        "    }",
                    ]
                    if has_leds
                    else []
                ),
                "    return done;",
                "}",
                "",
            ]
        )

    # Emit step_batch dispatcher using the selected tier.
    step_batch_body: list[str] = []
    if tier in (31, 30):
        step_batch_body.extend(
            [
                "        auto* const rp = r.rootp;",
                "        uint64_t total_done = 0u;",
                "        uint32_t stop_reason = VZLAB_BATCH_STOP_LIMIT;",
                "        uint32_t cur_pmod_in = ext_in ? ext_in->pmod_in : 0u;",
                "        (void)cur_pmod_in;",
                "        while (total_done < max_cycles) {",
                "            const uint64_t rem = max_cycles - total_done;",
                "            const uint64_t seg_start_ps = t_start_ps + total_done * (2ULL * half_period_ps);",
                "            (void)seg_start_ps;",
                "            bool pmod_in_changed = false;",
                "            uint64_t seg_done = 0u;",
            ]
        )
        if has_vga:
            step_batch_body.extend(
                [
                    "            if (vga_bulk != nullptr || vga_cb != nullptr) {",
                    "                seg_done = run_tier3_vga(rp, seg_start_ps, half_period_ps, rem, flags,",
                    "                                         vga_bulk, vga_cb, vga_ctx,",
                    "                                         cur_pmod_in, pmod_in_changed, pmod_cb, pmod_ctx,",
                    "                                         result->led_high_cycles, stop_reason);",
                    "            } else",
                ]
            )
        if has_pmod_out:
            step_batch_body.extend(
                [
                    "            if (pmod_cb != nullptr || (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u) {",
                    "                seg_done = run_tier3_pmod(rp, seg_start_ps, half_period_ps, rem, flags,",
                    "                                          cur_pmod_in, pmod_in_changed, pmod_cb, pmod_ctx,",
                    "                                          result->led_high_cycles, stop_reason);",
                    "            } else",
                ]
            )
        step_batch_body.extend(
            [
                "            {",
                "                const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;",
                "                seg_done = run_tier3_plain(rp, rem, break_on_led, result->led_high_cycles, stop_reason);",
                "            }",
                "            total_done += seg_done;",
                "            sync_tier3_exit(rp);",
                "            if (pmod_in_changed) {",
                "                vzlab_model_ext_inputs next_ext{cur_pmod_in};",
                "                eval_common(m, t_start_ps + total_done * (2ULL * half_period_ps), &sync_in, &next_ext, out, ext_out);",
                "                if (stop_reason != VZLAB_BATCH_STOP_LIMIT) break;",
                "                continue;",
                "            }",
                "            break;",
                "        }",
                "        m.context.time(t_start_ps + total_done * (2ULL * half_period_ps));",
                "        write_outputs(*rp, out, ext_out);",
                "        result->cycles_run = total_done;",
                "        result->stop_reason = stop_reason;",
            ]
        )
    elif tier == 15:
        step_batch_body.extend(
            [
                "        auto* const rp = r.rootp;",
                "        uint64_t total_done = 0u;",
                "        uint32_t stop_reason = VZLAB_BATCH_STOP_LIMIT;",
                "        uint32_t cur_pmod_in = ext_in ? ext_in->pmod_in : 0u;",
                "        while (total_done < max_cycles) {",
                "            const uint64_t rem = max_cycles - total_done;",
                "            const uint64_t seg_start_ps = t_start_ps + total_done * (2ULL * half_period_ps);",
                "            bool pmod_in_changed = false;",
                "            const uint64_t seg_done = run_tier15(rp, seg_start_ps, half_period_ps, rem, flags,",
                "                                                 vga_bulk, vga_cb, vga_ctx,",
                "                                                 cur_pmod_in, pmod_in_changed, pmod_cb, pmod_ctx,",
                "                                                 result->led_high_cycles, stop_reason);",
                "            total_done += seg_done;",
                "            if (pmod_in_changed) {",
                "                vzlab_model_ext_inputs next_ext{cur_pmod_in};",
                "                eval_common(m, t_start_ps + total_done * (2ULL * half_period_ps), &sync_in, &next_ext, out, ext_out);",
                "                if (stop_reason != VZLAB_BATCH_STOP_LIMIT) break;",
                "                continue;",
                "            }",
                "            break;",
                "        }",
                "        m.context.time(t_start_ps + total_done * (2ULL * half_period_ps));",
                "        write_outputs(*rp, out, ext_out);",
                "        result->cycles_run = total_done;",
                "        result->stop_reason = stop_reason;",
            ]
        )
    else:
        # Tier 1: Batched full r.eval() fallback (handles clockless, $fatal, $display, $time, exotic SV).
        clk_set_1 = f"            r.{clk_cxx} = 1u;" if clk_cxx is not None else ""
        clk_set_0 = f"            r.{clk_cxx} = 0u;" if clk_cxx is not None else ""
        step_batch_body.extend(
            [
                "        auto& led_high = result->led_high_cycles;",
                "        (void)led_high;",
                "        const uint64_t cycle_ps = 2ULL * half_period_ps;",
                "        const bool break_on_led = (flags & VZLAB_BATCH_FLAG_BREAK_ON_LED) != 0u;",
                "        const bool break_on_pmod = (flags & VZLAB_BATCH_FLAG_BREAK_ON_PMOD) != 0u;",
                "        (void)break_on_led;",
                "        (void)break_on_pmod;",
                "        uint32_t cur_pmod_in = ext_in ? ext_in->pmod_in : 0u;",
                "        (void)cur_pmod_in;",
                "        uint64_t done = 0u;",
                "        uint32_t stop_reason = VZLAB_BATCH_STOP_LIMIT;",
                *(["        uint32_t prev_pmod_out = read_pmod_out(r);"] if has_pmod_out else []),
                *(
                    [
                        "        const uint8_t initial_led = read_leds(r);",
                        "        uint8_t last_led = initial_led;",
                        "        uint8_t run_led = initial_led;",
                        "        uint64_t run_len = 0u;",
                    ]
                    if has_leds
                    else []
                ),
                *(
                    [
                        "        uint32_t held_rgb = (vga_bulk != nullptr) ? vga_bulk->held_rgb12 : read_vga_rgb(r);",
                        "        uint8_t held_hs = (vga_bulk != nullptr) ? vga_bulk->held_hs : read_vga_hs(r);",
                        "        uint8_t held_vs = (vga_bulk != nullptr) ? vga_bulk->held_vs : read_vga_vs(r);",
                    ]
                    if has_vga
                    else []
                ),
                "        for (uint64_t i = 0u; i < max_cycles; ++i) {",
                *(
                    [
                        "            if (vga_bulk != nullptr && vga_cb == nullptr &&",
                        "                (vga_bulk->active == 0u || held_hs != vga_bulk->expected_hs ||",
                        "                 held_vs != vga_bulk->expected_vs ||",
                        "                 vga_bulk->clk_in_line >= vga_bulk->max_clk_in_line)) {",
                        "                stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                        "                break;",
                        "            }",
                    ]
                    if has_vga
                    else []
                ),
                "            const uint64_t rise_t = t_start_ps + i * cycle_ps + half_period_ps;",
                "            const uint64_t fall_t = t_start_ps + (i + 1u) * cycle_ps;",
                "            m.context.time(rise_t);",
                *([clk_set_1] if clk_set_1 else []),
                "            r.eval();",
                "            if (VL_UNLIKELY(m.context.gotError())) {",
                '                throw std::runtime_error("model entered fatal error state");',
                "            }",
                "            bool stopped = false;",
                *(
                    [
                        "            const uint32_t rise_pmod = read_pmod_out(r);",
                        "            if (VL_UNLIKELY(rise_pmod != prev_pmod_out)) {",
                        "                prev_pmod_out = rise_pmod;",
                        "                if (pmod_cb != nullptr) {",
                        "                    const uint32_t old_in = cur_pmod_in;",
                        "                    if (pmod_cb(pmod_ctx, rise_t, rise_pmod, kPmodOeMask, &cur_pmod_in) != 0) {",
                        "                        stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true;",
                        "                    } else if (cur_pmod_in != old_in) {",
                        "                        vzlab_model_ext_inputs next_ext{cur_pmod_in};",
                        "                        vzlab_model_inputs rise_in = sync_in; rise_in.clk = 1u;",
                        "                        apply_inputs(r, &rise_in, &next_ext); r.eval();",
                        "                    }",
                        "                }",
                        "                if (!stopped && break_on_pmod) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                        "            }",
                    ]
                    if has_pmod_out
                    else []
                ),
                "            m.context.time(fall_t);",
                *([clk_set_0] if clk_set_0 else []),
                "            r.eval();",
                "            if (VL_UNLIKELY(m.context.gotError())) {",
                '                throw std::runtime_error("model entered fatal error state");',
                "            }",
                "            done = i + 1u;",
                *(
                    [
                        "            const uint32_t post_rgb = read_vga_rgb(r);",
                        "            const uint8_t post_hs = read_vga_hs(r);",
                        "            const uint8_t post_vs = read_vga_vs(r);",
                        "            if (vga_bulk != nullptr && vga_bulk->active != 0u &&",
                        "                held_hs == vga_bulk->expected_hs && held_vs == vga_bulk->expected_vs &&",
                        "                vga_bulk->clk_in_line < vga_bulk->max_clk_in_line) {",
                        "                ++vga_bulk->clk_in_line;",
                        "                if (vga_bulk->row_buf != nullptr && vga_bulk->sample_clks != nullptr &&",
                        "                    vga_bulk->px_idx < vga_bulk->sample_count &&",
                        "                    vga_bulk->clk_in_line == static_cast<uint32_t>(vga_bulk->sample_clks[vga_bulk->px_idx])) {",
                        "                    vga_bulk->row_buf[vga_bulk->px_idx] = static_cast<uint16_t>(held_rgb);",
                        "                    if (held_rgb != 0u) vga_bulk->row_nonblack = 1u;",
                        "                    ++vga_bulk->px_idx;",
                        "                }",
                        "                vga_bulk->prev_rgb12 = held_rgb;",
                        "                vga_bulk->held_rgb12 = post_rgb;",
                        "                vga_bulk->held_hs = post_hs;",
                        "                vga_bulk->held_vs = post_vs;",
                        "            } else if (vga_cb != nullptr) {",
                        "                if (vga_bulk != nullptr) {",
                        "                    vga_bulk->held_rgb12 = post_rgb;",
                        "                    vga_bulk->held_hs = post_hs;",
                        "                    vga_bulk->held_vs = post_vs;",
                        "                }",
                        "                if (vga_cb(vga_ctx, rise_t, held_rgb, held_hs, held_vs) != 0) {",
                        "                    stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                        "                    stopped = true;",
                        "                }",
                        "            } else if (vga_bulk != nullptr) {",
                        "                vga_bulk->held_rgb12 = post_rgb;",
                        "                vga_bulk->held_hs = post_hs;",
                        "                vga_bulk->held_vs = post_vs;",
                        "                stop_reason = VZLAB_BATCH_STOP_VGA_EDGE;",
                        "                stopped = true;",
                        "            }",
                        "            held_rgb = post_rgb; held_hs = post_hs; held_vs = post_vs;",
                    ]
                    if has_vga
                    else []
                ),
                *_emit_led_update_code("            ", "r", False),
                *(
                    [
                        "            const uint32_t fall_pmod = read_pmod_out(r);",
                        "            if (VL_UNLIKELY(fall_pmod != prev_pmod_out)) {",
                        "                prev_pmod_out = fall_pmod;",
                        "                if (pmod_cb != nullptr) {",
                        "                    const uint32_t old_in = cur_pmod_in;",
                        "                    if (pmod_cb(pmod_ctx, fall_t, fall_pmod, kPmodOeMask, &cur_pmod_in) != 0) {",
                        "                        stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true;",
                        "                    } else if (cur_pmod_in != old_in) {",
                        "                        vzlab_model_ext_inputs next_ext{cur_pmod_in};",
                        "                        apply_inputs(r, &sync_in, &next_ext); r.eval();",
                        "                    }",
                        "                }",
                        "                if (!stopped && break_on_pmod) { stop_reason = VZLAB_BATCH_STOP_PMOD; stopped = true; }",
                        "            }",
                    ]
                    if has_pmod_out
                    else []
                ),
                "            if (VL_UNLIKELY(stopped)) break;",
                "        }",
                *(
                    [
                        "        if (break_on_led) {",
                        "            if (done > 0u && last_led != initial_led) {",
                        "                add_led_run(result->led_high_cycles, initial_led, done - 1u);",
                        "                add_led_run(result->led_high_cycles, last_led, 1u);",
                        "            } else {",
                        "                add_led_run(result->led_high_cycles, initial_led, done);",
                        "            }",
                        "        } else {",
                        "            add_led_run(result->led_high_cycles, run_led, run_len);",
                        "        }",
                    ]
                    if has_leds
                    else []
                ),
                "        write_outputs(r, out, ext_out);",
                "        result->cycles_run = done;",
                "        result->stop_reason = stop_reason;",
            ]
        )

    lines = [
        '#include "model/private_abi.h"',
        f'#include "{unity_header}"',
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
        f"// VZLAB batch codegen: {plan.tier_name} (code={plan.tier_code}): {plan.reason}",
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
        f"constexpr uint32_t kPmodOeMask = 0x{pmod_oe_mask:08X}u;",
        "",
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
        "template <typename State>",
        "inline uint8_t read_leds(const State& s) noexcept {",
        "    (void)s;",
        "    uint8_t val = 0u;",
        *led_lines,
        "    return val;",
        "}",
        "",
        "template <typename State>",
        "inline uint32_t read_pmod_out(const State& s) noexcept {",
        "    (void)s;",
        "    uint32_t val = 0u;",
        *pmod_out_lines,
        "    return val;",
        "}",
        "",
        "template <typename State>",
        "inline uint32_t read_vga_rgb(const State& s) noexcept {",
        "    (void)s;",
        "    uint32_t val = 0u;",
        *vga_rgb_lines,
        "    return val;",
        "}",
        "",
        "template <typename State>",
        "inline uint8_t read_vga_hs(const State& s) noexcept {",
        "    (void)s;",
        "    uint8_t val = 0u;",
        *vga_hs_lines,
        "    return val;",
        "}",
        "",
        "template <typename State>",
        "inline uint8_t read_vga_vs(const State& s) noexcept {",
        "    (void)s;",
        "    uint8_t val = 0u;",
        *vga_vs_lines,
        "    return val;",
        "}",
        "",
        "inline void apply_inputs(Vvzlab_user& r,",
        "                         const vzlab_model_inputs* in,",
        "                         const vzlab_model_ext_inputs* ext_in) noexcept {",
        "    (void)r;",
        "    (void)in;",
        "    (void)ext_in;",
        *in_lines,
        "}",
        "",
        "template <typename State>",
        "inline void write_outputs(const State& s,",
        "                          vzlab_model_outputs* out,",
        "                          vzlab_model_ext_outputs* ext_out) noexcept {",
        "    std::memset(out, 0, sizeof(*out));",
        "    out->leds = read_leds(s);",
        "    if (ext_out != nullptr) {",
        "        std::memset(ext_out, 0, sizeof(*ext_out));",
        "        ext_out->pmod_out = read_pmod_out(s);",
        "        ext_out->pmod_oe = kPmodOeMask;",
        "        ext_out->vga_rgb = read_vga_rgb(s);",
        "        ext_out->vga_hsync = read_vga_hs(s);",
        "        ext_out->vga_vsync = read_vga_vs(s);",
        f"        ext_out->has_pmod = {1 if has_pmod else 0}u;",
        f"        ext_out->has_vga = {1 if has_vga else 0}u;",
        "    }",
        "}",
        "",
        *(
            [
                "inline void add_led_run(uint64_t (&led_high)[8], uint8_t led_val, uint64_t count) noexcept {",
                "    if (count == 0u || led_val == 0u) return;",
                "    for (unsigned b = 0u; b < 8u; ++b) {",
                "        if (((led_val >> b) & 1u) != 0u) {",
                "            led_high[b] += count;",
                "        }",
                "    }",
                "}",
                "",
            ]
            if has_leds
            else []
        ),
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
        "    apply_inputs(r, in, ext_in);",
        "    r.eval();",
        "    write_outputs(r, out, ext_out);",
        "}",
        "",
        *batch_helpers,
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
        "int step_batch(void* opaque,",
        "               uint64_t t_start_ps,",
        "               uint64_t half_period_ps,",
        "               uint64_t max_cycles,",
        "               uint32_t flags,",
        "               const vzlab_model_inputs* in,",
        "               const vzlab_model_ext_inputs* ext_in,",
        "               vzlab_model_outputs* out,",
        "               vzlab_model_ext_outputs* ext_out,",
        "               vzlab_vga_bulk_state* vga_bulk,",
        "               vzlab_vga_edge_cb vga_cb,",
        "               void* vga_ctx,",
        "               vzlab_pmod_change_cb pmod_cb,",
        "               void* pmod_ctx,",
        "               vzlab_model_batch_result* result,",
        "               char* error,",
        "               size_t capacity) {",
        "    (void)vga_bulk;",
        "    (void)vga_cb;",
        "    (void)vga_ctx;",
        "    (void)pmod_cb;",
        "    (void)pmod_ctx;",
        "    (void)flags;",
        f"    (void){'true' if has_pmod_in else 'false'};",
        "    try {",
        "        if (opaque == nullptr || in == nullptr || out == nullptr || result == nullptr || half_period_ps == 0u) {",
        '            write_msg(error, capacity, "invalid batch arguments");',
        "            return -1;",
        "        }",
        "        std::memset(result, 0, sizeof(*result));",
        "        auto& m = *static_cast<Model*>(opaque);",
        "        if (VL_UNLIKELY(m.context.gotError())) {",
        "            result->stop_reason = VZLAB_BATCH_STOP_FATAL;",
        '            write_msg(error, capacity, "model is in fatal error state");',
        "            return -1;",
        "        }",
        "        auto& r = *m.rtl;",
        "        vzlab_model_inputs sync_in = *in;",
        "        sync_in.clk = 0u;",
        "        eval_common(m, t_start_ps, &sync_in, ext_in, out, ext_out);",
        "        if (max_cycles == 0u) {",
        "            result->stop_reason = VZLAB_BATCH_STOP_LIMIT;",
        "            return 0;",
        "        }",
        *step_batch_body,
        "        return 0;",
        "    } catch (const std::exception& e) {",
        "        if (result != nullptr) result->stop_reason = VZLAB_BATCH_STOP_FATAL;",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        "        if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));",
        "        write_msg(error, capacity, e.what());",
        "        return -1;",
        "    } catch (...) {",
        "        if (result != nullptr) result->stop_reason = VZLAB_BATCH_STOP_FATAL;",
        "        if (out != nullptr) std::memset(out, 0, sizeof(*out));",
        "        if (ext_out != nullptr) std::memset(ext_out, 0, sizeof(*ext_out));",
        '        write_msg(error, capacity, "unknown model batch evaluation failure");',
        "        return -1;",
        "    }",
        "}",
        "",
        f'const vzlab_model_api api{{2u, sizeof(vzlab_model_api), "{identity_escaped}", create, destroy, eval, create_seeded}};',
        f"const vzlab_model_ext_api ext_api{{VZLAB_MODEL_EXT_ABI_MAJOR, sizeof(vzlab_model_ext_api), {cap_expr}, 0u, eval_ext}};",
        f"const vzlab_model_batch_api batch_api{{VZLAB_MODEL_BATCH_ABI_MAJOR, sizeof(vzlab_model_batch_api), {tier}u, 0u, step_batch}};",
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
        'extern "C" __attribute__((visibility("default"))) const vzlab_model_batch_api* vzlab_model_batch_entry_v1(void) {',
        "    return &batch_api;",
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


def _detect_cxx_profile(cxx: Path, env: dict[str, str], cancel_check: Callable[[], None] | None = None) -> tuple[str, bool, bool]:
    """Return (cxx_version_line, is_clang, use_lto)."""
    ver_out = _run([str(cxx), "--version"], stage="tool", env=env, cancel_check=cancel_check).stdout
    ver_line = ver_out.splitlines()[0].strip() if ver_out else str(cxx)
    is_clang = "clang" in ver_out.lower()
    env_flags = " ".join(env.get(k, "") for k in ("CXXFLAGS", "LDFLAGS", "CFLAGS")).lower()
    disable_lto = (
        env.get("VZLAB_USER_RTL_NO_LTO", "").strip().lower() in ("1", "true", "yes")
        or "-fsanitize" in env_flags
        or "-fno-lto" in env_flags
    )
    return ver_line, is_clang, (not disable_lto)


def _cxx_opt_flags(is_clang: bool, use_lto: bool) -> list[str]:
    flags = ["-std=c++20", "-O3", "-march=native", "-fno-plt"]
    if use_lto:
        flags.append("-flto" if is_clang else "-flto=auto")
    if not is_clang:
        flags.extend(["-fno-store-merging", "-fno-tree-slp-vectorize"])
    return flags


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
    """Compile and cache verilated.o and verilated_threads.o for fast single-TU linking."""
    rt_srcs = [
        verilator_root / "include/verilated.cpp",
        verilator_root / "include/verilated_threads.cpp",
    ]
    rt_payload = {
        "schema": "verilator-rt-v1",
        "verilator_version": verilator_ver.strip(),
        "cxx_version": cxx_ver.strip(),
        "flags": rt_compile_flags,
        "sources": [[p.name, _sha256_file(p)] for p in rt_srcs],
    }
    rt_key = hashlib.sha256(
        json.dumps(rt_payload, sort_keys=True, separators=(",", ":")).encode("utf-8")
    ).hexdigest()[:24]
    rt_root = cache_root / "_runtime"
    rt_root.mkdir(parents=True, exist_ok=True)
    rt_dir = rt_root / rt_key
    expected_objs = [rt_dir / "verilated.o", rt_dir / "verilated_threads.o"]
    if all(o.is_file() for o in expected_objs):
        return expected_objs

    lock_path = rt_root / f".lock-{rt_key[:16]}"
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
            if all(o.is_file() for o in expected_objs):
                return expected_objs
            tmp_rt = rt_root / f".tmp-{rt_key[:12]}-{os.getpid()}-{secrets.token_hex(4)}"
            tmp_rt.mkdir(parents=True, exist_ok=False)
            try:
                jobs = [
                    (rt_srcs[0], tmp_rt / "verilated.o"),
                    (rt_srcs[1], tmp_rt / "verilated_threads.o"),
                ]

                def _build_rt_obj(job: tuple[Path, Path]) -> None:
                    src, obj = job
                    _run(
                        [str(cxx), *rt_compile_flags, "-c", str(src), "-o", str(obj)],
                        stage="cxx-compile",
                        cancel_check=cancel_check,
                        env=env,
                    )

                with ThreadPoolExecutor(max_workers=2) as pool:
                    list(pool.map(_build_rt_obj, jobs))

                if not rt_dir.exists():
                    os.replace(tmp_rt, rt_dir)
                else:
                    for _, tmp_obj in jobs:
                        final_obj = rt_dir / tmp_obj.name
                        stage_obj = rt_dir / f".{tmp_obj.name}.tmp.{os.getpid()}"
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
    file_entries = [[k, _sha256_bytes(v)] for k, v in sorted(effective_sources.items())]
    sorted_include_map = {k: dict(sorted(v.items())) for k, v in sorted(include_map.items())}
    payload = {
        **({"top_lib": project.top_lib} if project and project.top_lib else {}),
        "schema": "user-rtl-v2",
        "vivado": [(project.label(f.path), f.library, f.vhdl_2008)
                   for f in project.sources] if project else None,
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
        "cxx_version": cxx_version.strip(),
        "opt_flags": opt_flags,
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
        bindings_tsv = _ensure_bindings_tsv(cache_dir, render_bindings_tsv(
            bindings, str(cached["top_module"]), str(cached.get("binding_report") or "")))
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
            batch_tier=cached.get("batch_tier"),
            bindings_tsv_path=bindings_tsv,
            binding_report=cached.get("binding_report", ""),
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


def build_vivado_rtl(path: Path, build_dir: Path, *, top=None, xdc_path=None,
                     vhdl_std=None, mode="pl", rebuild=False, cancel_check=None) -> UserRtlResult:
    try:
        with open_vivado_project(path, load_constraints=mode == "pl" and not xdc_path) as project:
            top = top or project.top
            xdcs = str(xdc_path) if xdc_path else ", ".join(project.label(p) for p in project.constraints)
            print(f"Vivado {project.path.stem}: SrcSet={project.src_set} ConstrsSet={project.constrs_set} "
                  f"top={top or 'auto'} sources={len(project.sources)} XDC={xdcs or 'none'}",
                  file=sys.stderr, flush=True)
            if ((project.part and not project.part.lower().startswith("xc7z020")) or
                    (project.board_part and "zedboard" not in project.board_part.lower())):
                print(f"Warning: expected ZedBoard xc7z020, got {project.part} {project.board_part}",
                      file=sys.stderr)
            if vhdl_std is None and any(f.vhdl_2008 for f in project.sources):
                vhdl_std = "08"
            return build_user_rtl(project.path, build_dir, top=top, xdc_path=xdc_path,
                                  vhdl_std=vhdl_std, mode=mode, rebuild=rebuild,
                                  cancel_check=cancel_check, project=project)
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

    rtl = Path(rtl_path).resolve()
    build = Path(build_dir).resolve()
    xdc = Path(xdc_path).resolve() if xdc_path is not None else None
    if mode == "arm" and xdc is not None:
        raise UserRtlError("[stage: arm-ports] --xdc cannot be used with --mode arm")
    if xdc is not None and not xdc.is_file():
        raise UserRtlError(f"[stage: xdc-parse] {xdc}:1: file not found")

    if vhdl_std is None:
        vhdl_std = "08"
    if vhdl_std not in VHDL_STDS:
        raise UserRtlError(f"[stage: input] unsupported --vhdl-std {vhdl_std!r} (expected 08, 93, or 93c)")

    cache_root = build / "user-rtl-cache"
    exclude_dirs = {cache_root}
    search_root = rtl if rtl.is_dir() else rtl.parent
    if build != search_root and search_root in build.parents:
        exclude_dirs.add(build)
    libraries = []
    if project:
        verilog_files, vhdl_files = [], []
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
    verilator_ver = _run([str(verilator), "--version"], stage="tool", env=env, cancel_check=cancel_check).stdout.splitlines()[0]
    cxx_ver, is_clang, use_lto = _detect_cxx_profile(cxx, env, cancel_check)
    opt_flags = _cxx_opt_flags(is_clang, use_lto)
    ghdl_path: Path | None = None
    ghdl_ver = ""
    if vhdl_files:
        ghdl_path = _find_ghdl()
        ghdl_ver = _run([str(ghdl_path), "--version"], stage="tool", env=env, cancel_check=cancel_check).stdout.splitlines()[0]

    snapshot, verilog_keys, vhdl_keys, include_map, xdc_bytes = _snapshot_inputs(
        rtl, verilog_files, vhdl_files, xdc, project
    )
    if project and project.constraints and xdc is None:
        xdc = project.path.with_suffix(".merged.xdc")
        xdc_bytes = b"".join(
            f"# Source: {json.dumps(project.label(p))}\n".encode() + p.read_bytes() + b"\n"
            for p in project.constraints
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
        cxx_ver,
        opt_flags,
        project,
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
            # Archives are unpacked to a temporary place: name their files relative to the archive.
            user_dir = None if project and project.archive_root else search_root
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
                selected_library = None
                if staged_vhdl:
                    assert ghdl_path is not None
                    synth_files, vhdl_selected_top, selected_library = _ingest_vhdl(
                        ghdl_path,
                        staged_vhdl,
                        staged_verilog,
                        rtl,
                        top,
                        vhdl_std,
                        tmp_dir / "ghdl_work",
                        env,
                        cancel_check,
                        libraries,
                        project.top_lib if project else None,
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
                    cancel_check,
                )

                if selected_library and ast_top and top_module.lower() == ast_top.lower():
                    ports = _restore_vhdl_ranges(staged_vhdl, libraries, selected_library, top_module, ports)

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
                    "--no-timing",
                    "--output-split",
                    "0",
                    "-O3",
                    "--x-assign",
                    "fast",
                    "--x-initial",
                    "unique",
                    *VERILATOR_LINT,
                ]
                for inc in inc_dirs:
                    verilator_cc_cmd.append(f"-I{inc}")
                verilator_cc_cmd.extend(str(p) for p in all_verilog)
                lint = _run(verilator_cc_cmd, stage="verilator-cc", cwd=mdir, env=env, cancel_check=cancel_check)
                for note in _design_notes(_user_paths(lint.stderr, tmp_dir / "snapshot", user_dir)):
                    print(f"Design note: {note}", file=sys.stderr, flush=True)

                verilated_model_srcs = [
                    p
                    for p in sorted(mdir.glob("Vvzlab_user*.cpp"))
                    if p.name != "Vvzlab_user__ALL.cpp"
                ]
                unity_header_name = "Vvzlab_user__vzlab_unity.hpp"
                unity_header_lines = [
                    "#pragma once",
                    "#pragma GCC system_header",
                    '#include "Vvzlab_user.h"',
                    '#include "Vvzlab_user___024root.h"',
                    '#include "Vvzlab_user__Syms.h"',
                    '#include "verilated.h"',
                    *[f'#include "{p.name}"' for p in verilated_model_srcs],
                    "",
                ]
                (mdir / unity_header_name).write_text("\n".join(unity_header_lines), encoding="utf-8")

                exports_map = tmp_dir / "user_exports.map"
                fixture_cpp = tmp_dir / "user_fixture.cpp"
                batch_tier: str | None = None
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
                    plan = _analyze_verilated_root(mdir, ports, bindings)
                    batch_tier = plan.tier_name
                    exports_map.write_text(
                        "{ global: vzlab_model_entry_v1; vzlab_model_ext_entry_v1; vzlab_model_batch_entry_v1; local: *; };\n",
                        encoding="utf-8",
                    )
                    fixture_cpp.write_text(
                        _emit_shim_cpp(
                            top_module,
                            ports,
                            bindings,
                            has_pmod,
                            has_vga,
                            plan,
                            unity_header_name,
                        ),
                        encoding="utf-8",
                    )

                rt_compile_flags = [
                    *opt_flags,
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
                    "-isystem",
                    str(verilator_root / "include"),
                    "-isystem",
                    str(verilator_root / "include/vltstd"),
                ]
                rt_objs = _ensure_cached_verilator_runtime(
                    cache_root,
                    cxx,
                    cxx_ver,
                    verilator_ver,
                    verilator_root,
                    rt_compile_flags,
                    env,
                    cancel_check=cancel_check,
                )

                common_flags = [
                    *rt_compile_flags,
                    f"-I{ROOT / 'src'}",
                    "-isystem",
                    str(mdir),
                ]

                obj_dir = tmp_dir / "obj"
                obj_dir.mkdir(parents=True, exist_ok=True)

                compile_jobs: list[tuple[Path, Path, bool]] = [
                    (fixture_cpp, obj_dir / "user_fixture.o", True)
                ]
                if mode == "arm":
                    for idx, src in enumerate(verilated_model_srcs):
                        compile_jobs.append((src, obj_dir / f"v_{idx}_{src.stem}.o", False))

                def _compile_one(job: tuple[Path, Path, bool]) -> None:
                    src, obj, strict = job
                    flags = [*common_flags]
                    if strict:
                        flags.extend(["-Wall", "-Wextra", "-Wpedantic", "-Werror"])
                    _run(
                        [str(cxx), *flags, "-c", str(src), "-o", str(obj)],
                        stage="cxx-compile",
                        cancel_check=cancel_check,
                        env=env,
                    )

                if len(compile_jobs) == 1:
                    _compile_one(compile_jobs[0])
                else:
                    with ThreadPoolExecutor(max_workers=min(4, len(compile_jobs))) as pool:
                        list(pool.map(_compile_one, compile_jobs))

                tmp_so = tmp_dir / "libvzlab_user_model.so"
                objs = [str(job[1]) for job in compile_jobs] + [str(o) for o in rt_objs]
                _run(
                    [
                        str(cxx),
                        *opt_flags,
                        "-fPIC",
                        "-shared",
                        "-Wl,-Bsymbolic",
                        f"-Wl,--version-script={exports_map}",
                        *objs,
                        "-o",
                        str(tmp_so),
                    ],
                    stage="cxx-link",
                    cancel_check=cancel_check,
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
                    batch_tier=batch_tier,
                    bindings_tsv_path=cache_dir / BINDINGS_TSV_NAME,
                    binding_report=_binding_report(ports, bindings, xdc_res.ignored_clocks if xdc_res else 0)
                    if mode == "pl" else "",
                )

                manifest_payload = json.dumps(result.to_manifest_dict(), indent=2) + "\n"
                bindings_payload = render_bindings_tsv(bindings, top_module, result.binding_report)
                if not cache_dir.exists():
                    os.replace(tmp_so, tmp_dir / so_name)
                    (tmp_dir / "manifest.json").write_text(manifest_payload, encoding="utf-8")
                    _write_text_atomic(tmp_dir / BINDINGS_TSV_NAME, bindings_payload)
                    os.replace(tmp_dir, cache_dir)
                else:
                    # Preserve existing inode mappings during --rebuild via content-addressed .so + manifest commit.
                    stage_so = cache_dir / f".{so_name}.tmp.{os.getpid()}"
                    stage_manifest = cache_dir / f".manifest.json.tmp.{os.getpid()}"
                    try:
                        shutil.copy2(tmp_so, stage_so)
                        os.replace(stage_so, final_so)
                        _write_text_atomic(cache_dir / BINDINGS_TSV_NAME, bindings_payload)
                        stage_manifest.write_text(manifest_payload, encoding="utf-8")
                        os.replace(stage_manifest, final_manifest)
                    finally:
                        stage_so.unlink(missing_ok=True)
                        stage_manifest.unlink(missing_ok=True)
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
            args.xpr or args.rtl,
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
