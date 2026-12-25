#!/usr/bin/env python3
"""Digilent ZedBoard Rev D.2 CLG484 .xdc constraint parser."""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re
import sys

ZEDBOARD_BALLS: dict[str, tuple[str, int]] = {
    # 100 MHz oscillator (GCLK)
    "Y9": ("clk", 0),
    # User slide switches SW0..SW7
    **dict(zip(("F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"), (("switches", i) for i in range(8)))),
    # User LEDs LD0..LD7
    **dict(zip(("T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"), (("leds", i) for i in range(8)))),
    # Pushbuttons BTNC, BTND, BTNL, BTNR, BTNU
    **dict(zip(("P16", "R16", "N15", "R18", "T18"), (("buttons", i) for i in range(5)))),
    # Pmod JA (0..7), JB (8..15), JC (16..23), JD (24..31)
    **dict(zip(
        (
            "Y11", "AA11", "Y10", "AA9", "AB11", "AB10", "AB9", "AA8",
            "W12", "W11", "V10", "W8", "V12", "W10", "V9", "V8",
            "AB7", "AB6", "Y4", "AA4", "R6", "T6", "T4", "U4",
            "V7", "W7", "V5", "V4", "W6", "W5", "U6", "U5",
        ),
        (("pmod", i) for i in range(32)),
    )),
    # VGA 12-bit RGB + sync
    **dict(zip(("V20", "U20", "V19", "V18"), (("vga_r", i) for i in range(4)))),
    **dict(zip(("AB22", "AA22", "AB21", "AA21"), (("vga_g", i) for i in range(4)))),
    **dict(zip(("Y21", "Y20", "AB20", "AB19"), (("vga_b", i) for i in range(4)))),
    "AA19": ("vga_hs", 0),
    "Y19": ("vga_vs", 0),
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
    commands: list[tuple[int, str]] = []
    buf: list[str] = []
    has_non_ws = False
    at_word_start = True
    cmd_line: int | None = None
    line = 1
    brace_depth = 0
    bracket_depth = 0
    in_quotes = False
    i = 0
    n = len(text)

    while i < n:
        ch = text[i]
        if ch == "\r":
            i += 1
            continue

        # Tcl comment starts only at the start of a command (O(1) via has_non_ws).
        if brace_depth == 0 and not in_quotes and ch == "#" and not has_non_ws:
            while True:
                bs_count = 0
                while i < n and text[i] != "\n":
                    if text[i] == "\r":
                        if i + 1 < n and text[i + 1] == "\n":
                            i += 1
                            break
                        bs_count = 0
                    elif text[i] == "\\":
                        bs_count += 1
                    else:
                        bs_count = 0
                    i += 1
                if i < n and text[i] == "\n" and (bs_count % 2 == 1):
                    i += 1
                    line += 1
                    continue
                break
            continue

        if ch == "\\":
            if i + 1 < n and text[i + 1] in ("\n", "\r"):
                if cmd_line is None:
                    cmd_line = line
                if text[i + 1] == "\r" and i + 2 < n and text[i + 2] == "\n":
                    i += 3
                else:
                    i += 2
                line += 1
                while i < n and text[i] in (" ", "\t"):
                    i += 1
                buf.append(" ")
                at_word_start = True
                continue
            if i + 1 < n:
                # Preserve escaped char (including \{ and \} inside braces so depth stays accurate).
                if cmd_line is None:
                    cmd_line = line
                buf.append(ch)
                buf.append(text[i + 1])
                has_non_ws = True
                at_word_start = False
                i += 2
                continue

        # In Tcl, '"' only begins a quoted word at word start; mid-word '"' is literal.
        if ch == '"' and brace_depth == 0:
            if in_quotes:
                in_quotes = False
                buf.append(ch)
                at_word_start = False
                i += 1
                continue
            if at_word_start:
                if cmd_line is None:
                    cmd_line = line
                in_quotes = True
                has_non_ws = True
                at_word_start = False
                buf.append(ch)
                i += 1
                continue

        if not in_quotes:
            if ch == "{":
                if cmd_line is None:
                    cmd_line = line
                brace_depth += 1
                has_non_ws = True
                at_word_start = False
                buf.append(ch)
                i += 1
                continue
            if ch == "}":
                if brace_depth == 0:
                    raise _err(filename, line, "unexpected closing brace '}'")
                brace_depth -= 1
                has_non_ws = True
                at_word_start = False
                buf.append(ch)
                i += 1
                continue
            if brace_depth == 0:
                if ch == "[":
                    if cmd_line is None:
                        cmd_line = line
                    bracket_depth += 1
                    has_non_ws = True
                    at_word_start = True
                    buf.append(ch)
                    i += 1
                    continue
                if ch == "]":
                    if bracket_depth == 0:
                        raise _err(filename, line, "unexpected closing bracket ']'")
                    bracket_depth -= 1
                    has_non_ws = True
                    at_word_start = False
                    buf.append(ch)
                    i += 1
                    continue
                if ch in ("\n", ";") and bracket_depth == 0:
                    if has_non_ws:
                        cmd = "".join(buf).strip()
                        if cmd:
                            commands.append((cmd_line or line, cmd))
                    buf.clear()
                    has_non_ws = False
                    at_word_start = True
                    cmd_line = None
                    if ch == "\n":
                        line += 1
                    i += 1
                    continue

        if ch == "\n":
            line += 1
            buf.append(" " if not in_quotes and brace_depth > 0 else ch)
            if not in_quotes and brace_depth == 0:
                at_word_start = True
        else:
            if ch.isspace():
                if not in_quotes and brace_depth == 0:
                    at_word_start = True
            else:
                if cmd_line is None:
                    cmd_line = line
                has_non_ws = True
                at_word_start = False
            buf.append(ch)
        i += 1

    if in_quotes:
        raise _err(filename, cmd_line or line, "unterminated double quote")
    if brace_depth > 0:
        raise _err(filename, cmd_line or line, "unterminated '{' brace")
    if bracket_depth > 0:
        raise _err(filename, cmd_line or line, "unterminated '[' bracket")

    if has_non_ws:
        tail = "".join(buf).strip()
        if tail:
            commands.append((cmd_line or line, tail))
    return commands


def _split_tcl_words(text: str, filename: str, line: int) -> list[str]:
    """Split one balanced Tcl command or dict body into raw word tokens."""
    words: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        while i < n and text[i].isspace():
            i += 1
        if i >= n:
            break
        start = i
        brace_depth = 0
        bracket_depth = 0
        in_quotes = False
        while i < n:
            ch = text[i]
            if ch == "\\" and i + 1 < n:
                i += 2
                continue
            if ch == '"' and brace_depth == 0:
                if in_quotes:
                    in_quotes = False
                    i += 1
                    continue
                if i == start:
                    in_quotes = True
                    i += 1
                    continue
            if not in_quotes:
                if ch == "{":
                    brace_depth += 1
                elif ch == "}":
                    brace_depth -= 1
                elif brace_depth == 0:
                    if ch == "[":
                        bracket_depth += 1
                    elif ch == "]":
                        bracket_depth -= 1
                    elif bracket_depth == 0 and ch.isspace():
                        break
            i += 1
        if in_quotes or brace_depth != 0 or bracket_depth != 0:
            raise _err(filename, line, f"malformed Tcl token near {text[start:start + 32]!r}")
        words.append(text[start:i])
    return words


def _strip_outer_grouping(token: str) -> str:
    s = token.strip()
    while len(s) >= 2 and ((s[0] == "{" and s[-1] == "}") or (s[0] == '"' and s[-1] == '"')):
        if s[0] == "{":
            depth = 0
            escaped = False
            matched = True
            for idx, ch in enumerate(s):
                if escaped:
                    escaped = False
                elif ch == "\\":
                    escaped = True
                elif ch == "{":
                    depth += 1
                elif ch == "}":
                    depth -= 1
                    if depth == 0 and idx != len(s) - 1:
                        matched = False
                        break
            if not matched or depth != 0:
                break
        else:
            escaped = False
            matched = True
            for idx in range(1, len(s) - 1):
                ch = s[idx]
                if escaped:
                    escaped = False
                elif ch == "\\":
                    escaped = True
                elif ch == '"':
                    matched = False
                    break
            if not matched:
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
    args: list[str] = []
    seen_end_opts = False
    for w in words[1:]:
        if not seen_end_opts and w == "--":
            seen_end_opts = True
            continue
        if not seen_end_opts and w == "-quiet":
            continue
        args.append(w)
    if len(args) != 1:
        raise _err(filename, line, f"expected a single port argument in {expr!r}")
    port_text = re.sub(r"\\([\[\]])", r"\1", _strip_outer_grouping(args[0]))
    m = _PORT_RE.match(port_text)
    if not m:
        raise _err(filename, line, f"invalid RTL port reference {port_text!r} in {expr!r}")
    port_name = m.group(1)
    if m.group(2) is not None:
        bit_str = m.group(2)
        if len(bit_str.lstrip("-")) > 6 or abs(int(bit_str)) > 65535:
            raise _err(
                filename,
                line,
                f"bit index {bit_str!r} in {port_text!r} exceeds supported range [-65535..65535]",
            )
        return port_name, int(bit_str)
    return port_name, None


def detect_pmod_ssd_hint(bindings: list[XdcBinding]) -> str | None:
    """Detect single- or dual-header Pmod SSD pin mappings."""
    mapped = {b.index for b in bindings if b.signal == "pmod"}
    if {0, 1, 2, 3, 8, 9, 10, 11}.issubset(mapped) and not (mapped & {4, 5, 6, 7, 12, 13, 14, 15}):
        return "dual:JA+JB"
    if {16, 17, 18, 19, 24, 25, 26, 27}.issubset(mapped) and not (mapped & {20, 21, 22, 23, 28, 29, 30, 31}):
        return "dual:JC+JD"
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
        ball_token: str | None = None
        port_expr: str | None = None

        if rest and rest[0] == "-dict":
            if len(rest) != 3:
                raise _err(filename, line, f"malformed set_property -dict command: {cmd!r}")
            kv = _split_tcl_words(_strip_outer_grouping(rest[1]), filename, line)
            if len(kv) % 2 != 0:
                raise _err(filename, line, "odd number of elements in set_property -dict")
            for idx in range(0, len(kv), 2):
                if _strip_outer_grouping(kv[idx]) == "PACKAGE_PIN":
                    if ball_token is not None:
                        raise _err(filename, line, "duplicate PACKAGE_PIN key inside set_property -dict")
                    ball_token = kv[idx + 1]
            port_expr = rest[2]
        elif rest and _strip_outer_grouping(rest[0]) == "PACKAGE_PIN":
            if len(rest) != 3:
                raise _err(filename, line, f"malformed set_property PACKAGE_PIN command: {cmd!r}")
            ball_token = rest[1]
            port_expr = rest[2]
        else:
            continue

        if ball_token is None:
            continue
        if port_expr is None:
            raise _err(filename, line, f"missing port expression in {cmd!r}")

        ball = _strip_outer_grouping(ball_token).upper()
        if ball not in ZEDBOARD_BALLS:
            raise _err(filename, line, f"unknown ZedBoard Rev D.2 CLG484 ball {ball!r}")
        if ball in seen_balls:
            raise _err(filename, line, f"duplicate PACKAGE_PIN ball {ball!r} (previously mapped at line {seen_balls[ball]})")

        port_name, bit_index = _parse_get_ports(port_expr, filename, line)
        port_key = (port_name, bit_index)
        if port_key in seen_ports:
            prev_ball, prev_line = seen_ports[port_key]
            port_disp = f"{port_name}[{bit_index}]" if bit_index is not None else port_name
            raise _err(
                filename,
                line,
                f"RTL port {port_disp!r} mapped to multiple balls ({prev_ball} at line {prev_line}, {ball} at line {line})",
            )

        signal, index = ZEDBOARD_BALLS[ball]
        seen_balls[ball] = line
        seen_ports[port_key] = (ball, line)
        bindings.append(XdcBinding(ball, signal, index, port_name, bit_index, line))

    return XdcParseResult(
        path=path,
        bindings=bindings,
        pmod_ssd_hint=detect_pmod_ssd_hint(bindings),
        ignored_clocks=ignored_clocks,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xdc", type=Path, help="Path to ZedBoard .xdc file")
    args = parser.parse_args(argv)
    try:
        res = parse_xdc(args.xdc)
    except XdcParseError as exc:
        print(str(exc), file=sys.stderr)
        return 1
    payload = {
        "path": str(res.path),
        "pmod_ssd_hint": res.pmod_ssd_hint,
        "bindings": [
            {
                "ball": b.ball,
                "signal": b.signal,
                "index": b.index,
                "port_name": b.port_name,
                "bit_index": b.bit_index,
                "line": b.line,
            }
            for b in res.bindings
        ],
    }
    print(json.dumps(payload, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
