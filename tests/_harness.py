"""Shared lightweight test harness for Virtual_ZedBoard_Lab Python test suites."""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import time
from typing import Any, Callable, Sequence

ROOT = Path(__file__).resolve().parent.parent
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

ZED_SW_BALLS = ("F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15")
ZED_LED_BALLS = ("T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14")
ZED_BTN_BALLS = ("P16", "R16", "N15", "R18", "T18")
ZED_VGA_BALLS = {
    "r": ("V20", "U20", "V19", "V18"),
    "g": ("AB22", "AA22", "AB21", "AA21"),
    "b": ("Y21", "Y20", "AB20", "AB19"),
    "hs": "AA19",
    "vs": "Y19",
}
ZED_PMOD_BALLS = {
    "JA": ("Y11", "AA11", "Y10", "AA9", "AB11", "AB10", "AB9", "AA8"),
    "JB": ("W12", "W11", "V10", "W8", "V12", "W10", "V9", "V8"),
    "JC": ("AB7", "AB6", "Y4", "AA4", "R6", "T6", "T4", "U4"),
    "JD": ("V7", "W7", "V5", "V4", "W6", "W5", "U6", "U5"),
}


def require(cond: Any, msg: Any = "assertion failed") -> None:
    if not cond:
        raise AssertionError(msg)


def expect_error(fn: Callable[[], Any], exc_type: type[BaseException], *substrings: str, lower: bool = False) -> BaseException:
    try:
        fn()
    except exc_type as exc:
        text = str(exc).lower() if lower else str(exc)
        for s in substrings:
            needle = s.lower() if lower else s
            require(needle in text, f"expected {s!r} in {exc!r}")
        return exc
    raise AssertionError(f"expected {exc_type.__name__}({substrings!r})")


def wait_for(fn: Callable[[], Any], timeout: float = 30.0, interval: float = 0.05, desc: str = "condition") -> Any:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        val = fn()
        if val:
            return val
        time.sleep(interval)
    raise AssertionError(f"timed out after {timeout}s waiting for {desc}")


def read_json(path: Path) -> dict[str, Any]:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def stop_proc(proc: subprocess.Popen[str], timeout: float = 15.0) -> int:
    if proc.poll() is None:
        proc.send_signal(signal.SIGTERM)
        try:
            proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)
    return proc.returncode


def wait_socket(sock: Path, proc: subprocess.Popen[str], timeout: float = 15.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            out, err = proc.communicate(timeout=2)
            raise AssertionError(f"process exited prematurely ({proc.returncode}):\n{out}\n{err}")
        if sock.exists():
            return
        time.sleep(0.02)
    raise AssertionError(f"timed out waiting for control socket {sock}")


def wrap_display_cmd(cmd: list[str], env: dict[str, str]) -> tuple[list[str], str]:
    if env.get("DISPLAY") or env.get("WAYLAND_DISPLAY") or env.get("SDL_VIDEO_DRIVER"):
        return cmd, "native-display"
    xvfb = shutil.which("xvfb-run")
    if xvfb is not None and shutil.which("xauth") is not None:
        return [xvfb, "-a", *cmd], "xvfb"
    return cmd, "no-display"


def parse_p6_ppm(data: bytes) -> tuple[int, int, bytes]:
    parts = data.split(maxsplit=4)
    require(len(parts) == 5 and parts[0] == b"P6", f"malformed P6 PPM header: {parts[:4]!r}")
    w, h, maxval = int(parts[1]), int(parts[2]), int(parts[3])
    require(maxval == 255, f"expected PPM maxval 255, got {maxval}")
    payload = parts[4]
    require(len(payload) == w * h * 3, f"PPM payload length mismatch: {len(payload)} != {w * h * 3}")
    return w, h, payload


def xdc_bus(port: str, balls: Sequence[str], indices: Sequence[int] | None = None) -> str:
    idxs = range(len(balls)) if indices is None else indices
    return "\n".join(f"set_property PACKAGE_PIN {b} [get_ports {{{port}[{i}]}}]" for b, i in zip(balls, idxs)) + "\n"


def run_json_probe(bin_path: Path, sock: Path | str, *args: str, timeout: float = 60.0) -> dict[str, Any]:
    res = subprocess.run([str(bin_path), str(sock), *args], capture_output=True, text=True, timeout=timeout, check=False)
    require(res.returncode == 0, f"{bin_path.name} {args} failed ({res.returncode}):\n{res.stdout}\n{res.stderr}")
    lines = [ln for ln in res.stdout.splitlines() if ln.strip()]
    return json.loads(lines[-1])


class LiveSession:
    """`vzlabctl serve` in a private runtime directory."""

    def __init__(self, build_dir: Path, runtime_dir: Path, model: Path | None = None,
                 extra_env: dict[str, str] | None = None) -> None:
        self.build_dir = build_dir
        self.sock = runtime_dir / "ctl.sock"
        self.model = model
        self.extra_env = extra_env
        self.proc: subprocess.Popen[str] | None = None

    def __enter__(self) -> LiveSession:
        cmd = [str(self.build_dir / "vzlabctl"), "--socket", str(self.sock)]
        if self.model is not None:
            cmd += ["--model", str(self.model)]
        cmd.append("serve")
        env = {**os.environ, **self.extra_env} if self.extra_env else None
        self.proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)
        try:
            wait_socket(self.sock, self.proc)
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
                    subprocess.run([str(self.build_dir / "vzlabctl"), "--socket", str(self.sock), "stop"],
                                   capture_output=True, text=True, timeout=10, check=False)
                except (subprocess.TimeoutExpired, OSError):
                    pass
                try:
                    self.proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    self.proc.kill()
                    self.proc.wait(timeout=5)
        finally:
            for s in (self.proc.stdout, self.proc.stderr):
                if s:
                    s.close()

    def ctl(self, *args: str, timeout: float = 10.0) -> subprocess.CompletedProcess[str]:
        res = subprocess.run([str(self.build_dir / "vzlabctl"), "--socket", str(self.sock), *args],
                             capture_output=True, text=True, timeout=timeout, check=False)
        require(res.returncode == 0, f"vzlabctl {args} failed:\n{res.stdout}\n{res.stderr}")
        return res

    def probe(self, *args: str, tool: str = "vzlab-user-rtl-probe", timeout: float = 10.0) -> dict[str, Any]:
        return run_json_probe(self.build_dir / tool, self.sock, *args, timeout=timeout)


