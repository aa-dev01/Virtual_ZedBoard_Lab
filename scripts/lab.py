#!/usr/bin/env python3
"""Launch one owned Virtual ZedBoard session; no simulator/kernel calls here."""
from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import secrets
import select
import selectors
import shlex
import shutil
import signal
import socket
import stat
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(ROOT / "tools"))
from _build_common import write_atomic  # noqa: E402

PROFILES = ("pl", "bare", "linux", "dma", "smp", "spi", "i2c", "gem")
LIMIT = 1048576
NOTICE = b"\nLAUNCH_LOG_TRUNCATED byte_limit=1048576; last4096 bytes remain in session.json\n"


class Failure(RuntimeError):
    pass


class Cancelled(Failure):
    pass


def prctl(option: int, value: int) -> None:
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(option, value, 0, 0, 0):
        raise Failure(f"Linux process ownership prctl {option} failed: {os.strerror(ctypes.get_errno())}")


def owned_exec(parent: int, command: list[str]) -> None:
    prctl(1, signal.SIGTERM)
    if os.getppid() != parent:
        raise Failure("launcher died before owned exec")
    signal.signal(signal.SIGPIPE, signal.SIG_IGN)
    os.execvp(command[0], command)


def atomic_json(path: Path | str, data: object) -> None:
    write_atomic(path, json.dumps(data, indent=2) + "\n", mode=0o600)


def tail(path: Path | str, size: int = 4096) -> str:
    try:
        with Path(path).open("rb") as f:
            f.seek(0, 2)
            f.seek(max(0, f.tell() - size))
            return f.read(size).decode(errors="backslashreplace")
    except OSError:
        return ""


def process_start(pid: int) -> str | None:
    try:
        return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[19]
    except (OSError, IndexError):
        return None


class Log:
    def __init__(self, path: Path | str) -> None:
        self.path, self.file = Path(path), Path(path).open("wb")
        self.size, self.truncated, self.last = 0, False, b""

    def write(self, data: bytes) -> None:
        self.last = (self.last + data)[-4096:]
        if self.truncated:
            return
        chunk = NOTICE if self.size + len(data) > LIMIT - len(NOTICE) else data
        self.truncated = chunk is NOTICE
        self.file.write(chunk)
        self.size += len(chunk)
        self.file.flush()

    def close(self) -> None:
        if not self.file.closed:
            self.file.close()


def pidfd_open(pid: int) -> int:
    if hasattr(os, "pidfd_open"):
        return os.pidfd_open(pid)
    libc = ctypes.CDLL(None, use_errno=True)
    try:
        fn = libc.pidfd_open
    except AttributeError as e:
        raise Failure("pidfd_open requires a capable Linux libc/kernel") from e
    fn.argtypes, fn.restype = [ctypes.c_int, ctypes.c_uint], ctypes.c_int
    if (fd := fn(pid, 0)) < 0:
        raise OSError(ctypes.get_errno(), os.strerror(ctypes.get_errno()))
    return fd


def reap_group(pgid: int, deadline: float) -> None:
    while time.monotonic() < deadline:
        try:
            if not os.waitpid(-pgid, os.WNOHANG)[0]:
                time.sleep(0.01)
        except ChildProcessError:
            return
    raise Failure("owned descendant reaping deadline; cleanup incomplete")


class Owned:
    def __init__(self, role: str, command: list, env: dict[str, str]) -> None:
        self.role, self.command = role, [str(c) for c in command]
        self.process = subprocess.Popen(
            [sys.executable, str(Path(__file__).resolve()), "_exec", str(os.getpid()), *self.command],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            env=env, start_new_session=True,
        )
        self.pid, self.reaped, self.pidfd = self.process.pid, False, None
        try:
            self.pidfd = pidfd_open(self.pid)
        except Exception:
            try: os.killpg(self.pid, signal.SIGKILL)
            except ProcessLookupError: pass
            self.process.wait(timeout=2)
            self.reaped = True
            if self.process.stdout:
                self.process.stdout.close()
            reap_group(self.pid, time.monotonic() + 2)
            raise

    def exited(self) -> bool:
        return (self.process.poll() is not None) if self.pidfd is None else bool(select.select([self.pidfd], [], [], 0)[0])

    def group_signal(self, sig: int) -> None:
        if self.reaped:
            raise Failure("refusing signal after owned group anchor reaped")
        try: os.killpg(self.pid, sig)
        except ProcessLookupError: pass

    def close(self) -> None:
        if self.pidfd is not None:
            fd, self.pidfd = self.pidfd, None
            os.close(fd)


def capture(command: list, timeout: float = 3, pump=None, check=None, limit: int = 65536) -> tuple[int, str]:
    """Bound output/time; don't reap group anchor until all signalling is finished."""
    argv = [str(c) for c in command]
    p = subprocess.Popen(
        [sys.executable, str(Path(__file__).resolve()), "_exec", str(os.getpid()), *argv],
        stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True,
    )
    if p.stdout is None:
        raise Failure("capture stdout pipe unavailable")
    fd, data, end = p.stdout.fileno(), bytearray(), time.monotonic() + timeout
    os.set_blocking(fd, False)

    def _append(chunk: bytes) -> None:
        if len(data) + len(chunk) > limit:
            raise Failure("command output capacity exceeded")
        data.extend(chunk)

    try:
        while True:
            if pump: pump(0)
            if check: check()
            if time.monotonic() > end:
                raise Failure("command deadline (outcome may be pending; not replayed): " + shlex.join(argv))
            if select.select([fd], [], [], 0.02)[0]:
                _append(os.read(fd, 8192))
            if os.waitid(os.P_PID, p.pid, os.WEXITED | os.WNOHANG | os.WNOWAIT):
                while True:
                    try:
                        chunk = os.read(fd, 8192)
                    except BlockingIOError:
                        break
                    if not chunk:
                        break
                    _append(chunk)
                break
    finally:
        try: os.killpg(p.pid, signal.SIGKILL)
        except ProcessLookupError: pass
        rc = p.wait(timeout=2)
        p.stdout.close()
        reap_group(p.pid, time.monotonic() + 2)
    return rc, data.decode(errors="backslashreplace")


