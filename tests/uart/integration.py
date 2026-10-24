#!/usr/bin/env python3
"""Live production QEMU/UART/PTY qualification; host-only checks are separate."""
import argparse,json,os,re,signal,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'));sys.path.insert(0,str(ROOT/'tools'));sys.path.insert(0,str(ROOT/'tests/control'))
from session import Session
from debugger import GdbHalt
from uart_client import Client
from resources import quiescent_fds,no_fd_growth

def status(s):
 m,v,t=s.status();line=next(l for l in t.splitlines()if l.startswith('uart '));d={k:int(n)for k,n in re.findall(r'(\w+)=(\d+)',line)};d['state']=d.pop('availability');d['generation']=d.pop('epoch');d['endpoint']=re.search(r'endpoint=([^ ]*)',line).group(1);return m,d

def expect_response(c,data,seq,timeout=20):
 # The command was already sent while paused/debugger stopped.
 from uart_client import checksum
 import struct
 c.until(b'\xb7',timeout);c.buffer[:0]=b'\xb7';end=time.monotonic()+timeout
 while len(c.buffer)<len(data)+10:c.receive(end)
 expected=bytes(b^((0x5a+seq+i)&255)for i,b in enumerate(data));raw=bytes(c.buffer[:10+len(data)]);del c.buffer[:10+len(data)]
 assert raw[:6]==b'\xb7'+struct.pack('<BHH',1,len(data),seq)and raw[6:-4]==expected and struct.unpack('<I',raw[-4:])[0]==checksum(expected,seq),'UART pending request retained exactly once'

