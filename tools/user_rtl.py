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
import operator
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

_C_COMMENT = r"//[^\n]*|/\*.*?(?:\*/|\Z)"
# Verilog strings also end at a newline; generated C++ is only scanned for literals it really has.
_VERILOG_TOKEN_RE = re.compile(_C_COMMENT + r'|"(?:\\.|[^"\\\n])*(?:"|\n|\\?\Z)', re.DOTALL)
_VERILOG_INCLUDE_RE = re.compile(_VERILOG_TOKEN_RE.pattern + r"|\\\S+|`(?P<directive>[A-Za-z_][\w$]*)", re.DOTALL | re.ASCII)
_CXX_BRACE_RE = re.compile(
    _C_COMMENT + r'''|"(?:\\.|[^"\\])*(?:"|\\?\Z)|\'(?:\\.|[^\'\\])*(?:\'|\\?\Z)|[{}]''', re.DOTALL)
_VHDL_TOKEN_RE = re.compile(r'''--[^\n]*|\'.\'|"(?:""|[^"])*(?:"|\Z)''', re.DOTALL)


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
    source_bit: int | None = None  # index as written in the user's declaration
    range_direction: str | None = None


def _bind(port: RtlPort, signal: str, index: int, offset: int, *,
          inverted: bool = False, ball: str | None = None) -> PinBinding:
    """Connect packed bit `offset` of `port` to board signal `signal[index]`."""
    order = ("to" if port.left < port.right else "downto") if port.is_vector else None
    return PinBinding(signal, index, port.cxx_name, port.orig_name, offset, port.direction,
                      inverted, ball, port.source_index(offset), order)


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


def _strip_c_comments(text: str) -> str:
    """Drop // and /* */ comments and the contents of string literals, keeping line numbers."""
    def _replace(match: re.Match[str]) -> str:
        lines = "\n" * match[0].count("\n")
        return f" {lines} " if match[0][0] == '"' else lines

    return _VERILOG_TOKEN_RE.sub(_replace, text)


def _find_verilog_includes(text: str, source_path: Path) -> list[tuple[int, int, str]]:
    """Locate literal quoted `include directives outside comments and string literals."""
    spans: list[tuple[int, int, str]] = []
    pos = 0
    while match := _VERILOG_INCLUDE_RE.search(text, pos):
        pos = match.end()
        if match["directive"] != "include":
            continue
        path = re.compile(r'[ \t]*"([^"\n]*)"').match(text, pos)
        if path is None:
            raise UserRtlError(
                f"[stage: verilog-include] {source_path}: macro-named or angle-bracket `include directive "
                'is unsupported; use literal quoted `include "path"'
            )
        if not path[1]:
            raise UserRtlError(
                f"[stage: verilog-include] {source_path}: empty `include path is unsupported; "
                'use literal quoted `include "path"'
            )
        pos = path.end()
        spans.append((match.start(), pos, path[1]))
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


def _mask_vhdl(text: str) -> str:
    """Blank out comments, character literals and strings; offsets and line numbers stay the same."""
    return _VHDL_TOKEN_RE.sub(lambda match: re.sub(r"[^\n]", " ", match[0]), text)


def _discover_vhdl_entities(vhdl_files: list[Path]) -> list[str]:
    pattern = re.compile(r"\bentity\s+([A-Za-z][A-Za-z0-9_]*)\s+is\b", re.IGNORECASE)
    entities: list[str] = []
    seen_lower: set[str] = set()
    for p in vhdl_files:
        cleaned = _mask_vhdl(p.read_text(encoding="utf-8", errors="replace"))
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
        _mask_vhdl(p.read_text(encoding="utf-8", errors="replace")) for p in vhdl_files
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
        _mask_vhdl(p.read_text(encoding="utf-8", errors="replace"))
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
        masked = _mask_vhdl(raw)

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
            rest_masked = masked[end : len(raw) if nl_pos == -1 else nl_pos].strip()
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
            _strip_c_comments(p.read_text(encoding="utf-8", errors="replace")) for p in verilog_files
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
        match = entity.search(_mask_vhdl(path.read_text(encoding="utf-8", errors="replace")))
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
        bindings.append(_bind(port, xb.signal, xb.index, bit_offset, inverted=inverted, ball=xb.ball))

    # Auto-bind an unmapped standard reset port to in->reset_n unless already bound.
    for port in ports:
        if port.direction != "INPUT" or port.width != 1:
            continue
        lname = port.orig_name.lower()
        if lname in _RESET_NAMES and (port.cxx_name, 0) not in bound_bits:
            bindings.append(_bind(port, "reset_n", 0, 0, inverted=lname in _ACTIVE_HIGH_RESETS))
            break
    return bindings