def display_environment() -> dict:
    keys = ("DISPLAY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "SDL_VIDEO_DRIVER",
            "LIBGL_ALWAYS_SOFTWARE", "GALLIUM_DRIVER", "WSL_DISTRO_NAME", "WSL2_GUI_APPS_ENABLED")
    relevant = [
        x for x in tail("/mnt/wslg/weston.log", 65536).splitlines()
        if re.search(r"use_gfxredir|enable_copy_warning_title|rdp_allocate_shared_memory|Failed to open.*shared_memory", x)
    ][-30:]
    return {
        "platform": platform.platform(), "wsl": "microsoft" in platform.release().lower(),
        "environment": {k: os.environ[k] for k in keys if k in os.environ},
        "visibility": "unconfirmed", "wslg_versions": tail("/mnt/wslg/versions.txt"),
        "weston_relevant_lines": relevant,
        "shared_allocation_failure_observed": any("Failed" in x and "shared_memory" in x for x in relevant),
        "note": "Warning-title enabled is not evidence of an allocation failure. COPY MODE concerns WSLg transport; changing the GL renderer is not a guaranteed fix. No global changes made.",
    }


def gui_env(args, nvidia_present: bool | None = None) -> dict[str, str]:
    env = os.environ.copy()
    if args.backend != "auto":
        env["SDL_VIDEO_DRIVER"] = args.backend
    if args.software:
        env.update(LIBGL_ALWAYS_SOFTWARE="1", GALLIUM_DRIVER="llvmpipe")
        return env
    gpu = getattr(args, "gpu", "auto")
    if not getattr(args, "headless", False) and not getattr(args, "legacy_2d", False):
        if nvidia_present is None:
            nvidia_present = Path("/dev/nvidia0").exists()
        if (gpu == "nvidia" or (gpu == "auto" and nvidia_present)) and "__NV_PRIME_RENDER_OFFLOAD" not in env and "__GLX_VENDOR_LIBRARY_NAME" not in env:
            env.update(__NV_PRIME_RENDER_OFFLOAD="1", __GLX_VENDOR_LIBRARY_NAME="nvidia")
    return env


def resolve_pacing(args) -> str:
    if (pacing := getattr(args, "pacing", "auto")) in ("realtime", "max"):
        return pacing
    return "realtime" if (not getattr(args, "headless", False) and getattr(args, "profile", "pl") == "pl" and not getattr(args, "legacy_2d", False)) else "max"


def supervisor_env(args) -> dict[str, str]:
    env = os.environ.copy()
    if getattr(args, "init_zero", False):
        env["VZLAB_INIT_MODE"] = "0"
    env["VZLAB_PL_PACING"] = resolve_pacing(args)
    return env


def check_display(args) -> None:
    env = gui_env(args)
    driver = env.get("SDL_VIDEO_DRIVER", "auto")
    if driver == "x11" and not env.get("DISPLAY"):
        raise Failure("X11 needs DISPLAY. Launch from a graphical login/WSLg shell; see docs/DESKTOP_DIAGNOSTICS.md")
    if driver == "wayland":
        name, runtime = env.get("WAYLAND_DISPLAY"), env.get("XDG_RUNTIME_DIR")
        if not name or (not os.path.isabs(name) and not runtime):
            raise Failure("Wayland needs WAYLAND_DISPLAY and XDG_RUNTIME_DIR from the graphical login")
        path = Path(name) if os.path.isabs(name) else Path(runtime) / name  # type: ignore[arg-type]
        if not path.exists() or not stat.S_ISSOCK(path.stat().st_mode):
            raise Failure(f"Wayland socket missing: {path}; use an actual graphical session or explicit --backend x11")
    if driver == "auto" and not (env.get("DISPLAY") or env.get("WAYLAND_DISPLAY")):
        raise Failure("No display environment. Use --headless or launch inside a desktop session; doctor reports details")


def nearby_xdc(rtl: Path) -> Path | None:
    root = rtl if rtl.is_dir() else rtl.parent
    try:
        found = sorted(p for p in root.iterdir() if p.suffix.lower() == ".xdc" and p.is_file())
    except OSError:
        return None
    return found[0] if len(found) == 1 else None


def project_args(args) -> list[str]:
    keep: list[str] = []
    for name in ("top", "xdc", "vhdl_std"):
        if (val := getattr(args, name, None)):
            keep.extend(["--" + name.replace("_", "-"), str(Path(val).resolve()) if name == "xdc" else str(val)])
    for name in ("backend", "gpu", "pacing"):
        if (val := getattr(args, name, "auto")) != "auto":
            keep.extend(["--" + name, val])
    for name in ("software", "init_zero", "paused"):
        if getattr(args, name, False):
            keep.append("--" + name.replace("_", "-"))
    return ["--project", str(Path(args.rtl or args.xpr).resolve()), *(x for item in keep for x in ("--project-arg", item))]


def select_bench(info: dict, legacy_2d: bool = False) -> tuple[str, str]:
    key, target, label = ("bench", "vzlab-bench", "Legacy 2D") if legacy_2d else ("bench3d", "vzlab-bench-3d", "3D")
    if not info.get(key):
        raise Failure(f"{label} bench not built; configure VZLAB_BENCH=ON with pinned desktop dependencies, or use --headless")
    return info[key], target


