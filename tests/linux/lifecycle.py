#!/usr/bin/env python3
"""Linux peer loss/restart and real direct GDB halt, without an RSP proxy."""
import argparse,json,os,re,signal,subprocess,time,sys
from pathlib import Path
from session import Session,ROOT
from debugger import GdbHalt
sys.path.insert(0,str(ROOT/'tests/control'))
from resources import quiescent_fds,no_fd_growth
def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['lifecycle','gdb'],required=True);a=p.parse_args();b=a.build.resolve()
    out=(Path(os.environ['VZLAB_LINUX_TEST_OUTPUT'])/a.case if os.getenv('VZLAB_LINUX_TEST_OUTPUT')else b/'linux-tests'/a.case);boots=[];observed=set();gdb=None
    with Session(b,out)as s:
        def current():
            m,values,text=s.status();observed.update([m['pid'],m['qemu_pid']]);return m,values
        def restart(old):
            s.control('restart');new,values=current();assert new['generation']!=old['generation']and new['pid']!=old['pid']and new['qemu_pid']!=old['qemu_pid']
            for pid in(old['pid'],old['qemu_pid']):assert not Path(f'/proc/{pid}').exists(),'old peer not reaped before restart response'
            assert values[16]==values[17]==values[18]==0,'pending inputs replayed into cold guest'
            boots.append(s.boot());return current()[0]
        try:
            boots.append(s.boot());meta,_=current();fd_baseline=quiescent_fds(s.process.pid,s.socket)
            if a.case=='lifecycle':
                for n in range(2):
                    s.control('inputs',123,7);s.control('pause');paused,_=current();time.sleep(.02);assert current()[0]['time_ps']==paused['time_ps'];meta=restart(meta)
                    no_fd_growth(s.process.pid,s.socket,fd_baseline)
                for peer in('qemu','worker'):
                    cmd=[str(b/'vzlab-arm-pending'),s.socket,peer];s.commands.append(cmd);r=subprocess.run(cmd,capture_output=True,text=True,timeout=8)
                    (s.out/('pending-'+peer+'.log')).write_text(r.stdout+r.stderr);assert r.returncode==0,r.stdout+r.stderr
                    end=time.monotonic()+3
                    while time.monotonic()<end:
                        text=s.control('status',ok=False)
                        if 'state=4'in text:break
                        time.sleep(.01)
                    assert 'state=4'in text,'Linux pair loss not published';meta=restart(meta)
                os.kill(meta['qemu_pid'],signal.SIGSTOP);s.control('pause');before,_=current();time.sleep(.02);assert current()[0]['time_ps']==before['time_ps']
            else:
                for repeat in range(2):
                    paths=re.findall(r'gdb="([^"]+)"',(s.out/'supervisor.log').read_text());assert paths;path=paths[-1]
                    gdb=GdbHalt(ROOT/'.deps/phase2b/install/vmlinux',path,s.out/f'gdb-{repeat}');s.commands.append(gdb.command)
                    gdb.wait()
                    for _ in range(3):
                        gdb.ready();s.control('pause');held,_=current();time.sleep(.01);assert current()[0]['time_ps']==held['time_ps'],'Linux pause not established while GDB held'
                    if repeat==0:meta=restart(meta)
                    else:
                        s.control('shutdown');deadline=time.monotonic()+3
                        while any(Path(f'/proc/{p}').exists()for p in(meta['pid'],meta['qemu_pid']))and time.monotonic()<deadline:time.sleep(.01)
                        assert not any(Path(f'/proc/{p}').exists()for p in(meta['pid'],meta['qemu_pid'])),'halted Linux shutdown not confirmed'
                    gdb.ready();assert not Path(path).exists(),'held debugger endpoint survived paired death'
                    gdb.close();gdb=None
            if a.case=='lifecycle':s.control('shutdown')
            deadline=time.monotonic()+3
            while any(Path(f'/proc/{p}').exists()for p in(meta['pid'],meta['qemu_pid']))and time.monotonic()<deadline:time.sleep(.01)
            assert all(not Path(f'/proc/{p}').exists()for p in observed),'Linux paired child leaked'
            for path in re.findall(r'gdb="([^"]+)"',(s.out/'supervisor.log').read_text()):assert not Path(path).parent.exists(),'Linux runtime directory leaked'
            (s.out/'results.json').write_text(json.dumps(dict(passed=True,case=a.case,boot_wall_seconds=boots,observed_pids=sorted(observed)),indent=2)+'\n')
            print('PASS production Linux',a.case,'boots',len(boots),flush=True)
        finally:
            if gdb:gdb.close(checked=False)
if __name__=='__main__':main()