class LabLaunchSession:
    """`scripts/lab.py --headless --capture` driver with active/PASS polling."""

    def __init__(self, build_dir: Path, out_dir: Path, extra_args: list[str],
                 extra_env: dict[str, str] | None = None) -> None:
        self.build_dir = build_dir
        self.out_dir = out_dir
        self.manifest = out_dir / "session.json"
        self.log_path = out_dir.parent / f"{out_dir.name}-driver.log"
        self.extra_env = extra_env
        self.log_fh: Any = None
        self.proc: subprocess.Popen[str] | None = None
        self.cmd = [sys.executable, str(ROOT / "scripts/lab.py"), "--build", str(build_dir),
                    "--headless", "--capture", "--output", str(out_dir), *extra_args]

    def __enter__(self) -> LabLaunchSession:
        self.log_fh = self.log_path.open("w", encoding="utf-8")
        env = {**os.environ, **self.extra_env} if self.extra_env else None
        self.proc = subprocess.Popen(self.cmd, stdout=self.log_fh, stderr=subprocess.STDOUT, text=True, env=env)
        return self

    def __exit__(self, *_: object) -> None:
        try:
            if self.proc is not None:
                stop_proc(self.proc)
        finally:
            if self.log_fh is not None:
                self.log_fh.close()

    def state(self) -> dict[str, Any]:
        return read_json(self.manifest)

    def _log_tail(self) -> str:
        return self.log_path.read_text(encoding="utf-8", errors="replace")

    def wait_active(self, timeout: float = 45.0) -> dict[str, Any]:
        def _ready() -> dict[str, Any] | None:
            require(self.proc is not None, "not started")
            d = self.state()
            if self.proc.poll() is not None:
                raise AssertionError(f"launcher exited prematurely ({self.proc.returncode}):\n{self._log_tail()}\n{d}")
            return d if d.get("phase") == "active" and d.get("snapshot") else None
        return wait_for(_ready, timeout=timeout, desc="active launcher session")

    def wait_pass(self, timeout: float = 120.0) -> dict[str, Any]:
        def _ready() -> dict[str, Any] | None:
            require(self.proc is not None, "not started")
            d = self.state()
            if d.get("guest_verdict") == "FAIL":
                raise AssertionError(f"guest reported FAIL: {d}")
            if self.proc.poll() is not None and d.get("guest_verdict") != "PASS":
                raise AssertionError(f"launcher exited before PASS ({self.proc.returncode}): {d}\n{self._log_tail()}")
            return d if d.get("guest_verdict") == "PASS" else None
        return wait_for(_ready, timeout=timeout, desc="guest PASS")

    def ctl(self, *args: str) -> str:
        res = subprocess.run([str(self.build_dir / "vzlabctl"), "--socket", self.state()["socket"], *args],
                             capture_output=True, text=True, timeout=10, check=False)
        require(res.returncode == 0, f"vzlabctl {args} failed:\n{res.stdout}\n{res.stderr}")
        return res.stdout


def read_capture_logs(out_dir: Path) -> tuple[str, str]:
    uart = "\n".join(p.read_text(encoding="utf-8") for p in sorted((out_dir / "capture").glob("*/uart.log")))
    bus = "\n".join(p.read_text(encoding="utf-8") for p in sorted((out_dir / "capture").glob("*/bus.log")))
    return uart, bus
