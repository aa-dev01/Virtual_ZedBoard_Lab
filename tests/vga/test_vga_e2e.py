#!/usr/bin/env python3
"""Phase 7 M4a E2E: user RTL VGA outputs -> worker VgaCapture -> companion SHM -> probe."""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import sys
import tempfile

TESTS_DIR = Path(__file__).resolve().parents[1]
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from _harness import LabLaunchSession, LiveSession, parse_p6_ppm, require, run_json_probe  # noqa: E402
from tools.user_rtl import build_user_rtl  # noqa: E402

FIXTURES = Path(__file__).resolve().parent / "fixtures"
SOURCE_NO_VGA_PORTS, SOURCE_LIVE, SOURCE_RETIRED, SIGNAL_LOCKED = 1, 2, 3, 3
FLAG_COMPLETE, FLAG_STANDARD, FLAG_RAW, FLAG_BLACK, CAP_VGA = 1, 16, 32, 64, 1
BARS = (0xFFF, 0xFF0, 0x0FF, 0x0F0, 0xF0F, 0xF00, 0x00F, 0x000)


def bars_pixel(x: int, y: int, w: int, h: int) -> int:
    if x == 0 or y == 0 or x == w - 1 or y == h - 1:
        return 0xFFF
    return (0xFFF if (x ^ y) & 1 else 0x000) if y >= h - h // 8 else BARS[(x * 8 // w) & 7]


def bars_image(w: int, h: int) -> list[int]:
    return [bars_pixel(x, y, w, h) for y in range(h) for x in range(w)]


def window_image(w: int, h: int, ox: int, oy: int, aw: int, ah: int) -> list[int]:
    return [bars_pixel(x - ox, y - oy, aw, ah) if ox <= x < ox + aw and oy <= y < oy + ah else 0
            for y in range(h) for x in range(w)]


