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
    "F22": ("switches", 0),
    "G22": ("switches", 1),
    "H22": ("switches", 2),
    "F21": ("switches", 3),
    "H19": ("switches", 4),
    "H18": ("switches", 5),
    "H17": ("switches", 6),
    "M15": ("switches", 7),
    # User LEDs LD0..LD7
    "T22": ("leds", 0),
    "T21": ("leds", 1),
    "U22": ("leds", 2),
    "U21": ("leds", 3),
    "V22": ("leds", 4),
    "W22": ("leds", 5),
    "U19": ("leds", 6),
    "U14": ("leds", 7),
    # Pushbuttons BTNC, BTND, BTNL, BTNR, BTNU
    "P16": ("buttons", 0),
    "R16": ("buttons", 1),
    "N15": ("buttons", 2),
    "R18": ("buttons", 3),
    "T18": ("buttons", 4),
    # Pmod JA (pins 1..4 -> 0..3, pins 7..10 -> 4..7)
    "Y11": ("pmod", 0),
    "AA11": ("pmod", 1),
    "Y10": ("pmod", 2),
    "AA9": ("pmod", 3),
    "AB11": ("pmod", 4),
    "AB10": ("pmod", 5),
    "AB9": ("pmod", 6),
    "AA8": ("pmod", 7),
    # Pmod JB (pins 1..4 -> 8..11, pins 7..10 -> 12..15)
    "W12": ("pmod", 8),
    "W11": ("pmod", 9),
    "V10": ("pmod", 10),
    "W8": ("pmod", 11),
    "V12": ("pmod", 12),
    "W10": ("pmod", 13),
    "V9": ("pmod", 14),
    "V8": ("pmod", 15),
    # Pmod JC (pins 1..4 -> 16..19, pins 7..10 -> 20..23)
    "AB7": ("pmod", 16),
    "AB6": ("pmod", 17),
    "Y4": ("pmod", 18),
    "AA4": ("pmod", 19),
    "R6": ("pmod", 20),
    "T6": ("pmod", 21),
    "T4": ("pmod", 22),
    "U4": ("pmod", 23),
    # Pmod JD (pins 1..4 -> 24..27, pins 7..10 -> 28..31)
    "V7": ("pmod", 24),
    "W7": ("pmod", 25),
    "V5": ("pmod", 26),
    "V4": ("pmod", 27),
    "W6": ("pmod", 28),
    "W5": ("pmod", 29),
    "U6": ("pmod", 30),
    "U5": ("pmod", 31),
    # VGA 12-bit RGB + sync
    "V20": ("vga_r", 0),
    "U20": ("vga_r", 1),
    "V19": ("vga_r", 2),
    "V18": ("vga_r", 3),
    "AB22": ("vga_g", 0),
    "AA22": ("vga_g", 1),
    "AB21": ("vga_g", 2),
    "AA21": ("vga_g", 3),
    "Y21": ("vga_b", 0),
    "Y20": ("vga_b", 1),
    "AB20": ("vga_b", 2),
    "AB19": ("vga_b", 3),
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
    """Split XDC text into logical Tcl commands, stripping # comments safely."""
    commands: list[tuple[int, str]] = []
    buf: list[str] = []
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

        if brace_depth == 0 and not in_quotes and ch == "#" and not "".join(buf).strip():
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
                continue
            if brace_depth == 0 and i + 1 < n:
                if cmd_line is None:
                    cmd_line = line
                buf.append(ch)
                buf.append(text[i + 1])
                i += 2
                continue

        if ch == '"' and brace_depth == 0:
            if cmd_line is None:
                cmd_line = line
            in_quotes = not in_quotes
            buf.append(ch)
            i += 1
            continue

        if not in_quotes:
            if ch == "{":
                if cmd_line is None:
                    cmd_line = line
                brace_depth += 1
                buf.append(ch)
                i += 1
                continue
            if ch == "}":
                if brace_depth == 0:
                    raise _err(filename, line, "unexpected closing brace '}'")
                brace_depth -= 1
                buf.append(ch)
                i += 1
                continue
            if brace_depth == 0:
                if ch == "[":
                    if cmd_line is None:
                        cmd_line = line
                    bracket_depth += 1
                    buf.append(ch)
                    i += 1
                    continue
                if ch == "]":
                    if bracket_depth == 0:
                        raise _err(filename, line, "unexpected closing bracket ']'")
                    bracket_depth -= 1
                    buf.append(ch)
                    i += 1
                    continue
                if ch in ("\n", ";") and bracket_depth == 0:
                    cmd = "".join(buf).strip()
                    if cmd:
                        commands.append((cmd_line or line, cmd))
                    buf.clear()
                    cmd_line = None
                    if ch == "\n":
                        line += 1
                    i += 1
                    continue

        if ch == "\n":
            line += 1
            buf.append(" " if not in_quotes and brace_depth > 0 else ch)
        else:
            if cmd_line is None and not ch.isspace():
                cmd_line = line
            buf.append(ch)
        i += 1

    if in_quotes:
        raise _err(filename, cmd_line or line, "unterminated double quote")
    if brace_depth > 0:
        raise _err(filename, cmd_line or line, "unterminated '{' brace")
    if bracket_depth > 0:
        raise _err(filename, cmd_line or line, "unterminated '[' bracket")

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
            if ch == "\\" and brace_depth == 0 and i + 1 < n:
                i += 2
                continue
            if ch == '"' and brace_depth == 0:
                in_quotes = not in_quotes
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
    while len(s) >= 2:
        if (s[0] == "{" and s[-1] == "}") or (s[0] == '"' and s[-1] == '"'):
            inner = s[1:-1].strip()
            # Ensure outer pair matches itself (not "{a} {b}").
            if s[0] == "{":
                depth = 0
                matched = True
                for idx, ch in enumerate(s):
                    if ch == "{":
                        depth += 1
                    elif ch == "}":
                        depth -= 1
                        if depth == 0 and idx != len(s) - 1:
                            matched = False
                            break
                if not matched:
                    break
            else:
                # Only unwrap outer quotes if there are no unescaped interior quotes.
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
            s = inner
        else:
            break
    return s


