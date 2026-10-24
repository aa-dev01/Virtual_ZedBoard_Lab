#!/usr/bin/env python3
"""Production supervisor/worker/QEMU lifecycle and direct GDB halt checks."""
import argparse,json,os,re,signal,subprocess,tempfile,time,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/control'))
from resources import quiescent_fds,no_fd_growth
def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['firmware','lifecycle','gdb'],required=True);a=p.parse_args()
    b=a.build.resolve();out=(Path(os.environ['VZLAB_ARM_TEST_OUTPUT'])/'paired'/a.case if os.getenv('VZLAB_ARM_TEST_OUTPUT') else b/'arm-pair-tests'/a.case);out.mkdir(parents=True,exist_ok=True);commands=[];measurements=[]
    with tempfile.TemporaryDirectory(prefix='vzac-') as d,(out/'supervisor.log').open('w') as log:
        sock=d+'/control';base=[str(b/'vzlabctl'),'--socket',sock]
        launch=[*base,'--arm','--arm-evidence',str(out/'sessions'),'serve'];commands.append(launch)
        supervisor=subprocess.Popen(launch,stdout=log,stderr=log)
        gdb=None;observed_pids=set();runtime_paths=set()
        def control(*args,ok=True):
            cmd=base+list(map(str,args));commands.append(cmd);start=time.monotonic_ns()
            r=subprocess.run(cmd,capture_output=True,text=True,timeout=4);elapsed=(time.monotonic_ns()-start)/1e6
            measurements.append(dict(command=' '.join(map(str,args)),wall_ms=elapsed,returncode=r.returncode))
            with (out/'control.log').open('a')as f:f.write(r.stdout+r.stderr)
            if ok:assert r.returncode==0,(args,r.stdout,r.stderr)
            return r.stdout+r.stderr,r.returncode
        def status():
            text,_=control('status');meta=dict((k,int(v))for k,v in re.findall(r'(generation|time_ps|pid|qemu_pid|state|mode)=(\d+)',text))
            observed_pids.update([meta['pid'],meta['qemu_pid']]);return meta,text
        def wait_ready():
            end=time.monotonic()+8
            while time.monotonic()<end:
                if 'worker_started' in (out/'supervisor.log').read_text():return
                assert supervisor.poll() is None,(out/'supervisor.log').read_text();time.sleep(.01)
            raise AssertionError('paired setup deadline')
        def restart(previous):
            text,_=control('restart');meta,text=status();assert meta['generation']!=previous['generation']
            assert meta['pid']!=previous['pid'] and meta['qemu_pid']!=previous['qemu_pid']
            assert not Path(f"/proc/{previous['pid']}").exists() and not Path(f"/proc/{previous['qemu_pid']}").exists(),'old pair must be reaped before replacement acknowledgement'
            assert 'signal=16 bits=0 ' in text and 'signal=18 bits=0 ' in text,'cold state was replayed'
            return meta
        try:
            wait_ready();meta,text=status();assert meta['mode']==1 and meta['state']==1
            baseline_fds=quiescent_fds(supervisor.pid,sock)
            if a.case=='firmware':
                results=[]
                for run in range(3):
                    control('resume');end=time.monotonic()+10
                    while time.monotonic()<end:
                        meta,text=status()
                        if 'VZLAB PASS ARM-RP-AXIL-RTL' in text:break
                        assert 'VZLAB FAIL' not in text;text='';time.sleep(.01)
                    assert 'VZLAB PASS ARM-RP-AXIL-RTL' in text,'production paired firmware deadline'
                    control('pause');paused,_=status();time.sleep(.02);later,_=status();assert paused['time_ps']==later['time_ps']
                    assert 'T (stopped)' in Path(f"/proc/{meta['qemu_pid']}/status").read_text(),'QEMU stop unconfirmed'
                    results.append(meta)
                    if run<2:meta=restart(meta)
                (out/'runs.json').write_text(json.dumps(results,indent=2)+'\n')
            elif a.case=='lifecycle':
                for n in range(12):
                    control('resume');control('inputs',0xa5,3);control('pause');control('resume');control('pause')
                    paused,text=status();time.sleep(.005);later,_=status();assert paused['time_ps']==later['time_ps']
                    _,rc=control('step',ok=False);assert rc==1,'ARM step must explicitly reject'
                    meta=restart(paused)
                    fds=no_fd_growth(supervisor.pid,sock,baseline_fds)
                    children=Path(f'/proc/{supervisor.pid}/task/{supervisor.pid}/children').read_text().split();assert len(children)==2,children
                # Confirm control service while the real transport peer is stopped,
                # including owner-side pause and a subsequent whole restart.
                control('resume');os.kill(meta['qemu_pid'],signal.SIGSTOP)
                control('pause');paused,_=status();assert paused['state']==1
                meta=restart(meta)
                for peer in ('qemu','worker'):
                    cmd=[str(b/'vzlab-arm-pending'),sock,peer];commands.append(cmd)
                    result=subprocess.run(cmd,capture_output=True,text=True,timeout=6);assert result.returncode==0,result.stdout+result.stderr
                    with(out/'pending.log').open('a')as f:f.write(result.stdout+result.stderr)
                    end=time.monotonic()+3
                    while time.monotonic()<end:
                        text,rc=control('status',ok=False)
                        if 'state=4' in text:break
                        time.sleep(.01)
                    assert 'state=4' in text,'whole platform loss not published'
                    meta=restart(meta)
            else:
                control('resume');time.sleep(.02)
                lines=(out/'supervisor.log').read_text();paths=re.findall(r'gdb="([^"]+)"',lines);assert paths
                gdb_path=paths[-1];runtime_paths.add(str(Path(gdb_path).parent))
                with(out/'gdb.log').open('w')as glog:
                    cmd=['gdb','-q','--nx',str(b/'arm_generated/firmware.elf')];commands.append(cmd)
                    gdb=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=glog,stderr=glog,text=True)
                    gdb.stdin.write(f'set pagination off\nset confirm off\ntarget remote {gdb_path}\ninfo registers pc cpsr\nprintf "VZLAB_GDB_HALTED\\n"\n');gdb.stdin.flush()
                    end=time.monotonic()+5
                    while time.monotonic()<end and 'VZLAB_GDB_HALTED' not in (out/'gdb.log').read_text():time.sleep(.01)
                    assert 'VZLAB_GDB_HALTED' in (out/'gdb.log').read_text(),'real GDB target halt failed'
                    for _ in range(5):
                        control('pause');paused,text=status();time.sleep(.01);later,_=status();assert paused['time_ps']==later['time_ps']
                    meta=restart(meta);assert not Path(gdb_path).exists(),'old GDB socket survived cold restart'
                    gdb.stdin.write('quit\n');gdb.stdin.flush();gdb.wait(timeout=2);gdb=None
            # A normal owner-side shutdown while halted/paused must reap the pair.
            control('shutdown');end=time.monotonic()+3
            while time.monotonic()<end and any(Path(f'/proc/{pid}').exists() for pid in (meta['pid'],meta['qemu_pid'])):time.sleep(.01)
            assert not any(Path(f'/proc/{pid}').exists()for pid in(meta['pid'],meta['qemu_pid'])),'paired shutdown did not reap both'
            control('stop');supervisor.wait(timeout=3)
            for pid in observed_pids:assert not Path(f'/proc/{pid}').exists(),('leaked peer',pid)
            for path in re.findall(r'gdb="([^"]+)"',(out/'supervisor.log').read_text()):assert not Path(path).parent.exists(),'runtime directory leaked'
            (out/'results.json').write_text(json.dumps(dict(case=a.case,commands=commands,measurements=measurements,observed_pids=sorted(observed_pids),passed=True),indent=2)+'\n')
            print('PASS real paired',a.case,'commands',len(measurements),'maximum_ms',max(m['wall_ms']for m in measurements))
        finally:
            if gdb is not None:
                gdb.terminate()
                try:gdb.wait(timeout=1)
                except subprocess.TimeoutExpired:gdb.kill();gdb.wait()
            if supervisor.poll() is None:
                supervisor.terminate()
                try:supervisor.wait(timeout=3)
                except subprocess.TimeoutExpired:supervisor.kill();supervisor.wait()
if __name__=='__main__':main()
