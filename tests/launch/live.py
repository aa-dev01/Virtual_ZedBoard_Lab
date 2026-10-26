#!/usr/bin/env python3
"""Real launcher/SDL/QEMU profiles. Rendering evidence never claims desktop visibility."""
import argparse,ctypes as C,json,os,re,signal,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'scripts'));sys.path.insert(0,str(ROOT/'tests/linux'));import lab
from debugger import GdbHalt

def wait_for(fn,timeout=20):
 end=time.monotonic()+timeout
 while time.monotonic()<end:
  v=fn()
  if v:return v
  time.sleep(.05)
 raise AssertionError('live launcher deadline')
def read(path):
 try:return json.loads(path.read_text())
 except(OSError,ValueError):return {}
def close_x11_window(pid):
 """Deliver WM_DELETE only to our uniquely identified Linux client window.
 X11 mapping/events do NOT establish visibility on the Windows desktop.
 """
 x=C.CDLL('libX11.so.6');P=C.c_void_p;W=C.c_ulong
 x.XOpenDisplay.argtypes=[C.c_char_p];x.XOpenDisplay.restype=P;x.XDefaultRootWindow.argtypes=[P];x.XDefaultRootWindow.restype=W
 x.XInternAtom.argtypes=[P,C.c_char_p,C.c_int];x.XInternAtom.restype=W;x.XFree.argtypes=[P]
 x.XQueryTree.argtypes=[P,W,C.POINTER(W),C.POINTER(W),C.POINTER(C.POINTER(W)),C.POINTER(C.c_uint)]
 x.XGetWindowProperty.argtypes=[P,W,W,C.c_long,C.c_long,C.c_int,W,C.POINTER(W),C.POINTER(C.c_int),C.POINTER(C.c_ulong),C.POINTER(C.c_ulong),C.POINTER(P)]
 x.XCloseDisplay.argtypes=[P];x.XFlush.argtypes=[P]
 display=x.XOpenDisplay(None);assert display,'X11 not available';found=[]
 try:
  queue=[(x.XDefaultRootWindow(display),0)];atom=x.XInternAtom(display,b'_NET_WM_PID',0)
  while queue:
   win,depth=queue.pop();kind=W();fmt=C.c_int();count=W();after=W();data=P()
   if x.XGetWindowProperty(display,win,atom,0,1,0,6,C.byref(kind),C.byref(fmt),C.byref(count),C.byref(after),C.byref(data))==0 and data.value:
    if fmt.value==32 and count.value==1 and C.cast(data,C.POINTER(W))[0]==pid:found.append(win)
    x.XFree(data)
   if depth<3:
    root=W();parent=W();children=C.POINTER(W)();n=C.c_uint()
    if x.XQueryTree(display,win,C.byref(root),C.byref(parent),C.byref(children),C.byref(n)):
     queue.extend((children[i],depth+1)for i in range(n.value))
     if children:x.XFree(children)
  assert len(found)==1,('owned X11 window identity',pid,found)
  class Data(C.Union):_fields_=[('b',C.c_char*20),('s',C.c_short*10),('l',C.c_long*5)]
  class Client(C.Structure):_fields_=[('type',C.c_int),('serial',C.c_ulong),('send_event',C.c_int),('display',P),('window',W),('message_type',W),('format',C.c_int),('data',Data)]
  class Event(C.Union):_fields_=[('client',Client),('pad',C.c_long*24)]
  event=Event();event.client.type=33;event.client.display=display;event.client.window=found[0];event.client.message_type=x.XInternAtom(display,b'WM_PROTOCOLS',0);event.client.format=32;event.client.data.l[0]=x.XInternAtom(display,b'WM_DELETE_WINDOW',0)
  x.XSendEvent.argtypes=[P,W,C.c_int,C.c_long,C.POINTER(Event)];assert x.XSendEvent(display,found[0],0,0,C.byref(event));x.XFlush(display)
 finally:x.XCloseDisplay(display)

