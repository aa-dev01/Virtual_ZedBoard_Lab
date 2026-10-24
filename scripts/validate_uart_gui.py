#!/usr/bin/env python3
"""Run the real SMP/DMA/GDB display path with a concurrent independent PTY reader."""
import hashlib,json,os,re,sys,threading,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tests/linux'))
import validate_smp_gui as gui
from session import Session
class ObservedSession(Session):
 def __init__(self,*args,**kw):super().__init__(*args,**kw);self.extra.append('--uart-pty');self.readers=[]
 def attach(self):
  t=self.control('status');m=re.search(r'uart availability=1 epoch=(\d+) endpoint=([^ ]+)',t)
  assert m,'live session UART missing from status';fd=os.open(m[2],os.O_RDONLY|os.O_NONBLOCK|os.O_NOCTTY|os.O_CLOEXEC)
  item=dict(epoch=int(m[1]),endpoint=m[2],raw=bytearray(),stop=threading.Event(),error=None)
  def drain():
   try:
    while not item['stop'].wait(.005):
     try:
      b=os.read(fd,4096)
      if not b:break
      if len(item['raw'])+len(b)>131072:raise AssertionError('GUI observer test capacity exceeded')
      item['raw'].extend(b)
     except BlockingIOError:pass
   except OSError as e:
    if e.errno!=5:item['error']=str(e)
   finally:os.close(fd)
  thread=threading.Thread(target=drain);thread.start();item['thread']=thread;self.readers.append(item)
 def __enter__(self):super().__enter__();self.attach();self.start_monitor();return self
 def control(self,*args,**kw):
  result=super().control(*args,**kw)
  # The bench sends restarts itself; discover replacements while GDB/GUI poll
  # runs, using a separate observer thread that never calls SystemC.
  return result
 def __exit__(self,*args):
  try:return super().__exit__(*args)
  finally:
   self.monitor_stop.set();self.monitor.join(timeout=5)
   for item in self.readers:item['stop'].set();item['thread'].join(timeout=3)
   records=[]
   for item in self.readers:
    raw=bytes(item['raw']);(self.out/('pty-'+str(item['epoch'])+'.bin')).write_bytes(raw);records.append(dict(epoch=item['epoch'],endpoint=item['endpoint'],bytes=len(raw),sha256=hashlib.sha256(raw).hexdigest(),guest_pass=b'VZLAB PASS LINUX-UIO'in raw,error=item['error']))
   assert not any(x['error']for x in records),records
   if args[0]is None:assert sum(x['guest_pass']for x in records)>=2,'terminal observer did not receive both cold-boot PASS records'
   (self.out/'pty-observer.json').write_text(json.dumps(dict(author_execution=True,records=records),indent=2)+'\n')
 def start_monitor(self):
  self.monitor_stop=threading.Event()
  def scan():
   while not self.monitor_stop.wait(.02):
    try:
     epochs={i['epoch']for i in self.readers}
     # Wait until the new worker endpoint exists; attach before resumed Linux
     # emits PASS. Catch process-loss intervals, never replay functional input.
     workers=re.findall(r'worker_started pid=\d+ generation=(\d+)',(self.out/'supervisor.log').read_text())
     if workers and int(workers[-1])not in epochs:self.attach()
    except (RuntimeError,OSError):pass
  self.monitor=threading.Thread(target=scan);self.monitor.start()
gui.Session=ObservedSession
if __name__=='__main__':gui.main()
