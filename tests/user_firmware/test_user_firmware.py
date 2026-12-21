#!/usr/bin/env python3
"""CTest suite for Phase 7 M2: bare-metal --firmware, --linux-app, and --rtl --mode arm."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[2]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

import tools.user_firmware as user_firmware_mod
from tools.user_firmware import (
    UserFirmwareError,
    _asm_defines_start,
    _find_arm_gcc,
    _find_musl_gcc,
    _find_tool,
    prepare_bare_firmware,
    prepare_linux_app,
    prepare_linux_custom_pl_boot,
    validate_arm_elf,
)
from tools.user_rtl import UserRtlError, build_user_rtl

CUSTOM_AXIL_VERILOG = """\
module custom_axil (
    input  wire        clk,
    input  wire        reset_n,
    input  wire        awvalid,
    output wire        awready,
    input  wire [31:0] awaddr,
    input  wire        wvalid,
    output wire        wready,
    input  wire [31:0] wdata,
    input  wire [3:0]  wstrb,
    output wire        bvalid,
    input  wire        bready,
    output reg  [1:0]  bresp,
    input  wire        arvalid,
    output wire        arready,
    input  wire [31:0] araddr,
    output wire        rvalid,
    input  wire        rready,
    output reg  [31:0] rdata,
    output reg  [1:0]  rresp,
    input  wire [7:0]  switches,
    input  wire [4:0]  buttons,
    output wire [7:0]  leds,
    output reg         irq
);
    reg [31:0] scratch_reg;
    reg [7:0]  leds_reg;
    reg        have_aw;
    reg        have_w;
    reg [31:0] awaddr_lat;
    reg [31:0] wdata_lat;
    reg [3:0]  wstrb_lat;
    reg        bv;
    reg        rv;

    assign awready = !have_aw && !bv;
    assign wready  = !have_w && !bv;
    assign arready = !rv;
    assign bvalid  = bv;
    assign rvalid  = rv;
    assign leds    = leds_reg;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            scratch_reg <= 32'h00000000;
            leds_reg    <= 8'h00;
            irq         <= 1'b0;
            have_aw     <= 1'b0;
            have_w      <= 1'b0;
            awaddr_lat  <= 32'h0;
            wdata_lat   <= 32'h0;
            wstrb_lat   <= 4'h0;
            bv          <= 1'b0;
            rv          <= 1'b0;
            bresp       <= 2'b00;
            rresp       <= 2'b00;
            rdata       <= 32'h0;
        end else begin
            if (bv && bready) bv <= 1'b0;
            if (rv && rready) rv <= 1'b0;

            if (awvalid && !have_aw && !bv) begin
                awaddr_lat <= awaddr;
                have_aw    <= 1'b1;
            end
            if (wvalid && !have_w && !bv) begin
                wdata_lat <= wdata;
                wstrb_lat <= wstrb;
                have_w    <= 1'b1;
            end

            if (have_aw && have_w && !bv) begin
                have_aw <= 1'b0;
                have_w  <= 1'b0;
                bv      <= 1'b1;
                bresp   <= 2'b00;
                if (awaddr_lat[1:0] != 2'b00) begin
                    bresp <= 2'b11;
                end else begin
                    case (awaddr_lat[11:0])
                        12'h004: begin
                            if (wstrb_lat[0]) scratch_reg[7:0]   <= wdata_lat[7:0];
                            if (wstrb_lat[1]) scratch_reg[15:8]  <= wdata_lat[15:8];
                            if (wstrb_lat[2]) scratch_reg[23:16] <= wdata_lat[23:16];
                            if (wstrb_lat[3]) scratch_reg[31:24] <= wdata_lat[31:24];
                        end
                        12'h008: begin
                            if (wstrb_lat[0]) leds_reg <= wdata_lat[7:0];
                        end
                        12'h010: begin
                            if (wstrb_lat[0] && wdata_lat[0]) irq <= 1'b1;
                        end
                        12'h014: begin
                            if (wstrb_lat[0] && wdata_lat[0]) irq <= 1'b0;
                        end
                        12'h000, 12'h00C: bresp <= 2'b10;
                        default: bresp <= 2'b11;
                    endcase
                end
            end

            if (arvalid && !rv) begin
                rv    <= 1'b1;
                rresp <= 2'b00;
                rdata <= 32'h0;
                if (araddr[1:0] != 2'b00) begin
                    rresp <= 2'b11;
                end else begin
                    case (araddr[11:0])
                        12'h000: rdata <= 32'hCAFEBABE;
                        12'h004: rdata <= scratch_reg;
                        12'h008: rdata <= {24'h0, leds_reg};
                        12'h00C: rdata <= {19'h0, buttons, switches};
                        12'h010: rdata <= {31'h0, irq};
                        default: rresp <= 2'b11;
                    endcase
                end
            end
        end
    end
