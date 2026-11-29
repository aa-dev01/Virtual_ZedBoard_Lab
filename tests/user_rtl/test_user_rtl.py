#!/usr/bin/env python3
"""CTest suite for Phase 7 M1: ZedBoard XDC parsing, user RTL ingestion, and live IPC."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.user_rtl import UserRtlError, _compute_effective_sources, build_user_rtl
from tools.zedboard_xdc import XdcParseError, parse_xdc


def _wait_for_socket(sock: Path, proc: subprocess.Popen[str], timeout: float = 10.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            out, err = proc.communicate(timeout=2)
            raise AssertionError(f"vzlabctl exited prematurely ({proc.returncode}):\n{out}\n{err}")
        if sock.exists():
            return
        time.sleep(0.02)
    raise AssertionError(f"timed out waiting for control socket {sock}")


class LiveSession:
    def __init__(self, build_dir: Path, so_path: Path, runtime_dir: Path) -> None:
        self.build_dir = build_dir
        self.so_path = so_path
        self.sock = runtime_dir / "ctl.sock"
        self.proc: subprocess.Popen[str] | None = None

    def __enter__(self) -> "LiveSession":
        self.proc = subprocess.Popen(
            [
                str(self.build_dir / "vzlabctl"),
                "--socket",
                str(self.sock),
                "--model",
                str(self.so_path),
                "serve",
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            _wait_for_socket(self.sock, self.proc)
        except BaseException:
            self.__exit__(None, None, None)
            raise
        return self

    def __exit__(self, *_: object) -> None:
        if self.proc is not None:
            if self.proc.poll() is None:
                try:
                    subprocess.run(
                        [str(self.build_dir / "vzlabctl"), "--socket", str(self.sock), "stop"],
                        capture_output=True,
                        text=True,
                        timeout=5,
                        check=False,
                    )
                except Exception:
                    pass
                try:
                    self.proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    self.proc.kill()
                    self.proc.wait(timeout=5)
            if self.proc.stdout:
                self.proc.stdout.close()
            if self.proc.stderr:
                self.proc.stderr.close()

    def probe(self, *args: str) -> dict:
        cmd = [str(self.build_dir / "vzlab-user-rtl-probe"), str(self.sock), *args]
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=10, check=False)
        assert res.returncode == 0, f"probe failed ({args}): {res.stderr}"
        return json.loads(res.stdout)

    def ctl(self, *args: str) -> subprocess.CompletedProcess[str]:
        cmd = [str(self.build_dir / "vzlabctl"), "--socket", str(self.sock), *args]
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=10, check=False)
        assert res.returncode == 0, f"vzlabctl {args} failed: {res.stdout}\n{res.stderr}"
        return res


def case_xdc_parser() -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-xdc-test-") as td:
        d = Path(td)

        # 1. Valid XDC covering scalar, vector, -dict, multi-line, comments, and quoting variants.
        valid = d / "valid.xdc"
        valid.write_text(
            """
# ZedBoard Rev D.2 sample constraints
set_property PACKAGE_PIN Y9 [get_ports clk]; # inline comment
set_property IOSTANDARD LVCMOS33 [get_ports clk]
create_clock -period 10.000 -name gclk [get_ports clk]
set_input_delay -clock gclk 1.0 [get_ports {sw[0]}]

set_property -dict {
    PACKAGE_PIN F22
    IOSTANDARD LVCMOS33
} [get_ports {sw[0]}]

