#!/usr/bin/env python3
"""CTest suite for Phase 7 M1: ZedBoard XDC parsing, user RTL ingestion, and live IPC."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from unittest.mock import patch
import zipfile

TESTS_DIR = Path(__file__).resolve().parents[1]
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from _harness import (  # noqa: E402
    ROOT, LiveSession, ZED_BTN_BALLS, ZED_LED_BALLS, ZED_PMOD_BALLS, ZED_SW_BALLS, ZED_VGA_BALLS,
    expect_error, require, xdc_bus,
)
from tools.user_rtl import (  # noqa: E402
    BINDINGS_TSV_HEADER, PinBinding, RtlPort, UserRtlError, _binding_report, _compute_effective_sources,
    _find_ghdl, _map_ports_conventional, _run, build_user_rtl, build_vivado_rtl, render_bindings_tsv,
)
from tools.vivado_xpr import open_vivado_project  # noqa: E402
from tools.zedboard_xdc import XdcParseError, parse_xdc  # noqa: E402


def _has_ghdl() -> bool:
    try:
        _find_ghdl()
        return True
    except UserRtlError:
        return False


def _is_release_build(build_dir: Path) -> bool:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return False
    txt = cache.read_text(encoding="utf-8", errors="replace")
    return "CMAKE_BUILD_TYPE:STRING=Release" in txt and "-fsanitize=" not in txt


def _rising_edges(time_ps: int, half_period_ps: int = 5000) -> int:
    return (time_ps + half_period_ps) // (2 * half_period_ps)


def _assert_ssd(st: dict, want_d0: int, want_d1: int, *, zero_unlit: bool = True,
                port: int | None = None, dual_port: int | None = None) -> None:
    ssd = st["pmod_ssd"]
    require(ssd["visual_valid"] is True and (ssd["flags"] & 3) == 3, ssd)
    if port is not None:
        require(ssd["port"] == port and ssd["dual_port"] == dual_port, ssd)
    require(ssd["digit_seg_mask"] == [want_d0, want_d1], (ssd, hex(want_d0), hex(want_d1)))
    glow = ssd["seg_glow_q8"]
    for seg in range(7):
        for off, mask in ((0, want_d0), (7, want_d1)):
            if (mask >> seg) & 1:
                require(glow[off + seg] >= 240, (off + seg, glow))
            elif zero_unlit:
                require(glow[off + seg] == 0, (off + seg, glow))


def case_xdc_parser() -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-xdc-test-") as td:
        d = Path(td)
        valid = d / "valid.xdc"
        valid.write_text(
            "# ZedBoard Rev D.2\n"
            "set_property PACKAGE_PIN Y9 [get_ports clk]; # inline\n"
            "set_property IOSTANDARD LVCMOS33 [get_ports clk]\n"
            "create_clock -period 10.000 -name gclk [get_ports clk]\n"
            "set_input_delay -clock gclk 1.0 [get_ports {sw[0]}]\n"
            "set_property -dict {\n  PACKAGE_PIN F22\n  IOSTANDARD LVCMOS33\n} [get_ports {sw[0]}]\n"
            'set_property PACKAGE_PIN T22 [get_ports {led[0]}]\n'
            'set_property PACKAGE_PIN T21 [get_ports "LD1"]\n'
            'set_property PACKAGE_PIN Y20 [get_ports {VGA_B1}]\n'
            'set_property PACKAGE_PIN V20 [get_ports "{vga_r[0]}"]\n'
            'set_property PACKAGE_PIN U20 [get_ports "vga_r\\[1\\]"]\n'
            'set_property PACKAGE_PIN AA19 [get_ports VGA_HS]\n'
            'set_property PACKAGE_PIN P16 [get_ports btnc]\n', encoding="utf-8")
        res = parse_xdc(valid)
        by_b = {b.ball: (b.signal, b.index, b.port_name, b.bit_index) for b in res.bindings}
        require(res.ignored_clocks == 1 and res.pmod_ssd_hint is None and len(by_b) == 9, res)
        for ball, want in (
            ("Y9", ("clk", 0, "clk", None)), ("F22", ("switches", 0, "sw", 0)),
            ("T22", ("leds", 0, "led", 0)), ("T21", ("leds", 1, "LD1", None)),
            ("Y20", ("vga_b", 1, "VGA_B1", None)), ("V20", ("vga_r", 0, "vga_r", 0)),
            ("AA19", ("vga_hs", 0, "VGA_HS", None)),
        ):
            require(by_b[ball] == want, (ball, by_b[ball], want))

        for name, txt, substr in (
            ("bad_ball.xdc", "set_property PACKAGE_PIN Z99 [get_ports clk]\n", "Z99"),
            ("dup_ball.xdc", "set_property PACKAGE_PIN Y9 [get_ports clk]\nset_property PACKAGE_PIN Y9 [get_ports clk2]\n", "duplicate"),
            ("dup_port.xdc", "set_property PACKAGE_PIN T22 [get_ports {led[0]}]\nset_property PACKAGE_PIN T21 [get_ports {led[0]}]\n", "led[0]"),
            ("malformed.xdc", "set_property PACKAGE_PIN T22 [get_ports {led[0]}] extra\n", ""),
            ("unsemi.xdc", "set_property PACKAGE_PIN T22 [get_ports {led[0]}] # extra\n", ""),
        ):
            p = d / name
            p.write_text(txt, encoding="utf-8")
            expect_error(lambda p=p: parse_xdc(p), XdcParseError, "[stage: xdc-parse]", substr, lower=bool(substr == "duplicate"))

        bad_utf8 = d / "bad_utf8.xdc"
        bad_utf8.write_bytes(b"\xff\xfePACKAGE_PIN\n")
        expect_error(lambda: parse_xdc(bad_utf8), XdcParseError, "[stage: xdc-parse]")

        huge = d / "huge.xdc"
        for expr in ("9" * 5000, "65536", "-65536", "9999999"):
            huge.write_text(f"set_property PACKAGE_PIN T22 [get_ports {{led[{expr}]}}]\n", encoding="utf-8")
            expect_error(lambda: parse_xdc(huge), XdcParseError, "[stage: xdc-parse]")
        huge.write_text(f"set_property PACKAGE_PIN T22 [get_ports {{led[{'9' * 5000}]}}]\n", encoding="utf-8")
        sub = subprocess.run([sys.executable, str(ROOT / "tools/zedboard_xdc.py"), str(huge)],
                             env={**os.environ, "PYTHONINTMAXSTRDIGITS": "0"}, capture_output=True, text=True, timeout=10)
        require(sub.returncode != 0 and "[stage: xdc-parse]" in sub.stderr, sub.stderr)

        # Dual & single Pmod SSD detection + partial non-match + backslash continuation
        for tag, balls in (("dual:JA+JB", ZED_PMOD_BALLS["JA"][:4] + ZED_PMOD_BALLS["JB"][:4]),
                           ("dual:JC+JD", ZED_PMOD_BALLS["JC"][:4] + ZED_PMOD_BALLS["JD"][:4])):
            p = d / f"{tag.replace(':', '_')}.xdc"
            p.write_text(xdc_bus("seg", balls), encoding="utf-8")
            require(parse_xdc(p).pmod_ssd_hint == tag, tag)
        for hdr, balls in ZED_PMOD_BALLS.items():
            p = d / f"single_{hdr}.xdc"
            p.write_text(xdc_bus("p", balls), encoding="utf-8")
            require(parse_xdc(p).pmod_ssd_hint == f"single:{hdr}", hdr)

        part = d / "partial.xdc"
        part.write_text("set_property -dict { \\\n  PACKAGE_PIN Y11 \\\n  IOSTANDARD LVCMOS33 \\\n} [get_ports {p[0]}]\n"
                        "set_property PACKAGE_PIN W12 [get_ports {p[1]}]\n", encoding="utf-8")
        pres = parse_xdc(part)
        require(pres.pmod_ssd_hint is None and len(pres.bindings) == 2, pres)

        jc_neg = d / "jc_neg.xdc"
        jc_neg.write_bytes(
            b"# continued comment \\\r\nset_property PACKAGE_PIN Z99 [get_ports ignored]\r\n"
            b"# even backslashes \\\\\n"
            b"set_property PACKAGE_PIN Y4 [get_ports {jc_p[0]}]\nset_property PACKAGE_PIN AA4 [get_ports {jc_p[1]}]\n"
            b"set_property PACKAGE_PIN T4 [get_ports {jc_p[2]}]\nset_property PACKAGE_PIN U4 [get_ports {jc_p[3]}]\n"
            b"set_property PACKAGE_PIN F22 [get_ports {sw[-1]}]\n")
        jb = {b.ball: b for b in parse_xdc(jc_neg).bindings}
        require(len(jb) == 5 and (jb["Y4"].signal, jb["Y4"].index, jb["Y4"].line) == ("pmod", 18, 4)
                and (jb["AA4"].index, jb["T4"].index, jb["U4"].index) == (19, 22, 23)
                and (jb["F22"].port_name, jb["F22"].bit_index) == ("sw", -1), jb)

        # Non-UTF-8 `include rewrite + bindings.tsv + conventional clock/button mapping
        eff = _compute_effective_sources({"src/top.v": b'`include "defs.vh"\n// caf\xe9\nmodule m; endmodule\n'},
                                         [], {"src/top.v": {"defs.vh": "src/inc/defs.vh"}})
        require(eff["src/top.v"] == b'`include "src/inc/defs.vh"\n// caf\xe9\nmodule m; endmodule\n', eff)
        tsv = render_bindings_tsv([
            PinBinding("switches", 0, "en", "en", 0, "INPUT", ball="F22"),
            PinBinding("leds", 5, "led", "led", 5, "OUTPUT", ball="W22"),
            PinBinding("reset_n", 0, "rst", "rst", 0, "INPUT", inverted=True, ball=None),
            PinBinding("leds", 0, "x", "bad\tname\n", 0, "OUTPUT", ball="T22"),
        ], "counter\ttop")
        ls = tsv.splitlines()
        require(ls == ["# vzlab-rtl-bindings v1 top=counter top", BINDINGS_TSV_HEADER,
                       "F22\tswitches\t0\ten\t0\tINPUT\t0", "W22\tleds\t5\tled\t5\tOUTPUT\t0",
                       "-\treset_n\t0\trst\t0\tINPUT\t1", "T22\tleds\t0\tbad name\t0\tOUTPUT\t0"]
                and tsv.endswith("\n"), ls)

        def bit1(name: str, direction: str = "INPUT") -> RtlPort:
            return RtlPort(orig_name=name, cxx_name=name, direction=direction, width=1, left=0, right=0, is_vector=False)
        led = bit1("led", "OUTPUT")
        for nm in ("clk_100", "CLK100MHZ", "sysclk", "sys_clk", "clk_i", "i_clk", "clk_in", "GCLK"):
            require([(b.signal, b.port_orig) for b in _map_ports_conventional([bit1(nm), led], "top")] == [("clk", nm), ("leds", "led")], nm)
        for pts, clks in (([bit1("clk"), bit1("clk_100")], ["clk"]), ([bit1("clk_100"), bit1("sysclk")], []),
                          ([bit1("clk_en"), bit1("clk_div")], [])):
            require([b.port_orig for b in _map_ports_conventional([*pts, led], "top") if b.signal == "clk"] == clks, pts)
        require([(b.signal, b.index) for b in _map_ports_conventional([bit1("btn_c"), bit1("btn_up"), led], "top")
                 if b.signal == "buttons"] == [("buttons", 0), ("buttons", 4)], "btns")
        pts = [bit1("clk_100"), bit1("sysclk"), bit1("mode"), led]
        bnd = _map_ports_conventional(pts, "top")
        require(render_bindings_tsv(bnd, "top", _binding_report(pts, bnd, 0)).splitlines()[2:] ==
                ["# unbound\tclk_100", "# unbound\tsysclk", "# unbound\tmode", "# deadclock\tclk_100", "-\tleds\t0\tled\t0\tOUTPUT\t0"])
        for nms, noted in ((["none"], ["# unbound\tnone"]), (["clk"], [])):
            ps = [*(bit1(n) for n in nms), led]
            b = _map_ports_conventional(ps, "top")
            require([ln for ln in render_bindings_tsv(b, "top", _binding_report(ps, b, 0)).splitlines()
                     if ln.startswith("# unbound")] == noted, nms)
        for nms, dead in ((["my_clock"], "my_clock"), (["clk", "my_clock"], None), (["mode"], None)):
            ps = [*(bit1(n) for n in nms), led]
            rep = _binding_report(ps, _map_ports_conventional(ps, "top"), 0)
            require((f"probable dead clock: {dead}" in rep) if dead else ("Driven" in rep and "dead clock" not in rep), nms)
    print("PASS user_rtl.xdc-parser")


def case_verilog_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-v-e2e-") as td:
        d = Path(td)
        cache_build = d / "cache_build"
        rtl_dir = d / "rtl"
        rtl_dir.mkdir()
        sv = rtl_dir / "custom_board.sv"
        sv.write_text(
            "module custom_board(input logic clk, input logic reset_n, input logic [7:0] sw, input logic [4:0] btn,\n"
            "  output logic [7:0] led, output logic [3:0] ja_out, input logic jb_in);\n"
            "  logic [7:0] reg_led;\n"
            "  always_ff @(posedge clk or negedge reset_n) reg_led <= !reset_n ? 8'hA5 : ((~sw) ^ {3'b0, btn});\n"
            "  assign led = reg_led; assign ja_out = (sw[3:0] ^ 4'b0101) | {3'b0, jb_in};\nendmodule\n", encoding="utf-8")
        xdc = d / "zed.xdc"
        xdc.write_text(
            "set_property PACKAGE_PIN Y9 [get_ports clk]\n" + xdc_bus("sw", ZED_SW_BALLS)
            + xdc_bus("btn", ZED_BTN_BALLS) + xdc_bus("led", ZED_LED_BALLS)
            + xdc_bus("ja_out", ZED_PMOD_BALLS["JA"][:4])
            + "set_property PACKAGE_PIN W12 [get_ports jb_in]\n", encoding="utf-8")

        # Prepare independent sub-projects up front so Verilator+g++ compilations run in parallel!
        conv_sv = d / "conv_vga.sv"
        conv_sv.write_text(
            "module conv_vga(input logic clk, input logic rst_n, input logic [7:0] sw, output logic [7:0] led,\n"
            "  output logic [3:0] vga_r, output logic [3:0] vga_g, output logic [3:0] vga_b, output logic vga_hs, output logic vga_vs);\n"
            "  assign led = sw; assign vga_r = sw[3:0]; assign vga_g = sw[7:4]; assign vga_b = 4'hA; assign vga_hs = clk; assign vga_vs = rst_n;\nendmodule\n", encoding="utf-8")

        inc_dir = d / "inc_proj"; inc_dir.mkdir()
        hdr = inc_dir / "defs.svh"; hdr.write_text("localparam logic [7:0] MASK = 8'h0F;\n", encoding="utf-8")
        inc_sv = inc_dir / "top_inc.sv"
        inc_sv.write_text('module top_inc(input logic [7:0] sw, output logic [7:0] led);\n`include "defs.svh"\nassign led = sw ^ MASK;\nendmodule\n', encoding="utf-8")

        asc_dir = d / "asc_proj"; asc_dir.mkdir()
        (asc_dir / "asc_top.sv").write_text("module asc_top(input logic [0:7] sw, input logic clk_100, output logic [15:8] led);\n"
                                            "  assign led = {sw[0], 6'b0, ~sw[7]};\nendmodule\n", encoding="utf-8")
        asc_xdc = d / "asc.xdc"
        asc_xdc.write_text("create_clock -period 8.0 [get_ports clk_100]\n"
                           "set_property PACKAGE_PIN F22 [get_ports {sw[0]}]\nset_property PACKAGE_PIN G22 [get_ports {sw[7]}]\n"
                           "set_property PACKAGE_PIN T22 [get_ports {led[15]}]\nset_property PACKAGE_PIN T21 [get_ports {led[8]}]\n", encoding="utf-8")

        loop_sv = d / "pmod_loopback.sv"
        loop_sv.write_text("module pmod_loopback(input logic [7:0] sw, output logic [3:0] ja, input logic [3:0] pmod, output logic [7:0] led);\n"
                           "  assign ja = sw[3:0]; assign led = {4'b0, pmod};\nendmodule\n", encoding="utf-8")

        neg_sv = d / "neg_top.sv"
        neg_sv.write_text("typedef logic neg_bit_t;\nmodule neg_top(input logic [0:-1] sw, input neg_bit_t [-1:-2] btn, output logic [7:0] led);\n"
                          "  assign led = {4'b0, btn[-1], btn[-2], sw[0], sw[-1]};\nendmodule\n", encoding="utf-8")
        neg_xdc = d / "neg.xdc"
        neg_xdc.write_text("set_property PACKAGE_PIN F22 [get_ports {sw[-1]}]\nset_property PACKAGE_PIN G22 [get_ports {sw[0]}]\n"
                           "set_property PACKAGE_PIN P16 [get_ports {btn[-2]}]\nset_property PACKAGE_PIN R16 [get_ports {btn[-1]}]\n"
                           + xdc_bus("led", ZED_LED_BALLS), encoding="utf-8")

        nested_build = d / "nested_work"; nested_rtl = nested_build / "rtl"; nested_rtl.mkdir(parents=True)
        (nested_rtl / "inside_top.sv").write_text("module inside_top(input logic [7:0] sw, output logic [7:0] led); assign led = ~sw; endmodule\n", encoding="utf-8")

        inc_a = d / "split_inc" / "a"; inc_b = d / "split_inc" / "b"; inc_a.mkdir(parents=True); inc_b.mkdir(parents=True)
        (inc_a / "defs.svh").write_text("localparam logic [7:0] VAL_A = 8'h11;\n", encoding="utf-8")
        (inc_b / "defs.svh").write_text("localparam logic [7:0] VAL_B = 8'h22;\n", encoding="utf-8")
        (inc_a / "leaf.sv").write_text('module leaf(output logic [7:0] y); `include "defs.svh"\n assign y = VAL_A; endmodule\n', encoding="utf-8")
        (inc_b / "top_split.sv").write_text('module top_split(input logic [7:0] sw, output logic [7:0] led); `include "defs.svh"\n'
                                            "  logic [7:0] y; leaf u_l(.y(y)); assign led = sw ^ VAL_B ^ y; endmodule\n", encoding="utf-8")

        def _build_main_and_cache() -> object:
            r1 = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc)
            require(not r1.cache_hit and r1.so_path.is_file() and r1.has_pmod and not r1.has_vga and r1.top_module == "custom_board" and r1.pmod_ssd_hint is None, r1)
            r2 = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc)
            require(r2.cache_hit and r2.cache_key == r1.cache_key and r2.so_path == r1.so_path, r2)
            r3 = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc, rebuild=True)
            require(not r3.cache_hit and r3.cache_key == r1.cache_key and r3.so_path.is_file(), r3)
            tsv = r1.so_path.parent / "bindings.tsv"
            require(all(r.bindings_tsv_path == tsv for r in (r1, r2, r3)) and tsv.is_file() and not tsv.is_symlink() and (tsv.stat().st_mode & 0o777) == 0o644, tsv)
            txt = tsv.read_text(encoding="utf-8"); ls = txt.splitlines()
            require(ls[0] == "# vzlab-rtl-bindings v1 top=custom_board" and ls[1] == BINDINGS_TSV_HEADER
                    and "F22\tswitches\t0\tsw\t0\tINPUT\t0" in ls and "W22\tleds\t5\tled\t5\tOUTPUT\t0" in ls and "W12\tpmod\t8\tjb_in\t0\tINPUT\t0" in ls, ls)
            mdoc = json.loads(r3.manifest_path.read_text(encoding="utf-8"))
            require(mdoc["schema"] == 1 and mdoc["bindings_tsv"] == str(tsv), mdoc)
            tsv.unlink()
            require(build_user_rtl(rtl_dir, cache_build, xdc_path=xdc).cache_hit and tsv.read_text(encoding="utf-8") == txt, "recreate tsv")
            decoy = d / "decoy.tsv"; decoy.write_text("decoy\n", encoding="utf-8")
            tsv.unlink(); tsv.symlink_to(decoy)
            r_lnk = build_user_rtl(rtl_dir, cache_build, xdc_path=xdc)
            require(r_lnk.cache_hit and not tsv.is_symlink() and tsv.read_text(encoding="utf-8") == txt and decoy.read_text(encoding="utf-8") == "decoy\n", "symlink replace")
            return r3

        def _run_lab_headless() -> None:
            lab_out = d / "lab_out"
            proc = subprocess.run([sys.executable, str(ROOT / "scripts/lab.py"), "--build", str(build_dir),
                                   "--headless", "--rtl", str(sv), "--xdc", str(xdc), "--duration", "0.5", "--output", str(lab_out)],
                                  capture_output=True, text=True, timeout=60, check=False)
            require(proc.returncode == 0, f"lab.py failed:\n{proc.stdout}\n{proc.stderr}")
            man = json.loads((lab_out / "session.json").read_text(encoding="utf-8"))
            require(man["phase"] == "finished" and man["exit_code"] == 0 and man["user_rtl"]["top_module"] == "custom_board", man)

        def _run_nested_and_tamper() -> None:
            nr1 = build_user_rtl(nested_rtl, nested_build)
            nr2 = build_user_rtl(nested_rtl, nested_build)
            require(not nr1.cache_hit and nr2.cache_hit, "nested cache")
            mdata = json.loads(nr1.manifest_path.read_text(encoding="utf-8"))
            require(mdata["so_name"] == nr1.so_path.name and len(mdata["so_sha256"]) == 64, mdata)
            for field, bad_val in (("so_sha256", "0" * 64), ("so_name", "../evil.so")):
                cur = json.loads(nr1.manifest_path.read_text(encoding="utf-8"))
                cur[field] = bad_val
                nr1.manifest_path.write_text(json.dumps(cur), encoding="utf-8")
                rb = build_user_rtl(nested_rtl, nested_build)
                require(not rb.cache_hit and rb.so_path.is_file(), f"tamper {field}")

        def _run_inc_invalidation() -> None:
            ir1 = build_user_rtl(inc_sv, d / "cache_inc")
            hdr.write_text("localparam logic [7:0] MASK = 8'hF0;\n", encoding="utf-8")
            ir2 = build_user_rtl(inc_sv, d / "cache_inc")
            require(not ir2.cache_hit and ir2.cache_key != ir1.cache_key, "inc cache key")

        with ThreadPoolExecutor(max_workers=3) as pool:
            f_main = pool.submit(_build_main_and_cache)
            f_lab = pool.submit(_run_lab_headless)
            f_conv = pool.submit(build_user_rtl, conv_sv, d / "cache_conv")
            f_inc = pool.submit(_run_inc_invalidation)
            f_asc = pool.submit(build_user_rtl, asc_dir, asc_dir / "build", xdc_path=asc_xdc)
            f_loop = pool.submit(build_user_rtl, loop_sv, d / "cache_loop")
            f_neg = pool.submit(build_user_rtl, neg_sv, d / "cache_neg", xdc_path=neg_xdc)
            f_nest = pool.submit(_run_nested_and_tamper)
            f_split = pool.submit(build_user_rtl, d / "split_inc", d / "cache_split", top="top_split")
            res3, conv_res, asc_res1, loop_res, neg_res, split_res = (
                f_main.result(), f_conv.result(), f_asc.result(), f_loop.result(), f_neg.result(), f_split.result()
            )
            f_lab.result(); f_inc.result(); f_nest.result()

        require(conv_res.has_vga and not conv_res.has_pmod and conv_res.pmod_ssd_hint is None, conv_res)
        require(split_res.top_module == "top_split", split_res)
        asc_res2 = build_user_rtl(asc_dir, asc_dir / "build", xdc_path=asc_xdc)
        require(asc_res2.cache_hit and asc_res2.cache_key == asc_res1.cache_key
                and [(b.source_bit, b.port_bit) for b in asc_res2.bindings] == [(0, 7), (7, 0), (15, 7), (8, 0)], asc_res2)
        exp_lines = asc_res2.bindings_tsv_path.read_text().splitlines()
        require("# range\tsw\tto" in exp_lines and "# range\tled\tdownto" in exp_lines
                and "F22\tswitches\t0\tsw\t0\tINPUT\t0" in exp_lines and "G22\tswitches\t1\tsw\t7\tINPUT\t0" in exp_lines
                and "T22\tleds\t0\tled\t15\tOUTPUT\t0" in exp_lines and "T21\tleds\t1\tled\t8\tOUTPUT\t0" in exp_lines, exp_lines)
        rep = asc_res2.binding_report
        require(rep == asc_res1.binding_report and "sw[0]<-F22" in rep and "sw[6]" in rep
                and "probable dead clock: clk_100" in rep and "create_clock" in rep and "100 MHz" in rep, rep)

        # Live IPC checks
        with LiveSession(build_dir, d, res3.so_path) as sess:
            st0 = sess.probe("status")
            require(st0["visual_attached"] and st0["leds"] == 0xA5, st0)
            st1 = sess.probe("inputs", "0x3C", "0x03")
            require(st1["switches"] == 0x3C and st1["buttons"] == 0x03
                    and [st1["pmod_pins"][i]["dir"] for i in range(4)] == [1, 1, 1, 1]
                    and [st1["pmod_pins"][i]["level"] for i in range(4)] == [1, 0, 0, 1]
                    and st1["pmod_pins"][8]["dir"] == 0 and st1["pmod_pins"][8]["level"] == 3, st1)
            require(sess.probe("advance", "2")["leds"] == 0xC0, "adv leds")
            require([sess.probe("inputs", "0x35", "0x00")["pmod_pins"][i]["level"] for i in range(4)] == [0, 0, 0, 0])
            require([sess.probe("fault_inject", "35", "stuck1", "1")["pmod_pins"][i]["level"] for i in range(4)] == [1, 0, 0, 0])
            require([sess.probe("fault_clear", "all")["pmod_pins"][i]["level"] for i in range(4)] == [0, 0, 0, 0])
            sess.ctl("restart")
            sr = sess.probe("status")
            require(sr["generation"] != st0["generation"] and sr["state"] == 1 and sr["leds"] == 0xA5, sr)

        with LiveSession(build_dir, d, asc_res1.so_path) as s:
            require(s.probe("inputs", "0x01", "0")["leds"] == 0x03 and s.probe("inputs", "0x00", "0")["leds"] == 0x02)
        with LiveSession(build_dir, d, loop_res.so_path) as s:
            require(s.probe("inputs", "0x05", "0")["leds"] == 0x05 and s.probe("inputs", "0x0A", "0")["leds"] == 0x0A)
        with LiveSession(build_dir, d, neg_res.so_path) as s:
            require(s.probe("inputs", "0x02", "0x01")["leds"] == 0x06)

        # Include shadowing (uses os.chdir so runs outside thread pool)
        swap_rtl = d / "swap_proj" / "rtl"; swap_cwd = d / "swap_proj" / "cwd"
        swap_rtl.mkdir(parents=True); swap_cwd.mkdir(parents=True)
        (swap_cwd / "choice.vh").write_text("localparam logic [7:0] CHOICE = 8'hAA;\n", encoding="utf-8")
        (swap_rtl / "top_swap.sv").write_text('module top_swap(input logic [7:0] sw, output logic [7:0] led);\n`include "choice.vh"\nassign led = sw ^ CHOICE;\nendmodule\n', encoding="utf-8")
        prev_cwd = Path.cwd()
        try:
            os.chdir(swap_cwd)
            sr1 = build_user_rtl(swap_rtl, cache_build)
            (swap_rtl / "choice.vh").write_text("localparam logic [7:0] CHOICE = 8'hAA;\n", encoding="utf-8")
            sr2 = build_user_rtl(swap_rtl, cache_build)
            sr3 = build_user_rtl(swap_rtl, cache_build)
            require(not sr2.cache_hit and sr2.cache_key != sr1.cache_key and sr3.cache_hit and sr3.cache_key == sr2.cache_key, "swap")
        finally:
            os.chdir(prev_cwd)
    print("PASS user_rtl.verilog-e2e")


def case_mixed_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-mix-e2e-") as td:
        d = Path(td); cb = d / "cache"; mix = d / "mixed"; mix.mkdir()
        (mix / "sub_inv.vhd").write_text(
            'library ieee; use ieee.std_logic_1164.all;\n'
            'entity sub_inv is port(a: in std_logic_vector(7 downto 0); y: out std_logic_vector(7 downto 0)); end;\n'
            'architecture rtl of sub_inv is constant msg: string := "entity ghost is"; begin y <= not a; end;\n', encoding="utf-8")
        (mix / "top_mix.sv").write_text("module top_mix(input logic [7:0] sw, output logic [7:0] led); sub_inv u(.a(sw), .y(led)); endmodule\n", encoding="utf-8")
        mres = build_user_rtl(mix, cb, top="top_mix")
        require(mres.language == "mixed" and mres.top_module == "top_mix", mres)
        with LiveSession(build_dir, d, mres.so_path) as s:
            require(s.probe("inputs", "0x3C", "0")["leds"] == 0xC3)
        ghost = d / "real_only.vhd"
        ghost.write_text('library ieee; use ieee.std_logic_1164.all;\n'
                         'entity real_only is port(sw: in std_logic_vector(7 downto 0); led: out std_logic_vector(7 downto 0)); end;\n'
                         'architecture rtl of real_only is constant tag: string := "entity ghost is -- str"; constant q: character := \'"\'; begin led <= sw; end;\n', encoding="utf-8")
        require(build_user_rtl(ghost, cb).top_module == "real_only")
    print("PASS user_rtl.mixed-e2e")


def case_vhdl08_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-vhd08-") as td:
        d = Path(td)
        vhd = d / "blinky08.vhd"
        vhd_src = (
            "library ieee; use ieee.std_logic_1164.all; use ieee.numeric_std.all;\n"
            "entity blinky08 is port(clk: in std_logic; rst: in std_logic; sw: in std_logic_vector(0 to 7); led: out std_logic_vector(15 downto 8)); end entity;\n"
            'architecture rtl of blinky08 is signal st: std_logic_vector(7 downto 0) := x"5A"; begin\n'
            "  process(clk, rst) begin if rst='1' then st <= x\"5A\"; elsif rising_edge(clk) then st <= std_logic_vector(unsigned(sw)+1); end if; end process;\n"
            "  led <= st;\nend architecture;\n")
        vhd.write_text(vhd_src, encoding="utf-8")
        xdc = d / "blinky08.xdc"
        xdc.write_text("set_property PACKAGE_PIN Y9 [get_ports clk]\n"
                       + xdc_bus("sw", ZED_SW_BALLS, range(7, -1, -1))
                       + xdc_bus("led", ZED_LED_BALLS, range(8, 16)), encoding="utf-8")
        res = build_user_rtl(vhd, d / "cache", xdc_path=xdc, vhdl_std="08")
        tsv_txt = res.bindings_tsv_path.read_text()
        require(res.language == "vhdl" and res.vhdl_std == "08" and res.top_module == "blinky08"
                and "# range\tsw\tto" in tsv_txt and "T22\tleds\t0\tled\t8\tOUTPUT\t0" in tsv_txt, res)
        with LiveSession(build_dir, d, res.so_path) as s:
            require(s.probe("status")["leds"] == 0x5A)
            s.probe("inputs", "0x29", "0")
            require(s.probe("advance", "2")["leds"] == 0x2A)
        omit = d / "omit" / "blinky08.vhd"; omit.parent.mkdir()
        omit.write_text(vhd_src.replace("sw: in std_logic_vector(0 to 7)", "sw: std_logic_vector(0 to 7)"), encoding="utf-8")
        ores = build_user_rtl(omit, d / "cache_omit", xdc_path=xdc, vhdl_std="08")
        require(ores.bindings_tsv_path.read_text() == tsv_txt and ores.bindings == res.bindings and ores.binding_report == res.binding_report)
        pkg = d / "pkg"; pkg.mkdir()
        (pkg / "a_board.vhd").write_text("library ieee; use ieee.std_logic_1164.all; use work.z_types.all;\n"
                                         "entity a_board is port(sw: in std_logic_vector(W-1 downto 0); led: out std_logic_vector(W-1 downto 0)); end;\n"
                                         "architecture rtl of a_board is begin led <= sw; end;\n", encoding="utf-8")
        (pkg / "z_types.vhd").write_text("package z_types is constant W: integer := 8; end package;\n", encoding="utf-8")
        require(build_user_rtl(pkg, d / "cache", top="a_board", vhdl_std="08").top_module == "a_board")
    print("PASS user_rtl.vhdl08-e2e")


def case_vhdl93c_e2e(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-user-vhd93c-") as td:
        d = Path(td); vhd = d / "legacy93.vhd"; xdc = d / "legacy93.xdc"
        vhd.write_text(
            'library ieee; use ieee.std_logic_1164.all; use ieee.std_logic_unsigned.all;\n'
            'entity legacy93 is port(clk, rst_n: in std_logic; sw: in std_logic_vector(7 downto 0); led: out std_logic_vector(7 downto 0)); end legacy93;\n'
            'architecture rtl of legacy93 is signal acc: std_logic_vector(7 downto 0) := "00001111"; begin\n'
            '  process(clk, rst_n) begin if rst_n=\'0\' then acc <= "00001111"; elsif rising_edge(clk) then acc <= sw + "00000011"; end if; end process;\n'
            '  led <= acc;\nend rtl;\n', encoding="utf-8")
        xdc.write_text("set_property PACKAGE_PIN Y9 [get_ports clk]\n" + xdc_bus("sw", ZED_SW_BALLS) + xdc_bus("led", ZED_LED_BALLS), encoding="utf-8")
        res = build_user_rtl(vhd, d / "cache", xdc_path=xdc, vhdl_std="93c")
        require(res.language == "vhdl" and res.vhdl_std == "93c" and res.top_module == "legacy93", res)
        with LiveSession(build_dir, d, res.so_path) as s:
            require(s.probe("status")["leds"] == 0x0F)
            s.probe("inputs", "0x10", "0")
            require(s.probe("advance", "2")["leds"] == 0x13)
    print("PASS user_rtl.vhdl93c-e2e")


def case_error_diagnostics(build_dir: Path | None = None) -> None:
    env = os.environ.copy()
    noisy = [sys.executable, "-c", "import sys; print('a'*1000000); print('FIRST'+'b'*1000000+'LAST',file=sys.stderr)"]
    out = _run(noisy, "bounded", env)
    require(len(out.stdout) == len(out.stderr) == 16384 and out.stderr.startswith("FIRST") and out.stderr.endswith("LAST\n"))
    with tempfile.TemporaryDirectory(prefix="vzlab-user-err-") as td:
        d = Path(td); cb = d / "cache"
        target = d / "syn.v"
        _run(noisy, "stream", env, stdout_path=target)
        require(target.stat().st_size == 1000001)
        for cancel in (False, True):
            pf = d / f"desc-{cancel}"
            cmd = [sys.executable, "-c", "import os,time,sys; p=os.fork(); p and open(sys.argv[1],'w').write(str(p)); time.sleep(20)", str(pf)]
            def chk(c=cancel, f=pf) -> None:
                if c and f.exists() and f.stat().st_size:
                    raise UserRtlError("cancelled")
            expect_error(lambda: _run(cmd, "owned", env, timeout=0.5, cancel_check=chk), UserRtlError, "cancelled" if cancel else "timed out")
            st_p = Path("/proc") / pf.read_text() / "stat"
            for _ in range(100):
                try:
                    if st_p.read_text().split()[2] == "Z":
                        break
                except (FileNotFoundError, ProcessLookupError):
                    break
                time.sleep(0.01)
            else:
                raise AssertionError("compiler descendant survived")

        bad_v = d / "bad.sv"; bad_v.write_text("module bad(input logic clk, output logic led; assign led = ;\n", encoding="utf-8")
        exc = expect_error(lambda: build_user_rtl(bad_v, cb), UserRtlError, str(bad_v))
        require(("[stage: verilator-ast]" in str(exc) or "[stage: verilator-cc]" in str(exc)) and ".tmp-" not in str(exc), exc)

        stud = d / "student" / "blink.v"; stud.parent.mkdir()
        stud.write_text("module blink(input GCLK, input [7:0] SW, output reg [7:0] LD);\n  reg [3:0] n=0; always @(posedge GCLK) begin n<=n+1; LD<=n; end\nendmodule\n", encoding="utf-8")
        require(build_user_rtl(stud, cb).top_module == "blink")

        multi = d / "multi" / "multi.v"; multi.parent.mkdir()
        for edge in ("negedge", "posedge"):
            multi.write_text(f"module multi(input GCLK, input [7:0] SW, output reg [7:0] LD);\n  always @(posedge GCLK) LD<=SW;\n  always @({edge} GCLK) LD<=~SW;\nendmodule\n", encoding="utf-8")
            expect_error(lambda: build_user_rtl(multi, cb), UserRtlError, "MULTIDRIVEN", str(multi))
        multi.write_text("module multi(input GCLK, input [7:0] SW, output reg [7:0] LD);\n  always @(posedge GCLK) LD[3:0]<=SW[3:0];\n  always @(posedge GCLK) LD[7:4]<=SW[7:4];\nendmodule\n", encoding="utf-8")
        require(build_user_rtl(multi, cb).top_module == "multi")

        if _has_ghdl():
            um = d / "Übung 1" / "Zähler.vhd"; um.parent.mkdir()
            g = "library ieee;\nuse ieee.std_logic_1164.all;\nentity zaehler is port(clk: in std_logic; sw: in std_logic_vector(7 downto 0);\n  led: out std_logic_vector(7 downto 0)); end;\narchitecture r of zaehler is begin led <= sw; end;\n"
            um.write_text(g, encoding="utf-8")
            require(build_user_rtl(um, d / "Bau größe").top_module == "zaehler")
            um.write_text(g.replace("led <= sw", "led <= swx"), encoding="utf-8")
            exc = expect_error(lambda: build_user_rtl(um, d / "Bau größe"), UserRtlError, f"{um}:5:")
            require("vzlab_src_" not in str(exc), exc)
            bvhd = d / "bad.vhd"; bvhd.write_text("entity bad is port(clk: in std_logic); end entity;\narchitecture a of bad is begin broken <= ; end;\n", encoding="utf-8")
            expect_error(lambda: build_user_rtl(bvhd, cb), UserRtlError, "[stage: ghdl-analyze]")

        for fn, src, stage, sub in (
            ("inout_top.sv", "module inout_top(input logic clk, inout wire io_pin); endmodule\n", "verilator-ast", "inout"),
            ("md_packed.sv", "module md_packed(input logic [7:0] sw, output logic [1:0][32:0] led); assign led={58'b0,sw}; endmodule\n", "verilator-ast", "1D packed"),
            ("struct_packed.sv", "typedef struct packed { logic [3:0] a, b; } p_t;\nmodule struct_packed(input logic [7:0] sw, output p_t led); assign led=sw; endmodule\n", "verilator-ast", ""),
            ("conflict.sv", "module conflict(input logic [7:0] sw, output logic [7:0] led, output logic [7:0] leds); assign led=sw; assign leds=~sw; endmodule\n", "pin-map", ""),
        ):
            p = d / fn; p.write_text(src, encoding="utf-8")
            expect_error(lambda p=p: build_user_rtl(p, cb), UserRtlError, f"[stage: {stage}]", *(s for s in (sub,) if s), lower=(sub == "inout"))

        for bad_inc in ('`include `HDR\n', '`include HDR\n', '`include <defs.svh>\n'):
            msv = d / "macro_inc.sv"
            msv.write_text(f"module macro_inc(input logic [7:0] sw, output logic [7:0] led);\n{bad_inc} assign led=sw;\nendmodule\n", encoding="utf-8")
            expect_error(lambda: build_user_rtl(msv, cb), UserRtlError, "[stage: verilog-include]")

        ok_c = d / "ok_inc.sv"
        ok_c.write_text('`ifdef UNUSED\n`endif\n`define INCLUDE_LIKE 1\n// `include `HDR\n/* `include <foo.vh> */\n'
                        'module ok_inc(input logic [7:0] sw, output logic [7:0] led);\n  localparam byte S[0:11]="`include `HDR";\n'
                        "  assign led=sw^{7'b0,S[0][0]};\nendmodule\n", encoding="utf-8")
        require(build_user_rtl(ok_c, cb).so_path.is_file())

        fatal_sv = d / "fatal_top.sv"
        fatal_sv.write_text('module fatal_top(input logic [7:0] sw, output logic [7:0] led);\n  always_comb begin led=sw; if (sw==8\'hFF) $fatal(1,"bad"); end\nendmodule\n', encoding="utf-8")
        fres = build_user_rtl(fatal_sv, cb)
        if build_dir is not None:
            with LiveSession(build_dir, d, fres.so_path) as s:
                require(s.probe("inputs", "0x01", "0")["leds"] == 1)
                bp = subprocess.run([str(build_dir / "vzlab-user-rtl-probe"), str(s.sock), "inputs", "0xFF", "0"], capture_output=True, text=True, timeout=10)
                require(bp.returncode != 0 and "compiled model evaluation failed" in bp.stderr and s.probe("status")["state"] == 3, bp.stderr)

        good_v = d / "good.sv"; good_v.write_text("module good(input logic clk, output logic [7:0] led); assign led=0; endmodule\n", encoding="utf-8")
        mis = d / "mis.xdc"; mis.write_text("set_property PACKAGE_PIN Y9 [get_ports missing_clk]\n", encoding="utf-8")
        expect_error(lambda: build_user_rtl(good_v, cb, xdc_path=mis), UserRtlError, "[stage: xdc-parse]", "missing_clk")
        nop = d / "nop.xdc"; nop.write_text("set_property IOSTANDARD LVCMOS33 [get_ports reset_n]\n", encoding="utf-8")
        grst = d / "grst.sv"; grst.write_text("module grst(input logic reset_n, output logic [7:0] led); assign led={7'b0,reset_n}; endmodule\n", encoding="utf-8")
        expect_error(lambda: build_user_rtl(grst, cb, xdc_path=nop), UserRtlError, "[stage: xdc-parse]")

        for bad_args in (["--build", str(d), "--top", "foo"], ["--build", str(d), "--xdc", str(mis)],
                         ["--build", str(d), "--vhdl-std", "93c"], ["--build", str(d), "--rebuild"],
                         ["doctor", "--build", str(d), "--rtl", str(good_v)], ["--build", str(d), "--profile", "dma", "--rtl", str(good_v)]):
            r = subprocess.run([sys.executable, str(ROOT / "scripts/lab.py"), *bad_args], capture_output=True, text=True, timeout=10)
            require(r.returncode == 2, (bad_args, r.returncode, r.stderr))
    print("PASS user_rtl.error-diagnostics")


def case_pmod_ssd_e2e(build_dir: Path) -> None:
    ssd_sv = (
        "module ssd_mux_top(input logic clk, input logic [7:0] sw, output logic [6:0] seg, output logic cat);\n"
        "  logic [7:0] div_cnt; always_ff @(posedge clk) div_cnt <= div_cnt + 8'd1; assign cat = div_cnt[7];\n"
        "  function automatic logic [6:0] hex7(input logic [3:0] n); case (n)\n"
        "    4'h0:hex7=7'h3F;4'h1:hex7=7'h06;4'h2:hex7=7'h5B;4'h3:hex7=7'h4F;4'h4:hex7=7'h66;4'h5:hex7=7'h6D;4'h6:hex7=7'h7D;4'h7:hex7=7'h07;\n"
        "    4'h8:hex7=7'h7F;4'h9:hex7=7'h6F;4'hA:hex7=7'h77;4'hB:hex7=7'h7C;4'hC:hex7=7'h39;4'hD:hex7=7'h5E;4'hE:hex7=7'h79;default:hex7=7'h71;\n"
        "  endcase endfunction\n"
        "  always_comb seg = cat ? hex7(sw[7:4]) : hex7(sw[3:0]);\nendmodule\n")
    with tempfile.TemporaryDirectory(prefix="vzlab-ssd-e2e-") as td:
        d = Path(td); cb = d / "cache"; cb.mkdir()
        rtl = d / "ssd_mux_top.sv"; rtl.write_text(ssd_sv, encoding="utf-8")
        base_xdc = "set_property PACKAGE_PIN Y9 [get_ports clk]\n" + xdc_bus("sw", ZED_SW_BALLS)
        for hint, balls, cmd, sw_hex, d0, d1, port, dport in (
            ("single:JA", ZED_PMOD_BALLS["JA"], ("pmod_ssd", "JA"), "0x5A", 0x77, 0x6D, 0, 255),
            ("dual:JA+JB", ZED_PMOD_BALLS["JA"][:4] + ZED_PMOD_BALLS["JB"][:4], ("pmod_ssd", "JA", "JB"), "0x42", 0x5B, 0x66, 0, 1),
        ):
            xdc = d / f"{hint.replace(':', '_')}.xdc"
            xdc.write_text(base_xdc + xdc_bus("seg", balls[:7]) + f"set_property PACKAGE_PIN {balls[7]} [get_ports cat]\n", encoding="utf-8")
            res = build_user_rtl(rtl, cb, xdc_path=xdc)
            require(res.pmod_ssd_hint == hint, res.pmod_ssd_hint)
            with LiveSession(build_dir, d, res.so_path) as s:
                s.probe(*cmd); s.probe("inputs", sw_hex, "0")
                for _ in range(8):
                    st = s.probe("advance", "256")
                _assert_ssd(st, d0, d1, port=port, dual_port=dport)
    print("PASS user_rtl.pmod-ssd-e2e")


def case_vhdl_unused_lib(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-vhdl-unused-lib-") as td:
        d = Path(td); cb = d / "cache"; cb.mkdir()
        vhd = d / "tz_unused_lib.vhd"
        orig = (
            "library ieee, unused_foo, unused_bar;\nlibrary tzlib;\nuse ieee.std_logic_1164.all;\nuse ieee.numeric_std.all;\n"
            "-- library fake_comment_lib;\nentity tz_unused_lib is\n  port(clk, btnc: in std_logic; sw: in std_logic_vector(7 downto 0); led: out std_logic_vector(7 downto 0));\nend entity;\n"
            'architecture rtl of tz_unused_lib is\n  constant tag: string := "library tzlib; tzlib.unused";\n  signal cnt: unsigned(5 downto 0) := (others => \'0\');\nbegin\n'
            "  process(clk, btnc) begin if btnc='1' then cnt <= (others=>'0'); elsif rising_edge(clk) then cnt <= cnt+1; end if; end process;\n"
            "  led <= sw(7 downto 6) & std_logic_vector(cnt);\nend architecture;\n")
        vhd.write_text(orig, encoding="utf-8")
        res = build_user_rtl(vhd, cb, vhdl_std="08")
        require(res.language == "vhdl" and res.top_module == "tz_unused_lib" and res.batch_tier == "tier3b" and vhd.read_text(encoding="utf-8") == orig, res)
        with LiveSession(build_dir, d, res.so_path) as s:
            require(s.probe("inputs", "0xC0", "0x01")["leds"] == 0xC0)
            e0 = _rising_edges(s.probe("inputs", "0xC0", "0x00")["time_ps"])
            sa = s.probe("advance", "13")
            require(sa["leds"] == (0xC0 | ((_rising_edges(sa["time_ps"]) - e0) & 0x3F)), sa)

        err_v = d / "lp.vhd"
        err_v.write_text("library ieee;\nlibrary tzlib;\nuse ieee.std_logic_1164.all;\nentity lp is\n  port(sw: in std_logic_vector(7 downto 0); led: out std_logic_vector(7 downto 0));\nend entity;\narchitecture rtl of lp is\nbegin\n  -- line 9\n  led <= sw + ;\nend architecture;\n", encoding="utf-8")
        expect_error(lambda: build_user_rtl(err_v, cb, vhdl_std="08"), UserRtlError, "[stage: ghdl-analyze]", ":10:")
        used = d / "used.vhd"
        used.write_text("library ieee;\nlibrary my_missing_lib;\nuse ieee.std_logic_1164.all;\nuse my_missing_lib.my_pkg.all;\nentity used is port(sw: in std_logic_vector(7 downto 0); led: out std_logic_vector(7 downto 0)); end entity;\narchitecture rtl of used is begin led <= sw; end architecture;\n", encoding="utf-8")
        expect_error(lambda: build_user_rtl(used, cb, vhdl_std="08"), UserRtlError, "[stage: ghdl-analyze]", "my_missing_lib")
    print("PASS user_rtl.vhdl-unused-lib")


def case_fast_path_perf(build_dir: Path) -> None:
    is_rel = _is_release_build(build_dir)
    with tempfile.TemporaryDirectory(prefix="vzlab-fast-perf-") as td:
        d = Path(td); cb = d / "cache"; cb.mkdir()
        sources = {
            "teiler_zaehler_sim.sv": (
                "module teiler_zaehler_sim(input logic clk, input logic [7:0] sw, input logic [4:0] btn, output logic [7:0] led);\n"
                "  logic [23:0] div_cnt, div_lim; logic [5:0] bin_cnt;\n"
                "  always_comb case (sw) 8'h00: div_lim=0; 8'h01: div_lim=15; 8'hFF: div_lim=9_999_999; default: div_lim=999; endcase\n"
                "  always_ff @(posedge clk or posedge btn[0]) if (btn[0]) begin div_cnt<=0; bin_cnt<=0; end\n"
                "    else if (div_cnt>=div_lim) begin div_cnt<=0; bin_cnt<=bin_cnt+1; end else div_cnt<=div_cnt+1;\n"
                "  assign led = {2'b0, bin_cnt};\nendmodule\n", "tier3b"),
            "bram_t3a.sv": (
                "module bram_t3a(input logic clk, input logic [7:0] sw, output logic [7:0] led);\n"
                "  logic [31:0] mem[0:2047]; logic [10:0] idx;\n"
                "  always_ff @(posedge clk) begin mem[idx]<={24'd0,sw}+{21'd0,idx}; idx<=idx+1; led<=mem[idx][7:0]; end\nendmodule\n", "tier3a"),
            "ddr_t15.sv": (
                "module ddr_t15(input logic clk, input logic [7:0] sw, output logic [7:0] led);\n"
                "  logic [3:0] p, n; always_ff @(posedge clk) p<=p+sw[3:0]+1; always_ff @(negedge clk) n<=n+1; assign led={n,p};\nendmodule\n", "tier1.5"),
            "fatal_clk_t1.sv": (
                'module fatal_clk_t1(input logic clk, input logic [7:0] sw, output logic [7:0] led);\n'
                '  logic [19:0] cnt; always_ff @(posedge clk) begin cnt<=cnt+1; if (sw==8\'hEE && cnt==20\'d50000) $fatal(1,"trip"); end\n'
                '  assign led = cnt[7:0];\nendmodule\n', "tier1"),
        }
        paths = {}
        for fn, (src, _) in sources.items():
            p = d / fn; p.write_text(src, encoding="utf-8"); paths[fn] = p
        with ThreadPoolExecutor(max_workers=3) as pool:
            futs = {fn: pool.submit(build_user_rtl, paths[fn], d / f"c_{fn}") for fn in sources}
            built = {fn: f.result() for fn, f in futs.items()}
        for fn, (_, tier) in sources.items():
            require(built[fn].batch_tier == tier, (fn, built[fn].batch_tier, tier))
        m3 = json.loads(built["teiler_zaehler_sim.sv"].manifest_path.read_text(encoding="utf-8"))
        require(m3["schema"] == 1 and m3["batch_tier"] == "tier3b", m3)

        with LiveSession(build_dir, d, built["teiler_zaehler_sim.sv"].so_path) as s:
            s.probe("advance", "4"); s.probe("inputs", "0x00", "0x00")
            require(s.probe("advance", "7")["leds"] != 0 and s.probe("inputs", "0x00", "0x01")["leds"] == 0, "async btnc")
            sr = s.probe("inputs", "0x00", "0x00"); e0 = _rising_edges(sr["time_ps"]); seen = {sr["leds"]}
            for _ in range(64):
                si = s.probe("advance", "1")
                require(si["leds"] == ((_rising_edges(si["time_ps"]) - e0) & 0x3F), si)
                seen.add(si["leds"])
            require(len(seen) == 64, len(seen))

            # PWM adaptive breaking + static LEDs
            s.probe("inputs", "0x00", "0x01"); s.probe("inputs", "0x00", "0x00"); s.probe("resume"); time.sleep(0.15)
            duty = s.probe("pause")["led_duty_q16"]
            require(20000 <= duty[0] <= 45536 and duty[8] == 65535 and duty[9] == 65535, duty)

            # Fast-path parity (div=16)
            s.probe("inputs", "0x01", "0x01"); e16 = _rising_edges(s.probe("inputs", "0x01", "0x00")["time_ps"])
            s.probe("resume"); time.sleep(0.10); p16 = s.probe("pause"); e16_end = _rising_edges(p16["time_ps"])
            require(e16_end - e16 > 100_000 and p16["leds"] == (((e16_end - e16) // 16) & 0x3F), p16)

            # MaxSpeed, RealTime1x, TargetHz(20M)
            s.probe("inputs", "0xFF", "0x01"); em0 = _rising_edges(s.probe("inputs", "0xFF", "0x00")["time_ps"])
            s.probe("pacing", "max"); t0 = time.monotonic(); r0 = s.probe("resume"); time.sleep(0.35); r1 = s.probe("pause")
            mcyc = (r1["cycles"] - r0["cycles"]) / ((time.monotonic() - t0) * 1e6)
            require(r1["leds"] == (((_rising_edges(r1["time_ps"]) - em0) // 10_000_000) & 0x3F), r1)
            require(mcyc >= (100.0 if is_rel else 5.0), f"MaxSpeed {mcyc:.2f} Mcyc/s")

            s.probe("pacing", "realtime"); r0 = s.probe("resume"); t0 = time.monotonic(); time.sleep(0.50); r1 = s.probe("pause")
            mcyc_rt = (r1["cycles"] - r0["cycles"]) / ((time.monotonic() - t0) * 1e6)
            require((85.0 <= mcyc_rt <= 115.0) if is_rel else (mcyc_rt <= 115.0 and r1["cycles"] - r0["cycles"] > 100_000), mcyc_rt)

            s.probe("pacing", "hz", "20000000"); r0 = s.probe("resume"); t0 = time.monotonic(); time.sleep(0.30); r1 = s.probe("pause")
            mcyc_hz = (r1["cycles"] - r0["cycles"]) / ((time.monotonic() - t0) * 1e6)
            require((15.0 <= mcyc_hz <= 25.0) if is_rel else (mcyc_hz <= 25.0), mcyc_hz)

            for bad in (("pacing", "raw", "99", "0", "0"), ("pacing", "raw", "1", "2", "0"), ("pacing", "raw", "1", "9", "0")):
                bp = subprocess.run([str(build_dir / "vzlab-user-rtl-probe"), str(s.sock), *bad], capture_output=True, text=True, timeout=10)
                require(bp.returncode != 0, bad)
            require(s.probe("status")["state"] == 1 and s.probe("inputs", "0xFF", "0x01")["leds"] == 0)

        with LiveSession(build_dir, d, built["fatal_clk_t1.sv"].so_path) as s:
            s.probe("inputs", "0xEE", "0x00"); s.probe("resume")
            dl = time.monotonic() + 5.0
            while time.monotonic() < dl and s.probe("status")["state"] != 3:
                time.sleep(0.02)
            require(s.probe("status")["state"] == 3, "expected faulted state on $fatal")
    print("PASS user_rtl.fast-path-perf")


def case_fast_path_vga_pmod_parity(build_dir: Path) -> None:
    sys.path.insert(0, str(TESTS_DIR / "vga"))
    import test_vga_e2e as vga_mod  # noqa: E402

    combo_sv = (
        "module vga_ssd_combo_top(input logic clk, input logic reset_n, input logic [7:0] sw, output logic [7:0] led,\n"
        "  output logic [3:0] vga_r, output logic [3:0] vga_g, output logic [3:0] vga_b, output logic vga_hs, output logic vga_vs,\n"
        "  output logic [6:0] seg, output logic cat);\n"
        "  vga_bars_core #(.H_ACT(160),.H_FP(4),.H_SYNC(24),.H_BP(12),.V_ACT(120),.V_FP(3),.V_SYNC(2),.V_BP(7),.DIV(1)) u_vga(\n"
        "    .clk(clk),.reset_n(reset_n),.vga_r(vga_r),.vga_g(vga_g),.vga_b(vga_b),.vga_hs(vga_hs),.vga_vs(vga_vs));\n"
        "  logic [7:0] div_cnt; always_ff @(posedge clk or negedge reset_n) div_cnt <= !reset_n ? 0 : div_cnt + 1;\n"
        "  assign cat = div_cnt[7]; assign led = sw;\n"
        "  function automatic logic [6:0] hex7(input logic [3:0] n); case (n)\n"
        "    4'h0:hex7=7'h3F;4'h1:hex7=7'h06;4'h2:hex7=7'h5B;4'h3:hex7=7'h4F;4'h4:hex7=7'h66;4'h5:hex7=7'h6D;4'h6:hex7=7'h7D;4'h7:hex7=7'h07;\n"
        "    4'h8:hex7=7'h7F;4'h9:hex7=7'h6F;4'hA:hex7=7'h77;4'hB:hex7=7'h7C;4'hC:hex7=7'h39;4'hD:hex7=7'h5E;4'hE:hex7=7'h79;default:hex7=7'h71;\n"
        "  endcase endfunction\n"
        "  always_comb seg = cat ? hex7(sw[7:4]) : hex7(sw[3:0]);\nendmodule\n")
    xdc_txt = (
        "set_property PACKAGE_PIN Y9 [get_ports clk]\n" + xdc_bus("sw", ZED_SW_BALLS) + xdc_bus("led", ZED_LED_BALLS)
        + xdc_bus("vga_r", ZED_VGA_BALLS["r"]) + xdc_bus("vga_g", ZED_VGA_BALLS["g"]) + xdc_bus("vga_b", ZED_VGA_BALLS["b"])
        + f"set_property PACKAGE_PIN {ZED_VGA_BALLS['hs']} [get_ports vga_hs]\nset_property PACKAGE_PIN {ZED_VGA_BALLS['vs']} [get_ports vga_vs]\n"
        + xdc_bus("seg", ZED_PMOD_BALLS["JA"][:7]) + f"set_property PACKAGE_PIN {ZED_PMOD_BALLS['JA'][7]} [get_ports cat]\n")
    with tempfile.TemporaryDirectory(prefix="vzlab-vga-pmod-parity-") as td:
        d = Path(td); rtl = d / "rtl"; rtl.mkdir()
        (rtl / "vga_bars_core.v").write_text((ROOT / "tests/vga/fixtures/vga_bars_core.v").read_text(encoding="utf-8"), encoding="utf-8")
        (rtl / "vga_ssd_combo_top.sv").write_text(combo_sv, encoding="utf-8")
        xdc = d / "combo.xdc"; xdc.write_text(xdc_txt, encoding="utf-8")
        res = build_user_rtl(rtl, d / "cache", top="vga_ssd_combo_top", xdc_path=xdc)
        require(res.has_vga and res.has_pmod and res.batch_tier == "tier3b", res)
        bars = vga_mod.bars_image(160, 120)
        with LiveSession(build_dir, d, res.so_path, {"VZLAB_VGA_COMMIT": "every-frame"}) as s:
            s.probe("pmod_ssd", "JA"); s.probe("inputs", "0x5A", "0")
            i1 = vga_mod.run_probe(build_dir, s.sock, "capture", "--min-frames", "3", "--timeout-ms", "30000")
            vga_mod.check_frame(i1, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=bars, min_frames=3)
            st1 = s.probe("status"); require(st1["leds"] == 0x5A); _assert_ssd(st1, 0x77, 0x6D)

            s.probe("analyzer_arm"); s.probe("fault_inject", "18", "stuck1", "0x01"); s.probe("inputs", "0x42", "0")
            f2 = max(i1["frame_seq"], i1["frames_decoded"]) + 2
            i2 = vga_mod.run_probe(build_dir, s.sock, "capture", "--min-frames", str(f2), "--timeout-ms", "30000")
            vga_mod.check_frame(i2, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=bars, min_frames=f2)
            st2 = s.probe("status"); require(st2["leds"] == 0x43 and st2["pmod_ssd"]["seg_glow_q8"][2] < 255, st2)
            _assert_ssd(st2, 0x5B, 0x66, zero_unlit=False)

            s.probe("fault_clear", "all"); s.probe("analyzer_disarm"); s.probe("inputs", "0xA5", "0")
            f3 = max(i2["frame_seq"], i2["frames_decoded"]) + 800
            i3 = vga_mod.run_probe(build_dir, s.sock, "capture", "--min-frames", str(f3), "--timeout-ms", "60000")
            vga_mod.check_frame(i3, w=160, h=120, timing_id=6, cpp_q8=256, raw=False, expected=bars, min_frames=f3)
            st3 = s.probe("status"); require(st3["leds"] == 0xA5); _assert_ssd(st3, 0x6D, 0x77, zero_unlit=True)
    print("PASS user_rtl.fast-path-vga-pmod-parity")


def case_vivado(build: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-xpr-") as tmp:
        d = Path(tmp); proj = d / "demo.xpr"; arc = d / "demo.xpr.zip"; des = d / "demo.srcs"; des.mkdir()
        (des / "demo.vhd").write_text("library ieee; use ieee.std_logic_1164.all;\nentity demo is port(button: in std_logic; lamp: out std_logic); end entity;\narchitecture rtl of demo is begin process(all) begin lamp <= button; end process; end architecture;\n")
        (d / "a.xdc").write_text("set_property PACKAGE_PIN F22 [get_ports button]\n")
        (d / "b.xdc").write_text("set_property PACKAGE_PIN T22 [get_ports lamp]\n")
        xml = (r'<Project><FileSets><FileSet Name="rtl" Type="DesignSrcs">'
               r'<File Path="$PSRCDIR\demo.vhd"><FileInfo><Attr Name="FileType" Val="VHDL 2008"/><Attr Name="Library" Val="my_lib"/></FileInfo></File>'
               r'<File Path="disabled.vhd"><FileInfo><Attr Name="IsEnabled" Val="0"/></FileInfo></File>'
               r'<File Path="sim.v"><FileInfo><Attr Name="UsedIn" Val="simulation"/></FileInfo></File>'
               r'<File Path="archive_project_summary.txt"/><Config><Option Name="TopModule" Val="demo"/></Config></FileSet>'
               r'<FileSet Name="sim_1" Type="SimulationSrcs"><File Path="tb.vhd"/></FileSet>'
               r'<FileSet Name="pins" Type="Constrs"><File Path="$PPRDIR/a.xdc"/>'
               r'<File Path="b.xdc"><FileInfo><Attr Name="UsedIn" Val="implementation"/></FileInfo></File></FileSet></FileSets>'
               r'<Runs><Run Id="synth_1"/><Run Type="Ft3:Synth" State="current" SrcSet="rtl" ConstrsSet="pins"/></Runs></Project>')
        proj.write_text(xml)
        with open_vivado_project(proj) as p:
            require(len(p.sources) == 1 and p.sources[0].vhdl_2008 and p.sources[0].library == "my_lib" and p.constraints == [d / "a.xdc", d / "b.xdc"])
        res = build_vivado_rtl(proj, build)
        require(res.top_module == "demo" and res.vhdl_std == "08" and len(res.bindings) == 2)
        with LiveSession(build, d, res.so_path) as s:
            s.probe("inputs", "1", "0"); require(s.probe("status")["leds"] == 1)
        with zipfile.ZipFile(arc, "w") as out:
            for f in (proj, des / "demo.vhd", d / "a.xdc", d / "b.xdc"):
                out.write(f, "nested/" + str(f.relative_to(d)))
        with open_vivado_project(arc) as p:
            ext_p = p.path
        require(not ext_p.exists())
        launch = [sys.executable, str(ROOT / "scripts/lab.py"), "--build", str(build), "--profile", "pl", "--xpr", str(arc), "--headless", "--duration", "1"]
        subprocess.run(launch, check=True, timeout=60)
        require(build_vivado_rtl(arc, build).cache_hit)
        (d / "disabled.vhd").write_text("package extra is end package;\n")
        proj.write_text(xml.replace('Val="0"', 'Val="1"'))
        require(build_vivado_rtl(proj, build).cache_key != res.cache_key)

        proj.write_text(xml.replace('Val="demo"', 'Val="bad_top"').replace("a.xdc", "missing.xdc"))
        ov = d / "override.xdc"; ov.write_text((d / "a.xdc").read_text() + (d / "b.xdc").read_text())
        cli = [sys.executable, str(ROOT / "tools/user_rtl.py"), "--build", str(build), "--xpr", str(proj), "--top", "demo", "--xdc", str(ov)]
        require(json.loads(subprocess.check_output(cli, timeout=60))["top_module"] == "demo")
        for cmd in (cli, launch):
            bad = subprocess.run([*cmd, "--rtl", str(des)], capture_output=True, text=True, timeout=10)
            require(bad.returncode == 2 and "--xpr" in bad.stderr and "--rtl" in bad.stderr)

        board = (des / "demo.vhd").read_text().replace("demo", "board")
        (d / "a.vhd").write_text(board); (d / "b.vhd").write_text(board.replace("<= button", "<= not button"))
        qual = ('<Project><FileSets><FileSet Name="sources_1" Type="DesignSrcs">'
                '<File Path="core.xci"><FileInfo><Attr Name="UsedIn" Val="synthesis"/><Attr Name="AutoDisabled" Val="1"/></FileInfo></File>\n'
                '<File Path="a.vhd"><FileInfo SFType="VHDL2008"><Attr Name="Library" Val="lib_a"/></FileInfo></File>\n'
                '<File Path="b.vhd"><FileInfo SFType="VHDL 2008"><Attr Name="Library" Val="lib_b"/></FileInfo></File>\n'
                '<Config><Option Name="TopModule" Val="board"/><Option Name="TopLib" Val="lib_a"/></Config></FileSet></FileSets></Project>')
        for lib, want in (("lib_a", 1), ("lib_b", 0)):
            proj.write_text(qual.replace('Val="lib_a"', f'Val="{lib}"'))
            with open_vivado_project(proj) as p:
                require(p.top_lib == lib and len(p.sources) == 2 and all(s.vhdl_2008 for s in p.sources))
            m = build_vivado_rtl(proj, build, xdc_path=ov)
            with LiveSession(build, d, m.so_path) as s:
                s.probe("inputs", "1", "0"); require(s.probe("status")["leds"] == want)

        vec = board.replace("button: in std_logic", "sw: in std_logic_vector(7 downto 0)").replace("<= button", "<= sw(0)")
        (d / "a.vhd").write_text(vec); (d / "b.vhd").write_text(vec.replace("7 downto 0", "0 to 7"))
        vxdc = d / "vec.xdc"; vxdc.write_text(xdc_bus("sw", ZED_SW_BALLS, range(7, -1, -1)) + (d / "b.xdc").read_text())
        la, lb = [ln for ln in qual.splitlines() if 'Path="a.vhd"' in ln or 'Path="b.vhd"' in ln]
        for order in (qual, qual.replace(f"{la}\n{lb}", f"{lb}\n{la}")):
            proj.write_text(order)
            m = build_vivado_rtl(proj, build, xdc_path=vxdc)
            rows = m.bindings_tsv_path.read_text().splitlines()
            require("# range\tsw\tdownto" in rows)
            sws = {b.ball: (b.source_bit, b.port_bit) for b in m.bindings if b.port_orig == "sw"}
            for i, ball in enumerate(ZED_SW_BALLS):
                require(sws[ball] == (7 - i, 7 - i) and f"{ball}\tswitches\t{i}\tsw\t{7 - i}\tINPUT\t0" in rows)

        proj.write_text('<Project><FileSets><FileSet Name="sources_1" Type="DesignSrcs"><File Path="demo.v"/><Config><Option Name="TopModule" Val="demo"/></Config></FileSet></FileSets></Project>')
        opt = '`ifdef OPTIONAL\n`include "missing_optional.vh"\n`endif\nmodule demo(input button, output lamp); assign lamp=button; endmodule\n'
        (d / "demo.v").write_text(opt)
        require(json.loads(subprocess.check_output(cli, timeout=60))["top_module"] == "demo")
        for nm in ("missing_optional.vh", "../escape.vh"):
            with zipfile.ZipFile(arc, "w") as out:
                out.write(proj, proj.name); out.writestr("demo.v", opt.replace("missing_optional.vh", nm))
            if nm.startswith(".."):
                expect_error(lambda: build_vivado_rtl(arc, build, xdc_path=ov), UserRtlError, "unsafe archive include")
            else:
                require(build_vivado_rtl(arc, build, xdc_path=ov).top_module == "demo")
        caller = d / "caller"; caller.mkdir(); (caller / "defs.vh").write_text("`define VALUE button\n")
        with zipfile.ZipFile(arc, "w") as out:
            out.write(proj, proj.name); out.writestr("demo.v", '`include "defs.vh"\nmodule demo(input button, output lamp); assign lamp=`VALUE; endmodule\n')
        mis = subprocess.run([str(arc) if a == str(proj) else a for a in cli], cwd=caller, capture_output=True, text=True, timeout=60)
        require(mis.returncode != 0 and "verilator-ast" in mis.stderr and "defs.vh" in mis.stderr)

        def rej(p: Path, why: str) -> None:
            def _open() -> None:
                with open_vivado_project(p):
                    pass
            expect_error(_open, ValueError, why)
        for ext in ("bd", "xci", "xcix"):
            proj.write_text(xml.replace("archive_project_summary.txt", f"core.{ext}")); rej(proj, f"core.{ext}")
        with patch("tools.vivado_xpr.MAX_BYTES", 10): rej(arc, "size limit")
        with patch("tools.vivado_xpr.MAX_ENTRIES", 1): rej(arc, "too many")
        for fn in ("../evil.vhd", "C:\\evil.vhd", "/evil", "link"):
            with zipfile.ZipFile(arc, "w") as out:
                info = zipfile.ZipInfo(fn)
                if fn == "link": info.external_attr = 0o120777 << 16
                out.writestr(info, "target")
            rej(arc, "unsafe")
        with zipfile.ZipFile(arc, "w") as out: out.writestr("a.xpr", xml.replace("$PSRCDIR", ".."))
        rej(arc, "escapes")
        with zipfile.ZipFile(arc, "a") as out: out.writestr("b.xpr", xml)
        rej(arc, "exactly one")
        arc.write_bytes(b"bad"); rej(arc, "cannot read")
    print("PASS user_rtl.vivado")


CASES = {
    "xdc-parser": lambda _: case_xdc_parser(),
    "error-diagnostics": case_error_diagnostics,
    "vivado": case_vivado,
    "verilog-e2e": case_verilog_e2e,
    "mixed-e2e": case_mixed_e2e,
    "vhdl08-e2e": case_vhdl08_e2e,
    "vhdl93c-e2e": case_vhdl93c_e2e,
    "vhdl-unused-lib": case_vhdl_unused_lib,
    "fast-path-perf": case_fast_path_perf,
    "fast-path-vga-pmod-parity": case_fast_path_vga_pmod_parity,
    "pmod-ssd-e2e": case_pmod_ssd_e2e,
}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--case", required=True, choices=sorted(CASES))
    ap.add_argument("--build", type=Path)
    args = ap.parse_args()
    if args.case not in ("xdc-parser", "error-diagnostics") and not args.build:
        ap.error("--build is required for live e2e cases")
    CASES[args.case](args.build.resolve() if args.build else None)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
