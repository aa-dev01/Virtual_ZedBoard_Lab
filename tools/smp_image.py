#!/usr/bin/env python3
"""Build optional two-CPU SMP Linux guest artifacts deterministically; never fetch dependencies."""
import argparse,gzip,hashlib,json,os,struct,subprocess
from pathlib import Path
from arm_registers import generate
from dma_registers import generate as dma_generate
ROOT=Path(__file__).resolve().parents[1];DEPS=ROOT/'.deps/phase2b'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def cpio(entries):
    output=bytearray()
    for ino,(name,mode,data)in enumerate([*entries,('TRAILER!!!',0,b'')],1):
        encoded=name.encode()+b'\0';fields=[ino,mode,0,0,1,0,len(data),0,0,0,0,len(encoded),0]
        output.extend(('070701'+''.join(f'{v:08x}'for v in fields)).encode());output.extend(encoded)
        output.extend(b'\0'*(-len(output)%4));output.extend(data);output.extend(b'\0'*(-len(output)%4))
    return bytes(output)
def main():
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);a=p.parse_args();out=a.output.resolve();out.mkdir(parents=True,exist_ok=True)
    deps=json.loads((DEPS/'receipt.json').read_text());cc=deps['compiler'];generate(out);dma_generate(out)
    commands=[]
    def run(cmd):
        cmd=list(map(str,cmd));commands.append(cmd);subprocess.run(cmd,cwd=ROOT,check=True)
    compile_cmd=[cc,'-static','-Os','-g','-std=c11','-Wall','-Wextra','-Werror','-mcpu=cortex-a9','-mfpu=neon','-ffile-prefix-map='+str(ROOT)+'=/vzlab-source','-Wl,--build-id=none','-DVZLAB_DMA=1','-I',out,'-I',ROOT/'guest/dma',ROOT/'guest/smp/init.c',ROOT/'guest/smp/test.c','-o',out/'init']
    run(compile_cmd)
    raw=cpio([('dev',0o040755,b''),('proc',0o040755,b''),('sys',0o040755,b''),('init',0o100755,(out/'init').read_bytes())]);(out/'initramfs.cpio.gz').write_bytes(gzip.compress(raw,mtime=0))
    run(compile_cmd[:-2]+['-DVZLAB_SMP_CORRUPT_HANDOFF=1','-o',out/'init-corrupt'])
    corrupt=cpio([('dev',0o040755,b''),('proc',0o040755,b''),('sys',0o040755,b''),('init',0o100755,(out/'init-corrupt').read_bytes())]);(out/'initramfs-corrupt.cpio.gz').write_bytes(gzip.compress(corrupt,mtime=0))
    initrd_end=0x04000000+(out/'initramfs.cpio.gz').stat().st_size;assert initrd_end<0x05000000
    for variant in('guest','guest-no-secondary','guest-corrupt'):
        dts=(ROOT/'boards/zedboard/phase2d/guest.dts').read_text().replace('linux,initrd-end = <0x04100000>;',f'linux,initrd-end = <0x{initrd_end:08x}>;')
        if variant=='guest-no-secondary':dts=dts.replace('panic=0','panic=0 maxcpus=1')
        if variant=='guest-corrupt':dts=dts.replace(f'linux,initrd-end = <0x{initrd_end:08x}>;',f'linux,initrd-end = <0x{0x4000000+(out/"initramfs-corrupt.cpio.gz").stat().st_size:08x}>;')
        (out/(variant+'.dts')).write_text(dts);run(['dtc','-I','dts','-O','dtb','-o',out/(variant+'.dtb'),out/(variant+'.dts')])
    run(['dtc','-I','dts','-O','dtb','-o',out/'hardware.dtb',ROOT/'boards/zedboard/phase2d/hardware.dts'])
    run(['arm-none-eabi-gcc','-mcpu=cortex-a9','-marm','-mfloat-abi=soft','-Os','-g','-ffreestanding','-fno-builtin','-nostdlib','-Wall','-Wextra','-Werror','-fdebug-prefix-map='+str(ROOT)+'=/vzlab-source','-I',out,ROOT/'guest/linux/boot.S',ROOT/'guest/linux/boot.c','-T',ROOT/'guest/linux/boot.ld','-Wl,--build-id=none','-o',out/'boot.elf'])
    assert Path(json.loads((ROOT/'.deps/phase2d/receipt.json').read_text())['image']).stat().st_size<0x01000000
    inputs=[ROOT/'linux-dependencies.lock.json',ROOT/'tools/linux_image.py',ROOT/'tools/arm_registers.py',ROOT/'designs/arm/registers.json',*sorted((ROOT/'guest/linux').iterdir()),*sorted((ROOT/'guest/dma').iterdir()),*sorted((ROOT/'guest/smp').iterdir()),*sorted((ROOT/'boards/zedboard/phase2d').iterdir()),ROOT/'tools/smp_image.py',ROOT/'designs/dma/registers.json']
    data=dict(schema=1,commands=commands,kernel_receipt_sha256=sha(DEPS/'receipt.json'),kernel_image_sha256=sha(Path(json.loads((ROOT/'.deps/phase2d/receipt.json').read_text())['image'])),smp_kernel_receipt_sha256=sha(ROOT/'.deps/phase2d/receipt.json'),source_sha256={str(f.relative_to(ROOT)):sha(f)for f in inputs if f.is_file()},artifacts_sha256={f.name:sha(f)for f in out.iterdir()if f.is_file()and f.name!='receipt.json'},ram_layout=dict(image=0x8000,initramfs=0x4000000,dtb=0x6000000,shim=0x7f00000,initrd_end=initrd_end))
    (out/'receipt.json').write_text(json.dumps(data,indent=2)+'\n')
if __name__=='__main__':main()
