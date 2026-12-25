#!/usr/bin/env python3
"""CTest suite for Phase 7 M2: bare-metal --firmware, --linux-app, and --rtl --mode arm."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import threading

TESTS_DIR = Path(__file__).resolve().parents[1]
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

from _harness import (  # noqa: E402
    ROOT, LabLaunchSession, expect_error, read_capture_logs, read_json, require, wait_for,
)
import tools.user_firmware as user_firmware_mod  # noqa: E402
from tools.user_firmware import (  # noqa: E402
    UserFirmwareError, _asm_defines_start, _find_arm_gcc, _find_musl_gcc, _find_tool,
    prepare_bare_firmware, prepare_linux_app, prepare_linux_custom_pl_boot, validate_arm_elf,
)
from tools.user_rtl import UserRtlError, build_user_rtl  # noqa: E402

CUSTOM_AXIL_VERILOG = """\
module custom_axil(input wire clk, input wire reset_n,
  input wire awvalid, output wire awready, input wire [31:0] awaddr,
  input wire wvalid, output wire wready, input wire [31:0] wdata, input wire [3:0] wstrb,
  output wire bvalid, input wire bready, output reg [1:0] bresp,
  input wire arvalid, output wire arready, input wire [31:0] araddr,
  output wire rvalid, input wire rready, output reg [31:0] rdata, output reg [1:0] rresp,
  input wire [7:0] switches, input wire [4:0] buttons, output wire [7:0] leds, output reg irq);
  reg [31:0] scratch_reg, awaddr_lat, wdata_lat; reg [7:0] leds_reg; reg [3:0] wstrb_lat;
  reg have_aw, have_w, bv, rv;
  assign awready = !have_aw && !bv; assign wready = !have_w && !bv; assign arready = !rv;
  assign bvalid = bv; assign rvalid = rv; assign leds = leds_reg;
  always @(posedge clk or negedge reset_n) if (!reset_n) begin
    scratch_reg<=0; leds_reg<=0; irq<=0; have_aw<=0; have_w<=0; awaddr_lat<=0; wdata_lat<=0; wstrb_lat<=0; bv<=0; rv<=0; bresp<=0; rresp<=0; rdata<=0;
  end else begin
    if (bv && bready) bv<=0; if (rv && rready) rv<=0;
    if (awvalid && !have_aw && !bv) begin awaddr_lat<=awaddr; have_aw<=1; end
    if (wvalid && !have_w && !bv) begin wdata_lat<=wdata; wstrb_lat<=wstrb; have_w<=1; end
    if (have_aw && have_w && !bv) begin
      have_aw<=0; have_w<=0; bv<=1; bresp<=0;
      if (awaddr_lat[1:0]!=0) bresp<=2'b11;
      else case (awaddr_lat[11:0])
        12'h004: begin if (wstrb_lat[0]) scratch_reg[7:0]<=wdata_lat[7:0]; if (wstrb_lat[1]) scratch_reg[15:8]<=wdata_lat[15:8];
                       if (wstrb_lat[2]) scratch_reg[23:16]<=wdata_lat[23:16]; if (wstrb_lat[3]) scratch_reg[31:24]<=wdata_lat[31:24]; end
        12'h008: if (wstrb_lat[0]) leds_reg<=wdata_lat[7:0];
        12'h010: if (wstrb_lat[0] && wdata_lat[0]) irq<=1;
        12'h014: if (wstrb_lat[0] && wdata_lat[0]) irq<=0;
        12'h000, 12'h00C: bresp<=2'b10;
        default: bresp<=2'b11;
      endcase
    end
    if (arvalid && !rv) begin
      rv<=1; rresp<=0; rdata<=0;
      if (araddr[1:0]!=0) rresp<=2'b11;
      else case (araddr[11:0])
        12'h000: rdata<=32'hCAFEBABE; 12'h004: rdata<=scratch_reg; 12'h008: rdata<={24'h0,leds_reg};
        12'h00C: rdata<={19'h0,buttons,switches}; 12'h010: rdata<={31'h0,irq}; default: rresp<=2'b11;
      endcase
    end
  end