# Port name -> (board signal, first index, most bits). Scalar signals take 1-bit ports only.
_CONVENTIONAL_PMODS = {"ja": ("pmod", 0, 8), "jb": ("pmod", 8, 8), "jc": ("pmod", 16, 8), "jd": ("pmod", 24, 8),
                       "pmod": ("pmod", 0, 32)}
_CONVENTIONAL_INPUTS = {
    **dict.fromkeys(("clk", "gclk", "clock"), ("clk", 0, 1)),
    **dict.fromkeys(_RESET_NAMES, ("reset_n", 0, 1)),
    **dict.fromkeys(("sw", "switches"), ("switches", 0, 8)),
    **dict.fromkeys(("btn", "buttons", "btns"), ("buttons", 0, 5)),
    **{name: ("buttons", index, 1)
       for index, names in enumerate((("btnc", "btncenter"), ("btnd", "btndown"), ("btnl", "btnleft"),
                                      ("btnr", "btnright"), ("btnu", "btnup")))
       for name in names},
    **_CONVENTIONAL_PMODS,
}
_CONVENTIONAL_OUTPUTS = {
    **dict.fromkeys(("led", "leds"), ("leds", 0, 8)),
    **{name: (name, 0, 4) for name in ("vga_r", "vga_g", "vga_b")},
    **dict.fromkeys(("vga_hs", "vga_hsync"), ("vga_hs", 0, 1)),
    **dict.fromkeys(("vga_vs", "vga_vsync"), ("vga_vs", 0, 1)),
    **_CONVENTIONAL_PMODS,
}


def _map_ports_conventional(ports: list[RtlPort], top_module: str) -> list[PinBinding]:
    # Exact names win; otherwise a single clock-like input (clk_100, sysclk, clk_i, ...) is the clock.
    one_bit_inputs = [p for p in ports if p.direction == "INPUT" and p.width == 1]
    clock_like = [p for p in one_bit_inputs if _CLOCK_PORT.fullmatch(p.orig_name)]
    if len(clock_like) != 1 or any(_CONVENTIONAL_INPUTS.get(p.orig_name.lower(), ("",))[0] == "clk"
                                   for p in one_bit_inputs):
        clock_like = []

    bindings: list[PinBinding] = []
    driven: dict[tuple[str, int], RtlPort] = {}
    for port in ports:
        name = port.orig_name.lower()
        if port.direction == "OUTPUT":
            target = _CONVENTIONAL_OUTPUTS.get(name)
        elif port in clock_like:
            target = ("clk", 0, 1)
        else:
            target = _CONVENTIONAL_INPUTS.get(name) or _CONVENTIONAL_INPUTS.get(name.replace("_", ""))
            # Only the single buttons may be spelled with extra underscores (btn_c, BTN_CENTER).
            if name not in _CONVENTIONAL_INPUTS and target and (target[0], target[2]) != ("buttons", 1):
                target = None
        if target is None:
            continue
        signal, base, limit = target
        if limit == 1 and port.width != 1:
            continue
        for bit in range(min(port.width, limit)):
            if port.direction == "OUTPUT":
                other = driven.setdefault((signal, base + bit), port)
                if other is not port:
                    raise UserRtlError(
                        f"[stage: pin-map] conflicting conventional output mapping for {signal}[{base + bit}]: "
                        f"'{other.orig_name}' and '{port.orig_name}' both match; specify --xdc to assign pins explicitly"
                    )
            bindings.append(_bind(port, signal, base + bit, bit, inverted=name in _ACTIVE_HIGH_RESETS))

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


