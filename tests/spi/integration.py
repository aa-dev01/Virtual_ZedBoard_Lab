#!/usr/bin/env python3
"""Actual QEMU/RP/VHDL/resolver/C11 guest and active-transfer lifecycle checks."""
import argparse,json,os,re,signal,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'));sys.path.insert(0,str(ROOT/'tests/control'))
from session import Session
from debugger import GdbHalt
from resources import quiescent_fds,no_fd_growth
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',required=True);a=p.parse_args();b=a.build.resolve();case=a.case;out=Path(os.getenv('VZLAB_SPI_TEST_OUTPUT',b/'spi-production'))/case
 extra=['--spi','--uart-pty'];gdb=None;observed=set();records=[];smp=case=='smp'
 if smp:extra+=['--smp']
 if case=='production-corrupt':extra+=['--spi-device',str(b/'vzlab_spi_device_corrupt.so')]
 if case=='startup':extra+=['--spi-device','/nonexistent/vzlab-eeprom.so']
 if case=='startup':
  with Session(b,out,extra)as s:
   end=time.monotonic()+5
   while time.monotonic()<end:
    text=s.control('status',ok=False)
    if 'snapshot state=4'in text:break
    time.sleep(.01)
   assert 'snapshot state=4'in text,'bad plugin did not produce session loss'
   log=(out/'supervisor.log').read_text();assert 'cannot load device plugin'in log
   pids=re.findall(r'(?:pid|qemu_pid)=(\d+)',log)
   assert pids and all(not Path('/proc/'+p).exists()for p in pids),'startup plugin peer leak'
  (out/'results.json').write_text(json.dumps(dict(passed=True,startup_rejected=True))+'\n');return
 with Session(b,out,extra)as s:
  def current():
   m,v,t=s.status();observed.update([m['pid'],m['qemu_pid']]);return m,v,t
  def boot():
   elapsed=s.boot(expect='spi_complete_data_and_guards'if case=='production-corrupt'else None,timeout=240)
   return elapsed
  def pending():
   nonlocal gdb
   path=re.findall(r'gdb="([^"]+)"',(out/'supervisor.log').read_text())[-1]
   gdb=GdbHalt(b/'spi_generated/linux/init',path,out/('debugger-'+str(len(records))),breakpoint='vzlab_spi_active',cpu_count=2 if smp else 1)
   receipt=gdb.wait(timeout=120);m,v,_=current();assert v[14]&1,'GDB did not hold an actually active SPI transfer'
   records.append(dict(stopped_target=receipt,meta=m,signals=v));return m
  def restart(m):
   s.control('restart');new,v,_=current();assert new['generation']!=m['generation']and v[14]==v[15]==0,'SPI old-generation state replay'
   assert all(not Path('/proc/'+str(m[k])).exists()for k in('pid','qemu_pid')),'old pair not reaped'
   return new
  try:
   base=quiescent_fds(s.process.pid,s.socket);elapsed=boot();m,v,_=current()
   if case in('single','smp','production-corrupt'):pass
   elif case in('gdb','lifecycle'):
    pending();s.control('pause');held,hv,_=current();assert hv[14]&1
    time.sleep(.03);later,lv,_=current();assert later['time_ps']==held['time_ps']and lv[14]==hv[14]and lv[15]==hv[15],'SPI pause acknowledged before stable boundary'
    s.control('resume');gdb.ready();gdb.close();gdb=None
    # Verify a completed byte after resuming the genuine stopped guest.
    end=time.monotonic()+25
    while time.monotonic()<end:
     now,nv,_=current()
     if nv[15]>hv[15]:break
     time.sleep(.03)
    assert nv[15]>hv[15],'SPI pending byte lost on pause/GDB resume'
    if case=='lifecycle':
     for peer in('qemu','worker'):
      m=pending();s.control('pause');held,hv,_=current();assert hv[14]&1
      os.kill(m['qemu_pid']if peer=='qemu'else m['pid'],signal.SIGKILL);end=time.monotonic()+5
      while time.monotonic()<end:
       t=s.control('status',ok=False)
       if 'snapshot state=4'in t:break
       time.sleep(.01)
      assert 'snapshot state=4'in t,'SPI active peer loss outcome missing';gdb.close();gdb=None
      restart(m);no_fd_growth(s.process.pid,s.socket,base);boot()
     for _ in range(2):m=current()[0];s.control('pause');restart(m);no_fd_growth(s.process.pid,s.socket,base);boot()
   else:raise AssertionError(case)
   if case in('gdb','lifecycle'):pending();s.control('pause');assert current()[1][14]&1,'shutdown must cover active SPI'
   s.control('shutdown');end=time.monotonic()+3
   while any(Path('/proc/'+str(p)).exists()for p in observed)and time.monotonic()<end:time.sleep(.01)
   assert all(not Path('/proc/'+str(p)).exists()for p in observed),'SPI child leak'
   for path in re.findall(r'gdb="([^"]+)"',(out/'supervisor.log').read_text()):assert not Path(path).parent.exists(),'SPI runtime leak'
   bus='\n'.join(f.read_text()for f in(out/'sessions').glob('*/bus.log'))
   if case!='production-corrupt':assert 'addr=43c20000'in bus and 'SPI ps='in bus,'real GP0 and SPI pin observations missing'
   (out/'results.json').write_text(json.dumps(dict(passed=True,author_execution=True,case=case,boot_seconds=elapsed,pending=records,observed_pids=sorted(observed),control_measurements=s.measurements),indent=2)+'\n');print('PASS real SPI',case)
  finally:
   if gdb:gdb.close(checked=False)
if __name__=='__main__':main()
