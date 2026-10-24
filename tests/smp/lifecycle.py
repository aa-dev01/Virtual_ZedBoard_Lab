#!/usr/bin/env python3
"""Production paired ownership while real RTL DMA is pending, including direct GDB."""
import argparse,json,os,re,signal,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session
from debugger import GdbHalt
sys.path.insert(0,str(ROOT/'tests/control'))
from resources import quiescent_fds,no_fd_growth

def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['gdb','lifecycle','shutdown'],required=True);a=p.parse_args();b=a.build.resolve()
 out=(Path(os.environ['VZLAB_SMP_TEST_OUTPUT'])if os.getenv('VZLAB_SMP_TEST_OUTPUT')else b/'smp-production')/a.case;gdb=None;observed=set();boots=[];pending_states=[]
 with Session(b,out,['--smp'])as s:
  def current():
   m,v,t=s.status();observed.update([m['pid'],m['qemu_pid']]);return m,v,t
  def restart(old):
   s.control('restart');new,v,_=current();assert new['generation']!=old['generation'] and new['pid']!=old['pid'] and new['qemu_pid']!=old['qemu_pid']
   assert all(not Path(f'/proc/{old[k]}').exists()for k in('pid','qemu_pid')),'old DMA pair not reaped before restart'
   assert v[19]==v[20]==v[16]==v[17]==0,'old-generation DMA/inputs replayed'
   return new
  pending_index=0
  def pending():
   nonlocal gdb,pending_index
   assert gdb is None
   s.control('resume');path=re.findall(r'gdb="([^"]+)"',(s.out/'supervisor.log').read_text())[-1]
   kernel=Path(json.loads((ROOT/'.deps/phase2d/receipt.json').read_text())['vmlinux'])
   gdb=GdbHalt(kernel,path,s.out/f'pending-debugger-{pending_index}',breakpoint='lab_dma_started',cpu_count=2);pending_index+=1;s.commands.append(gdb.command)
   receipt=gdb.wait(timeout=180);m,v,_=current()
   assert m['cpus']==2 and v[19]&1 and v[20]<1024,('target was not held during a pending RTL DMA',v)
   pending_states.append(dict(meta=m,values=v,stopped_target=receipt));return m,v
  try:
   fd_base=quiescent_fds(s.process.pid,s.socket)
   if a.case=='gdb':
    s.control('resume');path=re.findall(r'gdb="([^"]+)"',(s.out/'supervisor.log').read_text())[-1]
    kernel=Path(json.loads((ROOT/'.deps/phase2d/receipt.json').read_text())['vmlinux'])
    gdb=GdbHalt(kernel,path,s.out/'debugger',breakpoint='lab_dma_started',cpu_count=2);s.commands.append(gdb.command)
    receipt=gdb.wait(timeout=180);m,v,_=current();assert m['cpus']==2 and v[19]&1 and v[20]<1024,('GDB did not hold an actually pending DMA',v)
    pending_states.append(dict(meta=m,values=v,stopped_target=receipt))
    for _ in range(3):
     gdb.ready();s.control('pause');held,values,_=current();assert values[19]&1,'pause lost accepted pending DMA'
     time.sleep(.02);later,lvalues,_=current()
     assert held['time_ps']==later['time_ps'] and values[19]==lvalues[19] and values[20]==lvalues[20],'pause acknowledgement preceded actual DMA safe boundary'
    m=restart(m);assert not Path(path).exists(),'old debugger endpoint survived';gdb.close();gdb=None;boots.append(s.boot());s.control('shutdown')
   elif a.case=='shutdown':
    m,v=pending();s.control('pause');held,values,_=current();assert values[19]&1
    s.control('shutdown');gdb.close();gdb=None
   else:
    m,v=pending();os.kill(m['qemu_pid'],signal.SIGSTOP);s.control('pause');held,values,_=current();assert values[19]&1,'DMA did not remain pending when transport stopped'
    pending_states.append(dict(meta=held,values=values));time.sleep(.02);later,lvalues,_=current();assert held['time_ps']==later['time_ps'] and values[20]==lvalues[20]
    s.control('resume');gdb.close();gdb=None;boots.append(s.boot());assert 'VZLAB SMP PASS'in s.uart(),'pause/resume lost DMA data or IRQ'
    # Both peer-loss paths occur with an admitted DMA, not just idle Linux.
    for peer in('qemu','worker'):
     m=restart(m);m,v=pending();os.kill(m['qemu_pid'],signal.SIGSTOP);s.control('pause');held,values,_=current();assert values[19]&1
     pending_states.append(dict(peer_loss=peer,meta=held,values=values))
     cmd=[str(b/'vzlab-arm-pending'),s.socket,peer];s.commands.append(cmd);r=subprocess.run(cmd,capture_output=True,text=True,timeout=8);(s.out/('pending-'+peer+'.log')).write_text(r.stdout+r.stderr);assert r.returncode==0,r.stdout+r.stderr
     end=time.monotonic()+3
     while time.monotonic()<end:
      t=s.control('status',ok=False)
      if 'state=4'in t:break
      time.sleep(.01)
     assert 'state=4'in t,'pending DMA peer loss not published'
     gdb.close();gdb=None
    m=restart(m);boots.append(s.boot())
    for _ in range(2):
     s.control('pause');m=restart(m);no_fd_growth(s.process.pid,s.socket,fd_base);boots.append(s.boot())
    s.control('shutdown')
   end=time.monotonic()+4
   while any(Path(f'/proc/{p}').exists()for p in observed)and time.monotonic()<end:time.sleep(.01)
   assert all(not Path(f'/proc/{p}').exists()for p in observed),'DMA pair child leak'
   for path in re.findall(r'gdb="([^"]+)"',(s.out/'supervisor.log').read_text()):assert not Path(path).parent.exists(),'DMA socket/runtime leak'
   (s.out/'results.json').write_text(json.dumps(dict(passed=True,author_execution=True,case=a.case,pending_states=pending_states,boot_seconds=boots,observed_pids=sorted(observed),control_measurements=s.measurements),indent=2)+'\n')
   print('PASS real pending DMA',a.case,'boots',len(boots))
  finally:
   if gdb:gdb.close(checked=False)
if __name__=='__main__':main()