def preflight(build: Path, profile: str, headless: bool = False, backend: str = "auto", software: bool = False, legacy_2d: bool = False) -> dict:
    build = Path(build).resolve()
    ctl = build / "vzlabctl"
    if not ctl.is_file() or not os.access(ctl, os.X_OK):
        raise Failure(f"Missing executable {ctl}; explicitly configure/build this directory first")
    rc, text = capture([ctl, "--launch-info"])
    try:
        info = json.loads(text)
    except ValueError as e:
        raise Failure(f"Controller launch metadata unavailable; reconfigure/build current source in {build}\n{text[-1024:]}") from e
    if rc or info.get("schema") != 1 or Path(info.get("build", "")).resolve() != build or Path(info.get("source", "")).resolve() != ROOT:
        raise Failure("Build/source identity mismatch; select the correct --build or reconfigure this checkout")
    if profile not in info.get("profiles", {}):
        raise Failure(f"Profile {profile} not built. Enable its optional target explicitly; available: {', '.join(info.get('profiles', {}))}")

    files = [*info["profiles"][profile]["files"], dict(path=str(ctl), kind="executable")]
    bench_target: str | None = None
    if not headless:
        bench_path, bench_target = select_bench(info, legacy_2d)
        files.append(dict(path=bench_path, kind="executable"))
        check_display(argparse.Namespace(backend=backend, software=software))
        info.update(selected_bench=bench_path, selected_bench_target=bench_target)

    for item in files:
        path = Path(item["path"])
        if not path.is_file() or not os.access(path, os.R_OK):
            raise Failure(f"Missing runtime {item['kind']}: {path}; build the selected target/bootstrap its pinned dependencies")
        if item["kind"] == "executable" and not os.access(path, os.X_OK):
            raise Failure(f"Runtime executable is not executable: {path}")
        if item["kind"] in ("executable", "library"):
            rc, output = capture(["ldd", path])
            if "not found" in output or rc:
                raise Failure(f"Runtime dependency check failed for {path}\n{output[-2048:]}")

    for target in ["vzlabctl", "vzlab-plsim", *([] if headless or bench_target is None else [bench_target])]:
        record = build / "phase1c_receipts" / target / "record.json"
        try:
            data = json.loads(record.read_text())
            actual = hashlib.sha256((build / target).read_bytes()).hexdigest()
        except (OSError, ValueError) as e:
            raise Failure(f"Missing build receipt: {record}; complete the build") from e
        if data.get("artifact_sha256") != actual:
            raise Failure(f"Stale/modified binary: {target}; reconfigure/build instead of mixing artifacts")

    info["checked_files"] = files
    info["artifact_sha256"] = {str(Path(i["path"])): hashlib.sha256(Path(i["path"]).read_bytes()).hexdigest() for i in files}
    return info


def parse_status(text: str) -> dict | None:
    hdr = re.search(r"^generation=(\d+).*?status=(-?\d+).*?boundary=(\d+)", text, re.M)
    snap = re.search(r"^snapshot state=(\d+) time_ps=(\d+).*?pid=(\d+).*?mode=(\d+).*?cpus=(\d+).*?qemu_pid=(\d+)", text, re.M)
    if not hdr or not snap:
        return None
    g, reply, b = map(int, hdr.groups())
    state, phys, worker, mode, cpus, qemu = map(int, snap.groups())
    u, d = re.search(r"^uart availability=(\d+) epoch=(\d+) endpoint=(\S*)", text, re.M), re.search(r"^diagnostic: (.*)", text, re.M)
    return dict(generation=g, reply_status=reply, boundary=b, state=state, time_ps=phys, worker_pid=worker,
                qemu_pid=qemu, mode=mode, cpus=cpus, uart_endpoint=u[3] if u else "", diagnostic=d[1] if d else "")