endmodule
"""


def _make_synthetic_elf32(
    *,
    magic: bytes = b"\x7fELF",
    ei_class: int = 1,
    ei_data: int = 1,
    e_type: int = 2,
    e_machine: int = 40,
    e_entry: int = 0x00100000,
    e_phoff: int = 52,
    e_phentsize: int = 32,
    phdrs: list[tuple[int, int, int, int, int, int, int, int]] | None = None,
    payload: bytes = b"\x00" * 64,
) -> bytes:
    if phdrs is None:
        phdrs = [(1, 128, 0x00100000, 0x00100000, len(payload), len(payload), 5, 4)]
    e_ident = bytearray(16)
    e_ident[0:4] = magic
    e_ident[4] = ei_class
    e_ident[5] = ei_data
    e_ident[6] = 1
    ehdr = struct.pack(
        "<16sHHIIIIIHHHHHH",
        bytes(e_ident),
        e_type,
        e_machine,
        1,
        e_entry,
        e_phoff,
        0,
        0,
        52,
        e_phentsize,
        len(phdrs),
        40,
        0,
        0,
    )
    buf = bytearray(ehdr)
    if e_phoff > len(buf):
        buf.extend(b"\x00" * (e_phoff - len(buf)))
    for ph in phdrs:
        packed = struct.pack("<IIIIIIII", *ph)
        if e_phentsize > 32:
            packed += b"\x00" * (e_phentsize - 32)
        buf.extend(packed)
    max_end = max((ph[1] + ph[4] for ph in phdrs if ph[4] > 0), default=len(buf))
    if max_end > len(buf):
        buf.extend(b"\x00" * (max_end - len(buf)))
    return bytes(buf)


def _expect_fw_error(fn, stage: str, msg_substr: str | None = None) -> None:
    try:
        fn()
    except UserFirmwareError as exc:
        assert f"[stage: {stage}]" in str(exc), f"expected [stage: {stage}], got: {exc}"
        if msg_substr:
            assert msg_substr in str(exc).lower(), f"expected {msg_substr!r} in: {exc}"
    else:
        raise AssertionError(f"expected UserFirmwareError([stage: {stage}])")


def _expect_rtl_error(fn, stage: str) -> None:
    try:
        fn()
    except UserRtlError as exc:
        assert f"[stage: {stage}]" in str(exc), f"expected [stage: {stage}], got: {exc}"
    else:
        raise AssertionError(f"expected UserRtlError([stage: {stage}])")


def _read_capture_logs(out_dir: Path) -> tuple[str, str]:
    uarts = sorted((out_dir / "capture").glob("*/uart.log"))
    buses = sorted((out_dir / "capture").glob("*/bus.log"))
    uart_text = "\n".join(p.read_text(encoding="utf-8") for p in uarts)
    bus_text = "\n".join(p.read_text(encoding="utf-8") for p in buses)
    return uart_text, bus_text


def _read_json(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def _wait_for(fn, timeout: float = 30.0, desc: str = "condition"):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        val = fn()
        if val:
            return val
        time.sleep(0.05)
    raise AssertionError(f"timed out after {timeout}s waiting for {desc}")


def _ctl(build_dir: Path, sock: str, *args: str) -> str:
    res = subprocess.run(
        [str(build_dir / "vzlabctl"), "--socket", sock, *args],
        capture_output=True,
        text=True,
        timeout=10,
        check=False,
    )
    assert res.returncode == 0, f"vzlabctl {args} failed:\n{res.stdout}\n{res.stderr}"
    return res.stdout


def _stop_proc(proc: subprocess.Popen[str]) -> int:
    if proc.poll() is None:
        proc.send_signal(signal.SIGTERM)
        try:
            proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)
    return proc.returncode


class LabLaunchSession:
    def __init__(self, build_dir: Path, out_dir: Path, extra_args: list[str]) -> None:
        self.build_dir = build_dir
        self.out_dir = out_dir
        self.manifest = out_dir / "session.json"
        self.log_path = out_dir.parent / f"{out_dir.name}-driver.log"
        self.log_fh = None
        self.proc: subprocess.Popen[str] | None = None
        self.cmd = [
            sys.executable,
            str(ROOT / "scripts/lab.py"),
            "--build",
            str(build_dir),
            "--headless",
            "--capture",
            "--output",
            str(out_dir),
            *extra_args,
        ]

    def __enter__(self) -> "LabLaunchSession":
        self.log_fh = self.log_path.open("w", encoding="utf-8")
        self.proc = subprocess.Popen(
            self.cmd,
            stdout=self.log_fh,
            stderr=subprocess.STDOUT,
            text=True,
        )
        return self

    def __exit__(self, *_: object) -> None:
        try:
            if self.proc is not None:
                _stop_proc(self.proc)
        finally:
            if self.log_fh is not None:
                self.log_fh.close()

    def state(self) -> dict:
        return _read_json(self.manifest)

    def wait_active(self, timeout: float = 45.0) -> dict:
        def _ready():
            assert self.proc is not None
            d = self.state()
            if self.proc.poll() is not None:
                raise AssertionError(
                    f"launcher exited prematurely ({self.proc.returncode}):\n"
                    f"{self.log_path.read_text(encoding='utf-8', errors='replace')}\n{d}"
                )
            if d.get("phase") == "active" and d.get("snapshot"):
                return d
            return None

        return _wait_for(_ready, timeout=timeout, desc="active launcher session")

    def wait_pass(self, timeout: float = 120.0) -> dict:
        def _ready():
            assert self.proc is not None
            d = self.state()
            if d.get("guest_verdict") == "FAIL":
                raise AssertionError(f"guest reported FAIL: {d}")
            if self.proc.poll() is not None and d.get("guest_verdict") != "PASS":
                raise AssertionError(
                    f"launcher exited before PASS ({self.proc.returncode}): {d}\n"
                    f"{self.log_path.read_text(encoding='utf-8', errors='replace')}"
                )
            if d.get("guest_verdict") == "PASS":
                return d
            return None

        return _wait_for(_ready, timeout=timeout, desc="guest PASS")

    def ctl(self, *args: str) -> str:
        d = self.state()
        return _ctl(self.build_dir, d["socket"], *args)


def case_validate_errors() -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-fw-val-") as td:
        d = Path(td)
        fake_build = d / "build"
        fake_build.mkdir()

        # 1. ELF validation checks
        _expect_fw_error(lambda: validate_arm_elf(d / "missing.elf"), "firmware", "not found")
        small = d / "small.elf"
        small.write_bytes(b"\x7fELF")
        _expect_fw_error(lambda: validate_arm_elf(small), "firmware", "small")

        bad_magic = d / "bad_magic.elf"
        bad_magic.write_bytes(_make_synthetic_elf32(magic=b"NOPE"))
        _expect_fw_error(lambda: validate_arm_elf(bad_magic), "firmware", "magic")

        elf64 = d / "elf64.elf"
        elf64.write_bytes(_make_synthetic_elf32(ei_class=2))
        _expect_fw_error(lambda: validate_arm_elf(elf64), "firmware", "32-bit")

        big_end = d / "big_end.elf"
        big_end.write_bytes(_make_synthetic_elf32(ei_data=2))
        _expect_fw_error(lambda: validate_arm_elf(big_end), "firmware", "little-endian")

        et_rel = d / "et_rel.elf"
        et_rel.write_bytes(_make_synthetic_elf32(e_type=1))
        _expect_fw_error(lambda: validate_arm_elf(et_rel), "firmware", "et_exec")

        wrong_arch = d / "x86.elf"
        wrong_arch.write_bytes(_make_synthetic_elf32(e_machine=62))
        _expect_fw_error(lambda: validate_arm_elf(wrong_arch), "firmware", "arm")

        bad_phent = d / "bad_phent.elf"
        bad_phent.write_bytes(_make_synthetic_elf32(e_phentsize=16))
        _expect_fw_error(lambda: validate_arm_elf(bad_phent), "firmware", "e_phentsize")

        oob_ph = d / "oob_ph.elf"
        oob_ph.write_bytes(_make_synthetic_elf32(e_phoff=4096)[:100])
        _expect_fw_error(lambda: validate_arm_elf(oob_ph), "firmware", "bounds")

        oob_seg = d / "oob_seg.elf"
        oob_seg.write_bytes(
            _make_synthetic_elf32(phdrs=[(1, 128, 0x100000, 0x100000, 8192, 8192, 5, 4)])[:-4096]
        )
        _expect_fw_error(lambda: validate_arm_elf(oob_seg), "firmware", "exceeds")

        no_load = d / "no_load.elf"
        no_load.write_bytes(_make_synthetic_elf32(phdrs=[(4, 128, 0, 0, 4, 4, 4, 4)]))
        _expect_fw_error(lambda: validate_arm_elf(no_load), "firmware", "pt_load")

        dyn_interp = d / "dyn_interp.elf"
        dyn_interp.write_bytes(
            _make_synthetic_elf32(
                e_entry=0x10000,
                phdrs=[
                    (1, 256, 0x10000, 0x10000, 16, 16, 5, 4),
                    (3, 256, 0x10000, 0x10000, 8, 8, 4, 1),
                ],
            )
        )
        validate_arm_elf(dyn_interp, require_static=False)
        _expect_fw_error(lambda: validate_arm_elf(dyn_interp, require_static=True), "linux-app", "pt_interp")

        dyn_sec = d / "dyn_sec.elf"
        dyn_sec.write_bytes(
            _make_synthetic_elf32(
                e_entry=0x10000,
                phdrs=[
                    (1, 256, 0x10000, 0x10000, 16, 16, 5, 4),
                    (2, 256, 0x10000, 0x10000, 8, 8, 6, 4),
                ],
            )
        )
        _expect_fw_error(lambda: validate_arm_elf(dyn_sec, require_static=True), "linux-app", "pt_dynamic")

        bad_entry_oob = d / "bad_entry_oob.elf"
        bad_entry_oob.write_bytes(_make_synthetic_elf32(e_entry=0x00200000))
        _expect_fw_error(lambda: validate_arm_elf(bad_entry_oob, require_static=False), "firmware-elf", "e_entry")
        _expect_fw_error(lambda: validate_arm_elf(bad_entry_oob, require_static=True), "linux-app", "e_entry")

        nonexec_entry = d / "nonexec_entry.elf"
        nonexec_entry.write_bytes(
            _make_synthetic_elf32(
                e_entry=0x00100000,
                phdrs=[(1, 128, 0x00100000, 0x00100000, 64, 64, 4, 4)],
            )
        )
        _expect_fw_error(lambda: validate_arm_elf(nonexec_entry, require_static=False), "firmware-elf", "pf_x")
        _expect_fw_error(lambda: validate_arm_elf(nonexec_entry, require_static=True), "linux-app", "pf_x")

        misaligned_entry = d / "misaligned_entry.elf"
        misaligned_entry.write_bytes(_make_synthetic_elf32(e_entry=0x00100002))
        _expect_fw_error(lambda: validate_arm_elf(misaligned_entry, require_static=False), "firmware-elf", "e_entry")
        _expect_fw_error(lambda: validate_arm_elf(misaligned_entry, require_static=True), "linux-app", "e_entry")

        thumb_edge = d / "thumb_edge.elf"
        thumb_edge.write_bytes(
            _make_synthetic_elf32(
                e_entry=0x0010003D,
                phdrs=[(1, 128, 0x00100000, 0x00100000, 62, 62, 5, 4)],
            )
        )
        validate_arm_elf(thumb_edge, require_static=False)
        arm_edge = d / "arm_edge.elf"
        arm_edge.write_bytes(
            _make_synthetic_elf32(
                e_entry=0x0010003C,
                phdrs=[(1, 128, 0x00100000, 0x00100000, 62, 62, 5, 4)],
            )
        )
        _expect_fw_error(lambda: validate_arm_elf(arm_edge, require_static=False), "firmware-elf", "e_entry")

        # 2. Bare-metal prepare_bare_firmware validation, caching, and cancellation
        _expect_fw_error(lambda: prepare_bare_firmware(d / "nope.c", fake_build), "firmware")
        bad_ext = d / "readme.txt"
        bad_ext.write_text("hi", encoding="utf-8")
        _expect_fw_error(lambda: prepare_bare_firmware(bad_ext, fake_build), "firmware")
        empty_dir = d / "empty_fw"
        empty_dir.mkdir()
        _expect_fw_error(lambda: prepare_bare_firmware(empty_dir, fake_build), "firmware")

        broken_c = d / "broken.c"
        broken_c.write_text("int main(void) { return undefined_sym; }\n", encoding="utf-8")

        ev = threading.Event()
        ev.set()
        _expect_fw_error(
            lambda: prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fake_build, stop_event=ev),
            "cancelled",
        )

        try:
            _find_arm_gcc("firmware")
            has_arm_gcc = True
        except UserFirmwareError:
            has_arm_gcc = False
        if has_arm_gcc:
            _expect_fw_error(lambda: prepare_bare_firmware(broken_c, fake_build), "firmware")

            res1 = prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fake_build)
            assert not res1.cache_hit and res1.source_kind == "c"
            assert res1.elf_path.is_file() and res1.manifest_path.is_file()
            assert sorted(p.name for p in res1.manifest_path.parent.iterdir()) == sorted(
                [res1.elf_path.name, "manifest.json"]
            )
            validate_arm_elf(res1.elf_path, require_static=False)

            res2 = prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fake_build)
            assert res2.cache_hit and res2.elf_path == res1.elf_path
            res3 = prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fake_build, rebuild=True)
            assert not res3.cache_hit and res3.elf_path == res1.elf_path

            # Prebuilt ELF path
            elf_res = prepare_bare_firmware(res1.elf_path, fake_build)
            assert not elf_res.cache_hit and elf_res.source_kind == "elf"
            assert prepare_bare_firmware(res1.elf_path, fake_build).cache_hit

            # Directory with custom link.ld
            fw_dir = d / "dir_fw"
            fw_dir.mkdir()
            (fw_dir / "link.ld").write_text((ROOT / "firmware/template/link.ld").read_text(encoding="utf-8"), encoding="utf-8")
            (fw_dir / "app.c").write_text(
                '#include "vzlab_bare.h"\nint main(void) { vzlab_pl_init(); vzlab_set_leds(0x33); return 0; }\n',
                encoding="utf-8",
            )
            dir_res = prepare_bare_firmware(fw_dir, fake_build)
            assert dir_res.source_kind == "directory" and dir_res.elf_path.is_file()

            # Nested assembly defining _start must skip template start.S
            nested_fw = d / "nested_start_fw"
            (nested_fw / "arch").mkdir(parents=True)
            (nested_fw / "arch/entry.S").write_text(
                ".syntax unified\n.cpu cortex-a9\n.arm\n.section .vectors,\"ax\"\n.global _start\n"
                "_start:\n    ldr sp,=__stack_top\n    bl main\n1: wfi\n    b 1b\n",
                encoding="utf-8",
            )
            (nested_fw / "main.c").write_text("int main(void) { return 0; }\n", encoding="utf-8")
            nested_res = prepare_bare_firmware(nested_fw, fake_build)
            assert nested_res.source_kind == "directory" and nested_res.elf_path.is_file()

        # 3. Linux app validation (comma rejection, dynamic ELF rejection, standalone custom boot)
        comma_build = d / "bad,build"
        comma_build.mkdir()
        dummy_app = d / "dummy_app.c"
        dummy_app.write_text("int main(void) { return 0; }\n", encoding="utf-8")
        _expect_fw_error(lambda: prepare_linux_app(dummy_app, comma_build), "linux-path")
        _expect_fw_error(lambda: prepare_linux_app(dyn_interp, fake_build), "linux-app", "pt_interp")
        _expect_fw_error(lambda: prepare_linux_app(bad_ext, fake_build), "linux-app")

        if (ROOT / ".deps/phase2b/receipt.json").is_file():
            _expect_fw_error(lambda: prepare_linux_app(broken_c, fake_build), "linux-app")
        if has_arm_gcc:
            boot_elf = prepare_linux_custom_pl_boot(fake_build)
            assert boot_elf.is_file()
            validate_arm_elf(boot_elf, require_static=False)

        # 4. user_rtl --mode arm validation and symbol visibility
        rtl_ok = d / "custom_axil.v"
        rtl_ok.write_text(CUSTOM_AXIL_VERILOG, encoding="utf-8")
        xdc = d / "dummy.xdc"
        xdc.write_text("set_property PACKAGE_PIN Y9 [get_ports clk]\n", encoding="utf-8")
        _expect_rtl_error(lambda: build_user_rtl(rtl_ok, fake_build, xdc_path=xdc, mode="arm"), "arm-ports")

        missing_port_rtl = d / "missing_port.v"
        missing_port_rtl.write_text(
            "module bad_axil(input wire clk, input wire reset_n, output wire awready);\n"
            "assign awready = 1'b0;\nendmodule\n",
            encoding="utf-8",
        )
        _expect_rtl_error(lambda: build_user_rtl(missing_port_rtl, fake_build, mode="arm"), "arm-ports")

        # Minimal AXI4-Lite module omitting optional buttons/count_observed/ticks_observed/irq
        minimal_axil_src = """\
