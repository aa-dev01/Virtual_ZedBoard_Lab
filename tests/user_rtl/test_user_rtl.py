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

from tools.user_rtl import (
    BINDINGS_TSV_HEADER,
    PinBinding,
    UserRtlError,
    _compute_effective_sources,
    _run,
    build_user_rtl,
    render_bindings_tsv,
    RtlPort,
    _binding_report,
    _map_ports_conventional,
)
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
    def __init__(
        self,
        build_dir: Path,
        so_path: Path,
        runtime_dir: Path,
        extra_env: dict[str, str] | None = None,
    ) -> None:
        self.build_dir = build_dir
        self.so_path = so_path
        self.sock = runtime_dir / "ctl.sock"
        self.extra_env = extra_env
        self.proc: subprocess.Popen[str] | None = None

    def __enter__(self) -> "LiveSession":
        env = None
        if self.extra_env:
            env = dict(os.environ)
            env.update(self.extra_env)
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
            env=env,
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
        assert res.ignored_clocks == 1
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

        # 8. bench3d --rtl-bindings TSV: exact header, '-' for unbound balls, tabs/newlines sanitized
        tsv = render_bindings_tsv(
            [
                PinBinding("switches", 0, "en", "en", 0, "INPUT", ball="F22"),
                PinBinding("leds", 5, "led", "led", 5, "OUTPUT", ball="W22"),
                PinBinding("reset_n", 0, "rst", "rst", 0, "INPUT", inverted=True, ball=None),
                PinBinding("leds", 0, "x", "bad\tname\n", 0, "OUTPUT", ball="T22"),
            ],
            "counter\ttop",
        )
        tsv_lines = tsv.splitlines()
        assert tsv_lines[0] == "# vzlab-rtl-bindings v1 top=counter top", tsv_lines[0]
        assert tsv_lines[1] == BINDINGS_TSV_HEADER == "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted"
        assert tsv_lines[2] == "F22\tswitches\t0\ten\t0\tINPUT\t0", tsv_lines[2]
        assert tsv_lines[3] == "W22\tleds\t5\tled\t5\tOUTPUT\t0", tsv_lines[3]
        assert tsv_lines[4] == "-\treset_n\t0\trst\t0\tINPUT\t1", tsv_lines[4]
        assert tsv_lines[5] == "T22\tleds\t0\tbad name\t0\tOUTPUT\t0", tsv_lines[5]
        assert all(len(line.split("\t")) == 7 for line in tsv_lines[1:]) and tsv.endswith("\n")
        # 9. Inputs without a pin travel to the studio as comment lines older readers ignore
        def one_bit(name: str, direction: str = "INPUT") -> RtlPort:
            return RtlPort(orig_name=name, cxx_name=name, direction=direction, width=1, left=0, right=0, is_vector=False)

        led = one_bit("led", "OUTPUT")
        for name in ("clk_100", "CLK100MHZ", "sysclk", "sys_clk", "clk_i", "i_clk", "clk_in", "GCLK"):
            got = _map_ports_conventional([one_bit(name), led], "top")
            assert [(b.signal, b.port_orig) for b in got] == [("clk", name), ("leds", "led")], (name, got)
        for ports, clocks in (
            ([one_bit("clk"), one_bit("clk_100")], ["clk"]),  # an exact name wins
            ([one_bit("clk_100"), one_bit("sysclk")], []),  # two candidates: never guess
            ([one_bit("clk_en"), one_bit("clk_div")], []),  # not clocks by name
        ):
            got = _map_ports_conventional([*ports, led], "top")
            assert [b.port_orig for b in got if b.signal == "clk"] == clocks, got
        got = _map_ports_conventional([one_bit("btn_c"), one_bit("btn_up"), led], "top")
        assert [(b.signal, b.index) for b in got if b.signal == "buttons"] == [("buttons", 0), ("buttons", 4)], got

        ports = [one_bit("clk_100"), one_bit("sysclk"), one_bit("mode"), led]
        bound = _map_ports_conventional(ports, "top")
        notes = render_bindings_tsv(bound, "top", _binding_report(ports, bound, 0)).splitlines()[2:]
        assert notes == ["# unbound\tclk_100", "# unbound\tsysclk", "# unbound\tmode", "# deadclock\tclk_100",
                         "-\tleds\t0\tled\t0\tOUTPUT\t0"], notes
        for names, noted in ((["none"], ["# unbound\tnone"]), (["clk"], [])):  # a port may be called "none"
            ports = [*(one_bit(name) for name in names), led]
            bound = _map_ports_conventional(ports, "top")
            tsv = render_bindings_tsv(bound, "top", _binding_report(ports, bound, 0))
            assert [line for line in tsv.splitlines() if line.startswith("# unbound")] == noted, tsv
        for names, dead in ((["my_clock"], "my_clock"), (["clk", "my_clock"], None), (["mode"], None)):
            ports = [*(one_bit(n) for n in names), led]
            bound = _map_ports_conventional(ports, "top")
            assert ("probable dead clock: " + dead if dead else "Driven") in _binding_report(ports, bound, 0), names
            assert dead or "dead clock" not in _binding_report(ports, bound, 0), names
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

        # bench3d --rtl-bindings: bindings.tsv sits beside manifest.json (schema 1) on miss, hit and rebuild
        tsv_path = res1.so_path.parent / "bindings.tsv"
        for res in (res1, res2, res3):
            assert res.bindings_tsv_path == tsv_path, res.bindings_tsv_path
        assert tsv_path.is_file() and not tsv_path.is_symlink() and (tsv_path.stat().st_mode & 0o777) == 0o644
        tsv_text = tsv_path.read_text(encoding="utf-8")
        tsv_lines = tsv_text.splitlines()
        assert tsv_lines[0] == "# vzlab-rtl-bindings v1 top=custom_board", tsv_lines[0]
        assert tsv_lines[1] == BINDINGS_TSV_HEADER
        assert "F22\tswitches\t0\tsw\t0\tINPUT\t0" in tsv_lines, tsv_lines
        assert "W22\tleds\t5\tled\t5\tOUTPUT\t0" in tsv_lines, tsv_lines
        assert "W12\tpmod\t8\tjb_in\t0\tINPUT\t0" in tsv_lines, tsv_lines
        manifest_doc = json.loads(res3.manifest_path.read_text(encoding="utf-8"))
        assert manifest_doc["schema"] == 1 and manifest_doc["bindings_tsv"] == str(tsv_path), manifest_doc
        # Older cache entries (no bindings.tsv) are completed on the next cache hit.
        tsv_path.unlink()
        res_old = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc)
        assert res_old.cache_hit and tsv_path.read_text(encoding="utf-8") == tsv_text
        # A planted symlink is replaced by a regular file; its target is never written through.
        decoy = d / "decoy.tsv"
        decoy.write_text("decoy\n", encoding="utf-8")
        tsv_path.unlink()
        tsv_path.symlink_to(decoy)
        res_link = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc)
        assert res_link.cache_hit and res_link.bindings_tsv_path == tsv_path
        assert not tsv_path.is_symlink() and tsv_path.read_text(encoding="utf-8") == tsv_text
        assert decoy.read_text(encoding="utf-8") == "decoy\n"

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

        # Sparse ascending and nonzero descending ports use declared bits in labels only.
        asc_dir = d / "asc_proj"
        asc_dir.mkdir()
        asc_sv = asc_dir / "asc_top.sv"
        asc_sv.write_text(
            "module asc_top(input logic [0:7] sw, input logic clk_100, output logic [15:8] led);\n"
            "  assign led = {sw[0], 6\'b0, ~sw[7]};\n"
            "endmodule\n",
            encoding="utf-8",
        )
        asc_xdc = d / "asc.xdc"
        asc_xdc.write_text(
            "create_clock -period 8.0 [get_ports clk_100]\n"
            "set_property PACKAGE_PIN F22 [get_ports {sw[0]}]\n"
            "set_property PACKAGE_PIN G22 [get_ports {sw[7]}]\n"
            "set_property PACKAGE_PIN T22 [get_ports {led[15]}]\n"
            "set_property PACKAGE_PIN T21 [get_ports {led[8]}]\n",
            encoding="utf-8",
        )
        asc_res1 = build_user_rtl(asc_dir, asc_dir / "build", xdc_path=asc_xdc)
        asc_res2 = build_user_rtl(asc_dir, asc_dir / "build", xdc_path=asc_xdc)
        assert asc_res2.cache_hit and asc_res2.cache_key == asc_res1.cache_key
        assert [(b.source_bit, b.port_bit) for b in asc_res2.bindings] == [(0, 7), (7, 0), (15, 7), (8, 0)]
        exported = asc_res2.bindings_tsv_path.read_text().splitlines()
        assert "# range\tsw\tto" in exported and "# range\tled\tdownto" in exported
        assert "F22\tswitches\t0\tsw\t0\tINPUT\t0" in exported and "G22\tswitches\t1\tsw\t7\tINPUT\t0" in exported
        assert "T22\tleds\t0\tled\t15\tOUTPUT\t0" in exported and "T21\tleds\t1\tled\t8\tOUTPUT\t0" in exported
        report = asc_res2.binding_report
        assert report == asc_res1.binding_report and "sw[0]<-F22" in report and "sw[6]" in report
        assert "probable dead clock: clk_100" in report and "create_clock" in report and "100 MHz" in report
        with LiveSession(build_dir, asc_res1.so_path, d) as asc_sess:
            # Physical switches 0 and 1 map to sw[0] and sw[7].
            st_a = asc_sess.probe("inputs", "0x01", "0")
            assert st_a["leds"] == 0x03, st_a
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
    sw    : in  std_logic_vector(0 to 7);
    led   : out std_logic_vector(15 downto 8)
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
                f"set_property PACKAGE_PIN {ball} [get_ports {{sw[{7-i}]}}]"
                for i, ball in enumerate(["F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"])
            )
            + "\n"
            + "\n".join(
                f"set_property PACKAGE_PIN {ball} [get_ports {{led[{i+8}]}}]"
                for i, ball in enumerate(["T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"])
            )
            + "\n",
            encoding="utf-8",
        )
        res = build_user_rtl(vhd, d / "cache_build", xdc_path=xdc, vhdl_std="08")
        assert res.language == "vhdl" and res.vhdl_std == "08" and res.top_module == "blinky08"
        assert "# range\tsw\tto" in res.bindings_tsv_path.read_text()
        assert "T22\tleds\t0\tled\t8\tOUTPUT\t0" in res.bindings_tsv_path.read_text()
        with LiveSession(build_dir, res.so_path, d) as sess:
            st0 = sess.probe("status")
            assert st0["leds"] == 0x5A, f"expected active-high rst auto-inversion -> 0x5A, got {st0['leds']:#x}"
            sess.probe("inputs", "0x29", "0")
            st1 = sess.probe("advance", "2")
            assert st1["leds"] == 0x2A, f"expected sw+1 = 0x2A, got {st1['leds']:#x}"

        # Omitted VHDL port mode defaults to `in`: identical bindings/report to explicit `in`.
        omit_dir = d / "vhdl_omitted_mode"
        omit_dir.mkdir()
        omit_vhd = omit_dir / "blinky08.vhd"
        omit_vhd.write_text(
            vhd.read_text(encoding="utf-8").replace(
                "sw    : in  std_logic_vector(0 to 7)", "sw    : std_logic_vector(0 to 7)"
            ),
            encoding="utf-8",
        )
        assert "sw    : std_logic_vector(0 to 7)" in omit_vhd.read_text(encoding="utf-8")
        omit_res = build_user_rtl(omit_vhd, d / "cache_omit", xdc_path=xdc, vhdl_std="08")
        assert omit_res.bindings_tsv_path.read_text() == res.bindings_tsv_path.read_text(), (
            "omitted-mode and explicit-in VHDL ports must yield identical bindings.tsv"
        )
        assert omit_res.bindings == res.bindings
        assert omit_res.binding_report == res.binding_report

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
    env = os.environ.copy()
    noisy = [sys.executable, "-c", "import sys; print('a'*1000000); print('FIRST'+'b'*1000000+'LAST',file=sys.stderr)"]
    output = _run(noisy, "bounded", env)
    assert len(output.stdout) == len(output.stderr) == 16384
    # The first error explains the rest, so a long log keeps its beginning as well as its end.
    assert output.stderr.startswith("FIRST") and output.stderr.endswith("LAST\n")
    with tempfile.TemporaryDirectory() as td:
        target = Path(td) / "synthesis.v"
        _run(noisy, "stream", env, stdout_path=target)
        assert target.stat().st_size == 1000001
        for cancel in (False, True):
            pid_file = Path(td) / f"descendant-{cancel}"
            command = [sys.executable, "-c", "import os,time,sys; pid=os.fork(); "
                       "pid and open(sys.argv[1],'w').write(str(pid)); time.sleep(20)", str(pid_file)]

            def check_cancel() -> None:
                if cancel and pid_file.exists() and pid_file.stat().st_size:
                    raise UserRtlError("cancelled")

            try:
                _run(command, "owned", env, timeout=0.5, cancel_check=check_cancel)
                raise AssertionError("compiler unexpectedly completed")
            except UserRtlError as exc:
                assert ("cancelled" if cancel else "timed out") in str(exc)
            status = Path("/proc") / pid_file.read_text() / "stat"
            for _ in range(100):
                try:
                    if status.read_text().split()[2] == "Z":
                        break
                except (FileNotFoundError, ProcessLookupError):
                    break  # gone before the open, or between the open and the read
                time.sleep(0.01)
            else:
                raise AssertionError("compiler descendant survived")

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
            # The message names the user's file, not the private build snapshot.
            assert str(bad_v) in str(exc) and ".tmp-" not in str(exc), str(exc)
        else:
            raise AssertionError("expected UserRtlError on bad Verilog syntax")

        # 1b. What Vivado only warns about builds here too: register initial values and truncation.
        student_v = d / "student" / "blink.v"
        student_v.parent.mkdir()
        student_v.write_text(
            "module blink(input GCLK, input [7:0] SW, output reg [7:0] LD);\n"
            "  reg [3:0] n = 0;\n"
            "  always @(posedge GCLK) begin n <= n + 1; LD <= n; end\n"
            "endmodule\n", encoding="utf-8")
        assert build_user_rtl(student_v, cache_build).top_module == "blink"

        # 1c. What Vivado rejects still fails: two clocked blocks drive one register.
        multi_v = d / "multi" / "multi.v"
        multi_v.parent.mkdir()
        for second_edge in ("negedge", "posedge"):
            multi_v.write_text(
                "module multi(input GCLK, input [7:0] SW, output reg [7:0] LD);\n"
                "  always @(posedge GCLK) LD <= SW;\n"
                f"  always @({second_edge} GCLK) LD <= ~SW;\n"
                "endmodule\n", encoding="utf-8")
            try:
                build_user_rtl(multi_v, cache_build)
            except UserRtlError as exc:
                assert "MULTIDRIVEN" in str(exc) and str(multi_v) in str(exc), str(exc)
            else:
                raise AssertionError(f"expected UserRtlError on a register with two drivers ({second_edge})")

        # 1d. One block per bit of a register is a single driver per net, so it builds.
        multi_v.write_text(
            "module multi(input GCLK, input [7:0] SW, output reg [7:0] LD);\n"
            "  always @(posedge GCLK) LD[3:0] <= SW[3:0];\n"
            "  always @(posedge GCLK) LD[7:4] <= SW[7:4];\n"
            "endmodule\n", encoding="utf-8")
        assert build_user_rtl(multi_v, cache_build).top_module == "multi"

        # 1e. Folder and file names may hold spaces and umlauts, for VHDL too.
        from tools.user_rtl import _find_ghdl
        try:
            _find_ghdl()
        except UserRtlError:
            pass
        else:
            umlaut = d / "Übung 1" / "Zähler.vhd"
            umlaut.parent.mkdir()
            good = ("library ieee;\nuse ieee.std_logic_1164.all;\n"
                    "entity zaehler is port(clk: in std_logic; sw: in std_logic_vector(7 downto 0);\n"
                    "  led: out std_logic_vector(7 downto 0)); end;\n"
                    "architecture r of zaehler is begin led <= sw; end;\n")
            umlaut.write_text(good, encoding="utf-8")
            assert build_user_rtl(umlaut, d / "Bau größe").top_module == "zaehler"
            umlaut.write_text(good.replace("led <= sw", "led <= swx"), encoding="utf-8")
            try:
                build_user_rtl(umlaut, d / "Bau größe")
            except UserRtlError as exc:
                assert f"{umlaut}:5:" in str(exc) and "vzlab_src_" not in str(exc), str(exc)
            else:
                raise AssertionError("expected UserRtlError on an unknown VHDL name")

        # 2. VHDL syntax error (only when GHDL is installed)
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


