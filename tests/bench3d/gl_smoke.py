#!/usr/bin/env python3
"""Headless llvmpipe OpenGL 3.3 Core smoke tests for vzlab-bench-3d."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

SMPTE_TOP_RGB444 = (0xBBB, 0xBB0, 0x0BB, 0x0B0, 0xB0B, 0xB00, 0x00B)


def wrap_display_cmd(cmd: list[str], env: dict[str, str]) -> tuple[list[str], str]:
    has_display = bool(
        env.get("DISPLAY") or env.get("WAYLAND_DISPLAY") or env.get("SDL_VIDEO_DRIVER")
    )
    if has_display:
        return cmd, "native-display"
    xvfb_bin = shutil.which("xvfb-run")
    if xvfb_bin is not None and shutil.which("xauth") is not None:
        return [xvfb_bin, "-a", *cmd], "xvfb"
    return cmd, "no-display"


def parse_p6_ppm(data: bytes) -> tuple[int, int, bytes]:
    parts = data.split(b"\n", 3)
    if len(parts) != 4:
        raise AssertionError("Malformed P6 PPM header (expected 3 newline-delimited header lines)")
    magic, dims, maxval, payload = parts
    if magic != b"P6":
        raise AssertionError(f"Expected P6 PPM magic, got {magic!r}")
    if maxval != b"255":
        raise AssertionError(f"Expected PPM maxval 255, got {maxval!r}")
    dim_tokens = dims.split()
    if len(dim_tokens) != 2:
        raise AssertionError(f"Malformed PPM dimensions line: {dims!r}")
    w = int(dim_tokens[0])
    h = int(dim_tokens[1])
    expected_bytes = w * h * 3
    if len(payload) != expected_bytes:
        raise AssertionError(f"PPM payload length mismatch: {len(payload)} != {expected_bytes}")
    return w, h, payload


def run_gl_smoke(bin_path: Path, out_dir: Path, env: dict[str, str]) -> None:
    cmd = [
        str(bin_path),
        "--demo",
        "--software",
        "--builtin-font",
        "--preset",
        "1",
        "--smoke-out",
        str(out_dir),
    ]
    run_cmd, disp_mode = wrap_display_cmd(cmd, env)
    res = subprocess.run(run_cmd, env=env, capture_output=True, text=True, timeout=30)
    if res.returncode != 0:
        raise AssertionError(
            f"vzlab-bench-3d exited {res.returncode} ({disp_mode})\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )

    summary_path = out_dir / "summary.json"
    rgba_path = out_dir / "frame.rgba"
    ppm_path = out_dir / "frame.ppm"
    assert summary_path.is_file(), f"missing {summary_path}"
    assert rgba_path.is_file(), f"missing {rgba_path}"
    assert ppm_path.is_file(), f"missing {ppm_path}"

    summary = json.loads(summary_path.read_text(encoding="utf-8"))
    w = int(summary["fbo_w"])
    h = int(summary["fbo_h"])
    assert w >= 320 and h >= 220, f"unexpected FBO dimensions: {w}x{h}"
    assert summary["pcb_baked"] is True, f"PCB bake did not complete: {summary}"
    assert int(summary["pcb_tex_res"]) >= 2048, f"PCB tex res too low: {summary}"
    assert summary["tier"] == "software", f"expected software tier: {summary}"
    assert int(summary["redraws"]) >= 1, f"expected >= 1 redraws: {summary}"

    rgba = rgba_path.read_bytes()
    assert len(rgba) == w * h * 4, f"RGBA byte size mismatch: {len(rgba)} != {w * h * 4}"

    assert float(summary["luma_stddev"]) > 8.0, f"FBO lacks variance: {summary}"
    assert int(summary["unique_quantized_colors"]) >= 20, f"FBO too uniform: {summary}"
    assert int(summary["emerald_pixels"]) > 500, f"missing emerald PCB pixels: {summary}"
    assert int(summary["dark_desk_pixels"]) > 1000, f"missing dark desk pixels: {summary}"
    assert int(summary["bright_led_pixels"]) > 10, f"missing bright LED/OLED pixels: {summary}"

    print(
        "PASS bench3d.gl-smoke-llvmpipe "
        f"({w}x{h}, tris={summary['triangles']}, pcb={summary['pcb_tex_res']}, "
        f"emerald={summary['emerald_pixels']}, desk={summary['dark_desk_pixels']}, "
        f"led={summary['bright_led_pixels']}, renderer={summary['gl_renderer']}, {disp_mode})"
    )


def run_vga_demo(bin_path: Path, out_dir: Path, env: dict[str, str]) -> None:
    cmd = [
        str(bin_path),
        "--demo",
        "--software",
        "--builtin-font",
        "--deterministic",
        "--vga-monitor",
        "--size",
        "1440x900",
        "--window-out",
        str(out_dir),
    ]
    run_cmd, disp_mode = wrap_display_cmd(cmd, env)
    res = subprocess.run(run_cmd, env=env, capture_output=True, text=True, timeout=30)
    if res.returncode != 0:
        raise AssertionError(
            f"vzlab-bench-3d vga-demo exited {res.returncode} ({disp_mode})\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}"
        )

    summary_path = out_dir / "window_summary.json"
    ppm_path = out_dir / "window.ppm"
    assert summary_path.is_file(), f"missing {summary_path}"
    assert ppm_path.is_file(), f"missing {ppm_path}"

    summary = json.loads(summary_path.read_text(encoding="utf-8"))
    assert int(summary["width"]) == 1440 and int(summary["height"]) == 900, (
        f"unexpected window_summary dimensions: {summary}"
    )
    assert summary["tier"] == "software", f"expected software tier: {summary}"
    assert float(summary["luma_stddev"]) > 8.0, f"window lacks variance: {summary}"
    assert int(summary["unique_quantized_colors"]) >= 20, f"window too uniform: {summary}"

    w, h, rgb = parse_p6_ppm(ppm_path.read_bytes())
    assert w == 1440 and h == 900, f"unexpected window.ppm dimensions: {w}x{h}"
    total_px = w * h

    counts: Counter[int] = Counter()
    mv = memoryview(rgb)
    for off in range(0, len(mv), 3):
        q = ((mv[off] >> 4) << 8) | ((mv[off + 1] >> 4) << 4) | (mv[off + 2] >> 4)
        if q in SMPTE_TOP_RGB444:
            counts[q] += 1

    per_bar_pct = {}
    combined = 0
    for code in SMPTE_TOP_RGB444:
        c = counts[code]
        pct = 100.0 * c / total_px
        per_bar_pct[f"0x{code:03X}"] = round(pct, 2)
        assert pct >= 1.0, (
            f"SMPTE bar 0x{code:03X} coverage {pct:.2f}% < 1.0% (all={per_bar_pct})"
        )
        combined += c

    combined_pct = 100.0 * combined / total_px
    assert combined_pct >= 10.0, (
        f"Combined SMPTE bar coverage {combined_pct:.2f}% < 10.0% (bars={per_bar_pct})"
    )

    print(
        f"PASS bench3d.vga-demo-smoke ({w}x{h}, smpte_combined={combined_pct:.2f}%, "
        f"bars={per_bar_pct}, renderer={summary['gl_renderer']}, {disp_mode})"
    )


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--case", choices=("gl-smoke", "vga-demo"), default="gl-smoke")
    p.add_argument("--bin", type=Path, required=True)
    p.add_argument("--out", type=Path, default=None)
    args = p.parse_args()

    if args.out is not None:
        args.out.mkdir(parents=True, exist_ok=True)
        tmp_ctx = tempfile.TemporaryDirectory(prefix="run_", dir=args.out)
    else:
        tmp_ctx = tempfile.TemporaryDirectory(prefix="vzlab_bench3d_smoke_")
    out_dir = Path(tmp_ctx.name) / "smoke"

    try:
        env = os.environ.copy()
        env["LIBGL_ALWAYS_SOFTWARE"] = "1"
        env["GALLIUM_DRIVER"] = "llvmpipe"

        if args.case == "gl-smoke":
            run_gl_smoke(args.bin, out_dir, env)
        else:
            run_vga_demo(args.bin, out_dir, env)
    finally:
        tmp_ctx.cleanup()


if __name__ == "__main__":
    main()