# Optional ports: (signal, accepted names, what they are, direction, widest port, bits bound to pins)
_ARM_OPTIONAL_PORTS: tuple[tuple[str, tuple[str, ...], str, str, int, int], ...] = (
    ("switches", ("switches",), "", "INPUT", 32, 32),
    ("buttons", ("buttons",), "", "INPUT", 32, 32),
    ("count", ("count_observed",), "", "OUTPUT", 32, 1),
    ("ticks", ("ticks_observed",), "", "OUTPUT", 32, 1),
    ("irq", ("irq",), "", "OUTPUT", 1, 1),
    ("gpio", ("gpio_observed", "leds", "led"), "GPIO/LED", "OUTPUT", 32, 32),
    # Conventional VGA outputs (Phase 7 M4)
    ("vga_r", ("vga_r",), "VGA", "OUTPUT", 4, 4),
    ("vga_g", ("vga_g",), "VGA", "OUTPUT", 4, 4),
    ("vga_b", ("vga_b",), "VGA", "OUTPUT", 4, 4),
    ("vga_hs", ("vga_hs", "vga_hsync"), "VGA", "OUTPUT", 1, 1),
    ("vga_vs", ("vga_vs", "vga_vsync"), "VGA", "OUTPUT", 1, 1),
)


def _map_ports_arm(ports: list[RtlPort], top_module: str) -> tuple[dict[str, RtlPort], list[PinBinding]]:
    def _fail(message: str) -> UserRtlError:
        return UserRtlError(f"[stage: arm-ports] {message}")

    by_lower: dict[str, RtlPort] = {}
    for port in ports:
        other = by_lower.setdefault(port.orig_name.lower(), port)
        if other is not port:
            raise _fail(f"top module '{top_module}' has ambiguous case-insensitive ports "
                        f"'{other.orig_name}' and '{port.orig_name}'")

    mapped: dict[str, RtlPort] = {}
    bindings: list[PinBinding] = []
    missing: list[str] = []
    for name, direction, width in _ARM_MANDATORY_PORTS:
        port = by_lower.get(name)
        if port is None:
            missing.append(f"{name}:{direction.lower()}[{width}]")
            continue
        if port.direction != direction:
            raise _fail(f"top module '{top_module}' port '{port.orig_name}' must be {direction}, got {port.direction}")
        if port.width != width:
            raise _fail(f"top module '{top_module}' port '{port.orig_name}' must have width {width}, got {port.width}")
        mapped[name] = port
        bindings.append(_bind(port, name, 0, 0))
    if missing:
        raise _fail(f"top module '{top_module}' is missing required AXI4-Lite/clock/reset ports: {', '.join(missing)}")

    for signal, names, kind, direction, max_width, bound_bits in _ARM_OPTIONAL_PORTS:
        found = [by_lower[name] for name in names if name in by_lower]
        if kind == "VGA":  # an input that happens to be called vga_* is not a video output
            found = [port for port in found if port.direction == direction]
        if not found:
            continue
        if len(found) > 1:
            listed = ", ".join(names[:-1]) + ("," if len(names) > 2 else "") + f" or {names[-1]}"
            raise _fail(f"conflicting {kind} output ports ({', '.join(p.orig_name for p in found)}); "
                        f"provide at most one of {listed}")
        port = found[0]
        if port.direction != direction:
            raise _fail(f"optional port '{port.orig_name}' must be {direction}, got {port.direction}")
        if port.width > max_width:
            raise _fail(f"optional port '{port.orig_name}' width {port.width} out of range [1..{max_width}]")
        mapped[signal] = port
        bindings.extend(_bind(port, signal, bit, bit) for bit in range(min(port.width, bound_bits)))

    return mapped, bindings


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


def _extract_brace_block(text: str, open_brace_idx: int) -> tuple[str, int] | None:
    """Given index of '{', return (inner_text, close_brace_idx) or None if unbalanced."""
    depth = 0
    for match in _CXX_BRACE_RE.finditer(text, open_brace_idx):
        depth += {"{": 1, "}": -1}.get(match[0], 0)
        if depth == 0:
            return text[open_brace_idx + 1 : match.start()], match.start()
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
    cleaned = _strip_c_comments(body)
    cleaned = re.sub(r"VL_DEBUG_IF\s*\([^;]*;\s*\)\s*;", "", cleaned)
    cleaned = re.sub(r"Vvzlab_user__Syms\s*\*[^;]*;", "", cleaned)
    cleaned = re.sub(r"auto\s*&\s*vlSelfRef\s*=\s*std::ref\s*\(\s*\*\s*vlSelf\s*\)\s*\.get\s*\(\s*\)\s*;", "", cleaned)
    cleaned = cleaned.strip()
    if expect_return_zero:
        return bool(re.fullmatch(r"return\s*\(?\s*(?:0U?|false)\s*\)?\s*;", cleaned))
    return cleaned == ""


