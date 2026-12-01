#!/usr/bin/env python3
"""Phase 7 M4a E2E: user RTL VGA outputs -> worker VgaCapture -> companion SHM -> probe."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.user_rtl import build_user_rtl  # noqa: E402

FIXTURES = Path(__file__).resolve().parent / "fixtures"

SOURCE_NO_VGA_PORTS = 1
SOURCE_LIVE = 2
SOURCE_RETIRED = 3
SIGNAL_LOCKED = 3
FLAG_COMPLETE = 1 << 0
FLAG_STANDARD = 1 << 4
FLAG_RAW = 1 << 5
FLAG_BLACK = 1 << 6
CAP_VGA = 1 << 0

BARS = [0xFFF, 0xFF0, 0x0FF, 0x0F0, 0xF0F, 0xF00, 0x00F, 0x000]


def bars_pixel(x: int, y: int, w: int, h: int) -> int:
    if x == 0 or y == 0 or x == w - 1 or y == h - 1:
        return 0xFFF
    if y >= h - h // 8:
        return 0xFFF if (x ^ y) & 1 else 0x000
    return BARS[(x * 8 // w) & 7]


def bars_image(w: int, h: int) -> list[int]:
    return [bars_pixel(x, y, w, h) for y in range(h) for x in range(w)]


def window_image(w: int, h: int, ox: int, oy: int, aw: int, ah: int) -> list[int]:
    out = []
    for y in range(h):
        for x in range(w):
            inside = ox <= x < ox + aw and oy <= y < oy + ah
            out.append(bars_pixel(x - ox, y - oy, aw, ah) if inside else 0)
    return out


def fnv1a64(px: list[int]) -> int:
    h = 0xCBF29CE484222325
    for p in px:
        for b in (p & 0xFF, (p >> 8) & 0xFF):
            h ^= b
            h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def read_ppm(path: Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    parts = data.split(maxsplit=4)
    assert parts[0] == b"P6", parts[:4]
    w, h, maxval = int(parts[1]), int(parts[2]), int(parts[3])
    assert maxval == 255
    pixels = parts[4]
    assert len(pixels) == w * h * 3, (len(pixels), w, h)
    return w, h, pixels


def check_ppm(path: Path, expected: list[int], w: int, h: int) -> None:
    pw, ph, pixels = read_ppm(path)
    assert (pw, ph) == (w, h), (pw, ph, w, h)
    step = max(1, (w * h) // 997)
    for i in list(range(0, w * h, step)) + [w * h - 1]:
        p = expected[i]
        want = bytes((((p >> 8) & 15) * 17, ((p >> 4) & 15) * 17, (p & 15) * 17))
        got = pixels[3 * i : 3 * i + 3]
        assert got == want, f"PPM pixel ({i % w},{i // w}) got {got.hex()} want {want.hex()}"


def _wait_for_socket(sock: Path, proc: subprocess.Popen[str], timeout: float = 15.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            out, err = proc.communicate(timeout=2)
            raise AssertionError(f"vzlabctl exited prematurely ({proc.returncode}):\n{out}\n{err}")
        if sock.exists():
            return
        time.sleep(0.02)
    raise AssertionError(f"timed out waiting for control socket {sock}")


class Serve:
    """`vzlabctl serve` in a private runtime dir with every-frame VGA commits."""

    def __init__(self, build_dir: Path, runtime: Path, model: Path | None) -> None:
        self.build_dir = build_dir
        self.sock = runtime / "ctl.sock"
        self.model = model
        self.proc: subprocess.Popen[str] | None = None

    def __enter__(self) -> "Serve":
        cmd = [str(self.build_dir / "vzlabctl"), "--socket", str(self.sock)]
        if self.model is not None:
            cmd += ["--model", str(self.model)]
        cmd.append("serve")
        env = dict(os.environ)
        env["VZLAB_VGA_COMMIT"] = "every-frame"
        self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)
        try:
            _wait_for_socket(self.sock, self.proc)
        except BaseException:
            self.__exit__()
            raise
        return self

    def __exit__(self, *_: object) -> None:
        if self.proc is None:
            return
        try:
            if self.proc.poll() is None:
                try:
                    subprocess.run(
                        [str(self.build_dir / "vzlabctl"), "--socket", str(self.sock), "stop"],
                        capture_output=True,
                        text=True,
                        timeout=10,
                        check=False,
                    )
                except (subprocess.TimeoutExpired, OSError):
                    pass
                try:
                    self.proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    self.proc.kill()
                    self.proc.wait(timeout=5)
        finally:
            for stream in (self.proc.stdout, self.proc.stderr):
                if stream:
                    stream.close()

    def probe(self, *args: str, timeout: float = 60.0) -> dict:
        return run_probe(self.build_dir, self.sock, *args, timeout=timeout)


def run_probe(build_dir: Path, sock: Path | str, *args: str, timeout: float = 60.0) -> dict:
    cmd = [str(build_dir / "vzlab-vga-probe"), str(sock), *args]
    t0 = time.monotonic()
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout + 30, check=False)
    dt = time.monotonic() - t0
    assert res.returncode == 0, f"vga probe {args} failed ({res.returncode}) after {dt:.1f}s:\n{res.stdout}\n{res.stderr}"
    lines = [ln for ln in res.stdout.splitlines() if ln.strip()]
    print(f"probe {args[0]} ({dt:.2f}s): {lines[-1]}")
    return json.loads(lines[-1])


def stage(d: Path, wrapper: str | None, extra: list[Path] | None = None) -> Path:
    rtl = d / "rtl"
    rtl.mkdir()
    shutil.copy2(FIXTURES / "vga_bars_core.v", rtl / "vga_bars_core.v")
    if wrapper is not None:
        shutil.copy2(FIXTURES / wrapper / f"{wrapper}.v", rtl / f"{wrapper}.v")
    for p in extra or []:
        shutil.copy2(p, rtl / p.name)
    return rtl


def check_frame(info: dict, *, w: int, h: int, timing_id: int, cpp_q8: int, raw: bool, expected: list[int],
                min_frames: int = 2) -> None:
    assert info["source"] == SOURCE_LIVE, info
    assert info["signal"] == SIGNAL_LOCKED, info
    assert info["have_frame"] is True, info
    assert (info["caps"] & CAP_VGA) != 0, info
    assert (info["width"], info["height"], info["rows_valid"]) == (w, h, h), info
    assert info["timing_id"] == timing_id, info
    assert info["cpp_q8"] == cpp_q8, info
    want_flag = FLAG_RAW if raw else FLAG_STANDARD
    assert info["flags"] & (FLAG_COMPLETE | want_flag) == FLAG_COMPLETE | want_flag, info
    assert info["flags"] & FLAG_BLACK == 0, info
    assert info["frame_seq"] >= min_frames and info["frames_decoded"] >= info["frame_seq"], info
    assert info["content_fnv1a64"] == fnv1a64(expected), (info, fnv1a64(expected))


def pl_capture_case(build_dir: Path, wrapper: str, *, w: int, h: int, timing_id: int, cpp_q8: int,
                    raw: bool = False, expected: list[int] | None = None, timeout_ms: int = 60000,
                    min_frames: int = 2) -> None:
    with tempfile.TemporaryDirectory(prefix=f"vzlab-vga-{wrapper}-") as td:
        d = Path(td)
        rtl = stage(d, wrapper)
        t0 = time.monotonic()
        res = build_user_rtl(rtl, d / "build", top=wrapper)
        print(f"built {wrapper} in {time.monotonic() - t0:.1f}s (has_vga={res.has_vga})")
        assert res.has_vga, res
        exp = expected if expected is not None else bars_image(w, h)
        with Serve(build_dir, d, Path(res.so_path)) as srv:
            ppm = d / "frame.ppm"
            info = srv.probe("capture", "--min-frames", str(min_frames), "--timeout-ms", str(timeout_ms), "--ppm",
                             str(ppm), timeout=timeout_ms / 1000.0)
            check_frame(info, w=w, h=h, timing_id=timing_id, cpp_q8=cpp_q8, raw=raw, expected=exp,
                        min_frames=min_frames)
            check_ppm(ppm, exp, w, h)
    print(f"PASS vga.e2e {wrapper}")


def case_verilog_fast160(build_dir: Path) -> None:
    pl_capture_case(build_dir, "vga160_div4", w=160, h=120, timing_id=6, cpp_q8=1024)


def case_verilog_640_div4(build_dir: Path) -> None:
    # One complete post-lock frame keeps the slow (Debug/UBSan) profile well inside the CTest timeout.
    pl_capture_case(build_dir, "vga640_div4", w=640, h=480, timing_id=1, cpp_q8=1024, timeout_ms=150000,
                    min_frames=1)


def case_verilog_640_div2(build_dir: Path) -> None:
    pl_capture_case(build_dir, "vga640_div2", w=640, h=480, timing_id=1, cpp_q8=512, timeout_ms=100000,
                    min_frames=1)


def case_verilog_custom_raw(build_dir: Path) -> None:
    pl_capture_case(build_dir, "vga_custom", w=120, h=80, timing_id=0, cpp_q8=1024, raw=True,
                    expected=window_image(120, 80, 14, 3, 100, 75))


def case_vhdl_xdc_fast320(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-vhdl-") as td:
        d = Path(td)
        vhd = d / "vga_bars.vhd"
        shutil.copy2(FIXTURES / "vga_bars.vhd", vhd)
        res = build_user_rtl(vhd, d / "build", xdc_path=FIXTURES / "zedboard_vga.xdc", vhdl_std="08")
        assert res.has_vga and res.language == "vhdl", res
        exp = bars_image(320, 240)
        with Serve(build_dir, d, Path(res.so_path)) as srv:
            ppm = d / "frame.ppm"
            info = srv.probe("capture", "--min-frames", "2", "--timeout-ms", "60000", "--ppm", str(ppm))
            check_frame(info, w=320, h=240, timing_id=5, cpp_q8=512, raw=False, expected=exp)
            check_ppm(ppm, exp, 320, 240)
    print("PASS vga.e2e-vhdl-xdc-fast320")


def case_no_vga_model(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-novga-") as td:
        d = Path(td)
        with Serve(build_dir, d, None) as srv:
            out = srv.probe("info", "--timeout-ms", "5000", timeout=15)
        info = out["info"]
        assert info["source"] == SOURCE_NO_VGA_PORTS, out
        assert info["frames_decoded"] == 0 and info["frames_dropped"] == 0, out
        assert (info["caps"] & CAP_VGA) != 0, out
        assert out["dup_rejected"] is True, out
    print("PASS vga.e2e-no-vga-model")


def case_restart_retire(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-restart-") as td:
        d = Path(td)
        rtl = stage(d, "vga160_div1")
        res = build_user_rtl(rtl, d / "build", top="vga160_div1")
        with Serve(build_dir, d, Path(res.so_path)) as srv:
            out = srv.probe("restart-retire", "--timeout-ms", "10000", timeout=30)
            assert out["old_source_before"] == SOURCE_LIVE, out
            assert out["old_source_after"] == SOURCE_RETIRED, out
            assert out["new_source"] == SOURCE_LIVE, out
            assert out["new_generation"] != out["old_generation"], out
            # The restarted worker still decodes.
            info = srv.probe("capture", "--min-frames", "2", "--timeout-ms", "30000")
            check_frame(info, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=bars_image(160, 120))
    print("PASS vga.e2e-restart-retire")


def case_arm_fast160(build_dir: Path) -> None:
    import importlib.util

    spec = importlib.util.spec_from_file_location(
        "vzlab_user_firmware_tests", ROOT / "tests" / "user_firmware" / "test_user_firmware.py"
    )
    assert spec is not None and spec.loader is not None
    fw_tests = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(fw_tests)
    LabLaunchSession = fw_tests.LabLaunchSession

    with tempfile.TemporaryDirectory(prefix="vzlab-vga-arm-") as td:
        d = Path(td)
        rtl = stage(d, None, [FIXTURES / "arm_fast160" / "arm_vga_top.v"])
        fw = d / "arm_vga_fw.c"
        shutil.copy2(FIXTURES / "arm_fast160" / "arm_vga_fw.c", fw)
        out = d / "run-arm-vga"
        old = os.environ.get("VZLAB_VGA_COMMIT")
        os.environ["VZLAB_VGA_COMMIT"] = "every-frame"
        try:
            with LabLaunchSession(
                build_dir,
                out,
                ["--profile", "bare", "--rtl", str(rtl), "--top", "arm_vga_top", "--firmware", str(fw)],
            ) as sess:
                state = sess.wait_active(timeout=90.0)
                sess.wait_pass(timeout=60.0)
                info = run_probe(build_dir, state["socket"], "capture", "--min-frames", "2", "--timeout-ms",
                                 "60000", "--no-resume", "--no-pause")
                check_frame(info, w=160, h=120, timing_id=6, cpp_q8=1024, raw=False, expected=bars_image(160, 120))
        finally:
            if old is None:
                os.environ.pop("VZLAB_VGA_COMMIT", None)
            else:
                os.environ["VZLAB_VGA_COMMIT"] = old
    print("PASS vga.e2e-arm-fast160")


CASES = {
    "e2e-verilog-fast160": case_verilog_fast160,
    "e2e-verilog-640-div4": case_verilog_640_div4,
    "e2e-verilog-640-div2": case_verilog_640_div2,
    "e2e-verilog-custom-raw": case_verilog_custom_raw,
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
