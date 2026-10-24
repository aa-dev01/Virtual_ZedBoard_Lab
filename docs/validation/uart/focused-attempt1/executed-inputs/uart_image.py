#!/usr/bin/env python3
"""Build the bounded real UART fixtures with the existing pinned toolchains; no fetch."""
import argparse,gzip,json,subprocess,hashlib
from pathlib import Path
from linux_image import cpio
ROOT=Path(__file__).resolve().parents[1]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);a=p.parse_args();out=a.output.resolve();out.mkdir(parents=True,exist_ok=True);commands=[]
 def run(cmd):cmd=list(map(str,cmd));commands.append(cmd);subprocess.run(cmd,check=True,cwd=ROOT)
 deps=json.loads((ROOT/'.deps/phase2b/receipt.json').read_text());cc=deps['compiler']
 command=[cc,'-std=c11','-static','-Os','-g','-mcpu=cortex-a9','-mfpu=neon','-Wall','-Wextra','-Werror','-ffile-prefix-map='+str(ROOT)+'=/vzlab-source','-Wl,--build-id=none',ROOT/'guest/uart/init.c','-o',out/'init']
 run(command)
 run(command[:-2]+['-DVZLAB_UART_CORRUPT_RESPONSE=1','-o',out/'init-corrupt'])
 raw=cpio([('dev',0o040755,b''),('init',0o100755,(out/'init').read_bytes())]);(out/'initramfs.cpio.gz').write_bytes(gzip.compress(raw,mtime=0));end=0x4000000+(out/'initramfs.cpio.gz').stat().st_size
 corrupt=cpio([('dev',0o040755,b''),('init',0o100755,(out/'init-corrupt').read_bytes())]);(out/'initramfs-corrupt.cpio.gz').write_bytes(gzip.compress(corrupt,mtime=0))
 for name,phase in [('single','phase2b'),('smp','phase2d'),('corrupt','phase2b')]:
  dts=(ROOT/'boards/zedboard'/phase/'guest.dts').read_text().replace('linux,initrd-end = <0x04100000>;',f'linux,initrd-end = <0x{end:08x}>;');
  if name=='corrupt':dts=dts.replace(f'linux,initrd-end = <0x{end:08x}>;',f'linux,initrd-end = <0x{0x4000000+(out/"initramfs-corrupt.cpio.gz").stat().st_size:08x}>;')
  (out/(name+'.dts')).write_text(dts)
  run(['dtc','-I','dts','-O','dtb','-o',out/(name+'.dtb'),out/(name+'.dts')])
 run(['arm-none-eabi-gcc','-std=c11','-mcpu=cortex-a9','-marm','-mfloat-abi=soft','-Os','-g','-ffreestanding','-fno-builtin','-nostdlib','-Wall','-Wextra','-Werror','-fdebug-prefix-map='+str(ROOT)+'=/vzlab-source','-I',ROOT/'guest/uart',ROOT/'firmware/phase2a/start.S',ROOT/'firmware/phase3a/uart.c','-T',ROOT/'firmware/phase2a/link.ld','-Wl,--build-id=none','-o',out/'firmware.elf'])
 inputs=[ROOT/'tools/uart_image.py',*sorted((ROOT/'guest/uart').glob('*')),*sorted((ROOT/'firmware/phase3a').glob('*')),ROOT/'firmware/phase2a/start.S',ROOT/'firmware/phase2a/link.ld',ROOT/'tools/linux_image.py',ROOT/'boards/zedboard/phase2b/guest.dts',ROOT/'boards/zedboard/phase2d/guest.dts']
 (out/'receipt.json').write_text(json.dumps(dict(schema=1,commands=commands,source_sha256={str(f.relative_to(ROOT)):sha(f)for f in inputs},dependency_receipt_sha256=sha(ROOT/'.deps/phase2b/receipt.json'),artifacts_sha256={f.name:sha(f)for f in out.iterdir()if f.is_file()and f.name!='receipt.json'}),indent=2)+'\n')
if __name__=='__main__':main()