_C_EXPR_TOKEN_RE = re.compile(
    r"\s*(vlSelfRef\.[A-Za-z_]\w*|(?:0[xX][0-9a-fA-F]+|[0-9]+)(?:ULL|UL|LL|U|L)?|[A-Za-z_]\w*"
    r"|<<|>>|!=|==|<=|>=|&&|\|\||[()~!&|^+\-?:])",
    re.ASCII,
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


# Binary operators by precedence; every result is reduced to 64 bits.
_C_BINARY_OPS: dict[str, tuple[int, Callable[[int, int], int]]] = {
    "||": (1, lambda a, b: a != 0 or b != 0),
    "&&": (2, lambda a, b: a != 0 and b != 0),
    "|": (3, operator.or_),
    "^": (4, operator.xor),
    "&": (5, operator.and_),
    "==": (6, operator.eq),
    "!=": (6, operator.ne),
    "<=": (7, operator.le),
    ">=": (7, operator.ge),
    "<<": (8, lambda a, b: a << b if b < 64 else 0),
    ">>": (8, operator.rshift),
    "+": (9, operator.add),
    "-": (9, operator.sub),
}
_C_UNARY_OPS: dict[str, Callable[[int], int]] = {
    "~": operator.invert, "!": operator.not_, "-": operator.neg, "+": operator.pos,
}


def _eval_c_u64_expr(expr: str, env: dict[str, int]) -> int:
    """Safely parse and evaluate a Verilator C integer trigger expression in 64-bit unsigned arithmetic."""
    tokens: list[str] = []
    pos = 0
    expr = expr.rstrip()
    while pos < len(expr):
        match = _C_EXPR_TOKEN_RE.match(expr, pos)
        if not match:
            raise ValueError(f"unsupported token at {expr[pos:pos+24]!r}")
        tokens.append(match[1])
        pos = match.end()
    tokens.append("")  # end marker
    idx = 0

    def accept(token: str) -> bool:
        nonlocal idx
        idx += (hit := tokens[idx] == token)
        return hit

    def expect(token: str) -> None:
        if not accept(token):
            raise ValueError(f"expected {token!r}, got {tokens[idx]!r}")

    def expression(min_precedence: int = 0) -> int:
        nonlocal idx
        value = unary()
        while (op := _C_BINARY_OPS.get(tokens[idx])) and op[0] >= min_precedence:
            idx += 1
            value = int(op[1](value, expression(op[0] + 1))) & _U64_MASK
        if min_precedence == 0 and accept("?"):
            if_true = expression()
            expect(":")
            if_false = expression()
            return if_true if value else if_false
        return value

    def unary() -> int:
        nonlocal idx
        token = tokens[idx]
        idx += 1
        if token in _C_UNARY_OPS:
            return int(_C_UNARY_OPS[token](unary())) & _U64_MASK
        if token == "(":
            if tokens[idx] in _C_CAST_MASKS and tokens[idx + 1] == ")":
                mask = _C_CAST_MASKS[tokens[idx]]
                idx += 2
                return unary() & mask
            value = expression()
            expect(")")
            return value
        if token.startswith("vlSelfRef."):
            name = token.removeprefix("vlSelfRef.")
            if name not in env:
                raise ValueError(f"unknown root variable {name!r}")
            return env[name] & _U64_MASK
        if token[:1].isdigit():
            return int(token.rstrip("uUlL"), 0) & _U64_MASK
        raise ValueError(f"unexpected token {token!r}")

    result = expression()
    if tokens[idx]:
        raise ValueError(f"trailing tokens: {tokens[idx:-1]!r}")
    return result


def _prove_act_pure_posedge_clk(
    act_body: str,
    clk_port_cxx: str,
    input_port_widths: dict[str, int],
) -> int | None:
    """Return constant non-zero nba_mask if _eval_act is provably pure posedge clk, else None."""
    cleaned = _strip_c_comments(act_body)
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
    cleaned = _strip_c_comments(ico_body)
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
    hot_cpp_nocomment = _strip_c_comments(hot_cpp_nodebug)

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


def _shift(expr: str, by: int) -> str:
    return f"({expr} << {by}u)" if by else expr


def _emit_shim_cpp(
    top_module: str,
    ports: list[RtlPort],
    bindings: list[PinBinding],
    has_pmod: bool,
    has_vga: bool,
    plan: BatchCodegenPlan,
    unity_header: str,
) -> str:
    """Generate the design-specific half of the PL shim; src/model/user_shim_pl.hpp is the rest."""
    in_bits: dict[str, list[str]] = {p.cxx_name: [] for p in ports if p.direction == "INPUT"}
    out_bits: dict[str, list[str]] = {name: [] for name in ("leds", "pmod_out", "rgb12", "hsync", "vsync")}
    outputs = {"leds": ("leds", 0), "pmod": ("pmod_out", 0), "vga_r": ("rgb12", 8), "vga_g": ("rgb12", 4),
               "vga_b": ("rgb12", 0), "vga_hs": ("hsync", 0), "vga_vs": ("vsync", 0)}
    pmod_oe = 0
    for b in bindings:
        if b.direction == "INPUT":
            source = {"clk": "in.clk", "reset_n": "in.reset_n", "switches": "in.switches",
                      "buttons": "in.buttons", "pmod": "pmod_in"}.get(b.signal)
            if source is not None:
                index = b.index if b.signal in ("switches", "buttons", "pmod") else 0
                invert = " ^ 1u" if b.signal == "reset_n" and b.inverted else ""
                in_bits[b.port_cxx].append(f"(uint64_t{{((unsigned{{{source}}} >> {index}u) & 1u){invert}}} << {b.port_bit}u)")
        elif b.direction == "OUTPUT" and b.signal in outputs:
            name, offset = outputs[b.signal]
            out_bits[name].append(f"(((uint64_t{{s.{b.port_cxx}}} >> {b.port_bit}u) & 1u) << {offset + b.index}u)")
            if b.signal == "pmod":
                pmod_oe |= 1 << b.index

    def _reader(ctype: str, name: str) -> str:
        value = "\n            | ".join(out_bits[name]) or "0u"
        return f"    static {ctype} {name}([[maybe_unused]] const Root& s) noexcept {{\n        return static_cast<{ctype}>({value});\n    }}"

    applies = [
        f"        s.{port} = static_cast<std::decay_t<decltype(s.{port})>>({' | '.join(bits) or '0u'});"
        for port, bits in in_bits.items()
    ]
    set_clk = f"s.{plan.clk_port_cxx} = clk;" if plan.clk_port_cxx else ""
    caps = [cap for cap, on in (("VZLAB_MODEL_CAP_PMOD", has_pmod), ("VZLAB_MODEL_CAP_VGA", has_vga)) if on]
    identity = json.dumps(f"{top_module}/user-rtl/verilator-5.052/private-v2")

    def _flag(value: object) -> str:
        return "true" if value else "false"

    return "\n".join([
        '#include "model/private_abi.h"',
        f'#include "{unity_header}"',
        "#include <cstdint>",
        "#include <type_traits>",
        "",
        f"// VZLAB batch codegen: {plan.tier_name} (code={plan.tier_code}): {plan.reason}",
        "namespace {",
        "using Root = Vvzlab_user___024root;",
        "struct Design {",
        f"    static constexpr const char* kIdentity = {identity};",
        f"    static constexpr uint32_t kTier = {plan.tier_code}u;",
        f"    static constexpr uint32_t kCapabilities = {' | '.join(caps) or '0u'};",
        f"    static constexpr uint32_t kPmodOe = 0x{pmod_oe:08X}u;",
        f"    static constexpr uint64_t kNbaMask = 0x{plan.nba_mask:X}ULL;",
        f"    static constexpr bool kHasLeds = {_flag(out_bits['leds'])};",
        f"    static constexpr bool kHasPmod = {_flag(has_pmod)};",
        f"    static constexpr bool kHasPmodOut = {_flag(out_bits['pmod_out'])};",
        f"    static constexpr bool kHasVga = {_flag(has_vga)};",
        _reader("uint8_t", "leds"),
        _reader("uint32_t", "pmod_out"),
        _reader("uint32_t", "rgb12"),
        _reader("uint8_t", "hsync"),
        _reader("uint8_t", "vsync"),
        "    static void apply([[maybe_unused]] Root& s, [[maybe_unused]] const vzlab_model_inputs& in,",
        "                      [[maybe_unused]] uint32_t pmod_in) noexcept {",
        *applies,
        "    }",
        f"    static void set_clk([[maybe_unused]] Root& s, [[maybe_unused]] uint8_t clk) noexcept {{ {set_clk} }}",
        "    static void copy_state([[maybe_unused]] Root& dst, [[maybe_unused]] const Root& src) noexcept {",
        *(f"        dst.{name} = src.{name};" for name in plan.sra_fields),
        "    }",
        "    static void clear_clk_edges([[maybe_unused]] Root& s) noexcept {",
        *(f"        s.{name} = 0u;" for name in plan.clk_trig_prev_fields),
        "    }",
        "};",
        "} // namespace",
        "",
        '#include "model/user_shim_pl.hpp"',
        "",
    ])


def _emit_arm_shim_cpp(ports: list[RtlPort], port_map: dict[str, RtlPort]) -> str:
    """Generate the design-specific half of the ARM shim; src/model/user_shim_arm.hpp is the rest."""
    def _masked(expr: str, port: RtlPort) -> str:
        return f"(static_cast<uint32_t>({expr}) & 0x{(1 << min(port.width, 32)) - 1:X}u)"

    def _out(sig: str) -> str:
        port = port_map.get(sig)
        return _masked(f"r.{port.cxx_name}", port) if port else "0u"

    def _byte(sig: str) -> str:
        return f"static_cast<uint8_t>({_out(sig)})"

    signal_of = {port.cxx_name: sig for sig, port in port_map.items() if port.direction == "INPUT"}
    applies = [
        f"        r.{p.cxx_name} = static_cast<std::decay_t<decltype(r.{p.cxx_name})>>("
        f"{_masked('in.' + signal_of[p.cxx_name], p) if p.cxx_name in signal_of else '0u'});"
        for p in ports
        if p.direction == "INPUT"
    ]
    words = [_out(sig) for sig in ("rdata", "gpio", "count", "ticks")]
    flags = [_byte(sig) for sig in ("awready", "wready", "bvalid", "bresp", "arready", "rvalid", "rresp", "irq")]
    has_vga = any(sig.startswith("vga_") for sig in port_map)
    rgb = " | ".join(_shift(_out(sig), by) for sig, by in (("vga_r", 8), ("vga_g", 4), ("vga_b", 0)))
    return "\n".join([
        '#include "arm/model_abi.h"',
        '#include "Vvzlab_user.h"',
        '#include "verilated.h"',
        "#include <cstdint>",
        "#include <type_traits>",
        "",
        "namespace {",
        "struct Design {",
        "    static void apply(Vvzlab_user& r, const vzlab_arm_pins& in) noexcept {",
        *applies,
        "    }",
        "    static vzlab_arm_values values(const Vvzlab_user& r) noexcept {",
        "        return {" + ",\n                ".join(words + flags) + "};",
        "    }",
        "    static vzlab_arm_vga_values vga([[maybe_unused]] const Vvzlab_user& r) noexcept {",
        f"        return {{{rgb}, {_byte('vga_hs')}, {_byte('vga_vs')}, {{0u, 0u}}}};",
        "    }",
        "};",
        "} // namespace",
        "",
        *(["#define VZLAB_SHIM_ARM_VGA 1"] if has_vga else []),
        '#include "model/user_shim_arm.hpp"',
        "",
    ])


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
        "shim_sha256": [_sha256_file(p) for p in sorted((ROOT / "src/model").glob("user_shim_*.hpp"))],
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
