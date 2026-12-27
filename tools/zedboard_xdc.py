#!/usr/bin/env python3
"""Digilent ZedBoard Rev D.2 CLG484 .xdc constraint parser."""
from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
import json
from pathlib import Path
import re
import sys

_BALL_GROUPS = (
    ("clk", "Y9"),
    ("switches", "F22 G22 H22 F21 H19 H18 H17 M15"),
    ("leds", "T22 T21 U22 U21 V22 W22 U19 U14"),
    ("buttons", "P16 R16 N15 R18 T18"),
    ("pmod", "Y11 AA11 Y10 AA9 AB11 AB10 AB9 AA8 W12 W11 V10 W8 V12 W10 V9 V8 "
             "AB7 AB6 Y4 AA4 R6 T6 T4 U4 V7 W7 V5 V4 W6 W5 U6 U5"),
    ("vga_r", "V20 U20 V19 V18"),
    ("vga_g", "AB22 AA22 AB21 AA21"),
    ("vga_b", "Y21 Y20 AB20 AB19"),
    ("vga_hs", "AA19"),
    ("vga_vs", "Y19"),
)
ZEDBOARD_BALLS: dict[str, tuple[str, int]] = {
    ball: (sig, idx) for sig, balls in _BALL_GROUPS for idx, ball in enumerate(balls.split())
}
_PORT_RE = re.compile(r"^([A-Za-z_][A-Za-z0-9_$]*)(?:\[(-?\d+)\])?$")


class XdcParseError(RuntimeError):
    """Raised when a .xdc constraint file is malformed or violates board rules."""


@dataclass(frozen=True)
class XdcBinding:
    ball: str
    signal: str
    index: int
    port_name: str
    bit_index: int | None
    line: int


@dataclass(frozen=True)
class XdcParseResult:
    path: Path
    bindings: list[XdcBinding]
    pmod_ssd_hint: str | None
    ignored_clocks: int = 0


def _err(filename: str, line: int, msg: str) -> XdcParseError:
    return XdcParseError(f"[stage: xdc-parse] {filename}:{line}: {msg}")


def _iter_tcl_commands(text: str, filename: str) -> list[tuple[int, str]]:
    """Split XDC text into logical Tcl commands in O(N), handling comments/escapes/braces."""
    text = text.replace("\r\n", "\n").replace("\r", "")
    cmds: list[tuple[int, str]] = []
    buf: list[str] = []
    has_tok, at_start, cmd_line, line = False, True, None, 1
    b_depth = k_depth = 0
    in_q = False
    i, n = 0, len(text)
    while i < n:
        ch = text[i]
        if not b_depth and not in_q and ch == "#" and not has_tok:
            while i < n:
                nl = text.find("\n", i)
                end = n if nl == -1 else nl
                bs = 0
                j = end - 1
                while j >= i and text[j] == "\\":
                    bs += 1
                    j -= 1
                i = end
                if nl != -1 and (bs & 1):
                    i += 1
                    line += 1
                    continue
                break
            continue
        if ch == "\\" and i + 1 < n:
            if text[i + 1] == "\n":
                cmd_line = cmd_line or line
                i += 2
                line += 1
                while i < n and text[i] in " \t":
                    i += 1
                buf.append(" ")
                at_start = True
                continue
            cmd_line = cmd_line or line
            buf.append(text[i : i + 2])
            has_tok, at_start, i = True, False, i + 2
            continue
        if ch == '"' and not b_depth and (in_q or at_start):
            cmd_line = cmd_line or line
            in_q = not in_q
            has_tok, at_start = True, False
            buf.append(ch)
            i += 1
            continue
        if not in_q:
            if ch in "{}":
                if ch == "}" and not b_depth:
                    raise _err(filename, line, "unexpected closing brace '}'")
                cmd_line = cmd_line or line
                b_depth += 1 if ch == "{" else -1
                has_tok, at_start = True, False
                buf.append(ch)
                i += 1
                continue
            if not b_depth:
                if ch in "[]":
                    if ch == "]" and not k_depth:
                        raise _err(filename, line, "unexpected closing bracket ']'")
                    cmd_line = cmd_line or line
                    k_depth += 1 if ch == "[" else -1
                    has_tok, at_start = True, ch == "["
                    buf.append(ch)
                    i += 1
                    continue
                if ch in "\n;" and not k_depth:
                    if has_tok and (cmd := "".join(buf).strip()):
                        cmds.append((cmd_line or line, cmd))
                    buf.clear()
                    has_tok, at_start, cmd_line = False, True, None
                    line += int(ch == "\n")
                    i += 1
                    continue
        if ch == "\n":
            line += 1
            buf.append(" " if not in_q and b_depth else ch)
            if not in_q and not b_depth:
                at_start = True
        else:
            if ch.isspace():
                if not in_q and not b_depth:
                    at_start = True
            else:
                cmd_line = cmd_line or line
                has_tok, at_start = True, False
            buf.append(ch)
        i += 1
    for cond, msg in ((in_q, "unterminated double quote"), (b_depth > 0, "unterminated '{' brace"),
                      (k_depth > 0, "unterminated '[' bracket")):
        if cond:
            raise _err(filename, cmd_line or line, msg)
    if has_tok and (tail := "".join(buf).strip()):
        cmds.append((cmd_line or line, tail))
    return cmds