class Run:
    def __init__(self, args) -> None:
        self.cancel, self.selector, self.runtime, self.log = 0, None, None, None
        self.original_handlers = {sig: signal.signal(sig, lambda n, _: setattr(self, "cancel", n)) for sig in (signal.SIGINT, signal.SIGTERM)}
        try:
            self.setup(args)
        except BaseException:
            for obj in (self.log, self.selector):
                if obj is not None:
                    try: obj.close()
                    except OSError: pass
            if self.runtime is not None and self.runtime.exists():
                shutil.rmtree(self.runtime, ignore_errors=True)
            for sig, h in self.original_handlers.items():
                signal.signal(sig, h)
            raise

    def setup(self, args) -> None:
        self.args, self.build = args, args.build.resolve()
        self.children: list[Owned] = []
        self.logs: dict[str, Log] = {}
        self.selector = selectors.DefaultSelector()
        self.info = self.last_status = self.last_gui = None
        self.cleanup_errors: list[str] = []
        self.diagnostic_errors: list[str] = []
        self.commands: list[dict] = []

        parent = self.build / "lab-sessions"
        parent.mkdir(parents=True, exist_ok=True)
        self.out = args.output.resolve() if args.output else parent / f"{time.strftime('%Y%m%d-%H%M%S')}-{secrets.token_hex(4)}"
        self.out.mkdir(mode=0o700, parents=True, exist_ok=False)
        self.runtime = Path(tempfile.mkdtemp(prefix="vzlab-launch-"))
        self.socket, self.manifest, self.report = self.runtime / "control", self.out / "session.json", self.runtime / "window.json"
        self.log = Log(self.out / "launcher.log")
        self.data: dict = dict(
            command_count=0, commands_dropped=0, guest_failures=[], schema=1, run_id=secrets.token_hex(6),
            profile=args.profile, build=str(self.build), launcher_pid=os.getpid(), launcher_start=process_start(os.getpid()),
            runtime=str(self.runtime), socket=str(self.socket), phase="preflight", visibility="unconfirmed",
            commands=self.commands, children={}, cleanup={},
        )
        atomic_json(self.out / "display.json", display_environment())
        self.save()

    def record_command(self, record: dict) -> None:
        self.commands.append(record)
        self.data["command_count"] += 1
        if len(self.commands) > 128:
            self.data["commands_dropped"] += len(self.commands) - 128
            del self.commands[:-128]

    def emit(self, message: str) -> None:
        print(message, flush=True)
        if self.log is not None:
            self.log.write((message + "\n").encode())

    def save(self) -> None:
        atomic_json(self.manifest, self.data)

    def check(self) -> None:
        if self.cancel:
            raise Cancelled(f"user cancellation signal {self.cancel}")

    def pump(self, timeout: float = 0.02) -> None:
        if self.selector is None:
            return
        for key, _ in self.selector.select(timeout):
            child, log = key.data
            try:
                data = os.read(key.fd, 8192)
            except BlockingIOError:
                continue
            if data:
                log.write(data)
            else:
                self.selector.unregister(key.fd)
                child.process.stdout.close()

    def spawn(self, role: str, command: list, env: dict[str, str] | None = None) -> Owned:
        child = Owned(role, command, env or os.environ.copy())
        self.children.append(child)
        self.data["children"][role] = dict(pid=child.pid, pgid=child.pid)
        self.record_command(dict(role=role, argv=[str(c) for c in command]))
        self.logs[role] = log = Log(self.out / f"{role}.log")
        if child.process.stdout is not None and self.selector is not None:
            os.set_blocking(child.process.stdout.fileno(), False)
            self.selector.register(child.process.stdout, selectors.EVENT_READ, (child, log))
        self.save()
        return child

    def command(self, name: str, cleanup: bool = False) -> tuple[int, str]:
        cmd = [self.build / "vzlabctl", "--socket", self.socket, name]
        self.record_command(dict(role="control", argv=[str(c) for c in cmd]))
        return capture(cmd, self.args.control_timeout, self.pump, None if cleanup else self.check)

    def status(self) -> tuple[int, str, dict | None]:
        rc, text = self.command("status")
        if (val := parse_status(text)):
            self.last_status = self.data["snapshot"] = val
        return rc, text, val

    def wait_gui(self, child: Owned) -> None:
        end = time.monotonic() + self.args.frame_timeout
        while time.monotonic() < end:
            self.check(); self.pump()
            if child.exited():
                raise Failure("GUI exited before first frame; " + self.logs["gui"].last.decode(errors="backslashreplace"))
            try:
                rep = json.loads(self.report.read_text())
            except (OSError, ValueError):
                continue
            if rep.get("schema") == 1 and rep.get("pid") == child.pid and rep.get("frames", 0) > 0 and rep.get("phase") in ("first-frame", "visible-confirmed"):
                self.last_gui = self.data["gui"] = rep
                atomic_json(self.out / "window.json", rep)
                self.save()
                return
        raise Failure("GUI first-frame deadline. Process/GL startup is not proof of a rendered or visible window. See gui.log and docs/DESKTOP_DIAGNOSTICS.md")

    def _prepare_user_artifacts(self):
        rtl_res = fw_res = app_res = boot_elf = None
        if any(getattr(self.args, k, None) for k in ("rtl", "xpr", "firmware", "linux_app")) and str(ROOT) not in sys.path:
            sys.path.insert(0, str(ROOT))
        rebuild = getattr(self.args, "rebuild", False)
        if getattr(self.args, "rtl", None) or getattr(self.args, "xpr", None):
            from tools.user_rtl import UserRtlError, build_user_rtl, build_vivado_rtl
            mode = "pl" if self.args.profile == "pl" else "arm"
            try:
                rtl_res = (build_vivado_rtl if getattr(self.args, "xpr", None) else build_user_rtl)(
                    self.args.rtl or self.args.xpr, self.build, top=getattr(self.args, "top", None),
                    xdc_path=getattr(self.args, "xdc", None), vhdl_std=getattr(self.args, "vhdl_std", None),
                    mode=mode, rebuild=rebuild, cancel_check=self.check,
                )
            except UserRtlError as e:
                raise Failure(str(e)) from e
            self.data["user_rtl"] = rtl_res.to_manifest_dict()
            if rtl_res.binding_report:
                self.emit(rtl_res.binding_report)
            self.emit(f"Custom RTL ({mode}) {'cached' if rtl_res.cache_hit else 'compiled'}: top={rtl_res.top_module} cache={rtl_res.cache_key[:12]} bindings={len(rtl_res.bindings)}")
            self.save(); self.check()
        if getattr(self.args, "firmware", None):
            from tools.user_firmware import UserFirmwareError, prepare_bare_firmware
            try:
                fw_res = prepare_bare_firmware(self.args.firmware, self.build, rebuild=rebuild, stop_event=self.check)
            except UserFirmwareError as e:
                raise Failure(str(e)) from e
            self.data["user_firmware"] = fw_res.to_manifest_dict()
            self.emit(f"Bare-metal firmware {'cached' if fw_res.cache_hit else 'prepared'}: kind={fw_res.source_kind} cache={fw_res.cache_key[:12]}")
            self.save(); self.check()
        if getattr(self.args, "linux_app", None):
            from tools.user_firmware import UserFirmwareError, prepare_linux_app
            try:
                app_res = prepare_linux_app(self.args.linux_app, self.build, custom_rtl=rtl_res is not None, rebuild=rebuild, stop_event=self.check)
            except UserFirmwareError as e:
                raise Failure(str(e)) from e
            self.data["user_linux_app"] = app_res.to_manifest_dict()
            self.emit(f"Linux app overlay {'cached' if app_res.cache_hit else 'built'}: kind={app_res.app_kind} cache={app_res.cache_key[:12]}")
            self.save(); self.check()
        elif self.args.profile == "linux" and rtl_res is not None:
            from tools.user_firmware import UserFirmwareError, prepare_linux_custom_pl_boot
            try:
                boot_elf = prepare_linux_custom_pl_boot(self.build, rebuild=rebuild, stop_event=self.check)
            except UserFirmwareError as e:
                raise Failure(str(e)) from e
            self.data["user_linux_boot"] = str(boot_elf)
            self.emit(f"Linux custom-PL boot shim ready: {boot_elf.name}")
            self.save(); self.check()
        return rtl_res, fw_res, app_res, boot_elf

    def run(self) -> int:
        result, reason = 0, "normal close"
        try:
            self.check()
            self.emit(f"Virtual ZedBoard Lab / {self.args.profile} / build {self.build}")
            self.emit(f"Session report: {self.manifest}")
            self.info = preflight(self.build, self.args.profile, self.args.headless, self.args.backend, self.args.software, getattr(self.args, "legacy_2d", False))
            atomic_json(self.out / "launch-info.json", self.info)
            self.check()

            rtl_res, fw_res, app_res, boot_elf = self._prepare_user_artifacts()
            pacing = resolve_pacing(self.args)
            self.data["pl_pacing"] = pacing
            if getattr(self.args, "init_zero", False):
                self.data["init_zero"] = True

            gui: Owned | None = None
            if not self.args.headless:
                self.data["phase"] = "gui-starting"
                self.save()
                gui_cmd: list = [self.info["selected_bench"], "--socket", self.socket, "--launch-report", self.report,
                                 "--profile-label", f"{self.args.profile} / {self.data['run_id']}"]
                if not getattr(self.args, "legacy_2d", False):
                    gui_cmd += ["--pacing", pacing]
                    if rtl_res is not None:
                        if rtl_res.pmod_ssd_hint:
                            ssd = rtl_res.pmod_ssd_hint.split(":", 1)[-1]
                            gui_cmd += ["--pmod-ssd", ssd]
                            self.data["pmod_ssd"] = ssd
                        if rtl_res.has_vga:
                            gui_cmd += ["--vga-monitor"]
                            self.data["vga_monitor"] = True
                            self.emit("Custom RTL drives VGA (J10): Live VGA Monitor opened")
                        if (tsv := getattr(rtl_res, "bindings_tsv_path", None)) is not None and Path(tsv).is_file():
                            gui_cmd += ["--rtl-bindings", str(tsv)]
                        if self.args.profile == "pl":
                            gui_cmd += project_args(self.args)
                gui = self.spawn("gui", gui_cmd, gui_env(self.args))
                self.wait_gui(gui)
                self.emit("First frame rendered; desktop visibility UNCONFIRMED. If visible, press F2 (3D bench: the Verify window visibility: F2 chip; legacy 2D bench: Window visible / F2). COPY MODE is a WSLg transport diagnostic, not a GPU success check.")

            sup_args: list = [self.build / "vzlabctl", "--socket", self.socket, *self.info["profiles"][self.args.profile]["args"]]
            if self.args.profile != "pl": sup_args.append("--uart-pty")
            if self.args.capture: sup_args += ["--arm-evidence", self.out / "capture"]
            if rtl_res is not None: sup_args += ["--model", str(rtl_res.so_path)]
            if fw_res is not None: sup_args += ["--firmware", str(fw_res.elf_path)]
            if app_res is not None:
                sup_args += ["--initramfs", str(app_res.initramfs_path), "--guest-dtb", str(app_res.dtb_path)]
                if app_res.boot_elf_path is not None: sup_args += ["--firmware", str(app_res.boot_elf_path)]
            elif boot_elf is not None:
                sup_args += ["--firmware", str(boot_elf)]
            sup_args.append("serve")

            self.data["phase"] = "supervisor-starting"
            self.save()
            sup = self.spawn("supervisor", sup_args, supervisor_env(self.args))
            end = time.monotonic() + self.args.startup_timeout
            while True:
                self.check(); self.pump()
                if sup.exited(): raise Failure("Supervisor exited during startup; " + self.logs["supervisor"].last.decode(errors="backslashreplace"))
                if gui and gui.exited(): raise Failure("GUI exited during supervisor startup")
                rc, text, snap = self.status()
                if snap and snap["boundary"] and snap["state"] in (1, 2): break
                if snap and snap["state"] in (3, 4): raise Failure("Worker startup failed: " + snap["diagnostic"])
                if time.monotonic() > end: raise Failure("Supervisor/settled-snapshot startup deadline; " + text[-2048:])
                self.pump(0.03)

            if not self.args.paused:
                rc, text = self.command("resume")
                if rc: raise Failure("Resume not confirmed (not replayed): " + text[-2048:])
                self.data["initial_resume_outcome"] = text[-4096:]

            self.data["phase"] = "active"
            self.save()
            self.emit("Owned session connected. Closing this window or Ctrl+C stops only this run.")
            self.emit("Inspect: " + shlex.join([sys.executable, str(Path(__file__).resolve()), "status", str(self.manifest)]))
            self.emit("Control: " + shlex.join([str(self.build / "vzlabctl"), "--socket", str(self.socket)]) + " status|pause|resume|restart|shutdown")

            started = good = frame_progress = time.monotonic()
            next_status, identity, visible, verdict, last_frame, stalled = 0.0, None, False, "", None, False
            while True:
                self.check(); self.pump(0.05)
                if sup.exited():
                    raise Failure("Supervisor exited; owned peers will be terminated/reaped. " + self.logs["supervisor"].last.decode(errors="backslashreplace"))
                if gui and gui.exited():
                    st = os.waitid(os.P_PID, gui.pid, os.WEXITED | os.WNOWAIT | os.WNOHANG)
                    if st and st.si_status:
                        raise Failure("GUI failed: " + self.logs["gui"].last.decode(errors="backslashreplace"))
                    break
                finished = bool(self.args.duration and time.monotonic() - started >= self.args.duration)
                if finished and gui:
                    reason = "requested duration completed"
                    break
                if not finished and time.monotonic() < next_status:
                    continue
                next_status = time.monotonic() + 1.0
                rc, text, snap = self.status()
                if self.args.duration and self.args.headless:
                    if snap and snap["state"] in (3, 4):
                        raise Failure(("FAULTED" if snap["state"] == 3 else "SESSION LOST") + ": " + snap["diagnostic"])
                    if finished and (rc or not snap or snap["reply_status"] or not snap["boundary"] or snap["state"] not in (1, 2)):
                        raise Failure("Final control status unavailable: " + text[-2048:])
                if not snap:
                    if time.monotonic() - good > 8:
                        raise Failure("Control status unavailable; no pending command replayed. " + text[-2048:])
                    continue
                good = time.monotonic()
                new_id = (snap["generation"], snap["state"], snap["uart_endpoint"])
                if new_id != identity:
                    sname = {1: "paused", 2: "running", 3: "FAULTED", 4: "SESSION LOST / stopped"}[snap["state"]]
                    self.emit(f"Generation {snap['generation']} / {sname} / CPUs {snap['cpus']}")
                    if snap["state"] in (3, 4):
                        self.emit(snap["diagnostic"] + "; use F9 or the printed control command restart, then explicitly resume the fresh paused session. Pending actions are not replayed.")
                    if snap["uart_endpoint"]:
                        self.emit("UART (one reader, raw; fresh endpoint after restart): picocom --flow n --baud 115200 " + shlex.quote(snap["uart_endpoint"]))
                    identity = new_id
                    self.save()
                cur = ("FAIL" if any(x in snap["diagnostic"] for x in ("VZLAB FAIL", "Kernel panic", "Oops:"))
                       else "PASS" if "VZLAB PASS" in snap["diagnostic"] else "")
                if cur and (cur != verdict or self.data.get("verdict_generation") != snap["generation"]):
                    self.emit(f"Guest {cur}: {snap['diagnostic']}")
                    verdict, self.data["verdict_generation"] = cur, snap["generation"]
                if cur == "FAIL" and not any(x["generation"] == snap["generation"] for x in self.data["guest_failures"]):
                    self.data["guest_failures"] = [*self.data["guest_failures"], dict(generation=snap["generation"], diagnostic=snap["diagnostic"])][-16:]
                self.data["guest_verdict"] = (cur or "pending") if self.args.profile != "pl" else "not applicable"
                if finished:
                    if any(x["generation"] == snap["generation"] for x in self.data["guest_failures"]):
                        self.data["guest_verdict"] = "FAIL"
                        raise Failure("Guest failure retained for final generation")
                    reason = "requested duration completed"
                    break
                if gui:
                    try: rep = json.loads(self.report.read_text())
                    except (OSError, ValueError): rep = {}
                    if rep.get("pid") == gui.pid:
                        self.data["gui"] = rep
                        atomic_json(self.out / "window.json", rep)
                        if rep.get("frames") != last_frame:
                            last_frame, frame_progress, stalled = rep.get("frames"), time.monotonic(), False
                        self.data["render_stalled"] = time.monotonic() - frame_progress > 8
                        if self.data["render_stalled"] and not stalled:
                            stalled = True
                            self.emit("GUI frame progress stalled; visibility/usability unconfirmed. Control remains independent; Ctrl+C cleans this owned run.")
                        if rep.get("visibility_confirmed") is True and not visible:
                            visible, self.data["visibility"] = True, "operator-confirmed"
                            self.emit("Operator confirmed visible window. This records the explicit acknowledgement, not an automated desktop proof.")
                self.save()
        except Cancelled as e:
            result, reason = 128 + self.cancel, str(e)
            self.emit(reason)
        except Exception as e:
            result, reason = 1, str(e)
            self.emit("Launch failed: " + reason)
        finally:
            if not result and self.data.get("guest_verdict") == "FAIL":
                result, reason = 1, "guest reported failure; retained per-generation diagnostic"
            self.data.update(phase="stopping", reason=reason)
            try:
                self.data["display_after_window"] = display_environment()
                self.save()
                if self.report.exists():
                    rep = json.loads(self.report.read_text())
                    if rep.get("pid") == self.data["children"].get("gui", {}).get("pid"):
                        self.data["gui"] = rep
                        atomic_json(self.out / "window.json", rep)
                        if rep.get("visibility_confirmed") is True:
                            self.data["visibility"] = "operator-confirmed"
            except Exception as e:
                self.diagnostic_errors.append("retaining report: " + str(e))
            try:
                self.cleanup()
            except Exception as e:
                self.cleanup_errors.append(str(e))
            if self.cleanup_errors or self.diagnostic_errors:
                result = 1
            self.data.update(
                phase="finished" if not result else "cancelled" if result >= 128 else "failed",
                exit_code=result,
                cleanup=dict(complete=not self.cleanup_errors, errors=self.cleanup_errors, runtime_removed=self.runtime is None or not self.runtime.exists()),
                diagnostic_errors=self.diagnostic_errors,
                log_tails={k: v.last.decode(errors="backslashreplace") for k, v in self.logs.items()},
            )
            try: self.save()
            except Exception as e: result = 1; print("Final report write failed: " + str(e), file=sys.stderr)
            try: self.emit(f"Session ended: {reason}; cleanup {'complete' if not self.cleanup_errors else 'INCOMPLETE'}; report {self.manifest}")
            except OSError as e: result = 1; print("Final log write failed: " + str(e), file=sys.stderr)
            for obj in (self.log, *self.logs.values(), self.selector):
                if obj is not None: obj.close()
            for sig, h in self.original_handlers.items():
                signal.signal(sig, h)
        return result

    def cleanup(self) -> None:
        def drain(timeout: float) -> None:
            try:
                self.pump(timeout)
            except OSError as e:
                if (msg := "cleanup log I/O: " + str(e)) not in self.diagnostic_errors:
                    self.diagnostic_errors.append(msg)
                if timeout: time.sleep(min(timeout, 0.02))

        for child in reversed(self.children):
            try:
                if child.role == "supervisor" and not child.exited():
                    try: self.command("stop", cleanup=True)
                    except Exception: pass
                    end = time.monotonic() + 1.0
                    while not child.exited() and time.monotonic() < end: drain(0.02)
                child.group_signal(signal.SIGTERM)
                child.group_signal(signal.SIGCONT)
                end = time.monotonic() + 0.7
                while not child.exited() and time.monotonic() < end: drain(0.02)
                child.group_signal(signal.SIGKILL)
                child.process.wait(timeout=2)
                child.reaped = True
                self.data["children"][child.role]["exit_code"] = child.process.returncode
                reap_group(child.pid, time.monotonic() + 2)
                drain(0)
            except Exception as e:
                self.cleanup_errors.append(f"{child.role}: {e}")
            finally:
                try: child.close()
                except OSError as e: self.cleanup_errors.append(f"{child.role}: pidfd close: {e}")
                if (stream := child.process.stdout) and not stream.closed:
                    if self.selector is not None:
                        try: self.selector.unregister(stream)
                        except KeyError: pass
                    for _ in range(16):
                        try: data = os.read(stream.fileno(), 8192)
                        except BlockingIOError: break
                        if not data: break
                        if (log := self.logs.get(child.role)) is not None:
                            try: log.write(data)
                            except OSError as e: self.diagnostic_errors.append("log tail: " + str(e)); break
                    stream.close()
        if not self.cleanup_errors and self.runtime is not None and self.runtime.exists():
            for p in self.runtime.iterdir(): p.unlink()
            self.runtime.rmdir()


