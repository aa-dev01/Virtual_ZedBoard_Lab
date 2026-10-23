#!/usr/bin/env python3
"""Show the new regressions reject the exact reviewed supervisor (fresh controls)."""
import argparse,hashlib,json,os,subprocess,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
REVIEWED='79ee54702abc71ce9d503057a0382a8902e00a32'
def sha(data):return hashlib.sha256(data).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--build',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    b=a.build.resolve();out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
    record=dict(reviewed_head=REVIEWED,current_head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),commands=[],reviewed_sources={},current_fixture_sha256={},status='running')
    for name in ('tests/control/supervisor_failure.cpp','tests/arm/controls.cpp','tests/arm/control.py'):
        record['current_fixture_sha256'][name]=sha((ROOT/name).read_bytes())
    def save():(out/'results.json').write_text(json.dumps(record,indent=2)+'\n')
    def run(cmd,name,expected=None,timeout=90,env=None):
        cmd=list(map(str,cmd));log=out/name
        with log.open('w')as f:
            f.write('$ '+' '.join(cmd)+'\n');f.flush()
            result=subprocess.run(cmd,cwd=ROOT,stdout=f,stderr=subprocess.STDOUT,timeout=timeout,env=env)
        record['commands'].append(dict(command=cmd,returncode=result.returncode,log=name,expected_rejection=expected));save()
        text=log.read_text()
        if expected is None:assert result.returncode==0,text[-4000:]
        else:assert result.returncode!=0 and expected in text,('negative control did not detect specific defect',name,text[-4000:])
    save()
    try:
        with tempfile.TemporaryDirectory(prefix='vz-reviewed-')as tmp:
            tmp=Path(tmp);old=tmp/'reviewed';bin_dir=tmp/'build';bin_dir.mkdir()
            paths=['src/control/supervisor.cpp','src/control/arm_pair.cpp','src/control/arm_pair.hpp','src/control/client.cpp','src/control/client.hpp','src/ipc/transport.cpp','src/ipc/transport.hpp','src/ipc/protocol.hpp','apps/ctl/main.cpp']
            for name in paths:
                data=subprocess.check_output(['git','show',REVIEWED+':'+name],cwd=ROOT);record['reviewed_sources'][name]=sha(data)
                f=old/name;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(data)
            supervisor=old/'src/control/supervisor.cpp';original=supervisor.read_text()
            assert original.count('private:\n    void flush')==1
            supervisor.write_text(original.replace('private:\n    void flush','private:\n    friend struct SupervisorTest; // construction/assertion access only\n    void flush',1))
            record['seam']='Only a friend declaration is added to the reviewed supervisor. Production handlers, effects, flushing and startup cleanup remain unchanged.'
            record['reviewed_supervisor_with_friend_sha256']=sha(supervisor.read_bytes());save()
            compiler='/usr/bin/g++'
            flags=[compiler,'-std=c++20','-O1','-g','-fno-omit-frame-pointer','-pthread','-I'+str(old/'src')]
            support=[old/'src'/x for x in ('control/arm_pair.cpp','control/client.cpp','ipc/transport.cpp')]
            asan=tmp/'reviewed-r1-asan'
            run([*flags,'-fsanitize=address',ROOT/'tests/control/supervisor_failure.cpp',*support,'-o',asan],'compile-r1-asan.log')
            for mode in ('pause','resume'):
                run([asan,mode],f'reviewed-r1-{mode}.log',expected='AddressSanitizer: heap-use-after-free',env={**os.environ,'ASAN_OPTIONS':'detect_leaks=1:abort_on_error=1:disable_coredump=1','VZLAB_CONTROL_TEST_ROOT':str(tmp)})
            defines={
                'VZLAB_ARM_ENABLED':'1','VZLAB_WORKER':'"'+str(b/'vzlab-plsim')+'"','VZLAB_WORKER_MODEL':'"'+str(b/'vzlab_bench_native.so')+'"',
                'VZLAB_ARM_MODEL':'"'+str(b/'vzlab_arm_native.so')+'"','VZLAB_QEMU':'"'+str(ROOT/'.deps/phase2a/install/qemu/bin/qemu-system-aarch64')+'"',
                'VZLAB_ARM_FIRMWARE':'"'+str(b/'arm_generated/firmware.elf')+'"','VZLAB_ARM_HARDWARE':'"'+str(b/'arm_generated/hardware.dtb')+'"'}
            run([*flags,*['-D'+k+'='+v for k,v in defines.items()],old/'apps/ctl/main.cpp',supervisor,*support,'-o',bin_dir/'vzlabctl'],'compile-reviewed-controller.log')
            for name in ('vzlab-plsim','vzlab-arm-controls','arm_generated'):(bin_dir/name).symlink_to(b/name)
            for case,expected in [('ordering','ASSERT overlapping transition rejected before effects'),('startup-rollback','failed startup returned with surviving replacement child')]:
                env={**os.environ,'VZLAB_ARM_TEST_OUTPUT':str(out/'reviewed')}
                run(['python3',ROOT/'tests/arm/control.py','--build',bin_dir,'--case',case],f'reviewed-{case}.log',expected=expected,env=env,timeout=30)
        record['status']='passed-specific-defects-detected';save();print('PASS exact reviewed negative controls: R1 pause/resume ASan UAF, R2 ordering, R3 partial-start leak')
    except BaseException as e:
        record['status']='failed';record['failure']=str(e);save();raise
if __name__=='__main__':main()