module minimal_axil (
    input  wire        clk,
    input  wire        reset_n,
    input  wire        awvalid,
    output wire        awready,
    input  wire [31:0] awaddr,
    input  wire        wvalid,
    output wire        wready,
    input  wire [31:0] wdata,
    input  wire [3:0]  wstrb,
    output wire        bvalid,
    input  wire        bready,
    output wire [1:0]  bresp,
    input  wire        arvalid,
    output wire        arready,
    input  wire [31:0] araddr,
    output wire        rvalid,
    input  wire        rready,
    output wire [31:0] rdata,
    output wire [1:0]  rresp,
    input  wire [7:0]  switches,
    output wire [7:0]  leds
);
    assign awready = 1'b1;
    assign wready  = 1'b1;
    assign bvalid  = awvalid & wvalid;
    assign bresp   = 2'b00;
    assign arready = 1'b1;
    assign rvalid  = arvalid;
    assign rdata   = {24'h0, switches};
    assign rresp   = 2'b00;
    assign leds    = switches ^ 8'hFF;
endmodule
"""
        wrong_width_rtl = d / "wrong_width.v"
        wrong_width_rtl.write_text(
            minimal_axil_src.replace("input  wire [31:0] awaddr,", "input  wire [15:0] awaddr,"),
            encoding="utf-8",
        )
        _expect_rtl_error(lambda: build_user_rtl(wrong_width_rtl, fake_build, mode="arm"), "arm-ports")

        wrong_dir_rtl = d / "wrong_dir.v"
        wrong_dir_rtl.write_text(
            minimal_axil_src.replace("output wire        awready,", "input  wire        awready,").replace(
                "    assign awready = 1'b1;\n", ""
            ),
            encoding="utf-8",
        )
        _expect_rtl_error(lambda: build_user_rtl(wrong_dir_rtl, fake_build, mode="arm"), "arm-ports")

        # Unrelated INPUT ports named vga_* remain unmapped (tied low) rather than failing or enabling VGA.
        input_vga_rtl = d / "input_vga.v"
        input_vga_rtl.write_text(
            minimal_axil_src.replace(
                "    output wire [7:0]  leds\n",
                "    output wire [7:0]  leds,\n    input  wire [3:0]  vga_r,\n    input  wire        vga_hs\n",
            ),
            encoding="utf-8",
        )
        input_vga_res = build_user_rtl(input_vga_rtl, fake_build, mode="arm")
        assert input_vga_res.mode == "arm" and not input_vga_res.has_vga, input_vga_res

        # OUTPUT VGA ports still enforce alias conflicts and [1..max_w] width checks.
        conflict_vga_rtl = d / "conflict_vga.v"
        conflict_vga_rtl.write_text(
            minimal_axil_src.replace(
                "    output wire [7:0]  leds\n",
                "    output wire [7:0]  leds,\n    output wire        vga_hs,\n    output wire        vga_hsync\n",
            ).replace("endmodule", "    assign vga_hs = 1'b0;\n    assign vga_hsync = 1'b0;\nendmodule"),
            encoding="utf-8",
        )
        _expect_rtl_error(lambda: build_user_rtl(conflict_vga_rtl, fake_build, mode="arm"), "arm-ports")

        wide_vga_rtl = d / "wide_vga.v"
        wide_vga_rtl.write_text(
            minimal_axil_src.replace(
                "    output wire [7:0]  leds\n",
                "    output wire [7:0]  leds,\n    output wire [4:0]  vga_r\n",
            ).replace("endmodule", "    assign vga_r = 5'h0;\nendmodule"),
            encoding="utf-8",
        )
        _expect_rtl_error(lambda: build_user_rtl(wide_vga_rtl, fake_build, mode="arm"), "arm-ports")

        minimal_axil = d / "minimal_axil.v"
        minimal_axil.write_text(minimal_axil_src, encoding="utf-8")
        rtl_arm_res = build_user_rtl(minimal_axil, fake_build, mode="arm")
        assert not rtl_arm_res.cache_hit and rtl_arm_res.mode == "arm"
        assert build_user_rtl(minimal_axil, fake_build, mode="arm").cache_hit
        nm = subprocess.run(
            ["nm", "-D", "--defined-only", str(rtl_arm_res.so_path)],
            capture_output=True,
            text=True,
            check=True,
        )
        exported = [line.split()[-1] for line in nm.stdout.splitlines() if line.strip()]
        assert exported == ["vzlab_arm_model_entry_v1"], f"unexpected DSO exports: {exported}"

        # Directory inside build_dir must still be accepted
        if has_arm_gcc:
            in_build_fw = fake_build / "examples/demo"
            in_build_fw.mkdir(parents=True)
            (in_build_fw / "app.c").write_text(
                '#include "vzlab_bare.h"\nint main(void) { vzlab_pl_init(); return 0; }\n',
                encoding="utf-8",
            )
            in_build_res = prepare_bare_firmware(in_build_fw, fake_build)
            assert in_build_res.source_kind == "directory" and in_build_res.elf_path.is_file()

        # Oversized e_phentsize and p_filesz > p_memsz rejections
        oversized_ph = d / "oversized_ph.elf"
        oversized_ph.write_bytes(_make_synthetic_elf32(e_phentsize=36))
        validate_arm_elf(oversized_ph, require_static=False)
        _expect_fw_error(lambda: validate_arm_elf(oversized_ph, require_static=True), "linux-app", "e_phentsize")

        bad_memsz = d / "bad_memsz.elf"
        bad_memsz.write_bytes(_make_synthetic_elf32(phdrs=[(1, 128, 0x100000, 0x100000, 64, 32, 5, 4)]))
        _expect_fw_error(lambda: validate_arm_elf(bad_memsz), "firmware", "p_filesz")

        # 5. scripts/lab.py CLI validation errors (must fail in argparse with exit code 2 + expected error)
        bad_cli_cases = [
            (["--build", str(fake_build), "--profile", "linux", "--firmware", str(broken_c)], "--firmware requires --profile bare"),
            (["--build", str(fake_build), "--profile", "bare", "--linux-app", str(dummy_app)], "--linux-app requires --profile linux"),
            (["--build", str(fake_build), "--profile", "bare", "--firmware", str(broken_c), "--linux-app", str(dummy_app)], "--firmware cannot be combined with --linux-app"),
            (["--build", str(fake_build), "--profile", "bare", "--rtl", str(rtl_ok), "--xdc", str(xdc)], "--xdc is only supported with --profile pl"),
            (["--build", str(fake_build), "--profile", "dma", "--rtl", str(rtl_ok)], "--rtl or --xpr is supported only for --profile pl, bare, or linux"),
            (["--build", str(fake_build), "--profile", "bare", "--rebuild"], "--rebuild requires --rtl, --firmware, or --linux-app"),
            (["doctor", "--build", str(fake_build), "--profile", "bare", "--firmware", str(broken_c)], "--rtl, --firmware, and --linux-app cannot be used with doctor"),
        ]
        for argv, expected_msg in bad_cli_cases:
            proc = subprocess.run(
                [sys.executable, str(ROOT / "scripts/lab.py"), *argv],
                capture_output=True,
                text=True,
                timeout=15,
                check=False,
            )
            assert proc.returncode == 2, f"expected argparse exit code 2 for {argv}, got {proc.returncode}: {proc.stderr}"
            assert expected_msg in proc.stderr, f"expected {expected_msg!r} in stderr for {argv}, got: {proc.stderr}"

        assert _asm_defines_start(b".global _start; _start:\n    b .\n")
        assert _asm_defines_start(b"reset: _start:\n    b .\n")
        assert not _asm_defines_start(b'@ _start:\n/* _start: */\n.asciz "_start:"\n')

        # Non-dict JSON receipt must fall back cleanly without AttributeError
        list_receipt = d / "list_receipt.json"
        list_receipt.write_text("[]", encoding="utf-8")
        orig_receipt = user_firmware_mod.PHASE2B_RECEIPT
        user_firmware_mod.PHASE2B_RECEIPT = list_receipt
        try:
            try:
                _find_musl_gcc("linux-app")
            except UserFirmwareError:
                pass
        finally:
            user_firmware_mod.PHASE2B_RECEIPT = orig_receipt

        # PATH lookup must skip ccache wrapper and find real tool in later PATH entry
        bin_wrap = d / "bin_wrap"
        bin_real = d / "bin_real"
        bin_wrap.mkdir()
        bin_real.mkdir()
        fake_ccache = bin_wrap / "ccache"
        fake_ccache.write_text("#!/bin/sh\nexit 1\n", encoding="utf-8")
        fake_ccache.chmod(0o755)
        (bin_wrap / "dummy-tool").symlink_to(fake_ccache)
        real_tool = bin_real / "dummy-tool"
        real_tool.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
        real_tool.chmod(0o755)
        orig_path = os.environ.get("PATH", "")
        os.environ["PATH"] = f"{bin_wrap}{os.pathsep}{bin_real}{os.pathsep}{orig_path}"
        try:
            found_tool = _find_tool(("dummy-tool",), "tool", "dummy-tool")
            assert found_tool == real_tool.resolve(), f"expected {real_tool}, got {found_tool}"
        finally:
            os.environ["PATH"] = orig_path

        print("PASS validate-errors")


def case_bare_c_and_elf(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-bare-fw-") as td:
        d = Path(td)
        fw_c = d / "bare_test.c"
        fw_c.write_text(
            """\
#include "vzlab_bare.h"

int main(void) {
    vzlab_uart_init();
    vzlab_pl_init();
    vzlab_set_leds(0x5Au);
    vzlab_puts("VZLAB PASS BARE-C-FW\\n");
    for (;;) {
        uint8_t sw = vzlab_get_switches();
        uint8_t btn = vzlab_get_buttons();
        vzlab_set_leds((uint8_t)(sw ^ btn ^ 0x5Au));
        __asm__ volatile("nop");
    }
    return 0;
}
""",
            encoding="utf-8",
        )

        # Part A: --firmware <c_file> with --headless --capture and live inputs -> signal=18 check
        out1 = d / "run-c"
        with LabLaunchSession(build_dir, out1, ["--profile", "bare", "--firmware", str(fw_c)]) as sess:
            sess.wait_active(timeout=45.0)
            sess.wait_pass(timeout=45.0)
            sess.ctl("inputs", "0x3C", "0x05")  # 0x3C ^ 0x05 ^ 0x5A = 0x63 = 99
            _wait_for(
                lambda: bool(re.search(r"^signal=18 bits=99\b", sess.ctl("status"), re.M)),
                timeout=15.0,
                desc="signal=18 bits=99",
            )
        manifest1 = _read_json(out1 / "session.json")
        assert manifest1["cleanup"]["complete"] is True
        assert manifest1["guest_verdict"] == "PASS"
        assert manifest1["user_firmware"]["source_kind"] == "c"
        uart1, _ = _read_capture_logs(out1)
        assert "VZLAB PASS BARE-C-FW" in uart1, uart1

        # Part B: prebuilt .elf from firmware/template/example_blink.c with bounded --duration -> exit 0
        compiled = prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", build_dir)
        out2 = d / "run-elf"
        proc = subprocess.run(
            [
                sys.executable,
                str(ROOT / "scripts/lab.py"),
                "--build",
                str(build_dir),
                "--profile",
                "bare",
                "--headless",
                "--capture",
                "--firmware",
                str(compiled.elf_path),
                "--duration",
                "3",
                "--output",
                str(out2),
            ],
            capture_output=True,
            text=True,
            timeout=60,
            check=False,
        )
        assert proc.returncode == 0, f"prebuilt ELF run failed:\n{proc.stdout}\n{proc.stderr}"
        manifest2 = _read_json(out2 / "session.json")
        assert manifest2["exit_code"] == 0 and manifest2["cleanup"]["complete"] is True
        assert manifest2["user_firmware"]["source_kind"] == "elf"
        uart2, _ = _read_capture_logs(out2)
        assert "VZLAB BARE EXAMPLE BLINK READY" in uart2, uart2
        print("PASS bare-c-and-elf")


def case_bare_custom_rtl(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-bare-rtl-") as td:
        d = Path(td)
        rtl_file = d / "custom_axil.v"
        rtl_file.write_text(CUSTOM_AXIL_VERILOG, encoding="utf-8")
        fw_c = d / "custom_fw.c"
        fw_c.write_text(
            """\
#include "vzlab_bare.h"

int main(void) {
    vzlab_uart_init();
    vzlab_pl_init();

    if (vzlab_pl_read(0x00u) != 0xCAFEBABEu) {
        vzlab_puts("VZLAB FAIL BAD_MAGIC\\n");
        for (;;) __asm__ volatile("wfi");
    }
    vzlab_pl_write(0x04u, 0x12345678u);
    if (vzlab_pl_read(0x04u) != 0x12345678u) {
        vzlab_puts("VZLAB FAIL SCRATCH\\n");
        for (;;) __asm__ volatile("wfi");
    }
    vzlab_pl_write(0x08u, 0xA5u);
    vzlab_puts("VZLAB PASS BARE-CUSTOM-RTL\\n");

    uint32_t last_in = 0u;
    for (;;) {
        uint32_t in_val = vzlab_pl_read(0x0Cu);
        if (in_val != last_in) {
            uint8_t sw = (uint8_t)(in_val & 0xFFu);
            uint8_t btn = (uint8_t)((in_val >> 8u) & 0x1Fu);
            vzlab_pl_write(0x08u, (uint32_t)(uint8_t)(sw ^ btn));
            last_in = in_val;
        }
        __asm__ volatile("nop");
    }
    return 0;
}
""",
            encoding="utf-8",
        )

        out = d / "run-custom"
        with LabLaunchSession(
            build_dir,
            out,
            ["--profile", "bare", "--rtl", str(rtl_file), "--firmware", str(fw_c)],
        ) as sess:
            sess.wait_active(timeout=60.0)
            sess.wait_pass(timeout=45.0)
            _wait_for(
                lambda: bool(re.search(r"^signal=18 bits=165\b", sess.ctl("status"), re.M)),
                timeout=15.0,
                desc="initial custom RTL LEDs 0xA5",
            )
            sess.ctl("inputs", "0x2A", "0x03")  # 0x2A ^ 0x03 = 0x29 = 41
            _wait_for(
                lambda: bool(re.search(r"^signal=18 bits=41\b", sess.ctl("status"), re.M)),
                timeout=15.0,
                desc="updated custom RTL LEDs 0x29",
            )
        manifest = _read_json(out / "session.json")
        assert manifest["cleanup"]["complete"] is True
        assert manifest["guest_verdict"] == "PASS"
        assert manifest["user_rtl"]["mode"] == "arm"
        uart, bus = _read_capture_logs(out)
        assert "VZLAB PASS BARE-CUSTOM-RTL" in uart, uart
        assert "addr=43c00000 data=cafebabe" in bus, bus
        assert "addr=43c00004 data=12345678" in bus, bus
        print("PASS bare-custom-rtl")


def case_linux_app_c(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-linux-app-") as td:
        d = Path(td)
        app_c = d / "linux_user_app.c"
        app_c.write_text(
            """\
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    int fd = open("/dev/uio0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        printf("VZLAB FAIL LINUX-UIO open_uio\\n");
        return 1;
    }
    volatile uint32_t *regs = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (regs == MAP_FAILED) {
        printf("VZLAB FAIL LINUX-UIO mmap_uio\\n");
        close(fd);
        return 2;
    }
    if (regs[0] != 0x565A4C32u) {
        printf("VZLAB FAIL LINUX-UIO bad_id\\n");
        close(fd);
        return 3;
    }
    regs[2] = 0x5Cu;
    __asm__ volatile("dsb sy" ::: "memory");
    if ((regs[2] & 0xFFu) != 0x5Cu) {
        printf("VZLAB FAIL LINUX-UIO bad_gpio\\n");
        close(fd);
        return 4;
    }
    printf("VZLAB PASS LINUX-UIO user_app_c=0x%08x\\n", regs[0]);
    close(fd);
    return 42;
}
""",
            encoding="utf-8",
        )

        out = d / "run-linux-app"
        with LabLaunchSession(build_dir, out, ["--profile", "linux", "--linux-app", str(app_c)]) as sess:
            sess.wait_active(timeout=45.0)
            sess.wait_pass(timeout=180.0)
            _wait_for(
                lambda: bool(re.search(r"^signal=18 bits=92\b", sess.ctl("status"), re.M)),
                timeout=15.0,
                desc="Linux app GPIO 0x5C",
            )
            _wait_for(
                lambda: "[vzlab] /user_app exited status=42" in _read_capture_logs(out)[0],
                timeout=15.0,
                desc="PID-1 wrapper exit status log",
            )
        manifest = _read_json(out / "session.json")
        assert manifest["cleanup"]["complete"] is True
        assert manifest["guest_verdict"] == "PASS"
        assert manifest["user_linux_app"]["app_kind"] == "c"
        uart, _ = _read_capture_logs(out)
        assert "[vzlab] launching /user_app" in uart
        assert "[vzlab] /user_app exited status=42" in uart
        assert "Kernel panic" not in uart
        print("PASS linux-app-c")


def case_linux_app_custom_rtl(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-linux-rtl-") as td:
        d = Path(td)
        rtl_file = d / "custom_axil.v"
        rtl_file.write_text(CUSTOM_AXIL_VERILOG, encoding="utf-8")
        app_c = d / "custom_linux_app.c"
        app_c.write_text(
            """\
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    int fd = open("/dev/uio0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        printf("VZLAB FAIL LINUX-UIO open_uio\\n");
        return 1;
    }
    volatile uint32_t *regs = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (regs == MAP_FAILED) {
        printf("VZLAB FAIL LINUX-UIO mmap_uio\\n");
        return 2;
    }
    uint32_t magic = regs[0];
    if (magic != 0xCAFEBABEu) {
        printf("VZLAB FAIL LINUX-UIO magic=0x%08x\\n", magic);
        return 3;
    }
    regs[1] = 0x13572468u;
    __asm__ volatile("dsb sy" ::: "memory");
    if (regs[1] != 0x13572468u) {
        printf("VZLAB FAIL LINUX-UIO scratch\\n");
        return 4;
    }
    regs[2] = 0x6Bu;
    __asm__ volatile("dsb sy" ::: "memory");
    printf("VZLAB PASS LINUX-UIO custom_rtl=0x%08x\\n", magic);

    uint32_t last = 0u;
    for (;;) {
        uint32_t val = regs[3];
        if (val != last) {
            uint8_t sw = (uint8_t)(val & 0xFFu);
            uint8_t btn = (uint8_t)((val >> 8u) & 0x1Fu);
            regs[2] = (uint32_t)(uint8_t)(sw ^ btn);
            __asm__ volatile("dsb sy" ::: "memory");
            last = val;
        }
        struct timespec req = {0, 100000};
        nanosleep(&req, NULL);
    }
    return 0;
}
""",
            encoding="utf-8",
        )

        out = d / "run-linux-custom-rtl"
        with LabLaunchSession(
            build_dir,
            out,
            ["--profile", "linux", "--rtl", str(rtl_file), "--linux-app", str(app_c)],
        ) as sess:
            sess.wait_active(timeout=60.0)
            sess.wait_pass(timeout=180.0)
            _wait_for(
                lambda: bool(re.search(r"^signal=18 bits=107\b", sess.ctl("status"), re.M)),
                timeout=15.0,
                desc="Linux custom RTL LEDs 0x6B",
            )
            sess.ctl("inputs", "0x4E", "0x05")  # 0x4E ^ 0x05 = 0x4B = 75
            _wait_for(
                lambda: bool(re.search(r"^signal=18 bits=75\b", sess.ctl("status"), re.M)),
                timeout=15.0,
                desc="Linux custom RTL LEDs 0x4B",
            )
        manifest = _read_json(out / "session.json")
        assert manifest["cleanup"]["complete"] is True
        assert manifest["guest_verdict"] == "PASS"
        assert manifest["user_rtl"]["mode"] == "arm"
        assert manifest["user_linux_app"]["boot_elf_path"] is not None
        uart, bus = _read_capture_logs(out)
        assert "VZLAB LINUX USER-BOOT PL READY" in uart, uart
        assert "[vzlab] launching /user_app" in uart, uart
        assert "VZLAB PASS LINUX-UIO custom_rtl=0xcafebabe" in uart, uart
        assert "Kernel panic" not in uart, uart
        assert "addr=43c00000 data=cafebabe" in bus, bus
        assert "addr=43c00004 data=13572468" in bus, bus
        print("PASS linux-app-custom-rtl")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--case",
        required=True,
        choices=(
            "validate-errors",
            "bare-c-and-elf",
            "bare-custom-rtl",
            "linux-app-c",
            "linux-app-custom-rtl",
        ),
    )
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    build = args.build.resolve()

    if args.case == "validate-errors":
        case_validate_errors()
    elif args.case == "bare-c-and-elf":
        case_bare_c_and_elf(build)
    elif args.case == "bare-custom-rtl":
        case_bare_custom_rtl(build)
    elif args.case == "linux-app-c":
        case_linux_app_c(build)
    elif args.case == "linux-app-custom-rtl":
        case_linux_app_custom_rtl(build)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
