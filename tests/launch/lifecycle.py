#!/usr/bin/env python3
"""Fresh launcher boundary fixtures. Live cases use the production PL supervisor."""
import argparse,dataclasses,errno,json,os,signal,subprocess,sys,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'scripts'));import lab

def wait_for(fn,timeout=15):
 end=time.monotonic()+timeout
 while time.monotonic()<end:
  value=fn()
  if value:return value
  time.sleep(.02)
 raise AssertionError('fixture deadline: '+str(fn))
def read(path):
 try:return json.loads(path.read_text())
 except(OSError,ValueError):return {}
class Job:
 def __init__(self,b,out,extra=()):
  self.out=out;self.log=(out.parent/(out.name+'-driver.log')).open('w');self.p=subprocess.Popen([sys.executable,ROOT/'scripts/lab.py','--build',b,'--headless','--output',out,*extra],stdout=self.log,stderr=self.log);self.manifest=out/'session.json'
 def active(self):return wait_for(lambda:(d if(d:=read(self.manifest)).get('phase')=='active'and d.get('snapshot')else None))
 def finish(self,expected=0):
  rc=self.p.wait(timeout=15);d=read(self.manifest);assert rc==expected,(rc,self.log.name,d);assert d['cleanup']['complete'],d
  assert not Path(d['runtime']).exists(),d
  for c in d['children'].values():assert not Path('/proc/'+str(c['pid'])).exists(),c
  snap=d.get('snapshot',{})
  for k in ('worker_pid','qemu_pid'):
   if snap.get(k):assert not Path('/proc/'+str(snap[k])).exists(),snap
  return d
 def close(self):
  if self.p.poll()is None:self.p.send_signal(signal.SIGTERM);self.p.wait(timeout=15)
  self.log.close()
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',required=True);a=p.parse_args();b=a.build.resolve();out=Path(os.getenv('VZLAB_LAUNCH_TEST_OUTPUT',b/'launch-tests'))/(a.case+'-'+str(time.time_ns()));out.mkdir(parents=True);lab.prctl(36,1);jobs=[];sentinel=None
 try:
  if a.case=='preflight':
   info=lab.preflight(b,'pl',True);assert info['schema']==1 and'pl'in info['profiles']
   try:lab.preflight(b/'does-not-exist','pl',True)
   except lab.Failure as e:assert'Missing executable'in str(e)
   else:raise AssertionError('missing binary accepted')
   cmd=[sys.executable,ROOT/'scripts/lab.py','--build',b/'not-built','--headless','--output',out/'missing'];r=subprocess.run(cmd,capture_output=True,text=True,timeout=8);assert r.returncode==1 and'Missing executable'in r.stdout,(r.stdout,r.stderr);assert read(out/'missing/session.json')['cleanup']['complete']
   rc,text=lab.capture([sys.executable,ROOT/'scripts/lab.py','--build',b,'--headless','--control-timeout','nan']);assert rc==2 and'finite'in text,'non-finite control deadline accepted'
   # Rendering environment is validated without pretending a mere variable proves visibility.
   saved=dict(os.environ)
   try:
    for k in('DISPLAY','WAYLAND_DISPLAY','SDL_VIDEO_DRIVER'):os.environ.pop(k,None)
    try:lab.check_display(argparse.Namespace(backend='auto',software=False))
    except lab.Failure as e:assert'No display'in str(e)
    else:raise AssertionError('missing display accepted')
   finally:os.environ.clear();os.environ.update(saved)
   # Pacing, init-zero, and GPU offload policy checks (without requiring physical GPU).
   assert lab.resolve_pacing(argparse.Namespace(headless=False,profile='pl',legacy_2d=False,pacing='auto'))=='realtime'
   # The studio learns which project is open and how to rebuild it the same way.
   hdl=out/'nearby';hdl.mkdir();(hdl/'top.v').write_text('module top; endmodule\n')
   assert lab.nearby_xdc(hdl)is None and lab.nearby_xdc(out/'missing')is None
   (hdl/'pins.XDC').write_text('# pins\n');assert lab.nearby_xdc(hdl)==lab.nearby_xdc(hdl/'top.v')==hdl/'pins.XDC'
   given=argparse.Namespace(rtl=hdl/'top.v',xpr=None,top='top',xdc=hdl/'pins.XDC',vhdl_std=None,backend='auto',gpu='amd',pacing='max',software=True,init_zero=False,paused=False)
   got=lab.project_args(given);assert got[:2]==['--project',str((hdl/'top.v').resolve())],got
   assert got[2::2]==['--project-arg']*(len(got)//2-1)and got[3::2]==['--top','top','--xdc',str((hdl/'pins.XDC').resolve()),'--gpu','amd','--pacing','max','--software'],got
   (hdl/'other.xdc').write_text('');assert lab.nearby_xdc(hdl)is None,'two .xdc files must never be guessed'
   assert lab.resolve_pacing(argparse.Namespace(headless=True,profile='pl',legacy_2d=False,pacing='auto'))=='max'
   assert lab.resolve_pacing(argparse.Namespace(headless=False,profile='linux',legacy_2d=False,pacing='auto'))=='max'
   assert lab.resolve_pacing(argparse.Namespace(headless=False,profile='pl',legacy_2d=True,pacing='auto'))=='max'
   assert lab.resolve_pacing(argparse.Namespace(headless=True,profile='pl',legacy_2d=False,pacing='realtime'))=='realtime'
   assert lab.resolve_pacing(argparse.Namespace(headless=False,profile='pl',legacy_2d=False,pacing='max'))=='max'
   rc,text=lab.capture([sys.executable,ROOT/'scripts/lab.py','--build',b,'--headless','--pacing','bogus']);assert rc==2,(rc,text)
   rc,text=lab.capture([sys.executable,ROOT/'scripts/lab.py','--build',b,'--headless','--gpu','bogus']);assert rc==2,(rc,text)
   saved=dict(os.environ)
   try:
    for k in('VZLAB_INIT_MODE','VZLAB_PL_PACING','__NV_PRIME_RENDER_OFFLOAD','__GLX_VENDOR_LIBRARY_NAME','LIBGL_ALWAYS_SOFTWARE','GALLIUM_DRIVER'):
     os.environ.pop(k,None)
    senv_def=lab.supervisor_env(argparse.Namespace(init_zero=False,headless=True,profile='pl',legacy_2d=False,pacing='auto'))
    assert 'VZLAB_INIT_MODE' not in senv_def and senv_def['VZLAB_PL_PACING']=='max',senv_def
    senv_iz=lab.supervisor_env(argparse.Namespace(init_zero=True,headless=True,profile='pl',legacy_2d=False,pacing='realtime'))
    assert senv_iz['VZLAB_INIT_MODE']=='0' and senv_iz['VZLAB_PL_PACING']=='realtime',senv_iz
    genv_auto_nv=lab.gui_env(argparse.Namespace(backend='auto',software=False,headless=False,legacy_2d=False,gpu='auto'),nvidia_present=True)
    assert genv_auto_nv.get('__NV_PRIME_RENDER_OFFLOAD')=='1' and genv_auto_nv.get('__GLX_VENDOR_LIBRARY_NAME')=='nvidia',genv_auto_nv
    genv_auto_no=lab.gui_env(argparse.Namespace(backend='auto',software=False,headless=False,legacy_2d=False,gpu='auto'),nvidia_present=False)
    assert '__NV_PRIME_RENDER_OFFLOAD' not in genv_auto_no and '__GLX_VENDOR_LIBRARY_NAME' not in genv_auto_no,genv_auto_no
    genv_nv=lab.gui_env(argparse.Namespace(backend='auto',software=False,headless=False,legacy_2d=False,gpu='nvidia'),nvidia_present=False)
    assert genv_nv.get('__NV_PRIME_RENDER_OFFLOAD')=='1' and genv_nv.get('__GLX_VENDOR_LIBRARY_NAME')=='nvidia',genv_nv
    genv_amd=lab.gui_env(argparse.Namespace(backend='auto',software=False,headless=False,legacy_2d=False,gpu='amd'),nvidia_present=True)
    assert '__NV_PRIME_RENDER_OFFLOAD' not in genv_amd and '__GLX_VENDOR_LIBRARY_NAME' not in genv_amd,genv_amd
    genv_sw=lab.gui_env(argparse.Namespace(backend='auto',software=True,headless=False,legacy_2d=False,gpu='nvidia'),nvidia_present=True)
    assert '__NV_PRIME_RENDER_OFFLOAD' not in genv_sw and genv_sw.get('LIBGL_ALWAYS_SOFTWARE')=='1',genv_sw
    genv_2d=lab.gui_env(argparse.Namespace(backend='auto',software=False,headless=False,legacy_2d=True,gpu='nvidia'),nvidia_present=True)
    assert '__NV_PRIME_RENDER_OFFLOAD' not in genv_2d,genv_2d
    os.environ['__NV_PRIME_RENDER_OFFLOAD']='0'
    genv_usr=lab.gui_env(argparse.Namespace(backend='auto',software=False,headless=False,legacy_2d=False,gpu='nvidia'),nvidia_present=True)
    assert genv_usr.get('__NV_PRIME_RENDER_OFFLOAD')=='0' and '__GLX_VENDOR_LIBRARY_NAME' not in genv_usr,genv_usr
   finally:os.environ.clear();os.environ.update(saved)
  elif a.case=='bench-selection':
   rc,text=lab.capture([b/'vzlabctl','--launch-info']);assert rc==0,text
   info=json.loads(text);assert 'bench3d'in info,info
   if 'VZLAB_EXPECT_BENCH'in os.environ:
    expect_bench=os.environ['VZLAB_EXPECT_BENCH']=='1'
   else:
    cache=(b/'CMakeCache.txt').read_text()
    expect_bench='VZLAB_BENCH:BOOL=ON'in cache
   if not expect_bench:
    assert info.get('bench3d')is None and info.get('bench')is None,info
   else:
    assert info.get('bench3d')and info.get('bench'),info
    assert lab.select_bench(info,legacy_2d=False)==(info['bench3d'],'vzlab-bench-3d')
    assert lab.select_bench(info,legacy_2d=True)==(info['bench'],'vzlab-bench')
    saved=dict(os.environ)
    try:
     if not os.environ.get('DISPLAY'):os.environ['DISPLAY']=':0'
     info_3d=lab.preflight(b,'pl',headless=False,backend='x11',software=True,legacy_2d=False)
     assert info_3d['selected_bench']==info['bench3d'] and info_3d['selected_bench_target']=='vzlab-bench-3d',info_3d
     info_2d=lab.preflight(b,'pl',headless=False,backend='x11',software=True,legacy_2d=True)
     assert info_2d['selected_bench']==info['bench'] and info_2d['selected_bench_target']=='vzlab-bench',info_2d
    finally:os.environ.clear();os.environ.update(saved)
  elif a.case=='lifecycle':
   j=Job(b,out/'run',['--duration','.4']);jobs.append(j);d=j.active();assert d['snapshot']['generation']and d['snapshot']['state']in(1,2);assert oct(Path(d['runtime']).stat().st_mode&0o777)=='0o700';assert Path(d['socket']).is_socket();d=j.finish();assert d.get('pl_pacing')=='max'
   j2=Job(b,out/'init-zero-rt',['--init-zero','--pacing','realtime','--duration','.3']);jobs.append(j2);d2=j2.active();assert d2['snapshot']['generation']and d2['snapshot']['state']in(1,2);d2=j2.finish();assert d2.get('pl_pacing')=='realtime'and d2.get('init_zero')is True
  elif a.case=='timed-loss':
   j=Job(b,out/'timed',['--duration','.8']);jobs.append(j);d=j.active()
   os.kill(d['snapshot']['worker_pid'],signal.SIGKILL)
   final=j.finish(1)
   assert final['snapshot']['state']==4 and 'SESSION LOST'in final['reason'],final
   j=Job(b,out/'fault',['--duration','.8']);jobs.append(j);d=j.active()
   lab.capture([b/'vzlabctl','--socket',d['socket'],'sda-drive','X'])
   final=j.finish(1)
   assert final['snapshot']['state']==3 and 'FAULTED'in final['reason'],final
   # Force completion on the first active poll, after a real settled startup.
   for scenario in ('unavailable','retained','previous'):
    args=argparse.Namespace(build=b,output=out/scenario,profile='pl',backend='auto',software=False,headless=True,
                            frame_timeout=1,control_timeout=1,startup_timeout=5,duration=.000001,paused=True,capture=False)
    run=lab.Run(args);status=run.status
    def final_probe():
     if run.data['phase']!='active':return status()
     if scenario=='unavailable':return 1,'no final snapshot',None
     rc,text,snap=status()
     run.data['guest_failures']=[dict(generation=snap['generation']+int(scenario=='previous'),diagnostic='VZLAB FAIL')]
     return rc,text,snap
    run.status=final_probe
    assert run.run()==(0 if scenario=='previous'else 1)
    assert read(run.manifest)['cleanup']['complete']
  elif a.case=='status-trust':
   j=Job(b,out/'live');jobs.append(j);d=j.active()
   malicious=out/'untrusted';malicious.mkdir();binary=malicious/'vzlabctl'
   binary.write_text('#!/bin/sh\ntouch "$0.executed"\n');binary.chmod(0o755)
   report=out/'report.json';d['build']=str(malicious);lab.atomic_json(report,d)
   cmd=[sys.executable,ROOT/'scripts/lab.py','status',report]
   rc,text=lab.capture(cmd);assert rc==0 and json.loads(text)==d and not Path(str(binary)+'.executed').exists()
   rc,text=lab.capture([*cmd,'--build',b]);assert rc==0 and '\nsnapshot state='in text,text
   for patch in (dict(launcher_start=None),dict(launcher_start='0'),dict(launcher_pid=2147483647),
                 dict(schema=True),dict(children=dict(supervisor=dict(pid=os.getpid())))):
    lab.atomic_json(report,{**d,**patch})
    rc,text=lab.capture([*cmd,'--build',b]);assert rc!=0 and '\nsnapshot state='not in text,text
   j.p.send_signal(signal.SIGINT);j.finish(130)
  elif a.case=='supervisor-loss':
   sentinel=subprocess.Popen(['sleep','30']);j=Job(b,out/'run');jobs.append(j);d=j.active();worker=d['snapshot']['worker_pid'];os.kill(worker,signal.SIGSTOP);os.kill(d['children']['supervisor']['pid'],signal.SIGKILL);j.finish(1);assert sentinel.poll()is None
  elif a.case=='peer-loss':
   j=Job(b,out/'run');jobs.append(j);d=j.active();old=d['snapshot'];os.kill(old['worker_pid'],signal.SIGKILL)
   lost=wait_for(lambda:(d if(d:=read(j.manifest)).get('snapshot',{}).get('state')==4 else None));assert j.p.poll()is None
   ctl=[b/'vzlabctl','--socket',d['socket']];subprocess.run([*ctl,'restart'],check=True,capture_output=True,timeout=5)
   fresh=wait_for(lambda:(n if(n:=read(j.manifest)).get('snapshot',{}).get('generation')not in(None,old['generation'])else None));assert fresh['snapshot']['state']==1,'cold restart must stay paused'
   j.p.send_signal(signal.SIGINT);j.finish(130)
  elif a.case=='ownership':
   sentinel=subprocess.Popen(['sleep','30']);one=Job(b,out/'one');two=Job(b,out/'two');jobs.extend([one,two]);d=one.active();e=two.active();assert d['socket']!=e['socket']and d['snapshot']['generation']!=e['snapshot']['generation'];one.p.send_signal(signal.SIGINT);one.finish(130);assert two.p.poll()is None and sentinel.poll()is None
   rc,text=lab.capture([b/'vzlabctl','--socket',e['socket'],'status']);assert rc==0 and lab.parse_status(text)['state']==2;two.p.send_signal(signal.SIGTERM);two.finish(143)
  elif a.case=='cancel':
   j=Job(b,out/'early');jobs.append(j);wait_for(lambda:read(j.manifest));j.p.send_signal(signal.SIGINT);j.finish(130)
  elif a.case=='partial-start':
   # Fresh seam: production Run and controller, with an existing CLI worker override.
   # This does not alter production binaries or inject a successful simulation.
   runner=out/'partial.py';runner.write_text('import sys,os\nsys.path.insert(0,'+repr(str(ROOT/'scripts'))+')\nimport lab\nlab.prctl(36,1)\nreal=lab.preflight\ndef broken(*a,**k):\n d=real(*a,**k);d["profiles"]["pl"]["args"] += ["--worker","/nonexistent/vzlab-worker"];return d\nlab.preflight=broken\nsys.argv='+repr(['lab.py','--build',str(b),'--headless','--output',str(out/'run')])+'\nsys.exit(lab.main())\n')
   r=subprocess.run([sys.executable,runner],capture_output=True,text=True,timeout=15);(out/'partial.log').write_text(r.stdout+r.stderr);assert r.returncode==1 and'cannot spawn simulation worker'in r.stdout,(r.stdout,r.stderr);d=read(out/'run/session.json');assert d['cleanup']['complete']and not Path(d['runtime']).exists()
  elif a.case=='parent-death':
   j=Job(b,out/'run');jobs.append(j);d=j.active();supervisor=d['children']['supervisor']['pid'];worker=d['snapshot']['worker_pid'];os.kill(j.p.pid,signal.SIGKILL);assert j.p.wait(timeout=3)==-signal.SIGKILL
   # The fixture is subreaper solely for its own now-orphaned child supervisor.
   wait_for(lambda:bool(os.waitid(os.P_PID,supervisor,os.WEXITED|os.WNOHANG|os.WNOWAIT)),8);os.waitpid(supervisor,0);assert not Path('/proc/'+str(worker)).exists(),'parent-death supervisor did not reap worker'
   # SIGKILL cannot run filesystem cleanup; preserve record, remove only this fixture's empty runtime.
   for f in Path(d['runtime']).iterdir():f.unlink()
   Path(d['runtime']).rmdir()
  elif a.case=='report-identity':
   args=argparse.Namespace(build=b,output=out/'run',profile='pl',backend='auto',software=False,headless=True,frame_timeout=.2,control_timeout=.2,startup_timeout=1,duration=0,paused=False,capture=False)
   run=lab.Run(args);child=run.spawn('gui',[sys.executable,'-c','import time;time.sleep(30)'])
   try:
    lab.atomic_json(run.report,dict(schema=1,pid=child.pid+1,frames=100,phase='first-frame'))
    try:run.wait_gui(child)
    except lab.Failure as e:assert'first-frame deadline'in str(e)
    else:raise AssertionError('stale/foreign first-frame report accepted')
    value=lab.parse_status('generation=2 request=1 command=0 status=-32 time_ps=5 boundary=3 extra=0\nsnapshot state=4 time_ps=5 pid=1 mode=0 cpus=0 qemu_pid=0\ndiagnostic: worker lost')
    assert value and value['state']==4 and value['reply_status']==-32,'signed session loss must stay inspectable'
    for n in range(1000):run.record_command(dict(role='control',argv=['status']))
    assert len(run.commands)==128 and run.data['commands_dropped']>0
   finally:
    run.cleanup();run.log.close()
    for log in run.logs.values():log.close()
    run.selector.close()
    for sig,handler in run.original_handlers.items():signal.signal(sig,handler)
   assert not run.cleanup_errors and not Path('/proc/'+str(child.pid)).exists()
  elif a.case=='command-timeout':
   marker=out/'calls';start=time.monotonic()
   try:lab.capture([sys.executable,'-c','from pathlib import Path;import time;Path('+repr(str(marker))+').write_text("accepted once");time.sleep(30)'],timeout=.3)
   except lab.Failure as e:assert'not replayed'in str(e)
   else:raise AssertionError('stalled query accepted')
   assert time.monotonic()-start<3 and marker.read_text()=='accepted once'
  elif a.case=='display-diagnostics':
   original=lab.tail
   try:
    lab.tail=lambda path,size=4096:'RDP backend: enable_copy_warning_title = 1'if str(path).endswith('weston.log')else''
    value=lab.display_environment();assert value['visibility']=='unconfirmed'and not value['shared_allocation_failure_observed'],'enabled title must not fabricate COPY MODE failure'
    lab.tail=lambda path,size=4096:'rdp_allocate_shared_memory: Failed to open /mnt/shared_memory/a'if str(path).endswith('weston.log')else''
    assert lab.display_environment()['shared_allocation_failure_observed']
   finally:lab.tail=original
  elif a.case=='spawn-rollback':
   original=lab.pidfd_open;before=set(Path('/proc/self/task/'+str(os.getpid())+'/children').read_text().split())
   try:
    def deny(pid):raise OSError('fresh fixture pidfd denial')
    lab.pidfd_open=deny
    try:lab.Owned('denied',[sys.executable,'-c','import time;time.sleep(30)'],os.environ.copy())
    except OSError as e:assert'pidfd denial'in str(e)
    else:raise AssertionError('missing pidfd accepted')
   finally:lab.pidfd_open=original
   assert set(Path('/proc/self/task/'+str(os.getpid())+'/children').read_text().split())==before,'partial Owned constructor leaked a child'
  elif a.case=='pidfd-cleanup':
   args=argparse.Namespace(build=b,output=out/'pidfd',profile='pl',backend='auto',software=False,headless=True,frame_timeout=1,control_timeout=1,startup_timeout=5,duration=0,paused=False,capture=False)
   run=lab.Run(args);child=run.spawn('gui',[sys.executable,'-c','import time;time.sleep(.05)']);fd=child.pidfd
   assert fd is not None,'owned child must have a pidfd'
   original=lab.reap_group
   def fail_reap(*unused):raise lab.Failure('fresh fixture reap failure')
   lab.reap_group=fail_reap
   try:run.cleanup()
   finally:lab.reap_group=original
   assert run.cleanup_errors and 'fresh fixture reap failure' in run.cleanup_errors[0]
   assert child.reaped and not Path('/proc/'+str(child.pid)).exists(),'failure fixture must reap the child before simulating descendant-reap failure'
   assert child.pidfd is None,'pidfd ownership must be cleared on every cleanup path'
   try:os.fstat(fd)
   except OSError as e:assert e.errno==errno.EBADF,'owned pidfd must be closed after cleanup failure'
   else:raise AssertionError('pidfd leaked when descendant reaping raised')
   for path in run.runtime.iterdir():path.unlink()
   run.runtime.rmdir();run.log.close()
   for log in run.logs.values():log.close()
   run.selector.close()
   for sig,handler in run.original_handlers.items():signal.signal(sig,handler)
  elif a.case=='report-io':
   args=argparse.Namespace(build=b,output=out/'run',profile='pl',backend='auto',software=False,headless=True,frame_timeout=1,control_timeout=1,startup_timeout=5,duration=.1,paused=False,capture=False)
   run=lab.Run(args);original=run.save
   def failing():
    if run.data['phase']in('active','stopping'):raise OSError('fresh fixture report I/O failure')
    original()
   run.save=failing;assert run.run()==1;d=read(run.manifest);assert d['cleanup']['complete']and d['diagnostic_errors']
   for child in d['children'].values():assert not Path('/proc/'+str(child['pid'])).exists()
   assert not Path(d['runtime']).exists(),'report failure bypassed runtime cleanup'
   # Log creation can fail after a second child exists but before registration.
   # It must not prevent reaching/reaping the first child in the cleanup list.
   args.output=out/'log-open';r=lab.Run(args);original_log=lab.Log
   try:
    r.spawn('gui',[sys.executable,'-c','import time;time.sleep(30)'])
    def deny(path):
     if str(path).endswith('supervisor.log'):raise OSError('fresh fixture log open failure')
     return original_log(path)
    lab.Log=deny
    try:r.spawn('supervisor',[sys.executable,'-c','import time;print("diagnostic",flush=True);time.sleep(30)'])
    except OSError:pass
    else:raise AssertionError('log-open failure fixture did not execute')
    assert lab.select.select([r.children[-1].process.stdout],[],[],2)[0],'log-open fixture must have unread diagnostics'
    r.cleanup();assert not r.cleanup_errors
    assert all(c.reaped and not Path('/proc/'+str(c.pid)).exists()for c in r.children),'ASSERT all owned processes reaped after log open failure'
    assert not r.runtime.exists()
   finally:
    lab.Log=original_log
    for c in r.children:
     if not c.reaped:c.group_signal(signal.SIGKILL);c.process.wait(timeout=2);c.reaped=True;lab.reap_group(c.pid,time.monotonic()+2);c.close()
     if not c.process.stdout.closed:c.process.stdout.close()
    r.log.close()
    for log in r.logs.values():log.close()
    r.selector.close()
    for sig,handler in r.original_handlers.items():signal.signal(sig,handler)
   args.output=out/'log-write';r=lab.Run(args)
   try:
    child=r.spawn('gui',[sys.executable,'-c','import time;print("diagnostic",flush=True);time.sleep(30)'])
    assert lab.select.select([child.process.stdout],[],[],2)[0]
    def deny_write(data):raise OSError('fresh fixture log write failure')
    r.logs['gui'].write=deny_write;r.cleanup();assert not r.cleanup_errors and r.diagnostic_errors
    assert child.reaped and not Path('/proc/'+str(child.pid)).exists()and not r.runtime.exists(),'log write failure interrupted process cleanup'
   finally:
    if not child.reaped:child.group_signal(signal.SIGKILL);child.process.wait(timeout=2);child.reaped=True;lab.reap_group(child.pid,time.monotonic()+2);child.close()
    r.log.close()
    for log in r.logs.values():log.close()
    r.selector.close()
    for sig,handler in r.original_handlers.items():signal.signal(sig,handler)

  elif a.case=='logs':
   path=out/'bounded.log';log=lab.Log(path)
   for _ in range(500):log.write(b'x'*4096)
   log.write(b'TAIL_DIAGNOSTIC');log.close();data=path.read_bytes();assert len(data)<=lab.LIMIT and data.count(lab.NOTICE)==1 and log.last.endswith(b'TAIL_DIAGNOSTIC')
   rc,text=lab.capture([sys.executable,'-c','print("x"*100000)'],limit=200000);assert rc==0 and len(text)==100001
   try:lab.capture([sys.executable,'-c','print("x"*100000)'],limit=100)
   except lab.Failure as e:assert'capacity'in str(e)
   else:raise AssertionError('command output overflow accepted')
  else:raise AssertionError(a.case)
  (out/'results.json').write_text(json.dumps(dict(passed=True,author_execution=True,case=a.case,scope='Fresh focused fixture; live production supervisor/worker in lifecycle cases, explicit failure seams labelled.'),indent=2)+'\n');print('PASS launcher',a.case)
 finally:
  for j in jobs:j.close()
  if sentinel and sentinel.poll()is None:sentinel.terminate();sentinel.wait(timeout=2)
if __name__=='__main__':main()