set_property PACKAGE_PIN T22 [get_ports {led[0]}]
set_property PACKAGE_PIN T21 [get_ports "LD1"]
set_property PACKAGE_PIN Y20 [get_ports {VGA_B1}]
set_property PACKAGE_PIN V20 [get_ports "{vga_r[0]}"]
set_property PACKAGE_PIN U20 [get_ports "vga_r\\[1\\]"]
set_property PACKAGE_PIN AA19 [get_ports VGA_HS]
set_property PACKAGE_PIN P16 [get_ports btnc]
""",
            encoding="utf-8",
        )
        res = parse_xdc(valid)
        assert res.pmod_ssd_hint is None
        by_ball = {b.ball: b for b in res.bindings}
        assert len(by_ball) == 9
        assert (by_ball["Y9"].signal, by_ball["Y9"].index, by_ball["Y9"].port_name, by_ball["Y9"].bit_index) == (
            "clk", 0, "clk", None
        )
        assert (by_ball["F22"].signal, by_ball["F22"].index, by_ball["F22"].port_name, by_ball["F22"].bit_index) == (
            "switches", 0, "sw", 0
        )
        assert (by_ball["T22"].signal, by_ball["T22"].index, by_ball["T22"].port_name, by_ball["T22"].bit_index) == (
            "leds", 0, "led", 0
        )
        assert (by_ball["T21"].signal, by_ball["T21"].index, by_ball["T21"].port_name, by_ball["T21"].bit_index) == (
            "leds", 1, "LD1", None
        )
        assert (by_ball["Y20"].signal, by_ball["Y20"].index, by_ball["Y20"].port_name, by_ball["Y20"].bit_index) == (
            "vga_b", 1, "VGA_B1", None
        )
        assert (by_ball["V20"].signal, by_ball["V20"].index, by_ball["V20"].port_name, by_ball["V20"].bit_index) == (
            "vga_r", 0, "vga_r", 0
        )
        assert (by_ball["AA19"].signal, by_ball["AA19"].index, by_ball["AA19"].port_name, by_ball["AA19"].bit_index) == (
            "vga_hs", 0, "VGA_HS", None
        )

        # 2. Unknown ball error
        bad_ball = d / "bad_ball.xdc"
        bad_ball.write_text("set_property PACKAGE_PIN Z99 [get_ports clk]\n", encoding="utf-8")
        try:
            parse_xdc(bad_ball)
        except XdcParseError as exc:
            assert "[stage: xdc-parse]" in str(exc) and "Z99" in str(exc), str(exc)
        else:
            raise AssertionError("expected XdcParseError for unknown ball Z99")

        # 3. Duplicate ball error
        dup_ball = d / "dup_ball.xdc"
        dup_ball.write_text(
            "set_property PACKAGE_PIN Y9 [get_ports clk]\n"
            "set_property PACKAGE_PIN Y9 [get_ports clk2]\n",
            encoding="utf-8",
        )
        try:
            parse_xdc(dup_ball)
        except XdcParseError as exc:
            assert "[stage: xdc-parse]" in str(exc) and "duplicate" in str(exc).lower(), str(exc)
        else:
            raise AssertionError("expected XdcParseError for duplicate ball")

        # 4. Duplicate RTL port bit mapped to two different balls
        dup_port = d / "dup_port.xdc"
        dup_port.write_text(
            "set_property PACKAGE_PIN T22 [get_ports {led[0]}]\n"
            "set_property PACKAGE_PIN T21 [get_ports {led[0]}]\n",
            encoding="utf-8",
        )
        try:
            parse_xdc(dup_port)
        except XdcParseError as exc:
            assert "[stage: xdc-parse]" in str(exc) and "led[0]" in str(exc), str(exc)
        else:
            raise AssertionError("expected XdcParseError for duplicate RTL port mapping")

        # 5. Dual-header JA+JB and JC+JD Pmod SSD detection
        dual_ab = d / "dual_ab.xdc"
        dual_ab.write_text(
            "\n".join(
                [
                    f"set_property PACKAGE_PIN {ball} [get_ports {{seg[{i}]}}]"
                    for i, ball in enumerate(["Y11", "AA11", "Y10", "AA9", "W12", "W11", "V10", "W8"])
                ]
            )
            + "\n",
            encoding="utf-8",
        )
        assert parse_xdc(dual_ab).pmod_ssd_hint == "dual:JA+JB"

        dual_cd = d / "dual_cd.xdc"
        dual_cd.write_text(
            "\n".join(
                [
                    f"set_property PACKAGE_PIN {ball} [get_ports {{seg[{i}]}}]"
                    for i, ball in enumerate(["AB7", "AB6", "Y4", "AA4", "V7", "W7", "V5", "V4"])
                ]
            )
            + "\n",
            encoding="utf-8",
        )
        assert parse_xdc(dual_cd).pmod_ssd_hint == "dual:JC+JD"

        # 5b. Partial JA+JB overlap must NOT trigger dual:JA+JB, and backslash-newline inside -dict works
        partial_ab = d / "partial_ab.xdc"
        partial_ab.write_text(
            "set_property -dict { \\\n"
            "  PACKAGE_PIN Y11 \\\n"
            "  IOSTANDARD LVCMOS33 \\\n"
            "} [get_ports {p[0]}]\n"
            "set_property PACKAGE_PIN W12 [get_ports {p[1]}]\n",
            encoding="utf-8",
        )
        partial_res = parse_xdc(partial_ab)
        assert partial_res.pmod_ssd_hint is None and len(partial_res.bindings) == 2

        # 5c. Malformed PACKAGE_PIN extra argument must fail, and invalid UTF-8 must report xdc-parse
        malformed = d / "malformed.xdc"
        malformed.write_text("set_property PACKAGE_PIN T22 [get_ports {led[0]}] extra\n", encoding="utf-8")
        try:
            parse_xdc(malformed)
        except XdcParseError as exc:
            assert "[stage: xdc-parse]" in str(exc), str(exc)
        else:
            raise AssertionError("expected XdcParseError on malformed PACKAGE_PIN")

        bad_utf8 = d / "bad_utf8.xdc"
        bad_utf8.write_bytes(b"\xff\xfePACKAGE_PIN\n")
        try:
            parse_xdc(bad_utf8)
        except XdcParseError as exc:
            assert "[stage: xdc-parse]" in str(exc), str(exc)
        else:
            raise AssertionError("expected XdcParseError on invalid UTF-8")

        # 5d. Unsemicoloned # extra after command must be rejected, and oversized bit index must fail cleanly
        unsemi = d / "unsemi.xdc"
        unsemi.write_text("set_property PACKAGE_PIN T22 [get_ports {led[0]}] # extra\n", encoding="utf-8")
        try:
            parse_xdc(unsemi)
        except XdcParseError as exc:
            assert "[stage: xdc-parse]" in str(exc), str(exc)
        else:
            raise AssertionError("expected XdcParseError on unsemicoloned # comment")

        huge_idx = d / "huge_idx.xdc"
        huge_idx.write_text(f"set_property PACKAGE_PIN T22 [get_ports {{led[{'9' * 5000}]}}]\n", encoding="utf-8")
        for idx_expr in ("9" * 5000, "65536", "-65536", "9999999"):
            huge_idx.write_text(f"set_property PACKAGE_PIN T22 [get_ports {{led[{idx_expr}]}}]\n", encoding="utf-8")
            try:
                parse_xdc(huge_idx)
            except XdcParseError as exc:
                assert "[stage: xdc-parse]" in str(exc), str(exc)
            else:
                raise AssertionError(f"expected XdcParseError on oversized bit index {idx_expr}")

        # Verify oversized index rejection still holds with PYTHONINTMAXSTRDIGITS=0
        env_no_limit = os.environ.copy()
        env_no_limit["PYTHONINTMAXSTRDIGITS"] = "0"
        huge_idx.write_text(f"set_property PACKAGE_PIN T22 [get_ports {{led[{'9' * 5000}]}}]\n", encoding="utf-8")
        sub_huge = subprocess.run(
            [sys.executable, str(ROOT / "tools/zedboard_xdc.py"), str(huge_idx)],
            env=env_no_limit,
            capture_output=True,
            text=True,
            timeout=10,
            check=False,
        )
        assert sub_huge.returncode != 0 and "[stage: xdc-parse]" in sub_huge.stderr, sub_huge.stderr

        # 5e. Rev D.2 JC pins (Y4->18, AA4->19, T4->22, U4->23), negative bit indices, and backslash-continued # comments
        jc_neg = d / "jc_neg.xdc"
        jc_neg.write_bytes(
            b"# continued comment line 1 \\\r\n"
            b"set_property PACKAGE_PIN Z99 [get_ports ignored]\r\n"
            b"# even backslashes do not continue \\\\\n"
            b"set_property PACKAGE_PIN Y4 [get_ports {jc_p[0]}]\n"
            b"set_property PACKAGE_PIN AA4 [get_ports {jc_p[1]}]\n"
            b"set_property PACKAGE_PIN T4 [get_ports {jc_p[2]}]\n"
            b"set_property PACKAGE_PIN U4 [get_ports {jc_p[3]}]\n"
            b"set_property PACKAGE_PIN F22 [get_ports {sw[-1]}]\n"
        )
        jc_res = parse_xdc(jc_neg)
        jc_by_ball = {b.ball: b for b in jc_res.bindings}
        assert len(jc_by_ball) == 5
        assert (jc_by_ball["Y4"].signal, jc_by_ball["Y4"].index, jc_by_ball["Y4"].line) == ("pmod", 18, 4)
        assert (jc_by_ball["AA4"].signal, jc_by_ball["AA4"].index) == ("pmod", 19)
        assert (jc_by_ball["T4"].signal, jc_by_ball["T4"].index) == ("pmod", 22)
        assert (jc_by_ball["U4"].signal, jc_by_ball["U4"].index) == ("pmod", 23)
        assert (jc_by_ball["F22"].port_name, jc_by_ball["F22"].bit_index) == ("sw", -1)

        # 6. Single-header JA/JB/JC/JD Pmod SSD detection
        header_balls = {
            "JA": ["Y11", "AA11", "Y10", "AA9", "AB11", "AB10", "AB9", "AA8"],
            "JB": ["W12", "W11", "V10", "W8", "V12", "W10", "V9", "V8"],
            "JC": ["AB7", "AB6", "Y4", "AA4", "R6", "T6", "T4", "U4"],
            "JD": ["V7", "W7", "V5", "V4", "W6", "W5", "U6", "U5"],
        }
        for hdr, balls in header_balls.items():
            single_path = d / f"single_{hdr}.xdc"
            single_path.write_text(
                "\n".join(
                    f"set_property PACKAGE_PIN {ball} [get_ports {{p[{i}]}}]"
                    for i, ball in enumerate(balls)
                )
                + "\n",
                encoding="utf-8",
            )
            assert parse_xdc(single_path).pmod_ssd_hint == f"single:{hdr}"

        # 7. _compute_effective_sources preserves non-UTF-8 bytes alongside rewritten `include
        raw_v = b'`include "defs.vh"\n// caf\xe9\nmodule m; endmodule\n'
        eff = _compute_effective_sources(
            {"src/top.v": raw_v},
            [],
            {"src/top.v": {"defs.vh": "src/inc/defs.vh"}},
        )
        assert eff["src/top.v"] == b'`include "src/inc/defs.vh"\n// caf\xe9\nmodule m; endmodule\n'
    print("PASS user_rtl.xdc-parser")


def case_verilog_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-v-e2e-") as td:
        d = Path(td)
        rtl_dir = d / "rtl"
        rtl_dir.mkdir()
        sv = rtl_dir / "custom_board.sv"
        sv.write_text(
            """
