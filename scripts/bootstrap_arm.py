#!/usr/bin/env python3
"""Explicit, optional ARM integration bootstrap. Never invoked by CMake."""
import argparse, hashlib, json, shutil, subprocess, tarfile, urllib.request
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
BASE=ROOT/'.deps/phase2a'
def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--jobs',type=int,default=4)
    parser.add_argument('--sources-only',action='store_true');args=parser.parse_args()
    lock=json.loads((ROOT/'arm-dependencies.lock.json').read_text())
    for d in ('downloads','src','logs'): (BASE/d).mkdir(parents=True,exist_ok=True)
    # Always reconstruct and verify patched sources, avoiding acceptance of an
    # edited checkout as the dependency pin. Builds are outside the source tree.
    for name,entry in lock['dependencies'].items():
        archive=BASE/'downloads'/f"{name}-{entry['commit']}.tar.gz"
        if not archive.exists(): urllib.request.urlretrieve(entry['url'],archive)
        if sha(archive)!=entry['sha256']: raise SystemExit(f'Archive hash mismatch: {name}')
        dest=BASE/'src'/name
        if dest.exists(): shutil.rmtree(dest)
        with tarfile.open(archive) as t:
            top=t.getnames()[0].split('/')[0]; t.extractall(BASE/'src',filter='data')
        (BASE/'src'/top).rename(dest)
    for name in ('keycodemapdb','berkeley-softfloat-3','berkeley-testfloat-3'):
        dest=BASE/'src/qemu/subprojects'/name
        shutil.copytree(BASE/'src'/name,dest)
        extra=BASE/'src/qemu/subprojects/packagefiles'/name
        if extra.exists(): shutil.copytree(extra,dest,dirs_exist_ok=True)
    patch_receipts={}
    for p in sorted((ROOT/'patches/phase2a').glob('*.patch')):
        target='qemu' if 'qemu' in p.name else 'libsystemctlm-soc'
        subprocess.run(['patch','-p1','--batch','--forward','-i',str(p)],cwd=BASE/'src'/target,check=True)
        patch_receipts[str(p.relative_to(ROOT))]=sha(p)
    # Keep a second untouched bridge include root for the deliberate defect test.
    archive=BASE/'downloads'/f"libsystemctlm-soc-{lock['dependencies']['libsystemctlm-soc']['commit']}.tar.gz"
    dest=BASE/'upstream/tlm-bridges';dest.mkdir(parents=True,exist_ok=True)
    with tarfile.open(archive) as t:
        member=next(m for m in t.getmembers() if m.name.endswith('/tlm-bridges/tlm2axilite-bridge.h'))
        (dest/'tlm2axilite-bridge.h').write_bytes(t.extractfile(member).read())
    commands=[]
    if not args.sources_only:
        tool=subprocess.check_output(['arm-none-eabi-gcc','-dumpfullversion'],text=True).strip()
        if tool!=lock['toolchain']['arm-none-eabi-gcc']: raise SystemExit('Unsupported firmware compiler: '+tool)
        build=BASE/'build-qemu';build.mkdir(exist_ok=True)
        cmd=[str(BASE/'src/qemu/configure'),f'--prefix={BASE}/install/qemu',*lock['qemu_configure']]
        for label,cmd in [('configure',cmd),('build',['ninja','-j',str(args.jobs),'qemu-system-aarch64'])]:
            commands.append(cmd)
            with (BASE/'logs'/f'qemu-{label}.log').open('w') as log: subprocess.run(cmd,cwd=build,stdout=log,stderr=subprocess.STDOUT,check=True)
        install=BASE/'install/qemu/bin';install.mkdir(parents=True,exist_ok=True)
        shutil.copy2(build/'qemu-system-aarch64',install/'qemu-system-aarch64')
    sources={str(p.relative_to(BASE/'src')):sha(p) for p in (BASE/'src').rglob('*') if p.is_file()}
    receipt=dict(lock_sha256=sha(ROOT/'arm-dependencies.lock.json'),patches=patch_receipts,source_sha256=sources,commands=commands)
    (BASE/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print('Optional ARM dependencies ready; receipt:',BASE/'receipt.json')
if __name__=='__main__': main()
