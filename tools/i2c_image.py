#!/usr/bin/env python3
"""Pinned existing musl SDK, deterministic initramfs and separate guest DTs."""
import argparse,gzip,hashlib,json,subprocess
from pathlib import Path
from linux_image import cpio
from i2c_registers import generate
from arm_registers import generate as arm_generate
ROOT=Path(__file__).resolve().parents[1]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);a=p.parse_args();out=a.output.resolve();generate(out);arm_generate(out);commands=[]
 def run(cmd):cmd=list(map(str,cmd));commands.append(cmd);subprocess.run(cmd,check=True,cwd=ROOT)
 deps=json.loads((ROOT/'.deps/phase2b/receipt.json').read_text())
 run([deps['compiler'],'-std=c11','-static','-Os','-g','-mcpu=cortex-a9','-mfpu=neon','-Wall','-Wextra','-Werror','-ffile-prefix-map='+str(ROOT)+'=/vzlab-source','-Wl,--build-id=none','-I',out,ROOT/'guest/i2c/init.c','-o',out/'init'])
 raw=cpio([('dev',0o040755,b''),('init',0o100755,(out/'init').read_bytes())]);(out/'initramfs.cpio.gz').write_bytes(gzip.compress(raw,mtime=0));end=0x4000000+(out/'initramfs.cpio.gz').stat().st_size
 for name,phase in [('single','phase2b'),('smp','phase2d')]:
  dts=(ROOT/'boards/zedboard'/phase/'guest.dts').read_text().replace('linux,initrd-end = <0x04100000>;',f'linux,initrd-end = <0x{end:08x}>;')
  dts=dts.replace('    lab@43c00000', '    i2c@43c30000 { compatible = "vzlab,lab-axil"; linux,uio-name = "vzlab-i2c"; reg = <0x43c30000 0x1000>; };\n    lab@43c00000')
  (out/(name+'.dts')).write_text(dts);run(['dtc','-I','dts','-O','dtb','-o',out/(name+'.dtb'),out/(name+'.dts')])
 inputs=[ROOT/'tools/arm_registers.py',ROOT/'designs/arm/registers.json',ROOT/'tools/i2c_image.py',ROOT/'guest/i2c/init.c',ROOT/'tools/i2c_registers.py',ROOT/'designs/i2c/registers.json',ROOT/'tools/linux_image.py',ROOT/'boards/zedboard/phase2b/guest.dts',ROOT/'boards/zedboard/phase2d/guest.dts']
 (out/'receipt.json').write_text(json.dumps(dict(commands=commands,source_sha256={str(f.relative_to(ROOT)):sha(f)for f in inputs},dependency_receipt_sha256=sha(ROOT/'.deps/phase2b/receipt.json'),artifacts_sha256={f.name:sha(f)for f in out.iterdir()if f.is_file()and f.name!='receipt.json'}),indent=2)+'\n')
if __name__=='__main__':main()
