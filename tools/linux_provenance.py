#!/usr/bin/env python3
"""Bind Linux boot assets and host implementation to compiled identities."""
import argparse,hashlib,json,subprocess
from pathlib import Path
from phase1c_provenance import sources
ROOT=Path(__file__).resolve().parents[1];DEPS=ROOT/'.deps/phase2b'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def inputs(settings):
    d=dict(schema=1,sources=sources(),settings=settings,linux_receipt_sha256=sha(DEPS/'receipt.json'),arm_receipt_sha256=sha(ROOT/'.deps/phase2a/receipt.json'))
    d['id']=hashlib.sha256(json.dumps(d,sort_keys=True).encode()).hexdigest();return d
def main():
    p=argparse.ArgumentParser();p.add_argument('action',choices=['inputs','seal','verify']);p.add_argument('--build',type=Path,required=True);p.add_argument('--setting',action='append',default=[]);a=p.parse_args();b=a.build.resolve();out=b/'linux_receipts';out.mkdir(exist_ok=True)
    if a.action=='inputs':
        d=inputs(a.setting);(out/'inputs.json').write_text(json.dumps(d,indent=2)+'\n');(out/'identity.cpp').write_text('extern "C" { __attribute__((used,visibility("hidden"))) extern const char vzlab_linux_identity[] = "VZLAB_LINUX_ID:'+d['id']+'"; }\n');return
    d=json.loads((out/'inputs.json').read_text());assert d==inputs(d['settings']),'Linux inputs changed; reconfigure/rebuild'
    cache={line.split(':',1)[0]:line.split('=',1)[1]for line in(b/'CMakeCache.txt').read_text().splitlines()if'='in line and':'in line.split('=',1)[0]and not line.startswith('//')}
    assert cache['VZLAB_LINUX']=='ON'and cache['VZLAB_ARM']=='ON','Linux configuration disabled or stale'
    settings=dict(s.split('=',1)for s in d['settings'])
    for name,key in [('build_type','CMAKE_BUILD_TYPE'),('ubsan','VZLAB_UBSAN'),('bench','VZLAB_BENCH')]:assert settings[name]==cache[key],('stale Linux configuration',name)
    guest=json.loads((b/'linux_generated/receipt.json').read_text());assert guest['kernel_receipt_sha256']==sha(DEPS/'receipt.json')
    assert guest['kernel_image_sha256']==sha(DEPS/'install/Image')
    for name,h in guest['source_sha256'].items():assert sha(ROOT/name)==h,('stale guest input',name)
    for name,h in guest['artifacts_sha256'].items():assert sha(b/'linux_generated'/name)==h,('changed guest artifact',name)
    paths=['vzlabctl','vzlab-plsim']+(['vzlab-bench']if'bench=ON'in d['settings']else[])
    for name in paths:assert ('VZLAB_LINUX_ID:'+d['id']).encode()+b'\0'in(b/name).read_bytes(),('stale Linux host',name)
    record=dict(inputs_id=d['id'],host_sha256={n:sha(b/n)for n in paths},guest_receipt=guest,compile_commands=json.loads((b/'compile_commands.json').read_text()))
    if a.action=='seal':(out/'record.json').write_text(json.dumps(record,indent=2)+'\n')
    else:
        assert record==json.loads((out/'record.json').read_text()),'Linux host/artifact seal changed'
        subprocess.run(['python3',ROOT/'scripts/bootstrap_linux.py','--verify-only'],check=True,timeout=90)
        print('PASS Linux source/compiler/host/kernel/initramfs/DT/guest identities')
if __name__=='__main__':main()