def inspect_report(d: dict, build: Path | None) -> int:
    if not isinstance(d, dict) or type(d.get("schema")) is not int or d["schema"] != 1:
        raise Failure("Expected a schema 1 session report")
    print(json.dumps(d, indent=2))
    if build is None:
        return 0
    ctl = build.resolve(strict=True) / "vzlabctl"
    sup = d.get("children", {}).get("supervisor") if isinstance(d.get("children"), dict) else None
    pid, launcher, start = (sup.get("pid") if isinstance(sup, dict) else None), d.get("launcher_pid"), d.get("launcher_start")
    if (d.get("phase") != "active" or d.get("profile") not in PROFILES or type(pid) is not int or pid <= 0
            or type(launcher) is not int or launcher <= 0 or not isinstance(start, str) or not re.fullmatch(r"[0-9]+", start)
            or not isinstance(d.get("runtime"), str) or not isinstance(d.get("socket"), str)
            or not isinstance(d.get("run_id"), str) or not re.fullmatch(r"[0-9a-f]{12}", d["run_id"])):
        raise Failure("Invalid or inactive live session report")
    if process_start(launcher) != start:
        raise Failure("Launcher identity unavailable or stale")
    runtime, endpoint = Path(d["runtime"]), Path(d["runtime"]) / "control"
    if not runtime.is_absolute() or runtime.resolve(strict=True) != runtime or not runtime.name.startswith("vzlab-launch-") or str(endpoint) != d["socket"]:
        raise Failure("Invalid runtime or control socket path")
    ds, ss = runtime.lstat(), endpoint.lstat()
    if not stat.S_ISDIR(ds.st_mode) or ds.st_uid != os.geteuid() or ds.st_mode & 0o077 or not stat.S_ISSOCK(ss.st_mode) or ss.st_uid != os.geteuid() or ss.st_mode & 0o077:
        raise Failure("Untrusted control endpoint permissions")
    with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as probe:
        probe.settimeout(1)
        probe.connect(str(endpoint))
        peer, uid, _ = struct.unpack("3i", probe.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, struct.calcsize("3i")))
        if peer != pid or uid != os.geteuid():
            raise Failure("Control endpoint owner mismatch")
        proc = Path("/proc") / str(peer)
        parent = int((proc / "stat").read_text().rsplit(")", 1)[1].split()[1])
        if parent != launcher or not (proc / "exe").samefile(ctl) or process_start(launcher) != start:
            raise Failure("Supervisor does not belong to this launcher and trusted build")
    rc, text = capture([ctl, "--socket", endpoint, "status"])
    print(text)
    return rc