def _is_release_build(build_dir: Path) -> bool:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return False
    text = cache.read_text(encoding="utf-8", errors="replace")
    is_rel = "CMAKE_BUILD_TYPE:STRING=Release" in text
    has_san = "-fsanitize=" in text
    return is_rel and not has_san


def _rising_edges(time_ps: int, half_period_ps: int = 5000) -> int:
    return (time_ps + half_period_ps) // (2 * half_period_ps)


def case_vhdl_unused_lib(build_dir: Path) -> None:
    """Verify unused Vivado `library <name>;` VHDL drop-in sanitization, line preservation, and live parity."""
    with tempfile.TemporaryDirectory(prefix="vzlab-vhdl-unused-lib-") as td:
        d = Path(td)
        cache_build = d / "cache"
        cache_build.mkdir()

        # 1. Drop-in VHDL with unused `library tzlib;` and multi-lib `library ieee, unused_foo, unused_bar;`
        #    plus comment/string mentions that must not confuse the sanitizer.
        vhd = d / "tz_unused_lib.vhd"
        orig_text = (
            "library ieee, unused_foo, unused_bar;\n"
            "library tzlib;\n"
            "use ieee.std_logic_1164.all;\n"
            "use ieee.numeric_std.all;\n"
            "-- library fake_comment_lib;\n"
            "entity tz_unused_lib is\n"
            "  port (\n"
            "    clk  : in  std_logic;\n"
            "    btnc : in  std_logic;\n"
            "    sw   : in  std_logic_vector(7 downto 0);\n"
            "    led  : out std_logic_vector(7 downto 0)\n"
            "  );\n"
            "end entity;\n"
            "architecture rtl of tz_unused_lib is\n"
            '  constant tag : string := "library tzlib; tzlib.unused";\n'
            "  signal cnt : unsigned(5 downto 0) := (others => '0');\n"
            "begin\n"
            "  process(clk, btnc)\n"
            "  begin\n"
            "    if btnc = '1' then\n"
            "      cnt <= (others => '0');\n"
            "    elsif rising_edge(clk) then\n"
            "      cnt <= cnt + 1;\n"
            "    end if;\n"
            "  end process;\n"
            "  led <= sw(7 downto 6) & std_logic_vector(cnt);\n"
            "end architecture;\n"
        )
        vhd.write_text(orig_text, encoding="utf-8")

        res = build_user_rtl(vhd, cache_build, vhdl_std="08")
        assert res.language == "vhdl" and res.top_module == "tz_unused_lib", res
        assert res.batch_tier == "tier3b", f"expected tier3b for pure posedge VHDL counter, got {res.batch_tier}"
        # Original file on disk must NEVER be mutated!
        assert vhd.read_text(encoding="utf-8") == orig_text

        with LiveSession(build_dir, res.so_path, d) as sess:
            st_rst = sess.probe("inputs", "0xC0", "0x01")
            assert st_rst["leds"] == 0xC0, st_rst
            st_rel = sess.probe("inputs", "0xC0", "0x00")
            e0 = _rising_edges(st_rel["time_ps"])
            st_adv = sess.probe("advance", "13")
            e1 = _rising_edges(st_adv["time_ps"])
            expected = 0xC0 | ((e1 - e0) & 0x3F)
            assert st_adv["leds"] == expected, (st_adv, expected, e0, e1)

        # 2. Line numbers must be preserved after sanitizing unused library declarations.
        err_vhd = d / "line_preserve.vhd"
        err_vhd.write_text(
            "library ieee;\n"
            "library tzlib;\n"
            "use ieee.std_logic_1164.all;\n"
            "entity line_preserve is\n"
            "  port ( sw : in std_logic_vector(7 downto 0); led : out std_logic_vector(7 downto 0) );\n"
            "end entity;\n"
            "architecture rtl of line_preserve is\n"
            "begin\n"
            "  -- intentional syntax error on line 10\n"
            "  led <= sw + ;\n"
            "end architecture;\n",
            encoding="utf-8",
        )
        try:
            build_user_rtl(err_vhd, cache_build, vhdl_std="08")
        except UserRtlError as exc:
            msg = str(exc)
            assert "[stage: ghdl-analyze]" in msg and ":10:" in msg, msg
        else:
            raise AssertionError("expected UserRtlError on line 10 syntax error")

        # 3. Actually referenced non-standard library must NOT be stripped (genuine missing-library error).
        used_vhd = d / "used_unknown_lib.vhd"
        used_vhd.write_text(
            "library ieee;\n"
            "library my_missing_lib;\n"
            "use ieee.std_logic_1164.all;\n"
            "use my_missing_lib.my_pkg.all;\n"
            "entity used_unknown_lib is\n"
            "  port ( sw : in std_logic_vector(7 downto 0); led : out std_logic_vector(7 downto 0) );\n"
            "end entity;\n"
            "architecture rtl of used_unknown_lib is begin led <= sw; end architecture;\n",
            encoding="utf-8",
        )
        try:
            build_user_rtl(used_vhd, cache_build, vhdl_std="08")
        except UserRtlError as exc:
            msg = str(exc)
            assert "[stage: ghdl-analyze]" in msg and "my_missing_lib" in msg, msg
        else:
            raise AssertionError("expected UserRtlError when referenced unknown library is missing")
    print("PASS user_rtl.vhdl-unused-lib")