def _parse_get_ports(expr: str, filename: str, line: int) -> tuple[str, int | None]:
    raw = _strip_outer_grouping(expr)
    if not (raw.startswith("[") and raw.endswith("]")):
        raise _err(filename, line, f"expected [get_ports <port>], got {expr!r}")
    inner = raw[1:-1].strip()
    words = _split_tcl_words(inner, filename, line)
    if not words or words[0] != "get_ports":
        raise _err(filename, line, f"expected [get_ports <port>], got {expr!r}")
    args = [w for w in words[1:] if w != "-quiet"]
    if len(args) != 1:
        raise _err(filename, line, f"expected a single port argument in {expr!r}")
    port_text = _strip_outer_grouping(args[0])
    port_text = re.sub(r"\\([\[\]])", r"\1", port_text)
    m = _PORT_RE.match(port_text)
    if not m:
        raise _err(filename, line, f"invalid RTL port reference {port_text!r} in {expr!r}")
    port_name = m.group(1)
    if m.group(2) is not None:
        bit_str = m.group(2)
        digits = bit_str.lstrip("-")
        if len(digits) > 6:
            raise _err(
                filename,
                line,
                f"bit index {bit_str!r} in {port_text!r} exceeds supported range [-65535..65535]",
            )
        bit_index: int | None = int(bit_str)
        if abs(bit_index) > 65535:
            raise _err(
                filename,
                line,
                f"bit index {bit_index} in {port_text!r} exceeds supported range [-65535..65535]",
            )
    else:
        bit_index = None
    return port_name, bit_index


def detect_pmod_ssd_hint(bindings: list[XdcBinding]) -> str | None:
    """Detect single- or dual-header Pmod SSD pin mappings."""
    mapped = {b.index for b in bindings if b.signal == "pmod"}
    if {0, 1, 2, 3, 8, 9, 10, 11}.issubset(mapped) and not (
        mapped & {4, 5, 6, 7, 12, 13, 14, 15}
    ):
        return "dual:JA+JB"
    if {16, 17, 18, 19, 24, 25, 26, 27}.issubset(mapped) and not (
        mapped & {20, 21, 22, 23, 28, 29, 30, 31}
    ):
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
        raise XdcParseError(
            f"[stage: xdc-parse] {filename}:1: cannot read file as UTF-8: {exc}"
        ) from exc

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

        rest = words[1:]
        # Strip optional -quiet flag if present.
        if "-quiet" in rest:
            rest = [w for w in rest if w != "-quiet"]

        ball_token: str | None = None
        port_expr: str | None = None

        if rest and rest[0] == "-dict":
            if len(rest) != 3:
                raise _err(filename, line, f"malformed set_property -dict command: {cmd!r}")
            dict_raw = _strip_outer_grouping(rest[1])
            kv = _split_tcl_words(dict_raw, filename, line)
            if len(kv) % 2 != 0:
                raise _err(filename, line, "odd number of elements in set_property -dict")
            for idx in range(0, len(kv), 2):
                if _strip_outer_grouping(kv[idx]) == "PACKAGE_PIN":
                    ball_token = kv[idx + 1]
            port_expr = rest[2]
        elif rest and _strip_outer_grouping(rest[0]) == "PACKAGE_PIN":
            if len(rest) != 3:
                raise _err(filename, line, f"malformed set_property PACKAGE_PIN command: {cmd!r}")
            ball_token = rest[1]
            port_expr = rest[2]
        else:
            # Other set_property commands (e.g., IOSTANDARD, SLEW, PULLUP) are valid XDC directives.
            continue

        if ball_token is None:
            continue

        assert port_expr is not None
        ball = _strip_outer_grouping(ball_token).upper()
        if ball not in ZEDBOARD_BALLS:
            raise _err(filename, line, f"unknown ZedBoard Rev D.2 CLG484 ball {ball!r}")

        if ball in seen_balls:
            raise _err(
                filename,
                line,
                f"duplicate PACKAGE_PIN ball {ball!r} (previously mapped at line {seen_balls[ball]})",
            )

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
        bindings.append(
            XdcBinding(
                ball=ball,
                signal=signal,
                index=index,
                port_name=port_name,
                bit_index=bit_index,
                line=line,
            )
        )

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
