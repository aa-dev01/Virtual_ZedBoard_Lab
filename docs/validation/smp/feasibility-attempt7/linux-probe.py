import hashlib,json,os,subprocess,tempfile,time
from pathlib import Path
root=Path('/home/abdullah/projects/Virtual_ZedBoard_Lab');b=root/'build/dma-debug';images=root/'build/smp-feasibility';out=root/'docs/validation/smp/feasibility-attempt7/linux';out.mkdir();children=[];cmds=[]
with tempfile.TemporaryDirectory(prefix='vzsl-')as runtime,(out/'qemu.log').open('w')as qlog,(out/'worker.log').open('w')as wlog:
 try:
  image=json.loads((root/'.deps/phase2d/receipt.json').read_text())['image']
  cmd=[str(root/'.deps/phase2a/install/qemu/bin/qemu-system-aarch64'),'-M','arm-generic-fdt,linux=off,ignore-mem-tx-failures=off','-smp','2','-accel','tcg,thread=single','-m','128M','-hw-dtb',str(images/'hardware.dtb'),'-kernel',str(images/'boot.elf'),'-display','none','-serial',f'file:{out}/uart.log','-monitor','none','-nic','none','-machine-path',runtime,'-sync-quantum','1000','-icount','shift=0,align=off,sleep=off','-global','xilinx-zynq_slcr.vzlab-fixed-fclk=on']
  for f,address in [(image,'0x8000'),(images/'initramfs.cpio.gz','0x4000000'),(images/'guest.dtb','0x6000000')]:cmd+=['-device',f'loader,file={f},addr={address},force-raw=on']
  cmds.append(cmd);q=subprocess.Popen(cmd,stdout=qlog,stderr=qlog);children.append(q);end=time.monotonic()+6;sockets=[]
  while time.monotonic()<end and q.poll()is None:
   sockets=list(Path(runtime).glob('qemu-rport*'))
   if sockets:break
   time.sleep(.01)
  assert sockets,(out/'qemu.log').read_text();cmd=[str(b/'vzlab-arm-entry'),str(b/'vzlab_arm_native.so'),str(sockets[0]),str(out/'bus.log')];cmds.append(cmd);w=subprocess.Popen(cmd,env={**os.environ,'VZLAB_DMA_MODEL':str(b/'vzlab_dma_native.so')},stdout=wlog,stderr=wlog);children.append(w);end=time.monotonic()+180;uart=''
  while time.monotonic()<end and q.poll()is None and w.poll()is None:
   uart=(out/'uart.log').read_text()if(out/'uart.log').exists()else''
   if 'VZLAB SMP PASS feasibility'in uart or ('VZLAB FAIL'in uart and uart.endswith('\n')):break
   time.sleep(.02)
  assert 'VZLAB SMP PASS feasibility two online, actual affinity and per-CPU timers\n'in uart and 'VZLAB FAIL'not in uart,uart[-4000:]+'\n'+(out/'worker.log').read_text()[-1000:]
  (out/'results.json').write_text(json.dumps(dict(author_execution=True,passed=True,commands=cmds,uart=uart,artifacts_sha256={str(p):hashlib.sha256(p.read_bytes()).hexdigest()for p in [Path(image),images/'hardware.dtb',images/'guest.dtb',images/'boot.elf',images/'initramfs.cpio.gz']}),indent=2)+'\n');print('PASS actual Linux SMP2 affinity and timers')
 finally:
  for c in reversed(children):
   if c.poll()is None:c.terminate()
  for c in reversed(children):
   try:c.wait(timeout=2)
   except subprocess.TimeoutExpired:c.kill();c.wait()
