#!/usr/bin/env python3
"""Pinned-stack feasibility: real two-CPU QEMU, RP and compiled RTL; no replacement emulator."""
import argparse
import contextlib
import hashlib
import json
import os
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def prepare_explicit_output(path: Path) -> Path:
    out = path.resolve()
    if out.exists() and (not out.is_dir() or any(out.iterdir())):
        out.rename(out.with_name(f"{out.name}.previous-{time.time_ns()}-{os.getpid()}"))
    out.mkdir(parents=True, exist_ok=True)
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--missing-secondary', action='store_true')
    parser.add_argument('--trace', action='store_true')
    args = parser.parse_args()

    build = args.build.resolve()
    env_output = os.getenv('VZLAB_SMP_TEST_OUTPUT', '').strip()
    leaf = 'probe-missing' if args.missing_secondary else 'probe'

    with contextlib.ExitStack() as stack:
        if args.output is not None:
            out = prepare_explicit_output(args.output)
        elif env_output:
            out = prepare_explicit_output(Path(env_output) / leaf)
        else:
            out = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix='vzlab-smp-probe-')))

        commands = []
        children = []

        def run(cmd):
            commands.append(list(map(str, cmd)))
            subprocess.run(cmd, check=True, cwd=ROOT, timeout=30)

        run(['dtc', '-I', 'dts', '-O', 'dtb', '-o', out / 'hardware.dtb', ROOT / 'boards/zedboard/phase2d/hardware.dts'])
        cmd = [
            'arm-none-eabi-gcc', '-mcpu=cortex-a9', '-marm', '-mfloat-abi=soft', '-Os', '-g',
            '-ffreestanding', '-fno-builtin', '-nostdlib', '-Wall', '-Wextra', '-Werror',
            '-Wno-misleading-indentation', '-I', build / 'arm_generated/native',
            ROOT / 'firmware/phase2d/probe.S', ROOT / 'firmware/phase2d/probe.c',
            '-T', ROOT / 'firmware/phase2a/link.ld', '-Wl,--build-id=none',
            '-o', out / 'probe.elf',
        ]
        if args.missing_secondary:
            cmd.insert(1, '-DVZLAB_NO_SECONDARY_START=1')
        run(cmd)

        with tempfile.TemporaryDirectory(prefix='vzsm-') as runtime, \
                (out / 'qemu.log').open('w') as qlog, \
                (out / 'worker.log').open('w') as wlog:
            try:
                cmd = [
                    str(ROOT / '.deps/phase2a/install/qemu/bin/qemu-system-aarch64'),
                    '-M', 'arm-generic-fdt,linux=off,ignore-mem-tx-failures=off',
                    '-smp', '2', '-accel', 'tcg,thread=single', '-m', '128M',
                    '-hw-dtb', str(out / 'hardware.dtb'),
                    '-kernel', str(out / 'probe.elf'),
                    '-display', 'none',
                    '-serial', f'file:{out}/uart.log',
                    '-monitor', 'none', '-nic', 'none',
                    '-machine-path', runtime,
                    '-sync-quantum', '1000',
                    '-icount', 'shift=0,align=off,sleep=off',
                    '-global', 'xilinx-zynq_slcr.vzlab-fixed-fclk=on',
                ]
                if args.trace:
                    cmd += [
                        '-trace', 'enable=gic_*',
                        '-trace', 'enable=arm_psci_call',
                        '-trace', 'enable=hwdtb_node_gpio_connect*',
                        '-d', 'int,guest_errors',
                        '-D', str(out / 'cpu-trace.log'),
                    ]
                commands.append(cmd)
                qemu = subprocess.Popen(cmd, stdout=qlog, stderr=qlog)
                children.append(qemu)
                end = time.monotonic() + 6
                sockets = []
                while time.monotonic() < end and qemu.poll() is None:
                    sockets = list(Path(runtime).glob('qemu-rport*'))
                    if sockets:
                        break
                    time.sleep(0.01)
                assert sockets, (out / 'qemu.log').read_text()

                cmd = [
                    str(build / 'vzlab-arm-entry'),
                    str(build / 'vzlab_arm_native.so'),
                    str(sockets[0]),
                    str(out / 'bus.log'),
                ]
                commands.append(cmd)
                worker = subprocess.Popen(cmd, stdout=wlog, stderr=wlog)
                children.append(worker)
                end = time.monotonic() + 45
                uart = ''
                while time.monotonic() < end and qemu.poll() is None and worker.poll() is None:
                    uart = (out / 'uart.log').read_text() if (out / 'uart.log').exists() else ''
                    if 'VZLAB PASS SMP PROBE' in uart or ('VZLAB FAIL' in uart and uart.endswith('\n')):
                        break
                    time.sleep(0.01)

                if args.missing_secondary:
                    assert 'VZLAB FAIL SMP PROBE secondary_participation\n' in uart, uart
                else:
                    assert 'VZLAB PASS SMP PROBE CPU0 CPU1 PSCI SHARED RTL GIC\n' in uart and 'VZLAB FAIL' not in uart, (
                        uart + '\n' + (out / 'qemu.log').read_text()[-2000:]
                    )

                sources = [
                    ROOT / 'firmware/phase2d/probe.c',
                    ROOT / 'firmware/phase2d/probe.S',
                    ROOT / 'boards/zedboard/phase2d/hardware.dts',
                    out / 'probe.elf',
                    out / 'hardware.dtb',
                    build / 'vzlab-arm-entry',
                    build / 'vzlab_arm_native.so',
                ]
                (out / 'results.json').write_text(
                    json.dumps(
                        dict(
                            passed=True,
                            author_execution=True,
                            missing_secondary=args.missing_secondary,
                            commands=commands,
                            sha256={str(f): hashlib.sha256(f.read_bytes()).hexdigest() for f in sources},
                            uart=uart,
                        ),
                        indent=2,
                    )
                    + '\n'
                )
                print(
                    'PASS pinned two-A9 feasibility',
                    'negative' if args.missing_secondary else 'PSCI/shared/RTL/IRQ both CPUs',
                )
            finally:
                for child in reversed(children):
                    if child.poll() is None:
                        child.terminate()
                for child in reversed(children):
                    try:
                        child.wait(timeout=2)
                    except subprocess.TimeoutExpired:
                        child.kill()
                        child.wait()


if __name__ == '__main__':
    main()
