#!/usr/bin/env python3
"""Actual qualification GDB: failed attachment and stale receipt after exit."""
import argparse,json,os,re,subprocess,tempfile,time
from pathlib import Path
from debugger import GdbHalt,DebuggerFailure
from session import Session,ROOT

def reject_confirmation(confirmed):
    assert not confirmed,'ASSERT unavailable target cannot confirm halt'

def unavailable(elf,out):
    marker=out/'gdb-halted';gdb=GdbHalt(elf,out/'unavailable-target',out/'debugger');error=None
    try:
        deadline=time.monotonic()+8
        while time.monotonic()<deadline:
            try:gdb.publish(marker)
            except DebuggerFailure as e:error=str(e);break
            time.sleep(.01)
        assert error is not None,'ASSERT unavailable target must fail debugger gate'
        log=gdb.log.read_text()
        assert '"stage": "attach"'in log and 'VZLAB_GDB_ERROR'in log,('wrong failure',error,log)
        reject_confirmation(marker.exists() or gdb.ack.exists() or 'VZLAB_LINUX_GDB_HALTED'in log)
        assert gdb.process.returncode not in(None,0),'batch debugger must propagate command error'
        return dict(passed=True,specific_failure='attach',diagnostic=error,gdb_returncode=gdb.process.returncode)
    finally:
        gdb.close(checked=False);assert gdb.process.poll()is not None and not Path(f'/proc/{gdb.process.pid}').exists(),'debugger not reaped'

def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['unavailable','premature-exit'],required=True);a=p.parse_args();b=a.build.resolve()
    root=Path(os.environ['VZLAB_LINUX_TEST_OUTPUT'])if os.getenv('VZLAB_LINUX_TEST_OUTPUT')else b/'linux-tests'
    out=root/('gdb-'+a.case)
    if out.exists()and any(out.iterdir()):out.rename(out.with_name(out.name+'.previous-'+str(time.time_ns())))
    out.mkdir(parents=True,exist_ok=True);elf=ROOT/'.deps/phase2b/install/vmlinux'
    if a.case=='unavailable':result=unavailable(elf,out)
    else:
        # A real Linux/QEMU attach first creates a valid receipt. Killing GDB
        # afterwards must invalidate it, even though the receipt remains on disk.
        with Session(b,out/'session')as session:
            session.boot();paths=re.findall(r'gdb="([^"]+)"',(session.out/'supervisor.log').read_text());observed=[]
            for how in ('zero-exit','killed'):
                gdb=GdbHalt(elf,paths[-1],out/('debugger-'+how));marker=out/('gdb-halted-'+how)
                try:
                    data=gdb.wait();assert data['stopped']
                    if how=='zero-exit':gdb.process.stdin.write('release\n');gdb.process.stdin.flush()
                    else:gdb.process.kill()
                    gdb.process.wait(timeout=3)
                    if how=='zero-exit':assert gdb.process.returncode==0
                    try:gdb.publish(marker)
                    except DebuggerFailure as e:diagnostic=str(e)
                    else:raise AssertionError('ASSERT exited debugger cannot confirm halt')
                    assert not marker.exists()and gdb.ack.exists()
                    observed.append(dict(mode=how,returncode=gdb.process.returncode,diagnostic=diagnostic))
                finally:gdb.close(checked=False)
            session.control('pause');session.control('shutdown')
            result=dict(passed=True,specific_failure='premature debugger exit',observed=observed)
    (out/'results.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS debugger rejection',a.case)
if __name__=='__main__':main()