def _split_tcl_words(text: str, filename: str, line: int) -> list[str]:
    words: list[str] = []
    i, n = 0, len(text)
    while i < n:
        while i < n and text[i].isspace():
            i += 1
        if i >= n:
            break
        start, b, k, in_q = i, 0, 0, False
        while i < n:
            ch = text[i]
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == '"' and not b and (in_q or i == start):
                in_q = not in_q
            elif not in_q:
                if ch in "{}":
                    b += 1 if ch == "{" else -1
                elif not b:
                    if ch in "[]":
                        k += 1 if ch == "[" else -1
                    elif not k and ch.isspace():
                        break
            i += 1
        if in_q or b or k:
            raise _err(filename, line, f"malformed Tcl token near {text[start:start + 32]!r}")
        words.append(text[start:i])
    return words


def _strip_outer_grouping(token: str) -> str:
    s = token.strip()
    while len(s) >= 2 and (s[0], s[-1]) in (("{", "}"), ('"', '"')):
        esc, depth, ok = False, 0, True
        for idx, ch in enumerate(s if s[0] == "{" else s[1:-1]):
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif s[0] == "{":
                depth += (1 if ch == "{" else -1 if ch == "}" else 0)
                if depth == 0 and idx != len(s) - 1:
                    ok = False
                    break
            elif ch == '"':
                ok = False
                break
        if not ok or depth:
            break
        s = s[1:-1].strip()
    return s


def _parse_get_ports(expr: str, filename: str, line: int) -> tuple[str, int | None]:
    raw = _strip_outer_grouping(expr)
    if not (raw.startswith("[") and raw.endswith("]")):
        raise _err(filename, line, f"expected [get_ports <port>], got {expr!r}")
    words = _split_tcl_words(raw[1:-1].strip(), filename, line)
    if not words or words[0] != "get_ports":
        raise _err(filename, line, f"expected [get_ports <port>], got {expr!r}")
    args, end_opts = [], False
    for w in words[1:]:
        if not end_opts and w == "--":
            end_opts = True
        elif not end_opts and w == "-quiet":
            continue
        else:
            args.append(w)
    if len(args) != 1:
        raise _err(filename, line, f"expected a single port argument in {expr!r}")
    port_text = re.sub(r"\\([\[\]])", r"\1", _strip_outer_grouping(args[0]))
    m = _PORT_RE.match(port_text)
    if not m:
        raise _err(filename, line, f"invalid RTL port reference {port_text!r} in {expr!r}")
    if (bit_str := m.group(2)) is not None:
        if len(bit_str.lstrip("-")) > 6 or abs(int(bit_str)) > 65535:
            raise _err(filename, line, f"bit index {bit_str!r} in {port_text!r} exceeds supported range [-65535..65535]")
        return m.group(1), int(bit_str)
    return m.group(1), None


