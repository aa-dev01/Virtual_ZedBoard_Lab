#!/usr/bin/env python3
"""Real process/socket handoff: late disconnect, held peer and real FD-leak control."""
import os,select,signal,socket,sys,tempfile,threading,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/control'))
from resources import quiescent_fds,no_fd_growth

def main():
 with tempfile.TemporaryDirectory(prefix='vzresource-')as tmp:
  path=str(Path(tmp)/'control');commands_r,commands_w=os.pipe();ready_r,ready_w=os.pipe();pid=os.fork()
  if not pid:
   try:
    os.close(commands_w);os.close(ready_r);server=socket.socket(socket.AF_UNIX);server.bind(path);server.listen(1);os.write(ready_w,b'L')
    peer,_=server.accept();os.write(ready_w,b'A');leak=None
    while True:
     cmd=os.read(commands_r,1)
     if cmd==b'C':peer.close();os.write(ready_w,b'C')
     elif cmd==b'D':leak=os.open('/dev/null',os.O_RDONLY);os.write(ready_w,b'D')
     elif cmd==b'F':os.close(leak);leak=None;os.write(ready_w,b'F')
     elif cmd==b'Q':break
     else:os._exit(3)
    server.close();os._exit(0)
   except BaseException:os._exit(4)
  os.close(commands_r);os.close(ready_w)
  def ready(byte):
   assert select.select([ready_r],[],[],2)[0],'child resource fixture deadline'
   assert os.read(ready_r,1)==byte,'child resource fixture failure'
  try:
   ready(b'L');client=socket.socket(socket.AF_UNIX);client.connect(path);ready(b'A')
   initial=len(list(Path(f'/proc/{pid}/fd').iterdir()))
   try:quiescent_fds(pid,path,.1)
   except AssertionError as e:assert 'controller peers did not quiesce'in str(e)
   else:raise AssertionError('ASSERT held controller must not count as quiescent')
   start=time.monotonic();release=threading.Thread(target=lambda:(time.sleep(.06),os.write(commands_w,b'C')));release.start()
   try:baseline=quiescent_fds(pid,path)
   finally:release.join(timeout=1)
   ready(b'C');assert time.monotonic()-start>=.05,'ASSERT wait follows observed disconnect, not a sampled FD count'
   assert baseline==initial-1,'ASSERT actual accepted peer was released';client.close()
   os.write(commands_w,b'D');ready(b'D')
   try:no_fd_growth(pid,path,baseline)
   except AssertionError as e:assert 'persistent descriptor growth'in str(e)
   else:raise AssertionError('ASSERT deliberately leaked persistent FD escaped')
   os.write(commands_w,b'F');ready(b'F');assert no_fd_growth(pid,path,baseline)==baseline
   os.write(commands_w,b'Q');child,status=os.waitpid(pid,0);assert child==pid and status==0;pid=-1
   print('PASS cross-process resource observer: held peer, delayed disconnect and deliberate persistent FD leak')
  finally:
   if pid>0:os.kill(pid,signal.SIGKILL);os.waitpid(pid,0)
   os.close(commands_w);os.close(ready_r)
if __name__=='__main__':main()