endmodule
"""

MINIMAL_AXIL = """\
module minimal_axil(input wire clk, input wire reset_n,
  input wire awvalid, output wire awready, input wire [31:0] awaddr,
  input wire wvalid, output wire wready, input wire [31:0] wdata, input wire [3:0] wstrb,
  output wire bvalid, input wire bready, output wire [1:0] bresp,
  input wire arvalid, output wire arready, input wire [31:0] araddr,
  output wire rvalid, input wire rready, output wire [31:0] rdata, output wire [1:0] rresp,
  input wire [7:0] switches, output wire [7:0] leds);
  assign awready=1'b1; assign wready=1'b1; assign bvalid=awvalid&wvalid; assign bresp=2'b00;
  assign arready=1'b1; assign rvalid=arvalid; assign rdata={24'h0,switches}; assign rresp=2'b00; assign leds=switches^8'hFF;
endmodule
"""


def _elf32(*, magic: bytes = b"\x7fELF", ei_class: int = 1, ei_data: int = 1, e_type: int = 2,
           e_machine: int = 40, e_entry: int = 0x100000, e_phoff: int = 52, e_phentsize: int = 32,
           phdrs: list[tuple[int, ...]] | None = None, payload: bytes = b"\x00" * 64) -> bytes:
    if phdrs is None:
        phdrs = [(1, 128, 0x100000, 0x100000, len(payload), len(payload), 5, 4)]
    ident = bytearray(16); ident[0:4] = magic; ident[4], ident[5], ident[6] = ei_class, ei_data, 1
    buf = bytearray(struct.pack("<16sHHIIIIIHHHHHH", bytes(ident), e_type, e_machine, 1, e_entry, e_phoff, 0, 0, 52, e_phentsize, len(phdrs), 40, 0, 0))
    if e_phoff > len(buf): buf.extend(b"\x00" * (e_phoff - len(buf)))
    for ph in phdrs:
        buf.extend(struct.pack("<IIIIIIII", *ph) + b"\x00" * max(0, e_phentsize - 32))
    max_end = max((ph[1] + ph[4] for ph in phdrs if ph[4] > 0), default=len(buf))
    if max_end > len(buf): buf.extend(b"\x00" * (max_end - len(buf)))
    return bytes(buf)


def _fw_err(fn, stage: str, sub: str | None = None) -> None:
    expect_error(fn, UserFirmwareError, f"[stage: {stage}]", *(s for s in (sub,) if s), lower=bool(sub))


def _rtl_err(fn, stage: str) -> None:
    expect_error(fn, UserRtlError, f"[stage: {stage}]")


def case_validate_errors() -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-fw-val-") as td:
        d = Path(td); fb = d / "build"; fb.mkdir()
        _fw_err(lambda: validate_arm_elf(d / "missing.elf"), "firmware", "not found")
        for nm, blob, sub in (
            ("small", b"\x7fELF", "small"), ("magic", _elf32(magic=b"NOPE"), "magic"),
            ("elf64", _elf32(ei_class=2), "32-bit"), ("be", _elf32(ei_data=2), "little-endian"),
            ("rel", _elf32(e_type=1), "et_exec"), ("x86", _elf32(e_machine=62), "arm"),
            ("phent", _elf32(e_phentsize=16), "e_phentsize"), ("oobph", _elf32(e_phoff=4096)[:100], "bounds"),
            ("oobsg", _elf32(phdrs=[(1, 128, 0x100000, 0x100000, 8192, 8192, 5, 4)])[:-4096], "exceeds"),
            ("noload", _elf32(phdrs=[(4, 128, 0, 0, 4, 4, 4, 4)]), "pt_load"),
            ("memsz", _elf32(phdrs=[(1, 128, 0x100000, 0x100000, 64, 32, 5, 4)]), "p_filesz"),
        ):
            p = d / f"{nm}.elf"; p.write_bytes(blob)
            _fw_err(lambda p=p: validate_arm_elf(p), "firmware", sub)

        dyn_i = d / "di.elf"; dyn_i.write_bytes(_elf32(e_entry=0x10000, phdrs=[(1, 256, 0x10000, 0x10000, 16, 16, 5, 4), (3, 256, 0x10000, 0x10000, 8, 8, 4, 1)]))
        validate_arm_elf(dyn_i, require_static=False)
        _fw_err(lambda: validate_arm_elf(dyn_i, require_static=True), "linux-app", "pt_interp")
        dyn_s = d / "ds.elf"; dyn_s.write_bytes(_elf32(e_entry=0x10000, phdrs=[(1, 256, 0x10000, 0x10000, 16, 16, 5, 4), (2, 256, 0x10000, 0x10000, 8, 8, 6, 4)]))
        _fw_err(lambda: validate_arm_elf(dyn_s, require_static=True), "linux-app", "pt_dynamic")

        for nm, blob, sub in (
            ("eoob", _elf32(e_entry=0x200000), "e_entry"),
            ("noexec", _elf32(e_entry=0x100000, phdrs=[(1, 128, 0x100000, 0x100000, 64, 64, 4, 4)]), "pf_x"),
            ("misal", _elf32(e_entry=0x100002), "e_entry"),
        ):
            p = d / f"{nm}.elf"; p.write_bytes(blob)
            _fw_err(lambda p=p: validate_arm_elf(p, require_static=False), "firmware-elf", sub)
            _fw_err(lambda p=p: validate_arm_elf(p, require_static=True), "linux-app", sub)

        te = d / "te.elf"; te.write_bytes(_elf32(e_entry=0x10003D, phdrs=[(1, 128, 0x100000, 0x100000, 62, 62, 5, 4)]))
        validate_arm_elf(te, require_static=False)
        ae = d / "ae.elf"; ae.write_bytes(_elf32(e_entry=0x10003C, phdrs=[(1, 128, 0x100000, 0x100000, 62, 62, 5, 4)]))
        _fw_err(lambda: validate_arm_elf(ae, require_static=False), "firmware-elf", "e_entry")
        ov = d / "ov.elf"; ov.write_bytes(_elf32(e_phentsize=36))
        validate_arm_elf(ov, require_static=False)
        _fw_err(lambda: validate_arm_elf(ov, require_static=True), "linux-app", "e_phentsize")

        # Bare firmware validation, caching, cancellation
        bad_ext = d / "readme.txt"; bad_ext.write_text("hi"); emp = d / "empty"; emp.mkdir()
        broken_c = d / "broken.c"; broken_c.write_text("int main(void){return undefined_sym;}\n")
        for p in (d / "nope.c", bad_ext, emp):
            _fw_err(lambda p=p: prepare_bare_firmware(p, fb), "firmware")
        ev = threading.Event(); ev.set()
        _fw_err(lambda: prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fb, stop_event=ev), "cancelled")

        has_arm = True
        try: _find_arm_gcc("firmware")
        except UserFirmwareError: has_arm = False
        if has_arm:
            _fw_err(lambda: prepare_bare_firmware(broken_c, fb), "firmware")
            r1 = prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fb)
            require(not r1.cache_hit and r1.source_kind == "c" and r1.elf_path.is_file()
                    and sorted(p.name for p in r1.manifest_path.parent.iterdir()) == sorted([r1.elf_path.name, "manifest.json"]))
            validate_arm_elf(r1.elf_path, require_static=False)
            require(prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fb).cache_hit
                    and not prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", fb, rebuild=True).cache_hit)
            er = prepare_bare_firmware(r1.elf_path, fb)
            require(not er.cache_hit and er.source_kind == "elf" and prepare_bare_firmware(r1.elf_path, fb).cache_hit)
            fd = d / "dir_fw"; fd.mkdir()
            (fd / "link.ld").write_text((ROOT / "firmware/template/link.ld").read_text())
            (fd / "app.c").write_text('#include "vzlab_bare.h"\nint main(void){vzlab_pl_init();vzlab_set_leds(0x33);return 0;}\n')
            require(prepare_bare_firmware(fd, fb).source_kind == "directory")
            nf = d / "nested_fw"; (nf / "arch").mkdir(parents=True)
            (nf / "arch/entry.S").write_text('.syntax unified\n.cpu cortex-a9\n.arm\n.section .vectors,"ax"\n.global _start\n_start:\n ldr sp,=__stack_top\n bl main\n1: wfi\n b 1b\n')
            (nf / "main.c").write_text("int main(void){return 0;}\n")
            require(prepare_bare_firmware(nf, fb).source_kind == "directory")
            in_b = fb / "examples/demo"; in_b.mkdir(parents=True)
            (in_b / "app.c").write_text('#include "vzlab_bare.h"\nint main(void){vzlab_pl_init();return 0;}\n')
            require(prepare_bare_firmware(in_b, fb).source_kind == "directory")
            boot_elf = prepare_linux_custom_pl_boot(fb); validate_arm_elf(boot_elf, require_static=False)

        # Linux app validation & arm-mode RTL validation
        cb = d / "bad,build"; cb.mkdir(); da = d / "da.c"; da.write_text("int main(void){return 0;}\n")
        _fw_err(lambda: prepare_linux_app(da, cb), "linux-path")
        _fw_err(lambda: prepare_linux_app(dyn_i, fb), "linux-app", "pt_interp")
        _fw_err(lambda: prepare_linux_app(bad_ext, fb), "linux-app")
        if (ROOT / ".deps/phase2b/receipt.json").is_file():
            _fw_err(lambda: prepare_linux_app(broken_c, fb), "linux-app")

        rtl_ok = d / "custom_axil.v"; rtl_ok.write_text(CUSTOM_AXIL_VERILOG)
        xdc = d / "dummy.xdc"; xdc.write_text("set_property PACKAGE_PIN Y9 [get_ports clk]\n")
        _rtl_err(lambda: build_user_rtl(rtl_ok, fb, xdc_path=xdc, mode="arm"), "arm-ports")
        for nm, src in (
            ("missing.v", "module bad_axil(input wire clk, input wire reset_n, output wire awready); assign awready=0; endmodule\n"),
            ("ww.v", MINIMAL_AXIL.replace("input wire [31:0] awaddr,", "input wire [15:0] awaddr,")),
            ("wd.v", MINIMAL_AXIL.replace("output wire awready,", "input wire awready,").replace("assign awready=1'b1;", "")),
            ("cvga.v", MINIMAL_AXIL.replace("output wire [7:0] leds);", "output wire [7:0] leds, output wire vga_hs, output wire vga_hsync);").replace("endmodule", "assign vga_hs=0; assign vga_hsync=0; endmodule")),
            ("wvga.v", MINIMAL_AXIL.replace("output wire [7:0] leds);", "output wire [7:0] leds, output wire [4:0] vga_r);").replace("endmodule", "assign vga_r=0; endmodule")),
        ):
            p = d / nm; p.write_text(src)
            _rtl_err(lambda p=p: build_user_rtl(p, fb, mode="arm"), "arm-ports")

        iv = d / "iv.v"; iv.write_text(MINIMAL_AXIL.replace("output wire [7:0] leds);", "output wire [7:0] leds, input wire [3:0] vga_r, input wire vga_hs);"))
        ivr = build_user_rtl(iv, fb, mode="arm"); require(ivr.mode == "arm" and not ivr.has_vga)
        ma = d / "minimal_axil.v"; ma.write_text(MINIMAL_AXIL)
        mr = build_user_rtl(ma, fb, mode="arm"); require(not mr.cache_hit and build_user_rtl(ma, fb, mode="arm").cache_hit)
        nm_out = subprocess.run(["nm", "-D", "--defined-only", str(mr.so_path)], capture_output=True, text=True, check=True)
        require([ln.split()[-1] for ln in nm_out.stdout.splitlines() if ln.strip()] == ["vzlab_arm_model_entry_v1"])

        # CLI validation, _asm_defines_start, list receipt fallback, ccache skip
        for argv, msg in (
            (["--build", str(fb), "--profile", "linux", "--firmware", str(broken_c)], "--firmware requires --profile bare"),
            (["--build", str(fb), "--profile", "bare", "--linux-app", str(da)], "--linux-app requires --profile linux"),
            (["--build", str(fb), "--profile", "bare", "--firmware", str(broken_c), "--linux-app", str(da)], "--firmware cannot be combined with --linux-app"),
            (["--build", str(fb), "--profile", "bare", "--rtl", str(rtl_ok), "--xdc", str(xdc)], "--xdc is only supported with --profile pl"),
            (["--build", str(fb), "--profile", "dma", "--rtl", str(rtl_ok)], "--rtl or --xpr is supported only for --profile pl, bare, or linux"),
            (["--build", str(fb), "--profile", "bare", "--rebuild"], "--rebuild requires --rtl, --firmware, or --linux-app"),
            (["doctor", "--build", str(fb), "--profile", "bare", "--firmware", str(broken_c)], "--rtl, --firmware, and --linux-app cannot be used with doctor"),
        ):
            r = subprocess.run([sys.executable, str(ROOT / "scripts/lab.py"), *argv], capture_output=True, text=True, timeout=15)
            require(r.returncode == 2 and msg in r.stderr, (argv, r.returncode, r.stderr))

        require(_asm_defines_start(b".global _start; _start:\n b .\n") and _asm_defines_start(b"reset: _start:\n b .\n")
                and not _asm_defines_start(b'@ _start:\n/* _start: */\n.asciz "_start:"\n'))
        lr = d / "lr.json"; lr.write_text("[]"); orig_r = user_firmware_mod.PHASE2B_RECEIPT; user_firmware_mod.PHASE2B_RECEIPT = lr
        try:
            try: _find_musl_gcc("linux-app")
            except UserFirmwareError: pass
        finally:
            user_firmware_mod.PHASE2B_RECEIPT = orig_r

        bw, br = d / "bw", d / "br"; bw.mkdir(); br.mkdir()
        fc = bw / "ccache"; fc.write_text("#!/bin/sh\nexit 1\n"); fc.chmod(0o755); (bw / "dummy-tool").symlink_to(fc)
        rt = br / "dummy-tool"; rt.write_text("#!/bin/sh\nexit 0\n"); rt.chmod(0o755)
        op = os.environ.get("PATH", ""); os.environ["PATH"] = f"{bw}{os.pathsep}{br}{os.pathsep}{op}"
        try: require(_find_tool(("dummy-tool",), "tool", "dummy-tool") == rt.resolve())
        finally: os.environ["PATH"] = op
    print("PASS validate-errors")


def _wait_leds(sess: LabLaunchSession, bits: int, desc: str) -> None:
    wait_for(lambda: bool(re.search(rf"^signal=18 bits={bits}\b", sess.ctl("status"), re.M)), timeout=15.0, desc=desc)


def case_bare_c_and_elf(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-bare-fw-") as td:
        d = Path(td); fw_c = d / "bare_test.c"
        fw_c.write_text('#include "vzlab_bare.h"\nint main(void){vzlab_uart_init();vzlab_pl_init();vzlab_set_leds(0x5Au);'
                        'vzlab_puts("VZLAB PASS BARE-C-FW\\n");for(;;){vzlab_set_leds((uint8_t)(vzlab_get_switches()^vzlab_get_buttons()^0x5Au));__asm__ volatile("nop");}}\n')
        out1 = d / "run-c"
        with LabLaunchSession(build_dir, out1, ["--profile", "bare", "--firmware", str(fw_c)]) as sess:
            sess.wait_active(45.0); sess.wait_pass(45.0)
            sess.ctl("inputs", "0x3C", "0x05"); _wait_leds(sess, 99, "signal=18 bits=99")
        m1 = read_json(out1 / "session.json"); u1, _ = read_capture_logs(out1)
        require(m1["cleanup"]["complete"] and m1["guest_verdict"] == "PASS" and m1["user_firmware"]["source_kind"] == "c" and "VZLAB PASS BARE-C-FW" in u1)

        compiled = prepare_bare_firmware(ROOT / "firmware/template/example_blink.c", build_dir)
        out2 = d / "run-elf"
        r = subprocess.run([sys.executable, str(ROOT / "scripts/lab.py"), "--build", str(build_dir), "--profile", "bare",
                            "--headless", "--capture", "--firmware", str(compiled.elf_path), "--duration", "3", "--output", str(out2)],
                           capture_output=True, text=True, timeout=60)
        m2 = read_json(out2 / "session.json"); u2, _ = read_capture_logs(out2)
        require(r.returncode == 0 and m2["exit_code"] == 0 and m2["cleanup"]["complete"]
                and m2["user_firmware"]["source_kind"] == "elf" and "VZLAB BARE EXAMPLE BLINK READY" in u2)
    print("PASS bare-c-and-elf")


def case_bare_custom_rtl(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-bare-rtl-") as td:
        d = Path(td); rtl = d / "custom_axil.v"; rtl.write_text(CUSTOM_AXIL_VERILOG); fw = d / "custom_fw.c"
        fw.write_text(
            '#include "vzlab_bare.h"\nint main(void){vzlab_uart_init();vzlab_pl_init();\n'
            'if(vzlab_pl_read(0)!=0xCAFEBABEu){vzlab_puts("VZLAB FAIL MAGIC\\n");for(;;)__asm__ volatile("wfi");}\n'
            'vzlab_pl_write(4,0x12345678u);if(vzlab_pl_read(4)!=0x12345678u){vzlab_puts("VZLAB FAIL SCR\\n");for(;;)__asm__ volatile("wfi");}\n'
            'vzlab_pl_write(8,0xA5u);vzlab_puts("VZLAB PASS BARE-CUSTOM-RTL\\n");uint32_t last=0;\n'
            'for(;;){uint32_t v=vzlab_pl_read(0xCu);if(v!=last){vzlab_pl_write(8,(uint8_t)((v&0xFF)^((v>>8)&0x1F)));last=v;}__asm__ volatile("nop");}}\n')
        out = d / "run-custom"
        with LabLaunchSession(build_dir, out, ["--profile", "bare", "--rtl", str(rtl), "--firmware", str(fw)]) as sess:
            sess.wait_active(60.0); sess.wait_pass(45.0)
            _wait_leds(sess, 165, "0xA5"); sess.ctl("inputs", "0x2A", "0x03"); _wait_leds(sess, 41, "0x29")
        m = read_json(out / "session.json"); u, b = read_capture_logs(out)
        require(m["cleanup"]["complete"] and m["guest_verdict"] == "PASS" and m["user_rtl"]["mode"] == "arm"
                and "VZLAB PASS BARE-CUSTOM-RTL" in u and "addr=43c00000 data=cafebabe" in b and "addr=43c00004 data=12345678" in b)
    print("PASS bare-custom-rtl")


def case_linux_app_c(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-linux-app-") as td:
        d = Path(td); app = d / "linux_user_app.c"
        app.write_text(
            '#define _POSIX_C_SOURCE 200809L\n#include <fcntl.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <sys/mman.h>\n#include <unistd.h>\n'
            'int main(void){setvbuf(stdout,NULL,_IONBF,0);int fd=open("/dev/uio0",O_RDWR|O_CLOEXEC);if(fd<0)return 1;\n'
            'volatile uint32_t *r=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(r==MAP_FAILED||r[0]!=0x565A4C32u)return 2;\n'
            'r[2]=0x5Cu;__asm__ volatile("dsb sy":::"memory");if((r[2]&0xFFu)!=0x5Cu)return 4;\n'
            'printf("VZLAB PASS LINUX-UIO user_app_c=0x%08x\\n",r[0]);close(fd);return 42;}\n')
        out = d / "run-linux-app"
        with LabLaunchSession(build_dir, out, ["--profile", "linux", "--linux-app", str(app)]) as sess:
            sess.wait_active(45.0); sess.wait_pass(180.0); _wait_leds(sess, 92, "0x5C")
            wait_for(lambda: "[vzlab] /user_app exited status=42" in read_capture_logs(out)[0], timeout=15.0, desc="exit=42")
        m = read_json(out / "session.json"); u, _ = read_capture_logs(out)
        require(m["cleanup"]["complete"] and m["guest_verdict"] == "PASS" and m["user_linux_app"]["app_kind"] == "c"
                and "[vzlab] launching /user_app" in u and "[vzlab] /user_app exited status=42" in u and "Kernel panic" not in u)
    print("PASS linux-app-c")


def case_linux_app_custom_rtl(build_dir: Path) -> None:
    with tempfile.TemporaryDirectory(prefix="vzlab-linux-rtl-") as td:
        d = Path(td); rtl = d / "custom_axil.v"; rtl.write_text(CUSTOM_AXIL_VERILOG); app = d / "custom_linux_app.c"
        app.write_text(
            '#define _POSIX_C_SOURCE 200809L\n#include <fcntl.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <sys/mman.h>\n#include <time.h>\n#include <unistd.h>\n'
            'int main(void){setvbuf(stdout,NULL,_IONBF,0);int fd=open("/dev/uio0",O_RDWR|O_CLOEXEC);if(fd<0)return 1;\n'
            'volatile uint32_t *r=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(r==MAP_FAILED||r[0]!=0xCAFEBABEu)return 2;\n'
            'r[1]=0x13572468u;__asm__ volatile("dsb sy":::"memory");if(r[1]!=0x13572468u)return 4;\n'
            'r[2]=0x6Bu;__asm__ volatile("dsb sy":::"memory");printf("VZLAB PASS LINUX-UIO custom_rtl=0x%08x\\n",r[0]);\n'
            'uint32_t last=0;for(;;){uint32_t v=r[3];if(v!=last){r[2]=(uint8_t)((v&0xFF)^((v>>8)&0x1F));__asm__ volatile("dsb sy":::"memory");last=v;}'
            'struct timespec ts={0,100000};nanosleep(&ts,NULL);}}\n')
        out = d / "run-linux-custom-rtl"
        with LabLaunchSession(build_dir, out, ["--profile", "linux", "--rtl", str(rtl), "--linux-app", str(app)]) as sess:
            sess.wait_active(60.0); sess.wait_pass(180.0)
            _wait_leds(sess, 107, "0x6B"); sess.ctl("inputs", "0x4E", "0x05"); _wait_leds(sess, 75, "0x4B")
        m = read_json(out / "session.json"); u, b = read_capture_logs(out)
        require(m["cleanup"]["complete"] and m["guest_verdict"] == "PASS" and m["user_rtl"]["mode"] == "arm"
                and m["user_linux_app"]["boot_elf_path"] is not None and "VZLAB LINUX USER-BOOT PL READY" in u
                and "[vzlab] launching /user_app" in u and "VZLAB PASS LINUX-UIO custom_rtl=0xcafebabe" in u
                and "Kernel panic" not in u and "addr=43c00000 data=cafebabe" in b and "addr=43c00004 data=13572468" in b)
    print("PASS linux-app-custom-rtl")


CASES = {
    "validate-errors": lambda _: case_validate_errors(),
    "bare-c-and-elf": case_bare_c_and_elf,
    "bare-custom-rtl": case_bare_custom_rtl,
    "linux-app-c": case_linux_app_c,
    "linux-app-custom-rtl": case_linux_app_custom_rtl,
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
