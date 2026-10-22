#!/usr/bin/env python3
"""Bounded real-QEMU/direct-worker entry gate; no mock bus or CPU."""
import argparse,json,os,subprocess,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--output',type=Path);p.add_argument('--case',choices=['good','bad-clock','no-release'],default='good');a=p.parse_args()
    b=a.build.resolve();out=(a.output or (Path(os.environ['VZLAB_ARM_TEST_OUTPUT'])/'boot'/a.case if os.getenv('VZLAB_ARM_TEST_OUTPUT') else b/'arm-boot'/a.case)).resolve();out.mkdir(parents=True,exist_ok=True)
    firmware=b/'arm_generated'/('firmware.elf' if a.case=='good' else f'firmware-{a.case}.elf')
    qemu=ROOT/'.deps/phase2a/install/qemu/bin/qemu-system-aarch64'
    with tempfile.TemporaryDirectory(prefix='vza-') as runtime:
        cmd=[str(qemu),'-M','arm-generic-fdt,linux=off,ignore-mem-tx-failures=off','-smp','1','-m','128M',
             '-hw-dtb',str(b/'arm_generated/hardware.dtb'),'-kernel',str(firmware),'-display','none',
             '-serial',f'file:{out}/uart.log','-monitor','none','-nic','none','-machine-path',runtime,
             '-sync-quantum','1000','-icount','shift=0,align=off,sleep=off','-global','xilinx-zynq_slcr.vzlab-fixed-fclk=on']
        commands=[cmd];children=[]
        with (out/'qemu.log').open('w') as qlog,(out/'worker.log').open('w') as wlog:
            try:
                q=subprocess.Popen(cmd,stdout=qlog,stderr=qlog,env={**os.environ,'VZLAB_IRQ_TRACE':'1'});children.append(q)
                end=time.monotonic()+10;sockets=[]
                while time.monotonic()<end and q.poll() is None:
                    sockets=list(Path(runtime).glob('qemu-rport*'))
                    if sockets:break
                    time.sleep(.01)
                if not sockets:raise RuntimeError('QEMU startup failed: '+(out/'qemu.log').read_text()[-1800:])
                worker=[str(b/'vzlab-arm-entry'),str(b/'vzlab_arm_native.so'),str(sockets[0]),str(out/'bus.log')];commands.append(worker)
                w=subprocess.Popen(worker,stdout=wlog,stderr=wlog);children.append(w)
                end=time.monotonic()+30;uart=''
                while time.monotonic()<end and q.poll() is None and w.poll() is None:
                    uart=(out/'uart.log').read_text() if (out/'uart.log').exists() else ''
                    if 'VZLAB PASS' in uart or 'VZLAB FAIL' in uart:break
                    time.sleep(.01)
                if a.case!='good':
                    qlog.flush();wlog.flush()
                    diagnostic=(out/'qemu.log').read_text();bus=(out/'bus.log').read_text()
                    assert 'VZLAB PASS' not in uart,'negative boot certified successful firmware'
                    if a.case=='bad-clock':assert q.poll() not in (None,0) and 'VZLAB unsupported runtime FCLK/PLL control' in diagnostic
                    else:assert 'VZLAB FAIL ARM exception' in uart and 'addr=43c00000' in bus and 'status=-1' in bus,'held fabric reset did not explicitly fail ID access'
                    (out/'results.json').write_text(json.dumps(dict(passed=True,case=a.case,commands=commands,uart=uart,diagnostic=diagnostic),indent=2)+'\n')
                    print('PASS deliberate unsupported boot',a.case);return
                if 'VZLAB PASS ARM-RP-AXIL-RTL' not in uart or 'VZLAB FAIL' in uart:
                    raise AssertionError('real firmware did not pass: '+uart+'\n'+(out/'worker.log').read_text()[-1500:])
                for mode in range(3):assert f'IRQ mode={mode:08x}' in uart
                bus=(out/'bus.log').read_text();assert 'addr=43c00000 data=565a4c32' in bus
                assert bus.count('level=1')==3,'expected three RTL IRQ assertions'
                receipt=(out/'qemu.log').read_text();assert receipt.count('VZLAB_IRQ_ENTRY ')==3,'expected real CPU IRQ entries'
                result=dict(pass_result=True,commands=commands,uart=uart)
                (out/'results.json').write_text(json.dumps(result,indent=2)+'\n');print(uart,end='')
            finally:
                for c in reversed(children):
                    if c.poll() is None:c.terminate()
                for c in reversed(children):
                    try:c.wait(timeout=2)
                    except subprocess.TimeoutExpired:c.kill();c.wait()
if __name__=='__main__':main()