module custom_board (
    input  logic       clk,
    input  logic       reset_n,
    input  logic [7:0] sw,
    input  logic [4:0] btn,
    output logic [7:0] led,
    output logic [3:0] ja_out,
    input  logic       jb_in
);
    logic [7:0] reg_led;
    always_ff @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            reg_led <= 8'hA5;
        end else begin
            reg_led <= (~sw) ^ {3'b000, btn};
        end
    end
    assign led = reg_led;
    assign ja_out = (sw[3:0] ^ 4'b0101) | {3'b000, jb_in};
endmodule
""",
            encoding="utf-8",
        )
        xdc = d / "zed.xdc"
        xdc.write_text(
            """
set_property PACKAGE_PIN Y9  [get_ports clk]
set_property PACKAGE_PIN F22 [get_ports {sw[0]}]
set_property PACKAGE_PIN G22 [get_ports {sw[1]}]
set_property PACKAGE_PIN H22 [get_ports {sw[2]}]
set_property PACKAGE_PIN F21 [get_ports {sw[3]}]
set_property PACKAGE_PIN H19 [get_ports {sw[4]}]
set_property PACKAGE_PIN H18 [get_ports {sw[5]}]
set_property PACKAGE_PIN H17 [get_ports {sw[6]}]
set_property PACKAGE_PIN M15 [get_ports {sw[7]}]
set_property PACKAGE_PIN P16 [get_ports {btn[0]}]
set_property PACKAGE_PIN R16 [get_ports {btn[1]}]
set_property PACKAGE_PIN N15 [get_ports {btn[2]}]
set_property PACKAGE_PIN R18 [get_ports {btn[3]}]
set_property PACKAGE_PIN T18 [get_ports {btn[4]}]
set_property PACKAGE_PIN T22 [get_ports {led[0]}]
set_property PACKAGE_PIN T21 [get_ports {led[1]}]
set_property PACKAGE_PIN U22 [get_ports {led[2]}]
set_property PACKAGE_PIN U21 [get_ports {led[3]}]
set_property PACKAGE_PIN V22 [get_ports {led[4]}]
set_property PACKAGE_PIN W22 [get_ports {led[5]}]
set_property PACKAGE_PIN U19 [get_ports {led[6]}]
set_property PACKAGE_PIN U14 [get_ports {led[7]}]
set_property PACKAGE_PIN Y11  [get_ports {ja_out[0]}]
set_property PACKAGE_PIN AA11 [get_ports {ja_out[1]}]
set_property PACKAGE_PIN Y10  [get_ports {ja_out[2]}]
set_property PACKAGE_PIN AA9  [get_ports {ja_out[3]}]
set_property PACKAGE_PIN W12  [get_ports jb_in]
""",
            encoding="utf-8",
        )
        cache_build = d / "cache_build"
        res1 = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc)
        assert not res1.cache_hit and res1.so_path.is_file()
        assert res1.has_pmod and not res1.has_vga and res1.top_module == "custom_board"
        assert res1.pmod_ssd_hint is None

        res2 = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc)
        assert res2.cache_hit and res2.cache_key == res1.cache_key and res2.so_path == res1.so_path

        res3 = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc, rebuild=True)
        assert not res3.cache_hit and res3.cache_key == res1.cache_key and res3.so_path.is_file()

        with LiveSession(build_dir, res3.so_path, d) as sess:
            st0 = sess.probe("status")
            assert st0["visual_attached"], st0
            assert st0["leds"] == 0xA5, f"expected reset pattern 0xA5, got {st0['leds']:#x}"

            # Drive switches=0x3C, buttons=0x03 -> ja_out = (0xC ^ 0x5) = 0x9 (bits 0..3 -> 1,0,0,1)
            st1 = sess.probe("inputs", "0x3C", "0x03")
            assert st1["switches"] == 0x3C and st1["buttons"] == 0x03
            ja_dirs = [st1["pmod_pins"][i]["dir"] for i in range(4)]
            ja_lvls = [st1["pmod_pins"][i]["level"] for i in range(4)]
            assert ja_dirs == [1, 1, 1, 1], f"expected JA[0..3] kOutput(1), got {ja_dirs}"
            assert ja_lvls == [1, 0, 0, 1], f"expected JA[0..3] levels [1,0,0,1], got {ja_lvls}"
            # JB0 (index 8) is an RTL input -> kHiZ(0), level kZ(3)
            assert st1["pmod_pins"][8]["dir"] == 0 and st1["pmod_pins"][8]["level"] == 3, st1["pmod_pins"][8]

            # Advance 2 cycles so posedge clk captures (~0x3C) ^ 0x03 = 0xC3 ^ 0x03 = 0xC0
            st2 = sess.probe("advance", "2")
            assert st2["leds"] == 0xC0, f"expected custom (~sw)^btn = 0xC0, got {st2['leds']:#x}"

            # Inject stuck1 fault on JB1 (canonical net 27 + 8 = 35) to verify Pmod input feedback into RTL.
            # Set sw=0x35 first so (0x5 ^ 0x5) = 0x0 and JA0 is low; then verify fault_inject and fault_clear
            # immediately drive JA0 high/low without sending any extra `inputs` command.
            st_pre = sess.probe("inputs", "0x35", "0x00")
            assert [st_pre["pmod_pins"][i]["level"] for i in range(4)] == [0, 0, 0, 0]
            st_fi = sess.probe("fault_inject", "35", "stuck1", "1")
            assert [st_fi["pmod_pins"][i]["level"] for i in range(4)] == [1, 0, 0, 0], st_fi["pmod_pins"][:4]
            st_fc = sess.probe("fault_clear", "all")
            assert [st_fc["pmod_pins"][i]["level"] for i in range(4)] == [0, 0, 0, 0], st_fc["pmod_pins"][:4]

            # Cold restart must preserve custom RTL model
            sess.ctl("restart")
            st_restarted = sess.probe("status")
            assert st_restarted["generation"] != st0["generation"]
            assert st_restarted["state"] == 1
            assert st_restarted["leds"] == 0xA5, f"post-restart reset LED mismatch: {st_restarted['leds']:#x}"

        # Verify scripts/lab.py --headless --rtl ... --duration 0.5 works end-to-end
        lab_out = d / "lab_out"
        lab_cmd = [
            sys.executable,
            str(ROOT / "scripts/lab.py"),
            "--build",
            str(build_dir),
            "--headless",
            "--rtl",
            str(sv),
            "--xdc",
            str(xdc),
            "--duration",
            "0.5",
            "--output",
            str(lab_out),
        ]
        lab_proc = subprocess.run(lab_cmd, capture_output=True, text=True, timeout=60, check=False)
        assert lab_proc.returncode == 0, f"lab.py --rtl failed:\n{lab_proc.stdout}\n{lab_proc.stderr}"
        manifest = json.loads((lab_out / "session.json").read_text(encoding="utf-8"))
        assert manifest["phase"] == "finished" and manifest["exit_code"] == 0, manifest
        assert manifest["user_rtl"]["top_module"] == "custom_board", manifest["user_rtl"]

        # Verify conventional port mapping without --xdc + VGA capability detection
        conv_sv = d / "conv_vga.sv"
        conv_sv.write_text(
            """
module conv_vga (
    input  logic       clk,
    input  logic       rst_n,
    input  logic [7:0] sw,
    output logic [7:0] led,
    output logic [3:0] vga_r,
    output logic [3:0] vga_g,
    output logic [3:0] vga_b,
    output logic       vga_hs,
    output logic       vga_vs
);
    assign led = sw;
    assign vga_r = sw[3:0];
    assign vga_g = sw[7:4];
    assign vga_b = 4'hA;
    assign vga_hs = clk;
    assign vga_vs = rst_n;
endmodule
""",
            encoding="utf-8",
        )
        conv_res = build_user_rtl(conv_sv, cache_build)
        assert conv_res.has_vga and not conv_res.has_pmod and conv_res.pmod_ssd_hint is None

        # Verify `include header change invalidates cache key
        inc_dir = d / "inc_proj"
        inc_dir.mkdir()
        hdr = inc_dir / "defs.svh"
        hdr.write_text("localparam logic [7:0] MASK = 8'h0F;\n", encoding="utf-8")
        inc_sv = inc_dir / "top_inc.sv"
        inc_sv.write_text(
            "module top_inc(input logic [7:0] sw, output logic [7:0] led);\n"
            '`include "defs.svh"\n'
            "assign led = sw ^ MASK;\n"
            "endmodule\n",
            encoding="utf-8",
        )
        inc_res1 = build_user_rtl(inc_sv, cache_build)
        hdr.write_text("localparam logic [7:0] MASK = 8'hF0;\n", encoding="utf-8")
        inc_res2 = build_user_rtl(inc_sv, cache_build)
        assert not inc_res2.cache_hit and inc_res2.cache_key != inc_res1.cache_key

        # Verify ascending range [0:1] maps endpoint bits correctly and build inside RTL dir ignores cache
        asc_dir = d / "asc_proj"
        asc_dir.mkdir()
        asc_sv = asc_dir / "asc_top.sv"
        asc_sv.write_text(
            "module asc_top(input logic [0:1] sw, output logic [0:1] led);\n"
            "  assign led[0] = sw[0];\n"
            "  assign led[1] = ~sw[1];\n"
            "endmodule\n",
            encoding="utf-8",
        )
        asc_xdc = d / "asc.xdc"
        asc_xdc.write_text(
            "set_property PACKAGE_PIN F22 [get_ports {sw[0]}]\n"
            "set_property PACKAGE_PIN G22 [get_ports {sw[1]}]\n"
            "set_property PACKAGE_PIN T22 [get_ports {led[0]}]\n"
            "set_property PACKAGE_PIN T21 [get_ports {led[1]}]\n",
            encoding="utf-8",
        )
        asc_res1 = build_user_rtl(asc_dir, asc_dir / "build", xdc_path=asc_xdc)
        asc_res2 = build_user_rtl(asc_dir, asc_dir / "build", xdc_path=asc_xdc)
        assert asc_res2.cache_hit and asc_res2.cache_key == asc_res1.cache_key
        with LiveSession(build_dir, asc_res1.so_path, d) as asc_sess:
            # sw=0x01 (sw[0]=1, sw[1]=0) -> led[0]=1, led[1]=1 -> leds=0x03
            st_a = asc_sess.probe("inputs", "0x01", "0")
            assert st_a["leds"] == 0x03, st_a
            # sw=0x00 (sw[0]=0, sw[1]=0) -> led[0]=0, led[1]=1 -> leds=0x02
            st_b = asc_sess.probe("inputs", "0x00", "0")
            assert st_b["leds"] == 0x02, st_b

        # Verify PMOD pmod_out -> pmod_in -> led readback reevaluation on output-enabled pins
        loop_sv = d / "pmod_loopback.sv"
        loop_sv.write_text(
            "module pmod_loopback(\n"
            "    input  logic [7:0] sw,\n"
            "    output logic [3:0] ja,\n"
            "    input  logic [3:0] pmod,\n"
            "    output logic [7:0] led\n"
            ");\n"
            "    assign ja = sw[3:0];\n"
            "    assign led = {4'b0, pmod};\n"
            "endmodule\n",
            encoding="utf-8",
        )
        loop_res = build_user_rtl(loop_sv, cache_build)
        with LiveSession(build_dir, loop_res.so_path, d) as loop_sess:
            st_l1 = loop_sess.probe("inputs", "0x05", "0")
            assert st_l1["leds"] == 0x05, f"expected pmod readback 0x05, got {st_l1['leds']:#x}"
            st_l2 = loop_sess.probe("inputs", "0x0A", "0")
            assert st_l2["leds"] == 0x0A, f"expected pmod readback 0x0A, got {st_l2['leds']:#x}"

        # Verify negative Verilog port range [0:-1] and typedef PACKARRAYDTYPE [-1:-2] with XDC negative index
        neg_sv = d / "neg_top.sv"
        neg_sv.write_text(
            "typedef logic neg_bit_t;\n"
            "module neg_top(input logic [0:-1] sw, input neg_bit_t [-1:-2] btn, output logic [7:0] led);\n"
            "  assign led = {4'b0, btn[-1], btn[-2], sw[0], sw[-1]};\n"
            "endmodule\n",
            encoding="utf-8",
        )
        neg_xdc = d / "neg.xdc"
        neg_xdc.write_text(
            "set_property PACKAGE_PIN F22 [get_ports {sw[-1]}]\n"
            "set_property PACKAGE_PIN G22 [get_ports {sw[0]}]\n"
            "set_property PACKAGE_PIN P16 [get_ports {btn[-2]}]\n"
            "set_property PACKAGE_PIN R16 [get_ports {btn[-1]}]\n"
            + "\n".join(
                f"set_property PACKAGE_PIN {ball} [get_ports {{led[{i}]}}]"
                for i, ball in enumerate(["T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"])
            )
            + "\n",
            encoding="utf-8",
        )
        neg_res = build_user_rtl(neg_sv, cache_build, xdc_path=neg_xdc)
        with LiveSession(build_dir, neg_res.so_path, d) as neg_sess:
            st_neg = neg_sess.probe("inputs", "0x02", "0x01")
            assert st_neg["leds"] == 0x06, f"expected negative range 0x06, got {st_neg['leds']:#x}"

        # Verify --build work --rtl work/rtl discovers HDL inside build dir while ignoring user-rtl-cache
        nested_build = d / "nested_work"
        nested_rtl = nested_build / "rtl"
        nested_rtl.mkdir(parents=True)
        (nested_rtl / "inside_top.sv").write_text(
            "module inside_top(input logic [7:0] sw, output logic [7:0] led); assign led = ~sw; endmodule\n",
            encoding="utf-8",
        )
        nested_res1 = build_user_rtl(nested_rtl, nested_build)
        nested_res2 = build_user_rtl(nested_rtl, nested_build)
        assert not nested_res1.cache_hit and nested_res2.cache_hit

        # Verify retargeting an include between two files changes cache key even if the chosen header has same name
        swap_work = d / "swap_proj"
        swap_rtl = swap_work / "rtl"
        swap_rtl.mkdir(parents=True)
        swap_cwd = swap_work / "cwd"
        swap_cwd.mkdir(parents=True)
        (swap_cwd / "choice.vh").write_text("localparam logic [7:0] CHOICE = 8'hAA;\n", encoding="utf-8")
        (swap_rtl / "top_swap.sv").write_text(
            "module top_swap(input logic [7:0] sw, output logic [7:0] led);\n"
            '  `include "choice.vh"\n'
            "  assign led = sw ^ CHOICE;\n"
            "endmodule\n",
            encoding="utf-8",
        )
        prev_cwd = Path.cwd()
        try:
            os.chdir(swap_cwd)
            swap_res1 = build_user_rtl(swap_rtl, cache_build)
            # Same-content header placed inside swap_rtl shadows cwd/choice.vh -> include_map changes -> cache miss
            (swap_rtl / "choice.vh").write_text("localparam logic [7:0] CHOICE = 8'hAA;\n", encoding="utf-8")
            swap_res2 = build_user_rtl(swap_rtl, cache_build)
            assert not swap_res2.cache_hit and swap_res2.cache_key != swap_res1.cache_key
            swap_res3 = build_user_rtl(swap_rtl, cache_build)
            assert swap_res3.cache_hit and swap_res3.cache_key == swap_res2.cache_key
        finally:
            os.chdir(prev_cwd)

        # Verify manifest.json DSO SHA-256 and safe filename verification rejects tampering
        mdata = json.loads(nested_res1.manifest_path.read_text(encoding="utf-8"))
        assert mdata["so_name"] == nested_res1.so_path.name and len(mdata["so_sha256"]) == 64
        tampered_sha = dict(mdata)
        tampered_sha["so_sha256"] = "0" * 64
        nested_res1.manifest_path.write_text(json.dumps(tampered_sha), encoding="utf-8")
        rebuilt_sha = build_user_rtl(nested_rtl, nested_build)
        assert not rebuilt_sha.cache_hit and rebuilt_sha.so_path.is_file()

        mdata2 = json.loads(rebuilt_sha.manifest_path.read_text(encoding="utf-8"))
        tampered_name = dict(mdata2)
        tampered_name["so_name"] = "../evil.so"
        rebuilt_sha.manifest_path.write_text(json.dumps(tampered_name), encoding="utf-8")
        rebuilt_name = build_user_rtl(nested_rtl, nested_build)
        assert not rebuilt_name.cache_hit and rebuilt_name.so_path.is_file()

        # Verify two subdirs with distinct local defs.svh each compile against their own header
        inc_a = d / "split_inc" / "a"
        inc_b = d / "split_inc" / "b"
        inc_a.mkdir(parents=True)
        inc_b.mkdir(parents=True)
        (inc_a / "defs.svh").write_text("localparam logic [7:0] VAL_A = 8'h11;\n", encoding="utf-8")
        (inc_b / "defs.svh").write_text("localparam logic [7:0] VAL_B = 8'h22;\n", encoding="utf-8")
        (inc_a / "leaf.sv").write_text(
            'module leaf(output logic [7:0] y); `include "defs.svh"\n assign y = VAL_A; endmodule\n',
            encoding="utf-8",
        )
        (inc_b / "top_split.sv").write_text(
            'module top_split(input logic [7:0] sw, output logic [7:0] led); `include "defs.svh"\n'
            "  logic [7:0] y; leaf u_l(.y(y)); assign led = sw ^ VAL_B ^ y; endmodule\n",
            encoding="utf-8",
        )
        split_res = build_user_rtl(d / "split_inc", cache_build, top="top_split")
        assert split_res.top_module == "top_split"
    print("PASS user_rtl.verilog-e2e")


def case_mixed_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-mix-e2e-") as td:
        d = Path(td)
        cache_build = d / "cache_build"

        # Mixed SV top + VHDL submodule (--top names the SV top)
        mix_dir = d / "mixed"
        mix_dir.mkdir()
        (mix_dir / "sub_inv.vhd").write_text(
            "library ieee; use ieee.std_logic_1164.all;\n"
            "entity sub_inv is port(a : in std_logic_vector(7 downto 0); y : out std_logic_vector(7 downto 0)); end;\n"
            "architecture rtl of sub_inv is\n"
            '  constant msg : string := "entity ghost is";\n'
            "begin\n"
            "  y <= not a;\n"
            "end;\n",
            encoding="utf-8",
        )
        (mix_dir / "top_mix.sv").write_text(
            "module top_mix(input logic [7:0] sw, output logic [7:0] led);\n"
            "  sub_inv u_inv(.a(sw), .y(led));\n"
            "endmodule\n",
            encoding="utf-8",
        )
        mix_res = build_user_rtl(mix_dir, cache_build, top="top_mix")
        assert mix_res.language == "mixed" and mix_res.top_module == "top_mix"
        with LiveSession(build_dir, mix_res.so_path, d) as sess:
            st = sess.probe("inputs", "0x3C", "0")
            assert st["leds"] == 0xC3, st

        # Pure VHDL with string literal containing "entity ghost is" must NOT trigger multi-entity ambiguity
        ghost_vhd = d / "real_only.vhd"
        ghost_vhd.write_text(
            "library ieee; use ieee.std_logic_1164.all;\n"
            "entity real_only is port(sw : in std_logic_vector(7 downto 0); led : out std_logic_vector(7 downto 0)); end;\n"
            "architecture rtl of real_only is\n"
            '  constant tag : string := "entity ghost is -- still string";\n'
            '  constant q : character := \'"\';\n'
            "begin\n"
            "  led <= sw;\n"
            "end;\n",
            encoding="utf-8",
        )
        ghost_res = build_user_rtl(ghost_vhd, cache_build)
        assert ghost_res.top_module == "real_only"
    print("PASS user_rtl.mixed-e2e")


def case_vhdl08_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-vhd08-") as td:
        d = Path(td)
        vhd = d / "blinky08.vhd"
        vhd.write_text(
            """library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity blinky08 is
  port (
    clk   : in  std_logic;
    rst   : in  std_logic;
    sw    : in  std_logic_vector(7 downto 0);
    led   : out std_logic_vector(7 downto 0)
  );
end entity;

architecture rtl of blinky08 is
  signal state : std_logic_vector(7 downto 0) := x"5A";
begin
  process(clk, rst)
  begin
    if rst = '1' then
      state <= x"5A";
    elsif rising_edge(clk) then
      state <= std_logic_vector(unsigned(sw) + to_unsigned(1, 8));
    end if;
  end process;
  led <= state;
end architecture;
""",
            encoding="utf-8",
        )
        xdc = d / "blinky08.xdc"
        xdc.write_text(
            "set_property PACKAGE_PIN Y9 [get_ports clk]\n"
            + "\n".join(
                f"set_property PACKAGE_PIN {ball} [get_ports {{sw[{i}]}}]"
                for i, ball in enumerate(["F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"])
            )
            + "\n"
            + "\n".join(
                f"set_property PACKAGE_PIN {ball} [get_ports {{led[{i}]}}]"
                for i, ball in enumerate(["T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"])
            )
            + "\n",
            encoding="utf-8",
        )
        res = build_user_rtl(vhd, d / "cache_build", xdc_path=xdc, vhdl_std="08")
        assert res.language == "vhdl" and res.vhdl_std == "08" and res.top_module == "blinky08"
        with LiveSession(build_dir, res.so_path, d) as sess:
            st0 = sess.probe("status")
            assert st0["leds"] == 0x5A, f"expected active-high rst auto-inversion -> 0x5A, got {st0['leds']:#x}"
            sess.probe("inputs", "0x29", "0")
            st1 = sess.probe("advance", "2")
            assert st1["leds"] == 0x2A, f"expected sw+1 = 0x2A, got {st1['leds']:#x}"

        # Verify multi-file VHDL package dependency order even when alphabetical order is reversed
        pkg_dir = d / "vhdl_pkg_order"
        pkg_dir.mkdir()
        (pkg_dir / "a_board.vhd").write_text(
            "library ieee; use ieee.std_logic_1164.all; use work.z_types.all;\n"
            "entity a_board is port(sw: in std_logic_vector(W-1 downto 0); led: out std_logic_vector(W-1 downto 0)); end;\n"
            "architecture rtl of a_board is begin led <= sw; end;\n",
            encoding="utf-8",
        )
        (pkg_dir / "z_types.vhd").write_text(
            "package z_types is constant W : integer := 8; end package;\n",
            encoding="utf-8",
        )
        pkg_res = build_user_rtl(pkg_dir, d / "cache_build", top="a_board", vhdl_std="08")
        assert pkg_res.top_module == "a_board"
    print("PASS user_rtl.vhdl08-e2e")


def case_vhdl93c_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-vhd93c-") as td:
        d = Path(td)
        vhd = d / "legacy93.vhd"
        vhd.write_text(
            """library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_unsigned.all;

entity legacy93 is
  port (
    clk   : in  std_logic;
    rst_n : in  std_logic;
    sw    : in  std_logic_vector(7 downto 0);
    led   : out std_logic_vector(7 downto 0)
  );
end legacy93;

architecture rtl of legacy93 is
  signal acc : std_logic_vector(7 downto 0) := "00001111";
begin
  process(clk, rst_n)
  begin
    if rst_n = '0' then
      acc <= "00001111";
    elsif rising_edge(clk) then
      acc <= sw + "00000011";
    end if;
  end process;
  led <= acc;
end rtl;
""",
            encoding="utf-8",
        )
        xdc = d / "legacy93.xdc"
        xdc.write_text(
            "set_property PACKAGE_PIN Y9 [get_ports clk]\n"
            + "\n".join(
                f"set_property PACKAGE_PIN {ball} [get_ports {{sw[{i}]}}]"
                for i, ball in enumerate(["F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"])
            )
            + "\n"
            + "\n".join(
                f"set_property PACKAGE_PIN {ball} [get_ports {{led[{i}]}}]"
                for i, ball in enumerate(["T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"])
            )
            + "\n",
            encoding="utf-8",
        )
        res = build_user_rtl(vhd, d / "cache_build", xdc_path=xdc, vhdl_std="93c")
        assert res.language == "vhdl" and res.vhdl_std == "93c" and res.top_module == "legacy93"
        with LiveSession(build_dir, res.so_path, d) as sess:
            st0 = sess.probe("status")
            assert st0["leds"] == 0x0F, f"expected 0x0F after reset, got {st0['leds']:#x}"
            sess.probe("inputs", "0x10", "0")
            st1 = sess.probe("advance", "2")
            assert st1["leds"] == 0x13, f"expected sw+3 = 0x13, got {st1['leds']:#x}"
    print("PASS user_rtl.vhdl93c-e2e")


def case_error_diagnostics(build_dir: Path | None = None) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-err-") as td:
        d = Path(td)
        cache_build = d / "cache_build"

        # 1. Verilog syntax error
        bad_v = d / "bad.sv"
        bad_v.write_text("module bad(input logic clk, output logic led; assign led = ;\n", encoding="utf-8")
        try:
            build_user_rtl(bad_v, cache_build)
        except UserRtlError as exc:
            assert "[stage: verilator-ast]" in str(exc) or "[stage: verilator-cc]" in str(exc), str(exc)
        else:
            raise AssertionError("expected UserRtlError on bad Verilog syntax")

        # 2. VHDL syntax error (only when GHDL is installed)
        from tools.user_rtl import _find_ghdl
        has_ghdl = True
        try:
            _find_ghdl()
        except UserRtlError:
            has_ghdl = False
        if has_ghdl:
            bad_vhd = d / "bad.vhd"
            bad_vhd.write_text(
                "entity bad is port ( clk : in std_logic ); end entity;\n"
                "architecture a of bad is begin broken <= ; end;\n",
                encoding="utf-8",
            )
            try:
                build_user_rtl(bad_vhd, cache_build)
            except UserRtlError as exc:
                assert "[stage: ghdl-analyze]" in str(exc), str(exc)
            else:
                raise AssertionError("expected UserRtlError on bad VHDL syntax")

        # 3. inout port rejection
        inout_v = d / "inout_top.sv"
        inout_v.write_text("module inout_top(input logic clk, inout wire io_pin); endmodule\n", encoding="utf-8")
        try:
            build_user_rtl(inout_v, cache_build)
        except UserRtlError as exc:
            assert "[stage: verilator-ast]" in str(exc) and "inout" in str(exc).lower(), str(exc)
        else:
            raise AssertionError("expected UserRtlError on inout port")

        # 3b. Unsupported macro-named / angle-bracket `include rejection (while comments/strings/ifdef pass)
        for bad_inc in ('`include `HDR\n', '`include HDR\n', '`include <defs.svh>\n'):
            macro_sv = d / "macro_inc.sv"
            macro_sv.write_text(
                f"module macro_inc(input logic [7:0] sw, output logic [7:0] led);\n"
                f"{bad_inc}"
                f"  assign led = sw;\n"
                f"endmodule\n",
                encoding="utf-8",
            )
            try:
                build_user_rtl(macro_sv, cache_build)
            except UserRtlError as exc:
                assert "[stage: verilog-include]" in str(exc), str(exc)
            else:
                raise AssertionError(f"expected UserRtlError on {bad_inc.strip()}")

        ok_comment_sv = d / "ok_inc_comments.sv"
        ok_comment_sv.write_text(
            "`ifdef UNUSED_MACRO\n`endif\n"
            "`define INCLUDE_LIKE 1\n"
            "// `include `HDR\n"
            "/* `include <foo.vh> */\n"
            'module ok_inc_comments(input logic [7:0] sw, output logic [7:0] led);\n'
            '  localparam byte S [0:11] = "`include `HDR";\n'
            "  assign led = sw ^ {7'b0, S[0][0]};\n"
            "endmodule\n",
            encoding="utf-8",
        )
        ok_comment_res = build_user_rtl(ok_comment_sv, cache_build)
        assert ok_comment_res.so_path.is_file()

        # 3c. Multi-dimensional packed port [1:0][32:0] and packed struct rejection
        md_sv = d / "md_packed.sv"
        md_sv.write_text(
            "module md_packed(input logic [7:0] sw, output logic [1:0][32:0] led);\n"
            "  assign led = {58'b0, sw};\n"
            "endmodule\n",
            encoding="utf-8",
        )
        try:
            build_user_rtl(md_sv, cache_build)
        except UserRtlError as exc:
            assert "[stage: verilator-ast]" in str(exc) and "1D packed" in str(exc), str(exc)
        else:
            raise AssertionError("expected UserRtlError on multi-dimensional packed port")

        struct_sv = d / "struct_packed.sv"
        struct_sv.write_text(
            "typedef struct packed { logic [3:0] a; logic [3:0] b; } p_t;\n"
            "module struct_packed(input logic [7:0] sw, output p_t led); assign led = sw; endmodule\n",
            encoding="utf-8",
        )
        try:
            build_user_rtl(struct_sv, cache_build)
        except UserRtlError as exc:
            assert "[stage: verilator-ast]" in str(exc), str(exc)
        else:
            raise AssertionError("expected UserRtlError on packed struct port")

        # 3d. Verilator $fatal returns non-zero ABI error without crashing worker/probe
        fatal_sv = d / "fatal_top.sv"
        fatal_sv.write_text(
            "module fatal_top(input logic [7:0] sw, output logic [7:0] led);\n"
            "  always_comb begin\n"
            "    led = sw;\n"
            '    if (sw == 8\'hFF) $fatal(1, "bad 0xFF");\n'
            "  end\n"
            "endmodule\n",
            encoding="utf-8",
        )
        fatal_res = build_user_rtl(fatal_sv, cache_build)
        if build_dir is not None:
            with LiveSession(build_dir, fatal_res.so_path, d) as sess:
                ok_st = sess.probe("inputs", "0x01", "0")
                assert ok_st["leds"] == 0x01, ok_st
                bad_proc = subprocess.run(
                    [str(build_dir / "vzlab-user-rtl-probe"), str(sess.sock), "inputs", "0xFF", "0"],
                    capture_output=True,
                    text=True,
                    timeout=10,
                    check=False,
                )
                assert bad_proc.returncode != 0, "expected non-zero probe failure on $fatal"
                assert "compiled model evaluation failed" in bad_proc.stderr, bad_proc.stderr
                # Worker process must remain alive in faulted state (state == 3)
                after_st = sess.probe("status")
                assert after_st["state"] == 3, after_st

        # 4. .xdc port mismatch
        good_v = d / "good.sv"
        good_v.write_text("module good(input logic clk, output logic [7:0] led); assign led = 8'h00; endmodule\n", encoding="utf-8")
        mismatch_xdc = d / "mismatch.xdc"
        mismatch_xdc.write_text("set_property PACKAGE_PIN Y9 [get_ports missing_clk]\n", encoding="utf-8")
        try:
            build_user_rtl(good_v, cache_build, xdc_path=mismatch_xdc)
        except UserRtlError as exc:
            assert "[stage: xdc-parse]" in str(exc) and "missing_clk" in str(exc), str(exc)
        else:
            raise AssertionError("expected UserRtlError on .xdc port mismatch")

        # 5. XDC with only IOSTANDARD (no PACKAGE_PIN) must fail even if reset_n exists
        no_pins_xdc = d / "no_pins.xdc"
        no_pins_xdc.write_text("set_property IOSTANDARD LVCMOS33 [get_ports reset_n]\n", encoding="utf-8")
        good_rst = d / "good_rst.sv"
        good_rst.write_text("module good_rst(input logic reset_n, output logic [7:0] led); assign led = {7'b0, reset_n}; endmodule\n", encoding="utf-8")
        try:
            build_user_rtl(good_rst, cache_build, xdc_path=no_pins_xdc)
        except UserRtlError as exc:
            assert "[stage: xdc-parse]" in str(exc), str(exc)
        else:
            raise AssertionError("expected UserRtlError on XDC with zero PACKAGE_PIN bindings")

        # 6. Conflicting conventional output destinations must fail
        conflict_sv = d / "conflict.sv"
        conflict_sv.write_text(
            "module conflict(input logic [7:0] sw, output logic [7:0] led, output logic [7:0] leds);\n"
            "  assign led = sw; assign leds = ~sw;\n"
            "endmodule\n",
            encoding="utf-8",
        )
        try:
            build_user_rtl(conflict_sv, cache_build)
        except UserRtlError as exc:
            assert "[stage: pin-map]" in str(exc), str(exc)
        else:
            raise AssertionError("expected UserRtlError on conflicting conventional outputs")

        # 7. scripts/lab.py CLI guardrails
        for bad_args in (
            ["--build", str(d), "--top", "foo"],
            ["--build", str(d), "--xdc", str(mismatch_xdc)],
            ["--build", str(d), "--vhdl-std", "93c"],
            ["--build", str(d), "--rebuild"],
            ["doctor", "--build", str(d), "--rtl", str(good_v)],
            ["--build", str(d), "--profile", "dma", "--rtl", str(good_v)],
        ):
            r = subprocess.run(
                [sys.executable, str(ROOT / "scripts/lab.py"), *bad_args],
                capture_output=True,
                text=True,
                timeout=10,
                check=False,
            )
            assert r.returncode == 2, f"expected argparse exit 2 for {bad_args}, got {r.returncode}: {r.stderr}"
    print("PASS user_rtl.error-diagnostics")


def case_pmod_ssd_e2e(build_dir: Path) -> None:
    """End-to-end custom Verilog dual-digit 7-seg mux RTL driving vzlab_pmod_ssd.so."""
    ssd_sv = """
module ssd_mux_top(
    input  logic       clk,
    input  logic [7:0] sw,
    output logic [6:0] seg,
    output logic       cat
);
    logic [7:0] div_cnt;
    always_ff @(posedge clk) begin
        div_cnt <= div_cnt + 8'd1;
    end
    assign cat = div_cnt[7]; // toggles every 128 cycles = 1.28 us

    function automatic logic [6:0] hex7(input logic [3:0] n);
        case (n)
            4'h0: hex7 = 7'h3F;
            4'h1: hex7 = 7'h06;
            4'h2: hex7 = 7'h5B;
            4'h3: hex7 = 7'h4F;
            4'h4: hex7 = 7'h66;
            4'h5: hex7 = 7'h6D;
            4'h6: hex7 = 7'h7D;
            4'h7: hex7 = 7'h07;
            4'h8: hex7 = 7'h7F;
            4'h9: hex7 = 7'h6F;
            4'hA: hex7 = 7'h77;
            4'hB: hex7 = 7'h7C;
            4'hC: hex7 = 7'h39;
            4'hD: hex7 = 7'h5E;
            4'hE: hex7 = 7'h79;
            default: hex7 = 7'h71;
        endcase
    endfunction

    always_comb begin
        seg = cat ? hex7(sw[7:4]) : hex7(sw[3:0]);
    end
endmodule
"""
    with tempfile.TemporaryDirectory(prefix="vzlab-ssd-e2e-") as td:
        d = Path(td)
        cache_build = d / "cache"
        cache_build.mkdir()
        rtl_file = d / "ssd_mux_top.sv"
        rtl_file.write_text(ssd_sv, encoding="utf-8")

        # 1. Single-header JA (pins 1..4 = seg[0..3], pins 7..9 = seg[4..6], pin 10 = cat)
        xdc_single = d / "ssd_ja.xdc"
        xdc_single.write_text(
            "\n".join([
                "set_property PACKAGE_PIN Y9   [get_ports clk]",
                "set_property PACKAGE_PIN F22  [get_ports {sw[0]}]",
                "set_property PACKAGE_PIN G22  [get_ports {sw[1]}]",
                "set_property PACKAGE_PIN H22  [get_ports {sw[2]}]",
                "set_property PACKAGE_PIN F21  [get_ports {sw[3]}]",
                "set_property PACKAGE_PIN H19  [get_ports {sw[4]}]",
                "set_property PACKAGE_PIN H18  [get_ports {sw[5]}]",
                "set_property PACKAGE_PIN H17  [get_ports {sw[6]}]",
                "set_property PACKAGE_PIN M15  [get_ports {sw[7]}]",
                "set_property PACKAGE_PIN Y11  [get_ports {seg[0]}]",
                "set_property PACKAGE_PIN AA11 [get_ports {seg[1]}]",
                "set_property PACKAGE_PIN Y10  [get_ports {seg[2]}]",
                "set_property PACKAGE_PIN AA9  [get_ports {seg[3]}]",
                "set_property PACKAGE_PIN AB11 [get_ports {seg[4]}]",
                "set_property PACKAGE_PIN AB10 [get_ports {seg[5]}]",
                "set_property PACKAGE_PIN AB9  [get_ports {seg[6]}]",
                "set_property PACKAGE_PIN AA8  [get_ports cat]",
            ]) + "\n",
            encoding="utf-8",
        )
        res_single = build_user_rtl(rtl_file, cache_build, xdc_path=xdc_single)
        assert res_single.pmod_ssd_hint == "single:JA", res_single.pmod_ssd_hint

        with LiveSession(build_dir, res_single.so_path, d) as sess:
            sess.probe("pmod_ssd", "JA")
            # Drive sw = 0x5A -> Digit 1 ('5' = 0x6D), Digit 0 ('A' = 0x77)
            sess.probe("inputs", "0x5A", "0")
            # Advance 2048 cycles (8 x 256 = 20.48 us => ~8 full CAT periods)
            for _ in range(8):
                st = sess.probe("advance", "256")
            ssd = st["pmod_ssd"]
            assert ssd["visual_valid"] is True, ssd
            assert ssd["port"] == 0 and ssd["dual_port"] == 255, ssd
            assert (ssd["flags"] & 0x03) == 0x03, f"expected VALID|MUX_ACTIVE, got {ssd}"
            assert ssd["digit_seg_mask"] == [0x77, 0x6D], ssd
            glow = ssd["seg_glow_q8"]
            for seg in range(7):
                if (0x77 >> seg) & 1:
                    assert glow[seg] >= 240, (seg, glow)
                else:
                    assert glow[seg] == 0, (seg, glow)
                if (0x6D >> seg) & 1:
                    assert glow[7 + seg] >= 240, (seg, glow)
                else:
                    assert glow[7 + seg] == 0, (seg, glow)

        # 2. Dual-header JA+JB (JA pins 1..4 = seg[0..3], JB pins 1..4 = seg[4..6], cat)
        xdc_dual = d / "ssd_jajb.xdc"
        xdc_dual.write_text(
            "\n".join([
                "set_property PACKAGE_PIN Y9   [get_ports clk]",
                "set_property PACKAGE_PIN F22  [get_ports {sw[0]}]",
                "set_property PACKAGE_PIN G22  [get_ports {sw[1]}]",
                "set_property PACKAGE_PIN H22  [get_ports {sw[2]}]",
                "set_property PACKAGE_PIN F21  [get_ports {sw[3]}]",
                "set_property PACKAGE_PIN H19  [get_ports {sw[4]}]",
                "set_property PACKAGE_PIN H18  [get_ports {sw[5]}]",
                "set_property PACKAGE_PIN H17  [get_ports {sw[6]}]",
                "set_property PACKAGE_PIN M15  [get_ports {sw[7]}]",
                "set_property PACKAGE_PIN Y11  [get_ports {seg[0]}]",
                "set_property PACKAGE_PIN AA11 [get_ports {seg[1]}]",
                "set_property PACKAGE_PIN Y10  [get_ports {seg[2]}]",
                "set_property PACKAGE_PIN AA9  [get_ports {seg[3]}]",
                "set_property PACKAGE_PIN W12  [get_ports {seg[4]}]",
                "set_property PACKAGE_PIN W11  [get_ports {seg[5]}]",
                "set_property PACKAGE_PIN V10  [get_ports {seg[6]}]",
                "set_property PACKAGE_PIN W8   [get_ports cat]",
            ]) + "\n",
            encoding="utf-8",
        )
        res_dual = build_user_rtl(rtl_file, cache_build, xdc_path=xdc_dual)
        assert res_dual.pmod_ssd_hint == "dual:JA+JB", res_dual.pmod_ssd_hint

        with LiveSession(build_dir, res_dual.so_path, d) as sess:
            sess.probe("pmod_ssd", "JA", "JB")
            # Drive sw = 0x42 -> Digit 1 ('4' = 0x66), Digit 0 ('2' = 0x5B)
            sess.probe("inputs", "0x42", "0")
            for _ in range(8):
                st = sess.probe("advance", "256")
            ssd = st["pmod_ssd"]
            assert ssd["visual_valid"] is True, ssd
            assert ssd["port"] == 0 and ssd["dual_port"] == 1, ssd
            assert (ssd["flags"] & 0x03) == 0x03, f"expected VALID|MUX_ACTIVE, got {ssd}"
            assert ssd["digit_seg_mask"] == [0x5B, 0x66], ssd
            glow = ssd["seg_glow_q8"]
            for seg in range(7):
                if (0x5B >> seg) & 1:
                    assert glow[seg] >= 240, (seg, glow)
                else:
                    assert glow[seg] == 0, (seg, glow)
                if (0x66 >> seg) & 1:
                    assert glow[7 + seg] >= 240, (seg, glow)
                else:
                    assert glow[7 + seg] == 0, (seg, glow)
    print("PASS user_rtl.pmod-ssd-e2e (single JA & dual JA+JB Verilog mux)")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--case",
        required=True,
        choices=["xdc-parser", "verilog-e2e", "mixed-e2e", "vhdl08-e2e", "vhdl93c-e2e", "error-diagnostics", "pmod-ssd-e2e"],
    )
    parser.add_argument("--build", type=Path)
    args = parser.parse_args()

    if args.case == "xdc-parser":
        case_xdc_parser()
    elif args.case == "error-diagnostics":
        case_error_diagnostics(args.build.resolve() if args.build else None)
    else:
        if not args.build:
            parser.error("--build is required for live e2e cases")
        b = args.build.resolve()
        if args.case == "verilog-e2e":
            case_verilog_e2e(b)
        elif args.case == "mixed-e2e":
            case_mixed_e2e(b)
        elif args.case == "vhdl08-e2e":
            case_vhdl08_e2e(b)
        elif args.case == "vhdl93c-e2e":
            case_vhdl93c_e2e(b)
        elif args.case == "pmod-ssd-e2e":
            case_pmod_ssd_e2e(b)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