def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',required=True);a=p.parse_args();b=a.build.resolve();case=a.case
 out=(Path(os.environ['VZLAB_UART_TEST_OUTPUT'])if os.getenv('VZLAB_UART_TEST_OUTPUT')else b/'uart-production')/case
 smp=case in('smp','smp-gdb');bare=case=='bare';extra=['--uart-pty'];mode='--arm'if bare else'--linux'
 if smp:extra+=['--smp']
 if bare:extra+=['--firmware',str(b/'uart_generated/firmware.elf')]
 else:extra+=['--initramfs',str(b/'uart_generated/initramfs.cpio.gz'),'--guest-dtb',str(b/'uart_generated'/('smp.dtb'if smp else'single.dtb'))]
 if case=='disabled':extra=[];os.environ.pop('VZLAB_TEST_UART_PTY',None)
 if case=='detect-corruption':extra[-1]=str(b/'uart_generated/corrupt.dtb');extra[extra.index('--initramfs')+1]=str(b/'uart_generated/initramfs-corrupt.cpio.gz')
 if case=='startup':extra+=['--firmware','/nonexistent/vzlab-uart.elf']
 if case=='startup':
  try:
   with Session(b,out,extra,launch_mode=mode):raise AssertionError('bad firmware accepted')
  except RuntimeError:
   text=(out/'supervisor.log').read_text();paths=re.findall(r'gdb="([^"]+)"',text);pids=re.findall(r'(?:pid|qemu_pid)=(\d+)',text)
   assert paths and pids and all(not Path(p).parent.exists()for p in paths)and all(not Path('/proc/'+p).exists()for p in pids),'UART startup rollback resources'
  (out/'results.json').write_text(json.dumps(dict(author_execution=True,passed=True,rollback=True))+'\n');return
 gdb=None;c=None;results=dict(author_execution=True,case=case);observed=set();endpoints=[]
 with Session(b,out,extra,launch_mode=mode)as s:
  def connect():
   nonlocal c
   m,u=status(s);assert u['state']==1 and u['generation']==m['generation']and Path(u['endpoint']).is_symlink();assert oct(Path(u['endpoint']).stat().st_mode&0o777)=='0o600'
   observed.update([m['pid'],m['qemu_pid']]);endpoints.append(u['endpoint']);c=Client(u['endpoint']);return m,u
  def boot():
   s.control('resume');data=c.until(b'VZLAB UART READY v1\n',timeout=180);return data
  def restart(old):
   s.control('restart');new,u=connect();assert new['generation']!=old['generation']and u['input_accepted']==0 and not Path(endpoints[-2]).exists()
   assert all(not Path('/proc/'+str(old[k])).exists()for k in('pid','qemu_pid')),'old pair not reaped'
   return new,u
  try:
   if case=='disabled':
    m,u=status(s);assert u['state']==0 and not u['endpoint'];results['disabled']=True
   else:
    old,u=connect();fd_base=quiescent_fds(s.process.pid,s.socket);boot()
    if case in('single','smp','bare','detect-corruption'):
     patterns=[bytes(range(256)),bytes(range(255,-1,-1)),b'\0\r\n\x03\x11\x13\x7f\x80\xff',b'',bytes((n*71+13)&255 for n in range(256))]
     detected=False
     for i,data in enumerate(patterns):
      try:c.transact(data,fragment=[1,3,7,31,256][i])
      except AssertionError as e:
       assert case=='detect-corruption'and str(e)=='UART bidirectional transformed binary data',str(e);detected=True;break
     assert detected==(case=='detect-corruption')
     # Detach/reconnect the same guest: no reset/replay and sequence continues.
     if not detected:
      seq=c.sequence;c.close();_,u=connect();c.sequence=seq;c.transact(b'reconnect\x00\xff',fragment=1)
     results.update(binary_cases=len(patterns),detected_corruption=detected,host_bytes=sum(map(len,patterns)))
    elif case=='pressure':
     import select
     s.control('pause');data=bytes(range(256));packets=b''.join(c.request(data)for _ in range(128));sent=0;blocked=False
     end=time.monotonic()+4
     while time.monotonic()<end:
      try:sent+=os.write(c.fd,packets[sent:])
      except BlockingIOError:
       _,u=status(s)
       if u['input_pending']==4096:blocked=True;break
       time.sleep(.001)
     assert blocked and 0<sent<len(packets),'live PTY bounded backpressure while process-paused'
     _,u=status(s);assert u['input_forwarded']==0 and u['input_pending']==4096,'no paused input forwarding'
     results['paused_capacity']=u;s.control('resume');end=time.monotonic()+40
     while sent<len(packets):
      readable,writable,_=select.select([c.fd],[c.fd],[],max(0,end-time.monotonic()))
      assert readable or writable,'input saturation resume deadline'
      if readable:c.buffer.extend(os.read(c.fd,4096))
      if writable:
       try:sent+=os.write(c.fd,packets[sent:sent+512])
       except BlockingIOError:pass
     for seq in range(1,129):expect_response(c,data,seq,timeout=40)
     _,u=status(s);assert u['input_accepted']==len(packets)and u['input_forwarded']==len(packets)and not(u['input_pending']or u['input_discarded']or u['output_dropped']),'live saturated input delivered exactly once'
     c.transact(b'after-capacity');results.update(ordered_packets=128,queued_packet_bytes=len(packets))
    elif case=='observer':
     c.write(c.request(b'',op=2));c.close();c=None
     end=time.monotonic()+180
     while time.monotonic()<end:
      raw=b''.join(p.read_bytes()for p in(s.out/'sessions').glob('*/uart.log'))
      if b'VZLAB UART BURST DONE\n'in raw:break
      if b'VZLAB FAIL LINUX-UIO'in raw and 'pause_during_burst'not in results:
       s.control('pause');s.control('resume');results['pause_during_burst']=True
      assert s.process.poll()is None;time.sleep(.02)
     assert b'VZLAB UART BURST DONE\n'in raw,'actual guest output burst completed'
     m,u=status(s);text=s.status()[2];assert 'uart_first_failure'in text and 'uart_second_failure'not in text and u['output_dropped']>0 and u['output_pending']<=4096,'observer survives mirror overflow/tail eviction/first failure'
     results.update(burst_bytes=len(raw),status=u,first_failure='uart_first_failure')
    elif case in('gdb','smp-gdb'):
     path=re.findall(r'gdb="([^"]+)"',(s.out/'supervisor.log').read_text())[-1];elf=b/'uart_generated/init'
     gdb=GdbHalt(elf,path,s.out/'debugger',cpu_count=2 if smp else 1);receipt=gdb.wait();s.control('pause');held=s.status()[0]['time_ps']
     data=bytes(range(256));seq=c.sequence;c.write(c.request(data),fragment=1);time.sleep(.03);m,u=status(s)
     assert u['input_pending']>0 and s.status()[0]['time_ps']==held,'paused input admitted and PL time held'
     s.control('resume');time.sleep(.03);gdb.ready();s.control('pause');s.control('resume');gdb.close();gdb=None
     expect_response(c,data,seq);c.transact(b'after-gdb');results.update(stopped_contexts=receipt,queued_status=u)
    elif case=='lifecycle':
     for peer in('qemu','worker','shutdown'):
      s.control('pause');c.write(c.request(b'old-generation'),fragment=1);time.sleep(.02);m,u=status(s);assert u['input_pending']>0
      stale=c;c=None
      if peer=='shutdown':s.control('shutdown')
      else:
       os.kill(m['qemu_pid']if peer=='qemu'else m['pid'],signal.SIGKILL);end=time.monotonic()+4
       while time.monotonic()<end:
        text=s.control('status',ok=False)
        if 'snapshot state=4'in text:break
        time.sleep(.01)
       assert 'snapshot state=4'in text,'UART peer loss published'
      end=time.monotonic()+3
      while Path(u['endpoint']).exists()and time.monotonic()<end:time.sleep(.01)
      assert not Path(u['endpoint']).exists(),'retired endpoint unlinked'
      try:os.write(stale.fd,b'stale');raise AssertionError('stale descriptor accepted write')
      except OSError as e:assert e.errno==5
      old,u=restart(m);stale.close();no_fd_growth(s.process.pid,s.socket,fd_base);boot();c.transact(b'fresh-generation',fragment=1)
     results.update(restarts=3)
    else:raise AssertionError('unknown case '+case)
    results['final_status']=status(s)[1];s.control('shutdown')
   if c:c.close();c=None
   end=time.monotonic()+3
   while any(Path(p).exists()for p in endpoints)and time.monotonic()<end:time.sleep(.01)
   assert all(not Path(p).exists()for p in endpoints)
   assert all(not Path('/proc/'+str(p)).exists()for p in observed),'UART paired children not reaped'
   results.update(passed=True,observed_reaped_pids=sorted(observed),endpoints=endpoints,control_measurements=s.measurements)
   (s.out/'results.json').write_text(json.dumps(results,indent=2)+'\n');print('PASS actual guest UART PTY',case)
  finally:
   if c:c.close()
   if gdb:gdb.close(checked=False)
if __name__=='__main__':main()
