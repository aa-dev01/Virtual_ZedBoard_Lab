#!/usr/bin/env python3
"""Real paired production controls: pipelining and transactional startup failures."""
import argparse,json,os,re,struct,subprocess,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['ordering','startup-rollback'],required=True);p.add_argument('--linux',action='store_true');a=p.parse_args()
    env_name='VZLAB_LINUX_TEST_OUTPUT'if a.linux else'VZLAB_ARM_TEST_OUTPUT'
    b=a.build.resolve();out=(Path(os.environ[env_name])/'controls'/a.case if os.getenv(env_name)else b/('linux-control-tests'if a.linux else'arm-control-tests')/a.case)
    out.mkdir(parents=True,exist_ok=True);commands=[];observations=[]
    with tempfile.TemporaryDirectory(prefix='vzco-')as d,(out/'supervisor.log').open('w')as log:
        d=Path(d);sock=d/'control';base=[str(b/'vzlabctl'),'--socket',str(sock)]
        worker=d/'worker';worker.symlink_to(b/'vzlab-plsim');mode=d/'mode';mode.write_text('normal')
        wrapper=d/'qemu';qemu=ROOT/'.deps/phase2a/install/qemu/bin/qemu-system-aarch64'
        # Only failure injection: execute the real sealed QEMU with its QMP
        # listener omitted. Remote-Port and the real worker still launch/setup.
        wrapper.write_text('#!/usr/bin/python3\nimport json,os,sys\nfrom pathlib import Path\n'
            +f'args=sys.argv[1:]\nmode=Path({str(mode)!r}).read_text()\n'
            +'if mode=="no-qmp":\n i=args.index("-qmp");del args[i:i+2]\n'
            +f'with Path({str(out/"qemu-invocations.jsonl")!r}).open("a") as f: f.write(json.dumps(dict(mode=mode,args=args))+"\\n")\n'
            +f'os.execv({str(qemu)!r},[{str(qemu)!r},*args])\n')
        wrapper.chmod(0o755)
        launch=base+['--linux'if a.linux else'--arm','--worker',str(worker),'--qemu',str(wrapper),'serve'];commands.append(launch)
        supervisor=subprocess.Popen(launch,stdout=log,stderr=log)
        def run(cmd,timeout=10):
            commands.append(list(map(str,cmd)));r=subprocess.run(cmd,capture_output=True,text=True,timeout=timeout)
            with(out/'controls.log').open('a')as f:f.write('$ '+' '.join(map(str,cmd))+'\n'+r.stdout+r.stderr)
            assert r.returncode==0,(r.returncode,r.stdout,r.stderr);return r.stdout
        def children():return Path(f'/proc/{supervisor.pid}/task/{supervisor.pid}/children').read_text().split()
        def current():
            text=run(base+['status']);return {k:int(v)for k,v in re.findall(r'(generation|pid|qemu_pid)=(\d+)',text)}
        def boot_linux():
            run(base+['resume']);deadline=time.monotonic()+180
            while True:
                text=run(base+['status'])
                if 'VZLAB PASS LINUX-UIO'in text:return
                assert 'VZLAB FAIL'not in text and time.monotonic()<deadline,'Linux retry boot failure';time.sleep(.02)
        def live_memfds():
            result=[]
            for fd in Path(f'/proc/{supervisor.pid}/fd').iterdir():
                try:
                    if 'memfd:vzlab-ipc-v3' not in fd.readlink().as_posix():continue
                    held=os.open(fd,os.O_RDONLY);header=struct.unpack('<QIIQQQQQQIIII',os.pread(held,80,0))
                    if header[-1]==1:result.append((header[4],held))
                    else:os.close(held)
                except FileNotFoundError:continue
            return result
        try:
            end=time.monotonic()+8
            while 'worker_started'not in(out/'supervisor.log').read_text():
                assert supervisor.poll()is None,(out/'supervisor.log').read_text();assert time.monotonic()<end,'initial setup deadline';time.sleep(.01)
            if a.linux:boot_linux()
            if a.case=='ordering':
                run([b/'vzlab-arm-controls',sock,'ordering'],timeout=15)
            else:
                baseline_fds=len(list(Path(f'/proc/{supervisor.pid}/fd').iterdir()))
                for failure in ('missing-worker','no-qmp'):
                    for repeat in range(1 if a.linux else 3):
                        old=current();before=(out/'supervisor.log').read_text()
                        if failure=='missing-worker':worker.unlink();expected='cannot spawn simulation worker: 2'
                        else:mode.write_text('no-qmp');expected='QEMU setup socket unavailable:'
                        cmd=[str(b/'vzlab-arm-controls'),str(sock),'restart-fails',expected];commands.append(cmd)
                        # Hold the actual newly created worker memfd during the
                        # post-spawn failure, then check alive==0 after rollback.
                        held={};probe=subprocess.Popen(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
                        try:
                            deadline=time.monotonic()+12
                            while probe.poll()is None:
                                for generation,fd in live_memfds():
                                    if generation!=old['generation']and generation not in held:held[generation]=fd
                                    else:os.close(fd)
                                assert time.monotonic()<deadline,'failure response deadline';time.sleep(.005)
                            text=probe.communicate(timeout=1)[0]
                            with(out/'controls.log').open('a')as f:f.write('$ '+' '.join(cmd)+'\n'+text)
                            assert probe.returncode==0,text
                            # This is checked immediately after the failure
                            # response, before any retry or explicit cleanup.
                            assert children()==[],'failed startup returned with surviving replacement child'
                            state=run([b/'vzlab-arm-controls',sock,'failed-state'])
                            assert 'worker_pid=0 qemu_pid=0'in state,'failed snapshot retained peer identities'
                            delta=(out/'supervisor.log').read_text()[len(before):]
                            qemu_pids=re.findall(r'qemu_started pid=(\d+)',delta);spawned=re.findall(r'worker_spawned pid=(\d+)',delta)
                            assert len(qemu_pids)==1,delta
                            assert (len(spawned)==1)==(failure=='no-qmp'),delta
                            for pid in [old['pid'],old['qemu_pid'],*map(int,qemu_pids),*map(int,spawned)]:
                                assert not Path(f'/proc/{pid}').exists(),('unreaped peer after failed response',pid)
                            for path in re.findall(r'gdb="([^"]+)"',delta):assert not Path(path).parent.exists(),'failed runtime directory retained'
                            if failure=='no-qmp':assert held,'did not observe real post-spawn mapping'
                            for generation,fd in held.items():assert struct.unpack('<Q',os.pread(fd,8,128))[0]==0,('failed mapping still alive',generation)
                            # Remaining client mappings may await their HUP turn;
                            # no role-1 worker mapping may remain in the owner.
                            leftovers=live_memfds()
                            for _,fd in leftovers:os.close(fd)
                            assert not leftovers,'failed worker mapping retained by supervisor'
                            assert len(list(Path(f'/proc/{supervisor.pid}/fd').iterdir()))<=baseline_fds,'descriptor growth after failure'
                            observations.append(dict(failure=failure,repeat=repeat,root_diagnostic=expected,new_qemu_pids=qemu_pids,new_worker_pids=spawned,invalidated_generations=list(held),children_after_response=children()))
                        finally:
                            for fd in held.values():os.close(fd)
                            if probe.poll()is None:probe.kill();probe.wait()
                        if failure=='missing-worker':worker.symlink_to(b/'vzlab-plsim')
                        else:mode.write_text('normal')
                        run(base+['restart']);new=current();assert new['generation']!=old['generation']
                        assert len(children())==2,'retry must own exactly two peers'
                        if a.linux:boot_linux()
                        else:
                            run(base+['resume']);deadline=time.monotonic()+5
                            while True:
                                text=run(base+['status'])
                                if 'VZLAB PASS ARM-RP-AXIL-RTL'in text:break
                                assert 'VZLAB FAIL'not in text and time.monotonic()<deadline,'retry firmware failure';time.sleep(.01)
                        run(base+['pause'])
                assert len(observations)==(2 if a.linux else 6)
            run(base+['stop']);assert supervisor.wait(timeout=3)==0
            for path in re.findall(r'gdb="([^"]+)"',(out/'supervisor.log').read_text()):assert not Path(path).parent.exists(),'runtime directory leaked'
            (out/'results.json').write_text(json.dumps(dict(passed=True,case=a.case,commands=commands,observations=observations),indent=2)+'\n')
            print('PASS real production ARM controls',a.case,'rollback probes',len(observations))
        finally:
            if supervisor.poll()is None:
                supervisor.terminate()
                try:supervisor.wait(timeout=3)
                except subprocess.TimeoutExpired:supervisor.kill();supervisor.wait()
if __name__=='__main__':main()