def _run_doctor(a) -> int:
    info, rc = display_environment(), 0
    try:
        info["build_info"] = preflight(a.build, a.profile, a.headless, a.backend, a.software, a.legacy_2d)
    except Exception as e:
        info["error"], rc = str(e), 1
    if a.probe and not rc:
        out = a.output.resolve() if a.output else a.build.resolve() / "lab-diagnostics" / f"probe-{secrets.token_hex(4)}"
        out.mkdir(mode=0o700, parents=True, exist_ok=False)
        child = Owned("probe", [info["build_info"]["selected_bench"], "--display-probe", out / "window.json"], gui_env(a))
        log, end = Log(out / "probe.log"), time.monotonic() + a.frame_timeout
        try:
            if child.process.stdout is not None: os.set_blocking(child.process.stdout.fileno(), False)
            while not child.exited() and time.monotonic() < end:
                if child.process.stdout is not None and select.select([child.process.stdout], [], [], 0.05)[0]:
                    log.write(os.read(child.process.stdout.fileno(), 8192))
            if not child.exited(): raise Failure("display probe deadline")
            rep = json.loads((out / "window.json").read_text())
            if rep.get("pid") != child.pid or rep.get("frames", 0) < 3:
                raise Failure("probe did not report three frames for its owned process")
            st = os.waitid(os.P_PID, child.pid, os.WEXITED | os.WNOWAIT | os.WNOHANG)
            if st and st.si_status: raise Failure(f"display probe exited with status {st.si_status}")
            info["probe"] = rep
        except Exception as e:
            info["probe_error"], rc = str(e), 1
        finally:
            info["display_after_probe"] = display_environment()
            child.group_signal(signal.SIGKILL); child.process.wait(timeout=2); child.reaped = True
            reap_group(child.pid, time.monotonic() + 2); child.close()
            if child.process.stdout is not None: child.process.stdout.close()
            log.close(); atomic_json(out / "doctor.json", info)
    elif a.output:
        a.output.mkdir(mode=0o700, parents=True, exist_ok=False)
        atomic_json(a.output / "doctor.json", info)
    print(json.dumps(info, indent=2))
    return rc


