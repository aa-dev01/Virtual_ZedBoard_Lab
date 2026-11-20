#!/usr/bin/env python3
"""Headless llvmpipe OpenGL 3.3 Core smoke test for vzlab-bench-3d."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bin", type=Path, required=True)
    p.add_argument("--out", type=Path, default=None)
    args = p.parse_args()

    tmp_ctx = None
    if args.out is not None:
        out_dir = args.out
        if out_dir.exists():
            shutil.rmtree(out_dir)
        out_dir.mkdir(parents=True, exist_ok=True)
    else:
        tmp_ctx = tempfile.TemporaryDirectory(prefix="vzlab_bench3d_smoke_")
        out_dir = Path(tmp_ctx.name) / "smoke"

    try:
        env = os.environ.copy()
        env["LIBGL_ALWAYS_SOFTWARE"] = "1"
        env["GALLIUM_DRIVER"] = "llvmpipe"

        cmd = [
            str(args.bin),
            "--demo",
            "--software",
            "--builtin-font",
            "--preset",
            "1",
            "--smoke-out",
            str(out_dir),
        ]
        res = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=30)
        if res.returncode != 0:
            raise AssertionError(
                f"vzlab-bench-3d exited {res.returncode}\nstdout:\n{res.stdout}\nstderr:\n{res.stderr}"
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
            f"led={summary['bright_led_pixels']}, renderer={summary['gl_renderer']})"
        )
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()


if __name__ == "__main__":
    main()
