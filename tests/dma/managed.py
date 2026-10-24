#!/usr/bin/env python3
"""Actual pinned QEMU managed decode error/reset recovery, fresh firmware fixture."""
import argparse,json,os,subprocess,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);a=p.parse_args();b=a.build.resolve()
 out=(Path(os.environ['VZLAB_DMA_TEST_OUTPUT']) if os.getenv('VZLAB_DMA_TEST_OUTPUT') else b/'dma-production')/'managed'
 if out.exists()and any(out.iterdir()):out.rename(out.with_name(out.name+'.previous-'+str(time.time_ns())))
 out.mkdir(parents=True,exist_ok=True);commands=[];children=[]
 with tempfile.TemporaryDirectory(prefix='vzdm-')as runtime,(out/'qemu.log').open('w')as qlog,(out/'worker.log').open('w')as wlog:
  try:
   cmd=[str(ROOT/'.deps/phase2a/install/qemu/bin/qemu-system-aarch64'),'-M','arm-generic-fdt,linux=off,ignore-mem-tx-failures=off','-smp','1','-m','128M','-hw-dtb',str(b/'dma_generated/hardware-hole.dtb'),'-kernel',str(b/'dma_generated/probe.elf'),'-display','none','-serial',f'file:{out}/uart.log','-monitor','none','-nic','none','-machine-path',runtime,'-sync-quantum','1000','-icount','shift=0,align=off,sleep=off','-global','xilinx-zynq_slcr.vzlab-fixed-fclk=on'];commands.append(cmd)
   q=subprocess.Popen(cmd,stdout=qlog,stderr=qlog);children.append(q);end=time.monotonic()+8;sockets=[]
   while time.monotonic()<end and q.poll()is None:
    sockets=list(Path(runtime).glob('qemu-rport*'))
    if sockets:break
    time.sleep(.01)
   assert sockets,'managed QEMU did not start'
   env={**os.environ,'VZLAB_DMA_MODEL':str(b/'vzlab_dma_native.so')};cmd=[str(b/'vzlab-arm-entry'),str(b/'vzlab_arm_native.so'),str(sockets[0]),str(out/'bus.log')];commands.append(cmd)
   w=subprocess.Popen(cmd,env=env,stdout=wlog,stderr=wlog);children.append(w);end=time.monotonic()+40;uart=''
   while time.monotonic()<end and q.poll()is None and w.poll()is None:
    uart=(out/'uart.log').read_text()if(out/'uart.log').exists()else''
    if 'VZLAB PASS DMA MANAGED ERROR RESET RECOVERY\n'in uart or ('VZLAB FAIL'in uart and uart.endswith('\n')):break
    time.sleep(.01)
   assert 'VZLAB PASS DMA MANAGED ERROR RESET RECOVERY'in uart and 'VZLAB FAIL'not in uart,uart+'\n'+(out/'worker.log').read_text()[-1500:]
   bus=(out/'bus.log').read_text();assert 'addr=7000000 data=0 error=2'in bus,'actual managed decode failure not observed'
   assert bus.count('DMA_RESET_CANCEL')>=1,'reset did not cancel an accepted pending RTL job'
   assert 'addr=7fffffc data=dead4a11 error=0'in bus,'last DDR word not exercised'
   assert bus.count('error=1')==3,'trusted full range rejections missing'
   (out/'results.json').write_text(json.dumps(dict(passed=True,author_execution=True,commands=commands,worker_env={'VZLAB_DMA_MODEL':env['VZLAB_DMA_MODEL']},accepted_job_reset_cancellations=bus.count('DMA_RESET_CANCEL'),uart=uart,negative_hardware='real DDR hole 0x07000000..0x07001000, no mock responses'),indent=2)+'\n');print('PASS actual QEMU managed decode error, final DDR word, reset cancellation and recovery')
  finally:
   for c in reversed(children):
    if c.poll()is None:c.terminate()
   for c in reversed(children):
    try:c.wait(timeout=2)
    except subprocess.TimeoutExpired:c.kill();c.wait()
if __name__=='__main__':main()