def main() -> int:
    if len(sys.argv) > 1 and sys.argv[1] == "_exec":
        try: owned_exec(int(sys.argv[2]), sys.argv[3:])
        except Exception as e: print("owned exec:", e, file=sys.stderr); return 70
    if sys.platform != "linux":
        raise Failure("Launcher requires the existing Linux pidfd process-ownership profile")
    prctl(36, 1)
    if len(sys.argv) > 1 and sys.argv[1] == "status":
        p = argparse.ArgumentParser()
        p.add_argument("status"); p.add_argument("manifest", type=Path)
        p.add_argument("--build", type=Path, help="trusted local installation for live interrogation (default: offline)")
        a = p.parse_args()
        return inspect_report(json.loads(a.manifest.read_text()), a.build)

    doctor = len(sys.argv) > 1 and sys.argv[1] == "doctor"
    if doctor: sys.argv.pop(1)

    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--build", type=Path, required=True)
    p.add_argument("--profile", choices=PROFILES + ("arm",), default="pl")
    p.add_argument("--headless", action="store_true")
    p.add_argument("--legacy-2d", action="store_true")
    p.add_argument("--paused", action="store_true")
    p.add_argument("--output", type=Path)
    p.add_argument("--backend", choices=["auto", "x11", "wayland"], default="auto")
    p.add_argument("--software", action="store_true")
    p.add_argument("--init-zero", action="store_true")
    p.add_argument("--pacing", choices=["auto", "realtime", "max"], default="auto")
    p.add_argument("--gpu", choices=["auto", "nvidia", "amd"], default="auto")
    p.add_argument("--capture", action="store_true")
    p.add_argument("--duration", type=float, default=0)
    p.add_argument("--startup-timeout", type=float, default=12)
    p.add_argument("--frame-timeout", type=float, default=10)
    p.add_argument("--control-timeout", type=float, default=3)
    p.add_argument("--probe", action="store_true")
    inputs = p.add_mutually_exclusive_group()
    inputs.add_argument("--xpr", type=Path); inputs.add_argument("--rtl", type=Path)
    p.add_argument("--top"); p.add_argument("--xdc", type=Path)
    p.add_argument("--vhdl-std", choices=("08", "93", "93c"))
    p.add_argument("--firmware", type=Path); p.add_argument("--linux-app", type=Path)
    p.add_argument("--rebuild", action="store_true")
    a = p.parse_args()

    if a.profile == "arm": a.profile = "bare"
    custom = a.rtl or a.xpr
    checks = (
        (a.firmware and a.linux_app, "--firmware cannot be combined with --linux-app"),
        (a.firmware and a.profile != "bare", "--firmware requires --profile bare"),
        (a.linux_app and a.profile != "linux", "--linux-app requires --profile linux"),
        (doctor and (custom or a.firmware or a.linux_app), "--rtl, --firmware, and --linux-app cannot be used with doctor (nor --xpr)"),
        (custom and a.profile not in ("pl", "bare", "linux"), "--rtl or --xpr is supported only for --profile pl, bare, or linux"),
        (a.xdc and a.profile != "pl", "--xdc is only supported with --profile pl"),
        (not custom and (a.top or a.xdc or a.vhdl_std), "--top, --xdc, and --vhdl-std require --rtl or --xpr"),
        (a.rebuild and not (custom or a.firmware or a.linux_app), "--rebuild requires --rtl, --firmware, or --linux-app (or --xpr)"),
        (any(not math.isfinite(x) or x <= 0 or x > 120 for x in (a.startup_timeout, a.frame_timeout, a.control_timeout)) or not math.isfinite(a.duration) or a.duration < 0,
         "timeouts must be finite in (0,120], duration finite/nonnegative"),
        (a.capture and a.profile == "pl", "--capture uses the existing ARM capture path; PL capture remains a headless runner feature"),
        (a.probe and a.headless, "--probe needs a desktop bench, without --headless"),
        (a.probe and not doctor, "--probe is for doctor; normal launches wait for their own first frame"),
    )
    for bad, msg in checks:
        if bad: p.error(msg)
    if a.rtl and not a.xdc and a.profile == "pl" and (auto_xdc := nearby_xdc(a.rtl)):
        a.xdc = auto_xdc
        print(f"Using pin constraints from {a.xdc}", flush=True)
    return _run_doctor(a) if doctor else Run(a).run()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (KeyboardInterrupt, Failure, OSError, ValueError) as e:
        print("Lab:", e, file=sys.stderr)
        sys.exit(1)
