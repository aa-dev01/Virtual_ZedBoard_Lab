#!/usr/bin/env python3
"""Explicit optional Linux kernel/toolchain bootstrap; never downloads from CMake."""
import argparse,hashlib,json,os,shutil,subprocess,tarfile,urllib.request
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];BASE=ROOT/'.deps/phase2b'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def tree(p,build_inputs=False):
    h=hashlib.sha256();count=0
    for f in sorted(p.rglob('*')):
        if not f.is_file():continue
        if build_inputs and f.suffix not in('.h','.a','.o')and'bin'not in f.relative_to(p).parts and'libexec'not in f.relative_to(p).parts:continue
        h.update(str(f.relative_to(p)).encode()+b'\0'+sha(f).encode()+b'\n');count+=1
    return dict(files=count,sha256=h.hexdigest())
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--jobs',type=int,default=4);p.add_argument('--verify-only',action='store_true');p.add_argument('--verify-sources',action='store_true');p.add_argument('--sources-only',action='store_true');a=p.parse_args()
    lock=ROOT/'linux-dependencies.lock.json';data=json.loads(lock.read_text());receipt=BASE/'receipt.json'
    if a.verify_only:
        r=json.loads(receipt.read_text());assert r['lock_sha256']==sha(lock),'Linux lock changed'
        assert r['configuration_sha256']==sha(ROOT/'guest/linux/kernel.config'),'Linux configuration changed; explicit bootstrap required'
        for name,expected in r['artifact_sha256'].items():assert sha(BASE/name)==expected,('Linux artifact changed',name)
        for name,expected in r['compiler_sha256'].items():assert sha(Path(name))==expected,('Linux toolchain changed',name)
        assert tree(BASE/'src/toolchain',True)==r['toolchain_build_inputs'],'Linux toolchain/sysroot build inputs changed'
        if a.verify_sources:
            assert tree(BASE/'src/kernel')==r['kernel_source'],'Linux source tree changed'
            assert tree(BASE/'src/toolchain')==r['toolchain_source'],'Linux toolchain tree changed'
        print('PASS pinned Linux kernel/toolchain/config/artifacts');return
    for d in('downloads','src','logs'): (BASE/d).mkdir(parents=True,exist_ok=True)
    for name in('kernel','toolchain'):
        entry=data[name];archive=BASE/'downloads'/Path(entry['url']).name
        if not archive.exists():urllib.request.urlretrieve(entry['url'],archive)
        assert sha(archive)==entry['sha256'],('archive hash mismatch',name)
        dest=BASE/'src'/name
        # Reconstruct from the verified archive: never bless an edited source
        # checkout or SDK as the pin when explicitly rebuilding dependencies.
        if dest.exists():shutil.rmtree(dest)
        with tarfile.open(archive)as t:
            top=t.getnames()[0].split('/')[0];t.extractall(BASE/'src',filter='data')
        (BASE/'src'/top).rename(dest)
    if a.sources_only:return
    cc=BASE/'src/toolchain/bin/arm-buildroot-linux-musleabihf-gcc';assert cc.is_file()
    prefix=str(cc)[:-3];build=BASE/'build-kernel';build.mkdir(exist_ok=True)
    env={**os.environ,'ARCH':'arm','CROSS_COMPILE':prefix,'KCONFIG_ALLCONFIG':str(ROOT/'guest/linux/kernel.config'),
         'KBUILD_BUILD_TIMESTAMP':'2024-11-18 00:00:00 +0000','KBUILD_BUILD_USER':'vzlab','KBUILD_BUILD_HOST':'reproducible','KBUILD_BUILD_VERSION':'1','SOURCE_DATE_EPOCH':str(data['source_date_epoch'])}
    commands=[]
    for name,cmd in [('configure',['make','-C',str(BASE/'src/kernel'),'O='+str(build),'allnoconfig']),('clean',['make','-C',str(BASE/'src/kernel'),'O='+str(build),'clean']),('build',['make','-C',str(BASE/'src/kernel'),'O='+str(build),'-j'+str(a.jobs),'Image'])]:
        commands.append(cmd)
        with(BASE/'logs'/(name+'.log')).open('w')as f:subprocess.run(cmd,env=env,stdout=f,stderr=subprocess.STDOUT,check=True)
        config=(build/'.config').read_text()
        for flag in('MMU','ARCH_VIRT','AEABI','VFP','UIO','UIO_PDRV_GENIRQ','ARM_GLOBAL_TIMER','SERIAL_XILINX_PS_UART_CONSOLE','BLK_DEV_INITRD','DEVTMPFS','HIGH_RES_TIMERS'):
            assert 'CONFIG_'+flag+'=y\n'in config,('required kernel option unavailable',flag)
        assert 'CONFIG_SMP=y'not in config and 'CONFIG_ARCH_ZYNQ=y'not in config,'unsupported kernel machine profile'
    install=BASE/'install';install.mkdir(exist_ok=True)
    for src,name in [(build/'arch/arm/boot/Image','Image'),(build/'vmlinux','vmlinux'),(build/'.config','kernel.config')]:shutil.copyfile(src,install/name)
    names=[cc,Path(subprocess.check_output([str(cc),'-print-prog-name=cc1'],text=True).strip()),Path(prefix+'as'),Path(prefix+'ld')]
    r=dict(lock_sha256=sha(lock),configuration_sha256=sha(ROOT/'guest/linux/kernel.config'),kernel_source=tree(BASE/'src/kernel'),toolchain_source=tree(BASE/'src/toolchain'),toolchain_build_inputs=tree(BASE/'src/toolchain',True),compiler=str(cc),compiler_sha256={str(f):sha(f.resolve())for f in names},
           compiler_version=subprocess.check_output([str(cc),'--version'],text=True).splitlines()[0],commands=commands,environment={k:v for k,v in env.items()if k.startswith(('KBUILD','KCONFIG','CROSS','ARCH','SOURCE_DATE'))},
           toolchain_readme=(BASE/'src/toolchain/README.txt').read_text(),toolchain_buildroot_config=(BASE/'src/toolchain/buildroot.config').read_text(),
           artifact_sha256={str(f.relative_to(BASE)):sha(f)for f in install.iterdir()if f.is_file()})
    receipt.write_text(json.dumps(r,indent=2)+'\n');print('PASS Linux bootstrap',r['compiler_version'],flush=True)
if __name__=='__main__':main()
