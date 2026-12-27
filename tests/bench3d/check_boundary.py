#!/usr/bin/env python3
"""Check vzlab-bench-3d process boundary (no SystemC) and UI z-order contract (no GetForegroundDrawList)."""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import subprocess
import sys

TESTS_DIR = Path(__file__).resolve().parents[1]
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from _harness import require  # noqa: E402

FORBIDDEN_UI_CALLS = ("GetForegroundDrawList",)
_PREFIXES = ("u8", "u", "U", "L")
_SPLICE_RE = re.compile(r"\\\r?\n")


def splice_lines(text: str) -> tuple[str, list[int]]:
    out, offsets, pos, length = [], [], 0, 0
    for m in _SPLICE_RE.finditer(text):
        chunk = text[pos : m.start()]
        out.append(chunk)
        length += len(chunk)
        offsets.append(length)
        pos = m.end()
    out.append(text[pos:])
    return "".join(out), offsets


def original_line(spliced: str, offsets: list[int], idx: int) -> int:
    return spliced.count("\n", 0, idx) + sum(1 for o in offsets if o <= idx) + 1


def _blank(s: str) -> str:
    return "".join("\n" if c == "\n" else " " for c in s)


def mask_non_code(text: str) -> str:
    out: list[str] = []
    i, n = 0, len(text)

    def blank_q(start: int, q: str) -> int:
        j = start + 1
        while j < n and text[j] not in (q, "\n"):
            j += 2 if text[j] == "\\" else 1
        j = min(j, n)
        has_end = j < n and text[j] == q
        out.append(q + _blank(text[start + 1 : j]) + (q if has_end else ""))
        return j + (1 if has_end else 0)

    def blank_raw(start: int) -> int:
        paren = text.find("(", start + 1)
        if paren == -1 or "\n" in text[start + 1 : paren]:
            out.append(text[start])
            return start + 1
        closer = ")" + text[start + 1 : paren] + '"'
        end = text.find(closer, paren + 1)
        j = n if end == -1 else end + len(closer)
        out.append(_blank(text[start:j]))
        return j

    while i < n:
        c, nxt = text[i], text[i + 1] if i + 1 < n else ""
        if c == "/" and nxt == "/":
            j = text.find("\n", i)
            j = n if j == -1 else j
            out.append(_blank(text[i:j]))
            i = j
        elif c == "/" and nxt == "*":
            end = text.find("*/", i + 2)
            j = n if end == -1 else end + 2
            out.append(_blank(text[i:j]))
            i = j
        elif c.isdigit() or (c == "." and nxt.isdigit()):
            j = i + 1
            while j < n:
                d = text[j]
                if d.isalnum() or d in "_.":
                    j += 2 if (d in "eEpP" and j + 1 < n and text[j + 1] in "+-") else 1
                elif d == "'" and j + 1 < n and text[j + 1].isalnum():
                    j += 1
                else:
                    break
            out.append(text[i:j])
            i = j
        elif c.isalpha() or c == "_":
            j = i + 1
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            ident, i = text[i:j], j
            if i < n and text[i] in "\"'":
                base = ident[:-1] if ident.endswith("R") else None
                if text[i] == '"' and base is not None and (base == "" or base in _PREFIXES):
                    out.append(_blank(ident))
                    i = blank_raw(i)
                    continue
                if ident in _PREFIXES:
                    out.append(_blank(ident))
                    i = blank_q(i, text[i])
                    continue
            out.append(ident)
        elif c in "\"'":
            i = blank_q(i, c)
        else:
            out.append(c)
            i += 1
    return "".join(out)


def find_in_source(text: str, names: tuple[str, ...]) -> list[tuple[int, str]]:
    spliced, offsets = splice_lines(text)
    code = mask_non_code(spliced)
    return sorted((original_line(spliced, offsets, m.start()), nm)
                  for nm in names for m in re.finditer(r"\b" + re.escape(nm) + r"\b", code))


def _self_check() -> None:
    f = "GetForegroundDrawList"
    lines = lambda s: [ln for ln, _ in find_in_source(s, (f,))]
    for src, exp in (
        (f'auto u = "https://x"; ImGui::{f}();', [1]), (f'auto u = "a\\"//b"; ImGui::{f}();', [1]),
        (f"char q = '\"'; char s = '/'; ImGui::{f}();", [1]), (f'auto r = R"x(// "hi" /* )x"; ImGui::{f}();', [1]),
        (f"auto big = 100'000ULL; ImGui::{f}();", [1]), (f"// ImGui::{f}();", []), (f"/* ImGui::{f}(); */", []),
        (f"int a; // ImGui::{f}();", []), ('auto r = R"x(/* open )x"; /* c */ int b;', []),
        (f'constexpr auto msg = "{f}";', []), (f'auto m = R"d(ImGui::{f}())d";', []), (f'auto c = u8"{f}";', []),
        (f'constexpr auto msg = "{f}";\nImGui::GetForeground\\\nDrawList();\n', [2]),
        (f"// see \\\nImGui::{f}();\nint z;", []),
        ("int a;\nint b; \\\n// x\nImGui::GetForeground\\\nDrawList();\n", [4]),
    ):
        require(lines(src) == exp, f"self-check failed for {src!r}: {lines(src)} != {exp}")
    require(mask_non_code("a /* x\ny */ b\n// c\nd").count("\n") == 3, "line count")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bin", type=Path, required=True)
    p.add_argument("--src", type=Path)
    args = p.parse_args()
    _self_check()
    res = subprocess.run(["ldd", str(args.bin)], capture_output=True, text=True, timeout=5, check=True)
    require("systemc" not in res.stdout.lower(), (args.bin, res.stdout))
    if args.src is not None:
        require(args.src.is_dir(), f"--src {args.src} not a dir")
        hits = [f"{path}:{ln}: {nm}" for path in sorted(args.src.rglob("*"))
                if path.suffix in (".cpp", ".hpp", ".h", ".cc")
                for ln, nm in find_in_source(path.read_text(encoding="utf-8", errors="replace"), FORBIDDEN_UI_CALLS)]
        require(not hits, "GetForegroundDrawList banned:\n" + "\n".join(hits))
    print(f"PASS bench3d.process-link-boundary ({args.bin.name})")


if __name__ == "__main__":
    main()