class Job:
 def __init__(self,b,out,profile='pl',backend='x11',extra=()):
  self.out=out;self.log=(out.parent/(out.name+'-driver.log')).open('w');self.command=[sys.executable,ROOT/'scripts/lab.py','--build',b,'--profile',profile,'--backend',backend,'--output',out,*extra]
  self.p=subprocess.Popen(self.command,stdout=self.log,stderr=self.log);self.manifest=out/'session.json'
 def state(self):return read(self.manifest)
 def active(self):
  def ready():
   d=self.state()
   if self.p.poll()is not None:raise AssertionError('launcher exited: '+str(d))
   return d if d.get('phase')=='active'and d.get('snapshot')else None
  return wait_for(ready,30)
 def guest(self,timeout=240):
  def ready():
   d=self.state()
   if self.p.poll()is not None or d.get('guest_verdict')=='FAIL':raise AssertionError('guest/launch failed: '+str(d))
   return d if d.get('guest_verdict')=='PASS'else None
  return wait_for(ready,timeout)
 def control(self,*args):
  d=self.state();r=subprocess.run([Path(d['build'])/'vzlabctl','--socket',d['socket'],*args],capture_output=True,text=True,timeout=6);assert not r.returncode,r.stdout+r.stderr;return r.stdout
 def finish(self,code=0):
  assert self.p.wait(timeout=15)==code,self.state();d=self.state();assert d['cleanup']['complete']and d['cleanup']['runtime_removed'],d
  for c in d['children'].values():assert not Path('/proc/'+str(c['pid'])).exists(),c
  for k in ('worker_pid','qemu_pid'):
   pid=d.get('snapshot',{}).get(k)
   if pid:assert not Path('/proc/'+str(pid)).exists(),(k,pid)
  return d
 def close(self):
  if self.p.poll()is None:self.p.send_signal(signal.SIGTERM);self.p.wait(timeout=15)
  self.log.close()
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--part',choices=['profiles','failures','probes'],required=True);a=p.parse_args();b=a.build.resolve();out=a.output.resolve();out.mkdir(parents=True,exist_ok=False);lab.prctl(36,1);jobs=[];records=[];debugger=None
 try:
  if a.part=='profiles':
   for profile in lab.PROFILES:
    j=Job(b,out/profile,profile,extra=[]if profile=='pl'else['--capture']);jobs.append(j);d=j.active();assert d['profile']==profile and d['gui']['frames']>=1 and d['gui']['driver']=='x11'
    if profile!='pl':d=j.guest();assert d['snapshot']['cpus']==(2 if profile=='smp'else 1);assert d['snapshot']['uart_endpoint']
    else:wait_for(lambda:j.state().get('gui',{}).get('frames',0)>2)
    pause=j.control('pause');held=lab.parse_status(j.control('status'));time.sleep(.04);later=lab.parse_status(j.control('status'));assert held['state']==later['state']==1 and held['time_ps']==later['time_ps'],'pause acknowledged before established state'
    if profile=='pl':j.control('inputs','90','3');j.control('step');assert lab.parse_status(j.control('status'))['time_ps']>held['time_ps']
    j.control('resume')
    if profile in('linux','spi','i2c'):
     j.control('inputs','1','0')
     def reflected():return bool(re.search(r'^signal=18 bits=1 ',j.control('status'),re.M))
     wait_for(reflected,15)
    if profile=='smp':
     # Real direct GDB, actual paired profile through this launcher's supervisor.
     receipt=json.loads((ROOT/'.deps/phase2d/receipt.json').read_text());vmlinux=Path(receipt['vmlinux'])if'vmlinux'in receipt else None
     if not vmlinux or not vmlinux.is_file():
      candidates=list((ROOT/'.deps/phase2d').glob('*/install/vmlinux'));assert len(candidates)==1;vmlinux=candidates[0]
     path=re.findall(r'gdb="([^"]+)"',(j.out/'supervisor.log').read_text())[-1];debugger=GdbHalt(vmlinux,path,out/'smp-debugger',cpu_count=2);stopped=debugger.wait(timeout=30);assert stopped['cpu_count']==2 and len(stopped['contexts'])==2
     j.control('pause');assert lab.parse_status(j.control('status'))['state']==1
     j.p.send_signal(signal.SIGINT);final=j.finish(130);debugger.close(checked=False);debugger=None
    else:
     # Actual Linux window close request, never a Windows visibility claim.
     close_x11_window(d['children']['gui']['pid']);final=j.finish()
    records.append(dict(profile=profile,commands=list(map(str,j.command)),snapshot=final.get('snapshot'),gui=final.get('gui'),visibility=final['visibility'],cleanup=final['cleanup']))
  elif a.part=='failures':
   for case in('gui-loss','supervisor-loss','peer-loss','gui-stall','parent-death','partial-arm'):
    if case=='partial-arm':
     runner=out/'partial-arm.py';destination=out/'partial-arm';runner.write_text('import sys\nsys.path.insert(0,'+repr(str(ROOT/'scripts'))+')\nimport lab\nlab.prctl(36,1)\nreal=lab.preflight\ndef broken(*a,**k):\n d=real(*a,**k);d["profiles"]["bare"]["args"] += ["--worker","/nonexistent/vzlab-worker"];return d\nlab.preflight=broken\nsys.argv='+repr(['lab.py','--build',str(b),'--profile','bare','--backend','x11','--output',str(destination)])+'\nsys.exit(lab.main())\n')
     result=subprocess.run([sys.executable,runner],capture_output=True,text=True,timeout=25);(out/'partial-arm.log').write_text(result.stdout+result.stderr);final=read(destination/'session.json');assert result.returncode==1 and final['cleanup']['complete'];assert not Path(final['runtime']).exists()
     log=(destination/'supervisor.log').read_text();pids=re.findall(r'qemu_(?:started|spawned|reaped) pid=(\d+)',log);assert pids and all(not Path('/proc/'+pid).exists()for pid in pids),'partial QEMU startup not reaped'
     records.append(dict(case=case,cleanup=final['cleanup'],qemu_pids=pids));continue
    profile='bare'if case in('supervisor-loss','parent-death')else'pl';j=Job(b,out/case,profile);jobs.append(j);d=j.active();gui=d['children']['gui']['pid'];sup=d['children']['supervisor']['pid'];snap=d['snapshot']
    if case=='gui-loss':os.kill(gui,signal.SIGKILL);final=j.finish(1)
    elif case=='supervisor-loss':os.kill(snap['qemu_pid'],signal.SIGSTOP);os.kill(sup,signal.SIGKILL);final=j.finish(1)
    elif case=='peer-loss':
     os.kill(snap['worker_pid'],signal.SIGKILL);lost=wait_for(lambda:(v if(v:=j.state()).get('snapshot',{}).get('state')==4 else None));assert j.p.poll()is None;j.control('restart');fresh=wait_for(lambda:(v if(v:=j.state()).get('snapshot',{}).get('generation')not in(None,snap['generation'])else None));assert fresh['snapshot']['state']==1;close_x11_window(gui);final=j.finish()
    elif case=='gui-stall':os.kill(gui,signal.SIGSTOP);wait_for(lambda:j.state().get('render_stalled'),12);assert lab.parse_status(j.control('status'))['state']==2;j.p.send_signal(signal.SIGINT);final=j.finish(130)
    else:
     os.kill(j.p.pid,signal.SIGKILL);assert j.p.wait(timeout=3)==-signal.SIGKILL
     for pid in(sup,gui):wait_for(lambda pid=pid:bool(os.waitid(os.P_PID,pid,os.WEXITED|os.WNOHANG|os.WNOWAIT)),8);os.waitpid(pid,0)
     for k in('worker_pid','qemu_pid'):assert not Path('/proc/'+str(snap[k])).exists(),'parent-death paired cleanup failed'
     for f in Path(d['runtime']).iterdir():f.unlink()
     Path(d['runtime']).rmdir();final=dict(cleanup={'complete':True},note='SIGKILL left stale report/empty runtime; fixture removed only its own runtime after confirmed reaping')
    records.append(dict(case=case,cleanup=final['cleanup'],snapshot=final.get('snapshot')))
  else:
   for label,extra in [('x11', ['--backend','x11']),('software',['--backend','x11','--software']),('wayland',['--backend','wayland'])]:
    command=[sys.executable,ROOT/'scripts/lab.py','doctor','--build',b,'--probe','--output',out/label,*extra];r=subprocess.run(command,capture_output=True,text=True,timeout=20);(out/(label+'.log')).write_text(r.stdout+r.stderr);d=read(out/label/'doctor.json')
    # X11 + software are required here. Wayland unavailable is a recorded scope limit.
    if label!='wayland':assert r.returncode==0 and d['probe']['frames']>=3,(label,d)
    records.append(dict(label=label,command=list(map(str,command)),returncode=r.returncode,report=d))
  (out/'results.json').write_text(json.dumps(dict(passed=True,author_execution=True,part=a.part,records=records,visibility_scope='Actual SDL/GL rendering, X11 mapping/close and real supervisor/guest controls. No automated Windows desktop visibility or manual usability claim; no synthetic F2 confirmations.'),indent=2)+'\n');print('PASS live launcher',a.part)
 finally:
  if debugger:debugger.close(checked=False)
  for j in jobs:j.close()
if __name__=='__main__':main()
