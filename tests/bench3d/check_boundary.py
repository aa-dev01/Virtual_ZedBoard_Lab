#!/usr/bin/env python3
"""Check the vzlab-bench-3d process / UI layering contract.

1. The binary must not link libsystemc (process boundary).
2. apps/bench3d must never call ImGui::GetForegroundDrawList(): ImGui paints that list above
   every popup, menu and tooltip, which is how HUD chrome ended up on top of menu options.
   All HUD overlays live in the single "##ViewportHUD" window (L2 of the z-order contract).
"""
import argparse
import re
from pathlib import Path
import subprocess

FORBIDDEN_UI_CALLS = ("GetForegroundDrawList",)


_LITERAL_PREFIXES = ("u8", "u", "U", "L")
_SPLICE_RE = re.compile(r"\\\r?\n")


def splice_lines(text: str) -> tuple[str, list[int]]:
    """Translation phase 2: delete backslash-newline pairs.

    Returns the spliced text plus the offsets (in spliced coordinates) at which a splice was
    removed, so a diagnostic can be mapped back to its original physical line.
    """
    out: list[str] = []
    splice_offsets: list[int] = []
    pos = 0
    length = 0
    for m in _SPLICE_RE.finditer(text):
        chunk = text[pos:m.start()]
        out.append(chunk)
        length += len(chunk)
        splice_offsets.append(length)
        pos = m.end()
    out.append(text[pos:])
    return "".join(out), splice_offsets


def original_line(spliced: str, splice_offsets: list[int], index: int) -> int:
    """1-based physical line (in the unspliced source) of ``spliced[index]``."""
    removed = sum(1 for off in splice_offsets if off <= index)
    return spliced.count("\n", 0, index) + removed + 1


def _blank(segment: str) -> str:
    return "".join("\n" if ch == "\n" else " " for ch in segment)


def mask_non_code(text: str) -> str:
    """Return `text` with comments AND string / char / raw-string literal bodies blanked out.

    Only code tokens survive, so a diagnostic string such as ``"GetForegroundDrawList"`` or a
    comment mentioning the name never matches. Output has exactly the input's length and newline
    positions (literal bodies and comments become spaces), keeping line numbers exact. Numeric
    literals with digit separators (``100'000``) are not mistaken for char literals. Call
    ``splice_lines`` first so backslash-newline continuations are already joined.
    """
    out: list[str] = []
    i, n = 0, len(text)

    def blank_quoted(start: int, quote: str) -> int:
        # Blank a "..." / '...' literal body (honouring backslash escapes); keep the quotes.
        j = start + 1
        while j < n:
            c = text[j]
            if c == "\\":
                j += 2
                continue
            if c == quote or c == "\n":  # unterminated literal ends at the newline
                break
            j += 1
        j = min(j, n)
        if j < n and text[j] == quote:
            out.append(quote + _blank(text[start + 1:j]) + quote)
            return j + 1
        out.append(quote + _blank(text[start + 1:j]))
        return j

    def blank_raw(start: int) -> int:
        # start indexes the opening quote of R"delim( ... )delim".
        paren = text.find("(", start + 1)
        if paren == -1 or "\n" in text[start + 1:paren]:
            out.append(text[start:start + 1])
            return start + 1
        closer = ")" + text[start + 1:paren] + '"'
        end = text.find(closer, paren + 1)
        j = n if end == -1 else end + len(closer)
        out.append(_blank(text[start:j]))
        return j

    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if c == "/" and nxt == "/":
            j = text.find("\n", i)
            j = n if j == -1 else j
            out.append(_blank(text[i:j]))
            i = j
        elif c == "/" and nxt == "*":
            end = text.find("*/", i + 2)
            end = n if end == -1 else end + 2
            out.append(_blank(text[i:end]))
            i = end
        elif c.isdigit() or (c == "." and nxt.isdigit()):
            j = i + 1
            while j < n:
                d = text[j]
                if d.isalnum() or d in "_.":
                    if d in "eEpP" and j + 1 < n and text[j + 1] in "+-":
                        j += 1
                    j += 1
                elif d == "'" and j + 1 < n and text[j + 1].isalnum():
                    j += 1  # digit separator
                else:
                    break
            out.append(text[i:j])
            i = j
        elif c.isalpha() or c == "_":
            j = i + 1
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            ident = text[i:j]
            i = j
            if i < n and text[i] in "\"'":
                base = ident[:-1] if ident.endswith("R") else None
                if text[i] == '"' and base is not None and (base == "" or base in _LITERAL_PREFIXES):
                    out.append(_blank(ident))  # the R / uR / LR prefix belongs to the literal
                    i = blank_raw(i)
                    continue
                if ident in _LITERAL_PREFIXES:
                    out.append(_blank(ident))
                    i = blank_quoted(i, text[i])
                    continue
            out.append(ident)
        elif c == '"' or c == "'":
            i = blank_quoted(i, c)
        else:
            out.append(c)
            i += 1
    return "".join(out)