def fnv1a64(px: list[int]) -> int:
    h = 0xCBF29CE484222325
    for p in px:
        h = ((h ^ (p & 0xFF)) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
        h = ((h ^ ((p >> 8) & 0xFF)) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def check_ppm(path: Path, expected: list[int], w: int, h: int) -> None:
    pw, ph, pixels = parse_p6_ppm(path.read_bytes())
    require((pw, ph) == (w, h), (pw, ph, w, h))
    step = max(1, (w * h) // 997)
    for i in list(range(0, w * h, step)) + [w * h - 1]:
        p = expected[i]
        want = bytes((((p >> 8) & 15) * 17, ((p >> 4) & 15) * 17, (p & 15) * 17))
        require(pixels[3 * i : 3 * i + 3] == want, f"PPM mismatch at ({i % w},{i // w})")


def run_probe(build_dir: Path, sock: Path | str, *args: str, timeout: float = 60.0) -> dict:
    return run_json_probe(build_dir / "vzlab-vga-probe", sock, *args, timeout=timeout + 30)


def check_frame(info: dict, *, w: int, h: int, timing_id: int, cpp_q8: int, raw: bool,
                expected: list[int], min_frames: int = 2) -> None:
    want_flag = FLAG_COMPLETE | (FLAG_RAW if raw else FLAG_STANDARD)
    require(info["source"] == SOURCE_LIVE and info["signal"] == SIGNAL_LOCKED and info["have_frame"] is True, info)
    require((info["caps"] & CAP_VGA) != 0 and (info["width"], info["height"], info["rows_valid"]) == (w, h, h), info)
    require(info["timing_id"] == timing_id and info["cpp_q8"] == cpp_q8, info)
    require((info["flags"] & want_flag) == want_flag and (info["flags"] & FLAG_BLACK) == 0, info)
    require(info["frame_seq"] >= min_frames and info["frames_decoded"] >= info["frame_seq"], info)
    require(info["content_fnv1a64"] == fnv1a64(expected), (info, fnv1a64(expected)))


def _stage(d: Path, wrapper: str | None, extra: list[Path] | None = None) -> Path:
    rtl = d / "rtl"
    rtl.mkdir()
    shutil.copy2(FIXTURES / "vga_bars_core.v", rtl / "vga_bars_core.v")
    if wrapper:
        shutil.copy2(FIXTURES / wrapper / f"{wrapper}.v", rtl / f"{wrapper}.v")
    for p in extra or []:
        shutil.copy2(p, rtl / p.name)
    return rtl


def _pl_case(build_dir: Path, wrapper: str, w: int, h: int, tid: int, cpp: int,
             raw: bool = False, exp: list[int] | None = None, t_ms: int = 60000, min_f: int = 2) -> None:
    with tempfile.TemporaryDirectory(prefix=f"vzlab-vga-{wrapper}-") as td:
        d = Path(td)
        res = build_user_rtl(_stage(d, wrapper), d / "build", top=wrapper)
        require(res.has_vga, res)
        expected = exp if exp is not None else bars_image(w, h)
        with LiveSession(build_dir, d, Path(res.so_path), {"VZLAB_VGA_COMMIT": "every-frame"}) as srv:
            ppm = d / "frame.ppm"
            info = run_probe(build_dir, srv.sock, "capture", "--min-frames", str(min_f),
                             "--timeout-ms", str(t_ms), "--ppm", str(ppm), timeout=t_ms / 1000.0)
            check_frame(info, w=w, h=h, timing_id=tid, cpp_q8=cpp, raw=raw, expected=expected, min_frames=min_f)
            check_ppm(ppm, expected, w, h)
    print(f"PASS vga.e2e {wrapper}")


def case_vhdl_xdc_fast320(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-vhdl-") as td:
        d = Path(td)
        vhd = d / "vga_bars.vhd"
        shutil.copy2(FIXTURES / "vga_bars.vhd", vhd)
        res = build_user_rtl(vhd, d / "build", xdc_path=FIXTURES / "zedboard_vga.xdc", vhdl_std="08")
        require(res.has_vga and res.language == "vhdl", res)
        exp = bars_image(320, 240)
        with LiveSession(build_dir, d, Path(res.so_path), {"VZLAB_VGA_COMMIT": "every-frame"}) as srv:
            ppm = d / "frame.ppm"
            info = run_probe(build_dir, srv.sock, "capture", "--min-frames", "2", "--timeout-ms", "60000", "--ppm", str(ppm))
            check_frame(info, w=320, h=240, timing_id=5, cpp_q8=512, raw=False, expected=exp)
            check_ppm(ppm, exp, 320, 240)
    print("PASS vga.e2e-vhdl-xdc-fast320")


def case_no_vga_model(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-novga-") as td:
        with LiveSession(build_dir, Path(td), None, {"VZLAB_VGA_COMMIT": "every-frame"}) as srv:
            out = run_probe(build_dir, srv.sock, "info", "--timeout-ms", "5000", timeout=15)
        info = out["info"]
        require(info["source"] == SOURCE_NO_VGA_PORTS and info["frames_decoded"] == 0 and info["frames_dropped"] == 0
                and (info["caps"] & CAP_VGA) != 0 and out["dup_rejected"] is True, out)
    print("PASS vga.e2e-no-vga-model")


def case_restart_retire(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-restart-") as td:
        d = Path(td)
        res = build_user_rtl(_stage(d, "vga160_div1"), d / "build", top="vga160_div1")
        with LiveSession(build_dir, d, Path(res.so_path), {"VZLAB_VGA_COMMIT": "every-frame"}) as srv:
            out = run_probe(build_dir, srv.sock, "restart-retire", "--timeout-ms", "10000", timeout=30)
            require(out["old_source_before"] == SOURCE_LIVE and out["old_source_after"] == SOURCE_RETIRED
                    and out["new_source"] == SOURCE_LIVE and out["new_generation"] != out["old_generation"], out)
            info = run_probe(build_dir, srv.sock, "capture", "--min-frames", "2", "--timeout-ms", "30000")
            check_frame(info, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=bars_image(160, 120))
    print("PASS vga.e2e-restart-retire")


def case_arm_fast160(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-arm-") as td:
        d = Path(td)
        rtl = _stage(d, None, [FIXTURES / "arm_fast160" / "arm_vga_top.v"])
        fw = d / "arm_vga_fw.c"
        shutil.copy2(FIXTURES / "arm_fast160" / "arm_vga_fw.c", fw)
        with LabLaunchSession(build_dir, d / "run-arm-vga",
                              ["--profile", "bare", "--rtl", str(rtl), "--top", "arm_vga_top", "--firmware", str(fw)],
                              extra_env={"VZLAB_VGA_COMMIT": "every-frame"}) as sess:
            state = sess.wait_active(timeout=90.0)
            sess.wait_pass(timeout=60.0)
            info = run_probe(build_dir, state["socket"], "capture", "--min-frames", "2",
                             "--timeout-ms", "60000", "--no-resume", "--no-pause")
            check_frame(info, w=160, h=120, timing_id=6, cpp_q8=1024, raw=False, expected=bars_image(160, 120))
    print("PASS vga.e2e-arm-fast160")


CASES = {
    "e2e-verilog-fast160": lambda b: _pl_case(b, "vga160_div4", 160, 120, 6, 1024),
    "e2e-verilog-640-div4": lambda b: _pl_case(b, "vga640_div4", 640, 480, 1, 1024, t_ms=150000, min_f=1),
    "e2e-verilog-640-div2": lambda b: _pl_case(b, "vga640_div2", 640, 480, 1, 512, t_ms=100000, min_f=1),
    "e2e-verilog-custom-raw": lambda b: _pl_case(b, "vga_custom", 120, 80, 0, 1024, raw=True, exp=window_image(120, 80, 14, 3, 100, 75)),
    "e2e-vhdl-xdc-fast320": case_vhdl_xdc_fast320,
    "e2e-no-vga-model": case_no_vga_model,
    "e2e-restart-retire": case_restart_retire,
    "e2e-arm-fast160": case_arm_fast160,
}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--case", required=True, choices=sorted(CASES))
    ap.add_argument("--build", type=Path, required=True)
    args = ap.parse_args()
    CASES[args.case](args.build.resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