def case_fast_path_perf(build_dir: Path) -> None:
    """Verify 4-tier codegen selection, 64-state parity + async BTNC reset, adaptive PWM,
    MaxSpeed >= 100 Mcyc/s (Release), RealTime1x (~100 MHz +/-15%), TargetHz, and $fatal fault."""
    is_release = _is_release_build(build_dir)
    with tempfile.TemporaryDirectory(prefix="vzlab-fast-perf-") as td:
        d = Path(td)
        cache_build = d / "cache"
        cache_build.mkdir()

        # 1. Verify all 4 static analysis tiers in UserRtlResult and manifest.json
        tz_sv = d / "teiler_zaehler_sim.sv"
        tz_sv.write_text(
            """
module teiler_zaehler_sim (
    input  logic       clk,
    input  logic [7:0] sw,
    input  logic [4:0] btn,
    output logic [7:0] led
);
    logic [23:0] div_cnt;
    logic [5:0]  bin_cnt;
    logic [23:0] div_lim;

    always_comb begin
        case (sw)
            8'h00:   div_lim = 24'd0;          // 1 cycle/step (fast 64-state + high-freq PWM)
            8'h01:   div_lim = 24'd15;         // 16 cycles/step
            8'hFF:   div_lim = 24'd9_999_999;  // 10M cycles/step (10 Hz @ 100 MHz)
            default: div_lim = 24'd999;
        endcase
    end

    always_ff @(posedge clk or posedge btn[0]) begin
        if (btn[0]) begin
            div_cnt <= 24'd0;
            bin_cnt <= 6'd0;
        end else if (div_cnt >= div_lim) begin
            div_cnt <= 24'd0;
            bin_cnt <= bin_cnt + 6'd1;
        end else begin
            div_cnt <= div_cnt + 24'd1;
        end
    end

    assign led = {2'b00, bin_cnt};
endmodule
""",
            encoding="utf-8",
        )
        res_t3b = build_user_rtl(tz_sv, cache_build)
        assert res_t3b.batch_tier == "tier3b", res_t3b
        m_t3b = json.loads(res_t3b.manifest_path.read_text(encoding="utf-8"))
        assert m_t3b["schema"] == 1 and m_t3b["batch_tier"] == "tier3b", m_t3b

        bram_sv = d / "bram_t3a.sv"
        bram_sv.write_text(
            "module bram_t3a(input logic clk, input logic [7:0] sw, output logic [7:0] led);\n"
            "  logic [31:0] mem [0:2047];\n"
            "  logic [10:0] idx;\n"
            "  always_ff @(posedge clk) begin\n"
            "    mem[idx] <= {24'd0, sw} + {21'd0, idx};\n"
            "    idx <= idx + 11'd1;\n"
            "    led <= mem[idx][7:0];\n"
            "  end\n"
            "endmodule\n",
            encoding="utf-8",
        )
        res_t3a = build_user_rtl(bram_sv, cache_build)
        assert res_t3a.batch_tier == "tier3a", res_t3a

        ddr_sv = d / "ddr_t15.sv"
        ddr_sv.write_text(
            "module ddr_t15(input logic clk, input logic [7:0] sw, output logic [7:0] led);\n"
            "  logic [3:0] p, n;\n"
            "  always_ff @(posedge clk) p <= p + sw[3:0] + 4'd1;\n"
            "  always_ff @(negedge clk) n <= n + 4'd1;\n"
            "  assign led = {n, p};\n"
            "endmodule\n",
            encoding="utf-8",
        )
        res_t15 = build_user_rtl(ddr_sv, cache_build)
        assert res_t15.batch_tier == "tier1.5", res_t15

        fatal_clk_sv = d / "fatal_clk_t1.sv"
        fatal_clk_sv.write_text(
            "module fatal_clk_t1(input logic clk, input logic [7:0] sw, output logic [7:0] led);\n"
            "  logic [19:0] cnt;\n"
            "  always_ff @(posedge clk) begin\n"
            "    cnt <= cnt + 20'd1;\n"
            '    if (sw == 8\'hEE && cnt == 20\'d50000) $fatal(1, "fast-path fatal trip");\n'
            "  end\n"
            "  assign led = cnt[7:0];\n"
            "endmodule\n",
            encoding="utf-8",
        )
        res_t1 = build_user_rtl(fatal_clk_sv, cache_build)
        assert res_t1.batch_tier == "tier1", res_t1

        # 2. Live 64-state parity + async BTNC reset + PWM adaptive breaking + MaxSpeed + RealTime1x
        with LiveSession(build_dir, res_t3b.so_path, d) as sess:
            # Release initial reset window first
            sess.probe("advance", "4")

            # Assert async BTNC reset clears counter immediately while paused (no rising clock needed)
            sess.probe("inputs", "0x00", "0x00")
            st_nonzero = sess.probe("advance", "7")
            assert st_nonzero["leds"] != 0, st_nonzero
            st_btnc = sess.probe("inputs", "0x00", "0x01")
            assert st_btnc["leds"] == 0, f"async BTNC reset failed immediately: {st_btnc}"

            # Walk all 64 states sequentially (sw=0x00 -> period=1) and assert exact parity
            st_rel = sess.probe("inputs", "0x00", "0x00")
            e_base = _rising_edges(st_rel["time_ps"])
            seen_states: set[int] = {st_rel["leds"]}
            for _ in range(64):
                st_i = sess.probe("advance", "1")
                e_cur = _rising_edges(st_i["time_ps"])
                exp_led = (e_cur - e_base) & 0x3F
                assert st_i["leds"] == exp_led, (st_i, exp_led, e_base, e_cur)
                seen_states.add(st_i["leds"])
            assert len(seen_states) == 64, f"expected all 64 states, saw {len(seen_states)}"

            # High-frequency PWM adaptive breaking check (sw=0x00 -> LED0 toggles every 10ns)
            sess.probe("inputs", "0x00", "0x01")
            sess.probe("inputs", "0x00", "0x00")
            sess.probe("resume")
            time.sleep(0.15)
            st_pwm = sess.probe("pause")
            duty = st_pwm["led_duty_q16"]
            assert 20000 <= duty[0] <= 45536, f"expected ~50% PWM duty on LED0, got {duty}"
            # Static LD13 POWER (ch 8) and LD12 DONE (ch 9) must stay 65535 (kPlStaticLedMask intact)
            assert duty[8] == 65535 and duty[9] == 65535, f"static LED mask broken: {duty}"

            # Multi-cycle fast-path exact parity with sw=0x01 (period=16)
            sess.probe("inputs", "0x01", "0x01")
            st_rel16 = sess.probe("inputs", "0x01", "0x00")
            e16_base = _rising_edges(st_rel16["time_ps"])
            sess.probe("resume")
            time.sleep(0.10)
            st_p16 = sess.probe("pause")
            e16_end = _rising_edges(st_p16["time_ps"])
            assert e16_end - e16_base > 100_000, f"fast-path did not advance rapidly: {e16_end - e16_base}"
            exp16 = ((e16_end - e16_base) // 16) & 0x3F
            assert st_p16["leds"] == exp16, (st_p16, exp16, e16_base, e16_end)

            # MaxSpeed benchmark on teiler_zaehler workload (sw=0xFF -> 10M cycle divider)
            sess.probe("inputs", "0xFF", "0x01")
            st_max_rel = sess.probe("inputs", "0xFF", "0x00")
            e_max_base = _rising_edges(st_max_rel["time_ps"])
            sess.probe("pacing", "max")
            t0 = time.monotonic()
            st_r0 = sess.probe("resume")
            time.sleep(0.35)
            st_r1 = sess.probe("pause")
            dt_max = time.monotonic() - t0
            d_cyc_max = st_r1["cycles"] - st_r0["cycles"]
            mcyc_max = d_cyc_max / (dt_max * 1e6)
            e_max_end = _rising_edges(st_r1["time_ps"])
            exp_max = ((e_max_end - e_max_base) // 10_000_000) & 0x3F
            assert st_r1["leds"] == exp_max, (st_r1, exp_max, e_max_base, e_max_end)
            print(f"BENCH teiler_zaehler MaxSpeed: {mcyc_max:.2f} Mcyc/s ({d_cyc_max} cycles in {dt_max:.3f}s)")
            if is_release:
                assert mcyc_max >= 100.0, f"MaxSpeed below 100 Mcyc/s floor: {mcyc_max:.2f} Mcyc/s"
            else:
                assert mcyc_max >= 5.0, f"UBSan/Debug MaxSpeed unexpectedly slow: {mcyc_max:.2f} Mcyc/s"

            # RealTime1x pacing via kOpSimPacingSet (~100 MHz +/- 15% in Release)
            sess.probe("pacing", "realtime")
            st_rt0 = sess.probe("resume")
            t_rt0 = time.monotonic()
            time.sleep(0.50)
            st_rt1 = sess.probe("pause")
            dt_rt = time.monotonic() - t_rt0
            d_cyc_rt = st_rt1["cycles"] - st_rt0["cycles"]
            mcyc_rt = d_cyc_rt / (dt_rt * 1e6)
            print(f"BENCH teiler_zaehler RealTime1x: {mcyc_rt:.2f} Mcyc/s ({d_cyc_rt} cycles in {dt_rt:.3f}s)")
            if is_release:
                assert 85.0 <= mcyc_rt <= 115.0, f"RealTime1x outside 100 MHz +/-15%: {mcyc_rt:.2f} Mcyc/s"
            else:
                assert mcyc_rt <= 115.0 and d_cyc_rt > 100_000, f"UBSan RealTime1x unexpected: {mcyc_rt:.2f} Mcyc/s"

            # TargetHz pacing (20 MHz)
            sess.probe("pacing", "hz", "20000000")
            st_hz0 = sess.probe("resume")
            t_hz0 = time.monotonic()
            time.sleep(0.30)
            st_hz1 = sess.probe("pause")
            dt_hz = time.monotonic() - t_hz0
            mcyc_hz = (st_hz1["cycles"] - st_hz0["cycles"]) / (dt_hz * 1e6)
            print(f"BENCH teiler_zaehler TargetHz(20M): {mcyc_hz:.2f} Mcyc/s")
            if is_release:
                assert 15.0 <= mcyc_hz <= 25.0, f"TargetHz(20M) out of range: {mcyc_hz:.2f} Mcyc/s"
            else:
                assert mcyc_hz <= 25.0, f"UBSan TargetHz(20M) exceeded cap: {mcyc_hz:.2f} Mcyc/s"

            # Invalid SimPacingCommand rejection must fail cleanly without hurting session
            for bad_args in (("pacing", "raw", "99", "0", "0"), ("pacing", "raw", "1", "2", "0"), ("pacing", "raw", "1", "9", "0")):
                bad_p = subprocess.run(
                    [str(build_dir / "vzlab-user-rtl-probe"), str(sess.sock), *bad_args],
                    capture_output=True,
                    text=True,
                    timeout=10,
                    check=False,
                )
                assert bad_p.returncode != 0, f"expected rejection for {bad_args}"
            st_alive = sess.probe("status")
            assert st_alive["state"] == 1, st_alive

            # Verify async BTNC reset immediately after fast-path pause
            st_btnc2 = sess.probe("inputs", "0xFF", "0x01")
            assert st_btnc2["leds"] == 0, st_btnc2

        # 3. $fatal during fast-path resume must cleanly transition worker to ipc::State::faulted (state == 3)
        with LiveSession(build_dir, res_t1.so_path, d) as sess:
            sess.probe("inputs", "0xEE", "0x00")
            sess.probe("resume")
            deadline = time.monotonic() + 5.0
            faulted = False
            while time.monotonic() < deadline:
                st = sess.probe("status")
                if st["state"] == 3:
                    faulted = True
                    break
                time.sleep(0.02)
            assert faulted, "expected worker to transition cleanly to ipc::State::faulted on $fatal in fast-path"
    print("PASS user_rtl.fast-path-perf")


def case_fast_path_vga_pmod_parity(build_dir: Path) -> None:
    """Bit-exact VGA + Pmod SSD parity across fast-path -> analyzer arm + fault injection -> fast-path return."""
    import importlib.util

    vga_spec = importlib.util.spec_from_file_location("vzlab_vga_e2e", ROOT / "tests" / "vga" / "test_vga_e2e.py")
    assert vga_spec is not None and vga_spec.loader is not None
    vga_mod = importlib.util.module_from_spec(vga_spec)
    vga_spec.loader.exec_module(vga_mod)

    combo_sv = """
module vga_ssd_combo_top (
    input  logic       clk,
    input  logic       reset_n,
    input  logic [7:0] sw,
    output logic [7:0] led,
    output logic [3:0] vga_r,
    output logic [3:0] vga_g,
    output logic [3:0] vga_b,
    output logic       vga_hs,
    output logic       vga_vs,
    output logic [6:0] seg,
    output logic       cat
);
    vga_bars_core #(
        .H_ACT(160), .H_FP(4), .H_SYNC(24), .H_BP(12),
        .V_ACT(120), .V_FP(3), .V_SYNC(2),  .V_BP(7),
        .DIV(1)
    ) u_vga (
        .clk(clk), .reset_n(reset_n),
        .vga_r(vga_r), .vga_g(vga_g), .vga_b(vga_b),
        .vga_hs(vga_hs), .vga_vs(vga_vs)
    );

    logic [7:0] div_cnt;
    always_ff @(posedge clk or negedge reset_n) begin
        if (!reset_n) div_cnt <= 8'd0;
        else          div_cnt <= div_cnt + 8'd1;
    end
    assign cat = div_cnt[7];
    assign led = sw;

    function automatic logic [6:0] hex7(input logic [3:0] n);
        case (n)
            4'h0: hex7 = 7'h3F; 4'h1: hex7 = 7'h06; 4'h2: hex7 = 7'h5B; 4'h3: hex7 = 7'h4F;
            4'h4: hex7 = 7'h66; 4'h5: hex7 = 7'h6D; 4'h6: hex7 = 7'h7D; 4'h7: hex7 = 7'h07;
            4'h8: hex7 = 7'h7F; 4'h9: hex7 = 7'h6F; 4'hA: hex7 = 7'h77; 4'hB: hex7 = 7'h7C;
            4'hC: hex7 = 7'h39; 4'hD: hex7 = 7'h5E; 4'hE: hex7 = 7'h79; default: hex7 = 7'h71;
        endcase
    endfunction

    always_comb begin
        seg = cat ? hex7(sw[7:4]) : hex7(sw[3:0]);
    end
endmodule
"""
    xdc_text = "\n".join([
        "set_property PACKAGE_PIN Y9   [get_ports clk]",
        "set_property PACKAGE_PIN F22  [get_ports {sw[0]}]",
        "set_property PACKAGE_PIN G22  [get_ports {sw[1]}]",
        "set_property PACKAGE_PIN H22  [get_ports {sw[2]}]",
        "set_property PACKAGE_PIN F21  [get_ports {sw[3]}]",
        "set_property PACKAGE_PIN H19  [get_ports {sw[4]}]",
        "set_property PACKAGE_PIN H18  [get_ports {sw[5]}]",
        "set_property PACKAGE_PIN H17  [get_ports {sw[6]}]",
        "set_property PACKAGE_PIN M15  [get_ports {sw[7]}]",
        "set_property PACKAGE_PIN T22  [get_ports {led[0]}]",
        "set_property PACKAGE_PIN T21  [get_ports {led[1]}]",
        "set_property PACKAGE_PIN U22  [get_ports {led[2]}]",
        "set_property PACKAGE_PIN U21  [get_ports {led[3]}]",
        "set_property PACKAGE_PIN V22  [get_ports {led[4]}]",
        "set_property PACKAGE_PIN W22  [get_ports {led[5]}]",
        "set_property PACKAGE_PIN U19  [get_ports {led[6]}]",
        "set_property PACKAGE_PIN U14  [get_ports {led[7]}]",
        "set_property PACKAGE_PIN V20  [get_ports {vga_r[0]}]",
        "set_property PACKAGE_PIN U20  [get_ports {vga_r[1]}]",
        "set_property PACKAGE_PIN V19  [get_ports {vga_r[2]}]",
        "set_property PACKAGE_PIN V18  [get_ports {vga_r[3]}]",
        "set_property PACKAGE_PIN AB22 [get_ports {vga_g[0]}]",
        "set_property PACKAGE_PIN AA22 [get_ports {vga_g[1]}]",
        "set_property PACKAGE_PIN AB21 [get_ports {vga_g[2]}]",
        "set_property PACKAGE_PIN AA21 [get_ports {vga_g[3]}]",
        "set_property PACKAGE_PIN Y21  [get_ports {vga_b[0]}]",
        "set_property PACKAGE_PIN Y20  [get_ports {vga_b[1]}]",
        "set_property PACKAGE_PIN AB20 [get_ports {vga_b[2]}]",
        "set_property PACKAGE_PIN AB19 [get_ports {vga_b[3]}]",
        "set_property PACKAGE_PIN AA19 [get_ports vga_hs]",
        "set_property PACKAGE_PIN Y19  [get_ports vga_vs]",
        "set_property PACKAGE_PIN Y11  [get_ports {seg[0]}]",
        "set_property PACKAGE_PIN AA11 [get_ports {seg[1]}]",
        "set_property PACKAGE_PIN Y10  [get_ports {seg[2]}]",
        "set_property PACKAGE_PIN AA9  [get_ports {seg[3]}]",
        "set_property PACKAGE_PIN AB11 [get_ports {seg[4]}]",
        "set_property PACKAGE_PIN AB10 [get_ports {seg[5]}]",
        "set_property PACKAGE_PIN AB9  [get_ports {seg[6]}]",
        "set_property PACKAGE_PIN AA8  [get_ports cat]",
    ]) + "\n"

    def assert_ssd(st: dict, want_d0: int, want_d1: int, *, require_zero_unlit: bool = True) -> None:
        ssd = st["pmod_ssd"]
        assert ssd["visual_valid"] is True, ssd
        assert (ssd["flags"] & 0x03) == 0x03, f"expected VALID|MUX_ACTIVE, got {ssd}"
        assert ssd["digit_seg_mask"] == [want_d0, want_d1], (ssd, hex(want_d0), hex(want_d1))
        glow = ssd["seg_glow_q8"]
        for seg in range(7):
            if (want_d0 >> seg) & 1:
                assert glow[seg] >= 240, (seg, glow)
            elif require_zero_unlit:
                assert glow[seg] == 0, (seg, glow)
            if (want_d1 >> seg) & 1:
                assert glow[7 + seg] >= 240, (seg, glow)
            elif require_zero_unlit:
                assert glow[7 + seg] == 0, (seg, glow)

    with tempfile.TemporaryDirectory(prefix="vzlab-vga-pmod-parity-") as td:
        d = Path(td)
        rtl = d / "rtl"
        rtl.mkdir()
        (rtl / "vga_bars_core.v").write_text(
            (ROOT / "tests" / "vga" / "fixtures" / "vga_bars_core.v").read_text(encoding="utf-8"),
            encoding="utf-8",
        )
        (rtl / "vga_ssd_combo_top.sv").write_text(combo_sv, encoding="utf-8")
        xdc = d / "combo.xdc"
        xdc.write_text(xdc_text, encoding="utf-8")

        res = build_user_rtl(rtl, d / "cache", top="vga_ssd_combo_top", xdc_path=xdc)
        assert res.has_vga and res.has_pmod and res.batch_tier == "tier3b", res
        expected_bars = vga_mod.bars_image(160, 120)

        with LiveSession(build_dir, res.so_path, d, extra_env={"VZLAB_VGA_COMMIT": "every-frame"}) as sess:
            sess.probe("pmod_ssd", "JA")
            sess.probe("inputs", "0x5A", "0")  # '5'=0x6D, 'A'=0x77

            # Phase 1: Pure fast-path (Tier 3b + bulk VGA + Pmod SSD exact-timestamp callback)
            info1 = vga_mod.run_probe(build_dir, sess.sock, "capture", "--min-frames", "3", "--timeout-ms", "30000")
            vga_mod.check_frame(info1, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=expected_bars, min_frames=3)
            st1 = sess.probe("status")
            assert st1["leds"] == 0x5A, st1
            assert_ssd(st1, 0x77, 0x6D)

            # Phase 2: Fallback to slow SystemC path (analyzer armed + LED stuck1 fault injected)
            sess.probe("analyzer_arm")
            sess.probe("fault_inject", "18", "stuck1", "0x01")
            sess.probe("inputs", "0x42", "0")  # '4'=0x66, '2'=0x5B; led[0] forced 1 -> 0x43
            target_f2 = max(info1["frame_seq"], info1["frames_decoded"]) + 2
            info2 = vga_mod.run_probe(
                build_dir, sess.sock, "capture", "--min-frames", str(target_f2), "--timeout-ms", "30000"
            )
            vga_mod.check_frame(
                info2, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=expected_bars, min_frames=target_f2
            )
            st2 = sess.probe("status")
            assert st2["leds"] == 0x43, f"expected stuck1 fault on LED0 (0x43), got {st2['leds']:#x}"
            assert_ssd(st2, 0x5B, 0x66, require_zero_unlit=False)
            # Segments turned off in 0x42 vs 0x5A must actively decay (< 255) across the slow frames
            assert st2["pmod_ssd"]["seg_glow_q8"][2] < 255, st2["pmod_ssd"]

            # Phase 3: Clear fault + disarm analyzer -> return seamlessly to fast-path
            # Run enough frames (~800 = ~211ms > 13*tau) in fast-path so previous POV glow decays to 0.
            sess.probe("fault_clear", "all")
            sess.probe("analyzer_disarm")
            sess.probe("inputs", "0xA5", "0")  # 'A'=0x77, '5'=0x6D
            target_f3 = max(info2["frame_seq"], info2["frames_decoded"]) + 800
            info3 = vga_mod.run_probe(
                build_dir, sess.sock, "capture", "--min-frames", str(target_f3), "--timeout-ms", "60000"
            )
            vga_mod.check_frame(
                info3, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=expected_bars, min_frames=target_f3
            )
            st3 = sess.probe("status")
            assert st3["leds"] == 0xA5, st3
            assert_ssd(st3, 0x6D, 0x77, require_zero_unlit=True)
    print("PASS user_rtl.fast-path-vga-pmod-parity")


def case_vivado(build: Path) -> None:
    from unittest.mock import patch
    import zipfile
    from tools.user_rtl import build_vivado_rtl
    from tools.vivado_xpr import open_vivado_project

    with tempfile.TemporaryDirectory(prefix="vzlab-xpr-") as tmp:
        d = Path(tmp)
        project = d / "demo.xpr"
        archive = d / "demo.xpr.zip"
        design = d / "demo.srcs"
        design.mkdir()
        (design / "demo.vhd").write_text("""library ieee;
use ieee.std_logic_1164.all;
entity demo is port (button : in std_logic; lamp : out std_logic); end entity;
architecture rtl of demo is begin
  process(all) begin lamp <= button; end process;
end architecture;
""")
        (d / "a.xdc").write_text("set_property PACKAGE_PIN F22 [get_ports button]\n")
        (d / "b.xdc").write_text("set_property PACKAGE_PIN T22 [get_ports lamp]\n")
        xml = r"""<Project><FileSets>
<FileSet Name="rtl" Type="DesignSrcs">
<File Path="$PSRCDIR\demo.vhd"><FileInfo>
<Attr Name="FileType" Val="VHDL 2008"/><Attr Name="Library" Val="my_lib"/>
</FileInfo></File>
<File Path="disabled.vhd"><FileInfo><Attr Name="IsEnabled" Val="0"/></FileInfo></File>
<File Path="sim.v"><FileInfo><Attr Name="UsedIn" Val="simulation"/></FileInfo></File>
<File Path="archive_project_summary.txt"/>
<Config><Option Name="TopModule" Val="demo"/></Config></FileSet>
<FileSet Name="sim_1" Type="SimulationSrcs"><File Path="tb.vhd"/></FileSet>
<FileSet Name="pins" Type="Constrs"><File Path="$PPRDIR/a.xdc"/>
<File Path="b.xdc"><FileInfo><Attr Name="UsedIn" Val="implementation"/></FileInfo></File>
</FileSet></FileSets><Runs><Run Id="synth_1"/>
<Run Type="Ft3:Synth" State="current" SrcSet="rtl" ConstrsSet="pins"/></Runs></Project>"""
        project.write_text(xml)
        with open_vivado_project(project) as parsed:
            assert len(parsed.sources) == 1 and parsed.sources[0].vhdl_2008
            assert parsed.sources[0].library == "my_lib"
            assert parsed.constraints == [d / "a.xdc", d / "b.xdc"]
        result = build_vivado_rtl(project, build)
        assert result.top_module == "demo" and result.vhdl_std == "08"
        assert len(result.bindings) == 2
        with LiveSession(build, result.so_path, d) as sess:
            sess.probe("inputs", "1", "0")
            assert sess.probe("status")["leds"] == 1
        with zipfile.ZipFile(archive, "w") as out:
            for file in [project, design / "demo.vhd", d / "a.xdc", d / "b.xdc"]:
                out.write(file, "nested/" + str(file.relative_to(d)))
        with open_vivado_project(archive) as parsed:
            extracted = parsed.path
        assert not extracted.exists()
        launch = [sys.executable, str(ROOT / "scripts/lab.py"), "--build", str(build),
                  "--profile", "pl", "--xpr", str(archive), "--headless", "--duration", "1"]
        subprocess.run(launch, check=True, timeout=60)
        assert build_vivado_rtl(archive, build).cache_hit
        (d / "disabled.vhd").write_text("package extra is end package;\n")
        project.write_text(xml.replace('Val="0"', 'Val="1"'))
        assert build_vivado_rtl(project, build).cache_key != result.cache_key

        project.write_text(xml.replace('Val="demo"', 'Val="bad_top"').replace("a.xdc", "missing.xdc"))
        override = d / "override.xdc"
        override.write_text((d / "a.xdc").read_text() + (d / "b.xdc").read_text())
        cli = [sys.executable, str(ROOT / "tools/user_rtl.py"), "--build", str(build),
               "--xpr", str(project), "--top", "demo", "--xdc", str(override)]
        assert json.loads(subprocess.check_output(cli, timeout=60))["top_module"] == "demo"
        for cmd in (cli, launch):
            bad = subprocess.run([*cmd, "--rtl", str(design)], capture_output=True, text=True, timeout=10)
            assert bad.returncode == 2 and "--xpr" in bad.stderr and "--rtl" in bad.stderr

        board = (design / "demo.vhd").read_text().replace("demo", "board")
        (d / "a.vhd").write_text(board)
        (d / "b.vhd").write_text(board.replace("<= button", "<= not button"))
        qualified = """<Project><FileSets><FileSet Name="sources_1" Type="DesignSrcs">
<File Path="core.xci"><FileInfo><Attr Name="UsedIn" Val="synthesis"/>
<Attr Name="AutoDisabled" Val="1"/></FileInfo></File>
<File Path="a.vhd"><FileInfo SFType="VHDL2008"><Attr Name="Library" Val="lib_a"/></FileInfo></File>
<File Path="b.vhd"><FileInfo SFType="VHDL 2008"><Attr Name="Library" Val="lib_b"/></FileInfo></File>
<Config><Option Name="TopModule" Val="board"/><Option Name="TopLib" Val="lib_a"/></Config>
</FileSet></FileSets></Project>"""
        for lib, expected in (("lib_a", 1), ("lib_b", 0)):
            project.write_text(qualified.replace('Name="TopLib" Val="lib_a"', f'Name="TopLib" Val="{lib}"'))
            with open_vivado_project(project) as parsed:
                assert parsed.top_lib == lib and len(parsed.sources) == 2
                assert all(source.vhdl_2008 for source in parsed.sources)
            model = build_vivado_rtl(project, build, xdc_path=override)
            with LiveSession(build, model.so_path, d) as sess:
                sess.probe("inputs", "1", "0")
                assert sess.probe("status")["leds"] == expected

        vector = board.replace("button : in std_logic", "sw : in std_logic_vector(7 downto 0)").replace(
            "<= button", "<= sw(0)")
        (d / "a.vhd").write_text(vector)
        (d / "b.vhd").write_text(vector.replace("7 downto 0", "0 to 7"))
        vector_xdc = d / "vector.xdc"
        balls = ["F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"]
        vector_xdc.write_text("".join(
            f"set_property PACKAGE_PIN {ball} [get_ports {{sw[{7-i}]}}]\n"
            for i, ball in enumerate(balls)
        ) + (d / "b.xdc").read_text())
        a, b = [line for line in qualified.splitlines() if 'Path="a.vhd"' in line or 'Path="b.vhd"' in line]
        for xml_order in (qualified, qualified.replace(f"{a}\n{b}", f"{b}\n{a}")):
            project.write_text(xml_order)
            model = build_vivado_rtl(project, build, xdc_path=vector_xdc)
            rows = model.bindings_tsv_path.read_text().splitlines()
            assert "# range\tsw\tdownto" in rows
            switches = {b.ball: (b.source_bit, b.port_bit) for b in model.bindings if b.port_orig == "sw"}
            for i, ball in enumerate(balls):
                assert switches[ball] == (7 - i, 7 - i)
                assert f"{ball}\tswitches\t{i}\tsw\t{7-i}\tINPUT\t0" in rows

        project.write_text("""<Project><FileSets><FileSet Name="sources_1" Type="DesignSrcs">
<File Path="demo.v"/><Config><Option Name="TopModule" Val="demo"/></Config>
</FileSet></FileSets></Project>""")
        optional = """`ifdef OPTIONAL
`include "missing_optional.vh"
`endif
module demo(input button, output lamp);
assign lamp = button;
endmodule
"""
        (d / "demo.v").write_text(optional)
        assert json.loads(subprocess.check_output(cli, timeout=60))["top_module"] == "demo"
        for name in ("missing_optional.vh", "../escape.vh"):
            with zipfile.ZipFile(archive, "w") as out:
                out.write(project, project.name)
                out.writestr("demo.v", optional.replace("missing_optional.vh", name))
            if name.startswith(".."):
                try:
                    build_vivado_rtl(archive, build, xdc_path=override)
                except UserRtlError as exc:
                    assert "unsafe archive include" in str(exc)
                else:
                    raise AssertionError("accepted escaping archive include")
            else:
                assert build_vivado_rtl(archive, build, xdc_path=override).top_module == "demo"

        caller = d / "caller"
        caller.mkdir()
        (caller / "defs.vh").write_text("`define VALUE button\n")
        with zipfile.ZipFile(archive, "w") as out:
            out.write(project, project.name)
            out.writestr("demo.v", """`include "defs.vh"
module demo(input button, output lamp);
assign lamp = `VALUE;
endmodule
""")
        archive_cli = [str(archive) if arg == str(project) else arg for arg in cli]
        missing = subprocess.run(archive_cli, cwd=caller, capture_output=True, text=True, timeout=60)
        assert missing.returncode != 0 and "verilator-ast" in missing.stderr and "defs.vh" in missing.stderr, missing

        def reject(path, reason):
            try:
                with open_vivado_project(path):
                    raise AssertionError(f"accepted invalid project: {reason}")
            except ValueError as exc:
                assert reason in str(exc), exc

        for ext in ("bd", "xci", "xcix"):
            project.write_text(xml.replace("archive_project_summary.txt", "core." + ext))
            reject(project, "core." + ext)
        with patch("tools.vivado_xpr.MAX_BYTES", 10):
            reject(archive, "size limit")
        with patch("tools.vivado_xpr.MAX_ENTRIES", 1):
            reject(archive, "too many")
        for filename in ("../evil.vhd", "C:\\evil.vhd", "/evil", "link"):
            with zipfile.ZipFile(archive, "w") as out:
                info = zipfile.ZipInfo(filename)
                if filename == "link":
                    info.external_attr = 0o120777 << 16
                out.writestr(info, "target")
            reject(archive, "unsafe")
        with zipfile.ZipFile(archive, "w") as out:
            out.writestr("a.xpr", xml.replace("$PSRCDIR", ".."))
        reject(archive, "escapes")
        with zipfile.ZipFile(archive, "a") as out:
            out.writestr("b.xpr", xml)
        reject(archive, "exactly one")
        archive.write_bytes(b"bad")
        reject(archive, "cannot read")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--case",
        required=True,
        choices=[
            "vivado",
            "xdc-parser",
            "verilog-e2e",
            "mixed-e2e",
            "vhdl08-e2e",
            "vhdl93c-e2e",
            "vhdl-unused-lib",
            "fast-path-perf",
            "fast-path-vga-pmod-parity",
            "error-diagnostics",
            "pmod-ssd-e2e",
        ],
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
        if args.case == "vivado":
            case_vivado(b)
        elif args.case == "verilog-e2e":
            case_verilog_e2e(b)
        elif args.case == "mixed-e2e":
            case_mixed_e2e(b)
        elif args.case == "vhdl08-e2e":
            case_vhdl08_e2e(b)
        elif args.case == "vhdl93c-e2e":
            case_vhdl93c_e2e(b)
        elif args.case == "vhdl-unused-lib":
            case_vhdl_unused_lib(b)
        elif args.case == "fast-path-perf":
            case_fast_path_perf(b)
        elif args.case == "fast-path-vga-pmod-parity":
            case_fast_path_vga_pmod_parity(b)
        elif args.case == "pmod-ssd-e2e":
            case_pmod_ssd_e2e(b)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