def find_in_source(text: str, names: tuple[str, ...]) -> list[tuple[int, str]]:
    """(physical line, name) of every forbidden identifier that appears in *code* tokens."""
    spliced, offsets = splice_lines(text)
    code = mask_non_code(spliced)
    hits: list[tuple[int, str]] = []
    for name in names:
        for m in re.finditer(r"\b" + re.escape(name) + r"\b", code):
            hits.append((original_line(spliced, offsets, m.start()), name))
    return sorted(hits)


def _self_check_boundary_scan() -> None:
    forbidden = "GetForegroundDrawList"
    names = (forbidden,)

    def lines(src: str) -> list[int]:
        return [ln for ln, _ in find_in_source(src, names)]

    cases = [
        # '//' inside a string literal must not hide a later call on the same line.
        (f'auto u = "https://x"; ImGui::{forbidden}();', [1]),
        # Escaped quotes stay inside the literal.
        (f'auto u = "a\\"//b"; ImGui::{forbidden}();', [1]),
        # Char literals containing quote / slash characters.
        (f"char q = '\"'; char s = '/'; ImGui::{forbidden}();", [1]),
        # Raw strings may contain comment markers and quotes (and are not code).
        (f'auto r = R"x(// "hi" /* )x"; ImGui::{forbidden}();', [1]),
        # Digit separators are not char literals.
        (f"auto big = 100'000ULL; ImGui::{forbidden}();", [1]),
        # Real comments are stripped.
        (f"// ImGui::{forbidden}();", []),
        (f"/* ImGui::{forbidden}(); */", []),
        (f"int a; // ImGui::{forbidden}();", []),
        ('auto r = R"x(/* open )x"; /* c */ int b;', []),
        # A diagnostic / message string is data, not a call.
        (f'constexpr auto msg = "{forbidden}";', []),
        (f'auto m = R"d(ImGui::{forbidden}())d";', []),
        (f'auto c = u8"{forbidden}";', []),
        # A backslash-newline split identifier is a REAL call; the diagnostic string is not.
        (f'constexpr auto msg = "{forbidden}";\nImGui::GetForeground\\\nDrawList();\n', [2]),
        # A line comment continued over a splice stays a comment.
        (f"// see \\\nImGui::{forbidden}();\nint z;", []),
    ]
    for src, expect in cases:
        got = lines(src)
        assert got == expect, f"boundary self-check failed for {src!r}: got lines {got}, want {expect}"
    # Diagnostics report the physical line the (spliced) call starts on.
    spliced_call = "int a;\nint b; \\\n// x\nImGui::GetForeground\\\nDrawList();\n"
    assert lines(spliced_call) == [4], lines(spliced_call)
    assert mask_non_code("a /* x\ny */ b\n// c\nd").count("\n") == 3, "line numbers must be preserved"


def find_forbidden_calls(src_dir: Path) -> list[str]:
    hits: list[str] = []
    for path in sorted(src_dir.rglob("*")):
        if path.suffix not in (".cpp", ".hpp", ".h", ".cc"):
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for line, name in find_in_source(text, FORBIDDEN_UI_CALLS):
            hits.append(f"{path}:{line}: {name}")
    return hits


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bin", type=Path, required=True)
    p.add_argument("--src", type=Path, help="apps/bench3d source directory to scan for banned UI calls")
    args = p.parse_args()

    _self_check_boundary_scan()

    res = subprocess.run(["ldd", str(args.bin)], capture_output=True, text=True, timeout=5, check=True)
    assert "systemc" not in res.stdout.lower(), (args.bin, res.stdout)

    if args.src is not None:
        assert args.src.is_dir(), f"--src {args.src} is not a directory"
        hits = find_forbidden_calls(args.src)
        assert not hits, "GetForegroundDrawList is banned in apps/bench3d (use ##ViewportHUD):\n" + "\n".join(hits)
        print(f"PASS bench3d.process-link-boundary ({args.bin.name} does not link SystemC; "
              f"zero GetForegroundDrawList calls under {args.src.name}/)")
    else:
        print(f"PASS bench3d.process-link-boundary ({args.bin.name} does not link SystemC)")


if __name__ == "__main__":
    main()
