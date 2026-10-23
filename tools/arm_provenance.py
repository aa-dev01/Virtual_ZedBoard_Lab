#!/usr/bin/env python3
"""Bind the optional coupled platform to source, patched dependencies and artifacts."""
import argparse,hashlib,json,subprocess
from pathlib import Path
from phase1c_provenance import sources
ROOT=Path(__file__).resolve().parents[1]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def identity(data):return hashlib.sha256(json.dumps(data,sort_keys=True,separators=(',',':')).encode()).hexdigest()
def inputs(build,settings):
    receipt=ROOT/'.deps/phase2a/receipt.json'
    generated={}
    for name in ('native','broken'):
        for p in (build/'arm_generated'/name).rglob('*'):
            if p.is_file()and 'work'not in p.relative_to(build/'arm_generated'/name).parts:generated[str(p.relative_to(build))]=sha(p)
        for p in (build/f'CMakeFiles/vzlab_arm_{name}.dir/Vlab_axil.dir').glob('*'):
            if p.suffix in('.cpp','.h')or p.name=='verilator_args.txt':generated[str(p.relative_to(build))]=sha(p)
    data=dict(source_sha256=sources(),dependency_receipt_sha256=sha(receipt),dependency_lock=json.loads((ROOT/'arm-dependencies.lock.json').read_text()),
              generated_sha256=generated,settings=settings)
    data['id']=identity(data);return data
def artifacts(build,bench):
    paths=[build/n for n in ('vzlab-plsim','vzlabctl','vzlab_arm_native.so','vzlab_arm_broken.so','vzlab-arm-entry')]
    if bench:paths.append(build/'vzlab-bench')
    paths+=[build/'arm_generated'/n for n in ('firmware.elf','firmware-bad-clock.elf','firmware-no-release.elf','hardware.dtb')]
    return {str(p.relative_to(build)):sha(p)for p in paths}
def main():
    p=argparse.ArgumentParser();p.add_argument('action',choices=['inputs','seal','verify']);p.add_argument('--build',type=Path,required=True);p.add_argument('--setting',action='append',default=[]);a=p.parse_args();b=a.build.resolve();out=b/'arm_receipts';out.mkdir(exist_ok=True)
    if a.action=='inputs':
        data=inputs(b,a.setting);(out/'inputs.json').write_text(json.dumps(data,indent=2)+'\n')
        (out/'identity.cpp').write_text('extern "C" { __attribute__((used,visibility("hidden"))) extern const char vzlab_phase2a_identity[] = "VZLAB_PHASE2A_ID:'+data['id']+'"; }\n');return
    data=json.loads((out/'inputs.json').read_text());assert data==inputs(b,data['settings']),'ARM source/dependency/generated inputs changed; reconfigure/rebuild'
    current=artifacts(b,'bench=ON' in data['settings'])
    for name in ('vzlab-plsim','vzlabctl','vzlab_arm_native.so','vzlab_arm_broken.so','vzlab-arm-entry')+ (('vzlab-bench',)if 'vzlab-bench'in current else ()):
        assert ('VZLAB_PHASE2A_ID:'+data['id']).encode()+b'\0'in(b/name).read_bytes(),('stale coupled artifact',name)
    record=dict(inputs_id=data['id'],artifacts_sha256=current,compile_commands=json.loads((b/'compile_commands.json').read_text()),
                dependency_receipt_sha256=data['dependency_receipt_sha256'])
    if a.action=='seal':(out/'record.json').write_text(json.dumps(record,indent=2)+'\n')
    else:
        assert record==json.loads((out/'record.json').read_text()),'coupled artifact/compiler inventory changed'
        subprocess.run(['python3',str(ROOT/'scripts/bootstrap_arm.py'),'--verify-only'],check=True,timeout=30)
        print('PASS coupled source, firmware, hardware DTB, model, compiler and dependency identities')
if __name__=='__main__':main()