def detect_pmod_ssd_hint(bindings: list[XdcBinding]) -> str | None:
    mapped = {b.index for b in bindings if b.signal == "pmod"}
    for label, lo, hi in (("dual:JA+JB", 0, 8), ("dual:JC+JD", 16, 24)):
        if (set(range(lo, lo + 4)) | set(range(hi, hi + 4))).issubset(mapped) and not (
            mapped & (set(range(lo + 4, lo + 8)) | set(range(hi + 4, hi + 8)))
        ):
            return label
    for label, base in (("JA", 0), ("JB", 8), ("JC", 16), ("JD", 24)):
        if set(range(base, base + 8)).issubset(mapped):
            return f"single:{label}"
    return None


def parse_xdc(xdc_path: Path | str) -> XdcParseResult:
    """Parse a Digilent ZedBoard Rev D.2 .xdc file into validated board bindings."""
    path = Path(xdc_path)
    filename = str(path)
    try:
        text = path.read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError) as exc:
        raise XdcParseError(f"[stage: xdc-parse] {filename}:1: cannot read file as UTF-8: {exc}") from exc

    bindings: list[XdcBinding] = []
    ignored_clocks = 0
    seen_balls: dict[str, int] = {}
    seen_ports: dict[tuple[str, int | None], tuple[str, int]] = {}

    for line, cmd in _iter_tcl_commands(text, filename):
        words = _split_tcl_words(cmd, filename, line)
        if words and words[0] == "create_clock":
            ignored_clocks += 1
        if not words or words[0] != "set_property":
            continue
        rest = [w for w in words[1:] if w != "-quiet"]
        ball_tok, port_expr = None, None
        if rest and rest[0] == "-dict":
            if len(rest) != 3:
                raise _err(filename, line, f"malformed set_property -dict command: {cmd!r}")
            kv = _split_tcl_words(_strip_outer_grouping(rest[1]), filename, line)
            if len(kv) % 2:
                raise _err(filename, line, "odd number of elements in set_property -dict")
            for idx in range(0, len(kv), 2):
                if _strip_outer_grouping(kv[idx]) == "PACKAGE_PIN":
                    if ball_tok is not None:
                        raise _err(filename, line, "duplicate PACKAGE_PIN key inside set_property -dict")
                    ball_tok = kv[idx + 1]
            port_expr = rest[2]
        elif rest and _strip_outer_grouping(rest[0]) == "PACKAGE_PIN":
            if len(rest) != 3:
                raise _err(filename, line, f"malformed set_property PACKAGE_PIN command: {cmd!r}")
            ball_tok, port_expr = rest[1], rest[2]
        if ball_tok is None:
            continue
        if port_expr is None:
            raise _err(filename, line, f"missing port expression in {cmd!r}")
        ball = _strip_outer_grouping(ball_tok).upper()
        if ball not in ZEDBOARD_BALLS:
            raise _err(filename, line, f"unknown ZedBoard Rev D.2 CLG484 ball {ball!r}")
        if ball in seen_balls:
            raise _err(filename, line, f"duplicate PACKAGE_PIN ball {ball!r} (previously mapped at line {seen_balls[ball]})")
        port_name, bit_index = _parse_get_ports(port_expr, filename, line)
        if (port_name, bit_index) in seen_ports:
            prev_ball, prev_line = seen_ports[(port_name, bit_index)]
            disp = f"{port_name}[{bit_index}]" if bit_index is not None else port_name
            raise _err(filename, line, f"RTL port {disp!r} mapped to multiple balls ({prev_ball} at line {prev_line}, {ball} at line {line})")
        signal, index = ZEDBOARD_BALLS[ball]
        seen_balls[ball] = line
        seen_ports[(port_name, bit_index)] = (ball, line)
        bindings.append(XdcBinding(ball, signal, index, port_name, bit_index, line))

    return XdcParseResult(path, bindings, detect_pmod_ssd_hint(bindings), ignored_clocks)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xdc", type=Path, help="Path to ZedBoard .xdc file")
    try:
        res = parse_xdc(parser.parse_args(argv).xdc)
    except XdcParseError as exc:
        print(str(exc), file=sys.stderr)
        return 1
    print(json.dumps({"path": str(res.path), "pmod_ssd_hint": res.pmod_ssd_hint,
                      "bindings": [asdict(b) for b in res.bindings]}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
