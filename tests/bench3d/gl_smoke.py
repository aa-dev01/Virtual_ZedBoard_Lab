#!/usr/bin/env python3
"""Headless llvmpipe OpenGL 3.3 Core smoke tests for vzlab-bench-3d."""
from __future__ import annotations

import argparse
from collections import Counter
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

TESTS_DIR = Path(__file__).resolve().parents[1]
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from _harness import parse_p6_ppm, require, wrap_display_cmd  # noqa: E402

SMPTE_TOP_RGB444 = (0xBBB, 0xBB0, 0x0BB, 0x0B0, 0xB0B, 0xB00, 0x00B)


def _run_bench(cmd: list[str], env: dict[str, str], label: str) -> str:
    run_cmd, disp_mode = wrap_display_cmd(cmd, env)
    res = subprocess.run(run_cmd, env=env, capture_output=True, text=True, timeout=30)
    require(res.returncode == 0, f"{label} exited {res.returncode} ({disp_mode})\n{res.stdout}\n{res.stderr}")
    return disp_mode


def run_gl_smoke(bin_path: Path, out_dir: Path, env: dict[str, str]) -> None:
    disp = _run_bench([str(bin_path), "--demo", "--software", "--builtin-font", "--preset", "1",
                       "--smoke-out", str(out_dir)], env, "gl-smoke")
    s_path, rgba_path, ppm_path = out_dir / "summary.json", out_dir / "frame.rgba", out_dir / "frame.ppm"
    require(s_path.is_file() and rgba_path.is_file() and ppm_path.is_file(), f"missing smoke outputs in {out_dir}")
    s = json.loads(s_path.read_text(encoding="utf-8"))
    w, h = int(s["fbo_w"]), int(s["fbo_h"])
    require(w >= 320 and h >= 220 and s["pcb_baked"] is True and int(s["pcb_tex_res"]) >= 2048
            and s["tier"] == "software" and int(s["redraws"]) >= 1 and len(rgba_path.read_bytes()) == w * h * 4
            and float(s["luma_stddev"]) > 8.0 and int(s["unique_quantized_colors"]) >= 20
            and int(s["emerald_pixels"]) > 500 and int(s["dark_desk_pixels"]) > 1000
            and int(s["bright_led_pixels"]) > 10, s)
    print(f"PASS bench3d.gl-smoke-llvmpipe ({w}x{h}, renderer={s['gl_renderer']}, {disp})")


def run_vga_demo(bin_path: Path, out_dir: Path, env: dict[str, str]) -> None:
    disp = _run_bench([str(bin_path), "--demo", "--software", "--builtin-font", "--deterministic",
                       "--vga-monitor", "--size", "1440x900", "--window-out", str(out_dir)], env, "vga-demo")
    s_path, ppm_path = out_dir / "window_summary.json", out_dir / "window.ppm"
    require(s_path.is_file() and ppm_path.is_file(), f"missing vga-demo outputs in {out_dir}")
    s = json.loads(s_path.read_text(encoding="utf-8"))
    require(int(s["width"]) == 1440 and int(s["height"]) == 900 and s["tier"] == "software"
            and float(s["luma_stddev"]) > 8.0 and int(s["unique_quantized_colors"]) >= 20, s)
    w, h, rgb = parse_p6_ppm(ppm_path.read_bytes())
    require((w, h) == (1440, 900), (w, h))
    counts: Counter[int] = Counter()
    mv = memoryview(rgb)
    smpte_set = frozenset(SMPTE_TOP_RGB444)
    for off in range(0, len(mv), 3):
        q = ((mv[off] >> 4) << 8) | ((mv[off + 1] >> 4) << 4) | (mv[off + 2] >> 4)
        if q in smpte_set:
            counts[q] += 1
    total = w * h
    per_bar = {f"0x{c:03X}": round(100.0 * counts[c] / total, 2) for c in SMPTE_TOP_RGB444}
    for code in SMPTE_TOP_RGB444:
        require(100.0 * counts[code] / total >= 1.0, f"SMPTE bar 0x{code:03X} < 1.0% ({per_bar})")
    combined_pct = 100.0 * sum(counts[c] for c in SMPTE_TOP_RGB444) / total
    require(combined_pct >= 7.5, f"Combined SMPTE {combined_pct:.2f}% < 7.5% ({per_bar})")
    print(f"PASS bench3d.vga-demo-smoke ({w}x{h}, smpte={combined_pct:.2f}%, {disp})")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--case", choices=("gl-smoke", "vga-demo"), default="gl-smoke")
    p.add_argument("--bin", type=Path, required=True)
    p.add_argument("--out", type=Path, default=None)
    args = p.parse_args()
    if args.out is not None:
        args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="vzlab_b3d_smoke_", dir=args.out) as td:
        env = {**os.environ, "LIBGL_ALWAYS_SOFTWARE": "1", "GALLIUM_DRIVER": "llvmpipe"}
        (run_gl_smoke if args.case == "gl-smoke" else run_vga_demo)(args.bin, Path(td) / "smoke", env)


if __name__ == "__main__":
    main()
