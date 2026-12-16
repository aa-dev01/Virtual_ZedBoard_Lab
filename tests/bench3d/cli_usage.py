#!/usr/bin/env python3
"""CLI operand validation for vzlab-bench-3d (--preset / --probe-net / --pmod-* / --acl-tilt / --screenshot / --size / --workspace / --rtl-bindings).

Note: Negative CLI parsing checks and the display-free `--screenshot ./--software`
parser acceptance check always run without a display. End-to-end `--screenshot`
PNG rendering requires an available display backend (`DISPLAY`, `WAYLAND_DISPLAY`,
`SDL_VIDEO_DRIVER`, or `xvfb-run` with `xauth`); when none is present, only the
render verification step is skipped.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

BAD_ARGS = [
    ["--probe-net", "27junk"],
    ["--probe-net", "abc"],
    ["--probe-net", ""],
    ["--probe-net", "99999999999999999999"],
    ["--probe-net", "26"],
    ["--probe-net", "59"],
    ["--probe-net"],
    ["--preset", "2x"],
    ["--preset", "bogus"],
    ["--preset", ""],
    ["--preset", "5"],
    ["--preset", "-1"],
    ["--preset", "99999999999999999999"],
    ["--preset"],
    ["--pmod-oled"],
    ["--pmod-oled", ""],
    ["--pmod-oled", "JE"],
    ["--pmod-oled", "0"],
    ["--pmod-oled", "JA1"],
    ["--pmod-acl"],
    ["--pmod-acl", ""],
    ["--pmod-acl", "JZ"],
    ["--pmod-acl", "3"],
    ["--pmod-oled", "JB", "--pmod-acl", "jb"],
    ["--pmod-ssd"],
    ["--pmod-ssd", ""],
    ["--pmod-ssd", "JE"],
    ["--pmod-ssd", "JA+JC"],
    ["--pmod-ssd", "JB+JC"],
    ["--pmod-ssd", "JA+JA"],
    ["--pmod-ssd", "JA", "--pmod-oled", "ja"],
    ["--pmod-ssd", "JA+JB", "--pmod-acl", "JB"],
    ["--pmod-ssd", "JC+JD", "--pmod-oled", "jd"],
    ["--acl-tilt"],
    ["--acl-tilt", ""],
    ["--acl-tilt", "25"],
    ["--acl-tilt", "25,10,5"],
    ["--acl-tilt", "abc,10"],
    ["--acl-tilt", "10,20deg"],
    ["--acl-tilt", "90,0"],
    ["--acl-tilt", "0,-90"],
    ["--acl-tilt", "nan,0"],
    ["--acl-tilt", "inf,0"],
    ["--screenshot"],
    ["--screenshot", ""],
    ["--screenshot", "--software"],
    ["--screenshot", "-x"],
    ["--size"],
    ["--size", "1440"],
    ["--size", "0x900"],
    ["--size", "1440x900px"],
    ["--launch-report"],
    ["--launch-report", ""],
    ["--launch-report", "-x"],
    ["--rtl-bindings"],
    ["--rtl-bindings", ""],
    ["--rtl-bindings", "-x"],
    ["--rtl-bindings", "--software"],
    ["--display-probe"],
    ["--display-probe", ""],
    ["--display-probe", "-x"],
    ["--profile-label"],
    ["--profile-label", ""],
    ["--profile-label", "x" * 129],
    ["--workspace"],
    ["--workspace", ""],
    ["--workspace", "-x"],
    ["--workspace", "foo"],
    ["--workspace", "vidoe"],
    ["--launch-report", "foo.json", "--display-probe", "bar.json"],
    ["--launch-report", "foo.json", "--screenshot", "out.png"],
    ["--display-probe", "foo.json", "--smoke-out", "dir"],
    ["--launch-report", "foo.json", "--window-out", "dir"],
    ["--pacing"],
    ["--pacing", ""],
    ["--pacing", "bogus"],
    ["--pacing", "1x"],
]


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise AssertionError(msg)


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bin", type=Path, required=True)
    args = p.parse_args()
    bin_path = str(args.bin.resolve())

    for bad in BAD_ARGS:
        res = subprocess.run(
            [bin_path, "--demo", *bad], capture_output=True, text=True, timeout=10
        )
        require(
            res.returncode == 2,
            f"{bad}: expected CliUsageError exit 2, got {res.returncode}\n"
            f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}",
        )
        require(
            "Invalid --" in res.stderr,
            f"{bad}: missing usage diagnostic: {res.stderr!r}",
        )

    # Display-free CLI parser acceptance check: `./--software` must be accepted
    # as a valid `--screenshot` operand so parsing proceeds and fails on `--size 0x0`.
    parse_ok = subprocess.run(
        [bin_path, "--demo", "--screenshot", "./--software", "--size", "0x0"],
        capture_output=True,
        text=True,
        timeout=10,
    )
    require(
        parse_ok.returncode == 2,
        f"--screenshot ./--software --size 0x0: expected exit 2, got {parse_ok.returncode}\n"
        f"stdout:\n{parse_ok.stdout}\nstderr:\n{parse_ok.stderr}",
    )
    require(
        "Invalid --size" in parse_ok.stderr and "Invalid --screenshot" not in parse_ok.stderr,
        f"--screenshot ./--software was not accepted by CLI parser: {parse_ok.stderr!r}",
    )

    vga_ok = subprocess.run(
        [bin_path, "--demo", "--vga-monitor", "--software", "--size", "0x0"],
        capture_output=True,
        text=True,
        timeout=10,
    )
    require(
        vga_ok.returncode == 2,
        f"--vga-monitor --software --size 0x0: expected exit 2, got {vga_ok.returncode}\n"
        f"stdout:\n{vga_ok.stdout}\nstderr:\n{vga_ok.stderr}",
    )
    require(
        "Invalid --size" in vga_ok.stderr and "usage:" not in vga_ok.stderr,
        f"--vga-monitor was not accepted by CLI parser: {vga_ok.stderr!r}",
    )

    for pacing_mode in ("realtime", "max"):
        pacing_ok = subprocess.run(
            [bin_path, "--demo", "--pacing", pacing_mode, "--size", "0x0"],
            capture_output=True,
            text=True,
            timeout=10,
        )
        require(
            pacing_ok.returncode == 2,
            f"--pacing {pacing_mode} --size 0x0: expected exit 2, got {pacing_ok.returncode}\n"
            f"stdout:\n{pacing_ok.stdout}\nstderr:\n{pacing_ok.stderr}",
        )
        require(
            "Invalid --size" in pacing_ok.stderr and "Invalid --pacing" not in pacing_ok.stderr and "usage:" not in pacing_ok.stderr,
            f"--pacing {pacing_mode} was not accepted by CLI parser: {pacing_ok.stderr!r}",
        )

    for ws_mode in ("bench", "scope", "video", "Video"):
        ws_ok = subprocess.run(
            [bin_path, "--demo", "--workspace", ws_mode, "--size", "0x0"],
            capture_output=True,
            text=True,
            timeout=10,
        )
        require(
            ws_ok.returncode == 2,
            f"--workspace {ws_mode} --size 0x0: expected exit 2, got {ws_ok.returncode}\n"
            f"stdout:\n{ws_ok.stdout}\nstderr:\n{ws_ok.stderr}",
        )
        require(
            "Invalid --size" in ws_ok.stderr and "Invalid --workspace" not in ws_ok.stderr and "usage:" not in ws_ok.stderr,
            f"--workspace {ws_mode} was not accepted by CLI parser: {ws_ok.stderr!r}",
        )

    # `--rtl-bindings PATH` is accepted by the parser (file validation happens at startup).
    rb_ok = subprocess.run(
        [bin_path, "--demo", "--rtl-bindings", "./bindings.tsv", "--size", "0x0"],
        capture_output=True,
        text=True,
        timeout=10,
    )
    require(
        rb_ok.returncode == 2
        and "Invalid --size" in rb_ok.stderr
        and "Invalid --rtl-bindings" not in rb_ok.stderr
        and "usage:" not in rb_ok.stderr,
        f"--rtl-bindings ./bindings.tsv was not accepted by CLI parser: rc={rb_ok.returncode} {rb_ok.stderr!r}",
    )

    help_res = subprocess.run(
        [bin_path, "--help"],
        capture_output=True,
        text=True,
        timeout=10,
    )
    require(
        help_res.returncode == 2 and "--pacing realtime|max" in help_res.stderr,
        f"--help did not document --pacing realtime|max: rc={help_res.returncode} stderr={help_res.stderr!r}",
    )
    require(
        "--workspace bench|scope|video" in help_res.stderr,
        f"--help did not document --workspace bench|scope|video: stderr={help_res.stderr!r}",
    )
    require(
        "--rtl-bindings PATH.tsv" in help_res.stderr,
        f"--help did not document --rtl-bindings PATH.tsv: stderr={help_res.stderr!r}",
    )

    # End-to-end `--screenshot ./--software` render verification when a display
    # backend (DISPLAY / WAYLAND_DISPLAY / SDL_VIDEO_DRIVER) or xvfb-run+xauth exists.
    env = os.environ.copy()
    has_display = bool(
        env.get("DISPLAY") or env.get("WAYLAND_DISPLAY") or env.get("SDL_VIDEO_DRIVER")
    )
    xvfb_bin = None
    if not has_display:
        candidate = shutil.which("xvfb-run")
        if candidate is not None and shutil.which("xauth") is not None:
            xvfb_bin = candidate
    render_status = "render-verified"
    if has_display or xvfb_bin is not None:
        with tempfile.TemporaryDirectory(prefix="vzlab_cli_shot_") as tmpdir:
            env["LIBGL_ALWAYS_SOFTWARE"] = "1"
            env["GALLIUM_DRIVER"] = "llvmpipe"
            cmd = [
                bin_path,
                "--demo",
                "--software",
                "--builtin-font",
                "--size",
                "320x240",
                "--screenshot",
                "./--software",
            ]
            if xvfb_bin is not None:
                cmd = [xvfb_bin, "-a", *cmd]
                render_status = "render-verified-xvfb"
            res = subprocess.run(
                cmd,
                cwd=tmpdir,
                env=env,
                capture_output=True,
                text=True,
                timeout=20,
            )
            require(
                res.returncode == 0,
                f"--screenshot ./--software failed with {res.returncode}\n"
                f"stdout:\n{res.stdout}\nstderr:\n{res.stderr}",
            )
            out_png = Path(tmpdir) / "--software"
            require(
                out_png.is_file() and out_png.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n",
                f"expected valid PNG at {out_png}",
            )

            probe_json = Path(tmpdir) / "probe.json"
            probe_cmd = [
                bin_path,
                "--software",
                "--builtin-font",
                "--profile-label",
                "test-3d",
                "--display-probe",
                str(probe_json),
            ]
            if xvfb_bin is not None:
                probe_cmd = [xvfb_bin, "-a", *probe_cmd]
            probe_res = subprocess.run(
                probe_cmd,
                cwd=tmpdir,
                env=env,
                capture_output=True,
                text=True,
                timeout=20,
            )
            require(
                probe_res.returncode == 0,
                f"--display-probe failed with {probe_res.returncode}\n"
                f"stdout:\n{probe_res.stdout}\nstderr:\n{probe_res.stderr}",
            )
            require(probe_json.is_file(), f"missing probe report at {probe_json}")
            probe_data = json.loads(probe_json.read_text(encoding="utf-8"))
            require(probe_data.get("schema") == 1, f"unexpected schema: {probe_data!r}")
            require(
                probe_data.get("kind") == "render-probe",
                f"unexpected kind: {probe_data!r}",
            )
            require(
                probe_data.get("frames", 0) >= 3,
                f"expected frames >= 3: {probe_data!r}",
            )
            require(
                probe_data.get("title") == "Virtual ZedBoard Lab / test-3d",
                f"unexpected title: {probe_data!r}",
            )
    else:
        render_status = "render-skipped-headless"
        print(
            "NOTE bench3d.cli-usage: skipping --screenshot render verification "
            "(no DISPLAY, WAYLAND_DISPLAY, SDL_VIDEO_DRIVER, or xvfb-run+xauth available)"
        )

    print(
        f"PASS bench3d.cli-usage ({len(BAD_ARGS)} malformed operands rejected, "
        f"./--software accepted, {render_status})"
    )


if __name__ == "__main__":
    main()
