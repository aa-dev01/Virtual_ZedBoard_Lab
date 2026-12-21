#!/usr/bin/env python3
"""Launch one owned Virtual ZedBoard session; no simulator/kernel calls here."""
import argparse,ctypes,errno,hashlib,json,math,os,platform,re,secrets,select,selectors,shlex,signal,socket,stat,struct,subprocess,sys,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
PROFILES=('pl','bare','linux','dma','smp','spi','i2c','gem')
LIMIT=1048576
NOTICE=b'\nLAUNCH_LOG_TRUNCATED byte_limit=1048576; last4096 bytes remain in session.json\n'
class Failure(RuntimeError):pass
class Cancelled(Failure):pass

def prctl(option,value):
 libc=ctypes.CDLL(None,use_errno=True)
 if libc.prctl(option,value,0,0,0):raise Failure('Linux process ownership prctl '+str(option)+' failed: '+os.strerror(ctypes.get_errno()))
def owned_exec(parent,command):
 # Exec keeps the owned PID/group. Establish pdeathsig before checking the race.
 prctl(1,signal.SIGTERM)
 if os.getppid()!=parent:raise Failure('launcher died before owned exec')
 signal.signal(signal.SIGPIPE,signal.SIG_IGN) # Keep supervisor cleanup alive if owner log pipe closed.
 os.execvp(command[0],command)
def atomic_json(path,data):
 path=Path(path);temp=path.with_name(path.name+'.tmp')
 with temp.open('w')as f:json.dump(data,f,indent=2);f.write('\n');f.flush();os.fsync(f.fileno())
 os.replace(temp,path)
def tail(path,size=4096):
 try:
  with Path(path).open('rb')as f:f.seek(0,2);f.seek(max(0,f.tell()-size));return f.read(size).decode(errors='backslashreplace')
 except OSError:return ''
def process_start(pid):
 try:return Path(f'/proc/{pid}/stat').read_text().rsplit(')',1)[1].split()[19]
 except(OSError,IndexError):return None
class Log:
 def __init__(self,path):self.path=Path(path);self.file=self.path.open('wb');self.size=0;self.truncated=False;self.last=b''
 def write(self,b):
  self.last=(self.last+b)[-4096:]
  if self.truncated:return
  if self.size+len(b)>LIMIT-len(NOTICE):self.file.write(NOTICE);self.size+=len(NOTICE);self.truncated=True
  else:self.file.write(b);self.size+=len(b)
  self.file.flush()
 def close(self):self.file.close()
def pidfd_open(pid):
 if hasattr(os,'pidfd_open'):return os.pidfd_open(pid)
 # Some supported Python builds omit the wrapper despite capable libc/kernel.
 libc=ctypes.CDLL(None,use_errno=True)
 try:fn=libc.pidfd_open
 except AttributeError as e:raise Failure('pidfd_open requires a capable Linux libc/kernel')from e
 fn.argtypes=[ctypes.c_int,ctypes.c_uint];fn.restype=ctypes.c_int;fd=fn(pid,0)
 if fd<0:raise OSError(ctypes.get_errno(),os.strerror(ctypes.get_errno()))
 return fd
class Owned:
 def __init__(self,role,command,env):
  self.role=role;self.command=list(map(str,command));self.process=subprocess.Popen([sys.executable,str(Path(__file__).resolve()),'_exec',str(os.getpid()),*self.command],stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,env=env,start_new_session=True)
  self.pid=self.process.pid;self.reaped=False;self.pidfd=None
  try:self.pidfd=pidfd_open(self.pid)
  except Exception:
   try:os.killpg(self.pid,signal.SIGKILL)
   except ProcessLookupError:pass
   self.process.wait(timeout=2);self.reaped=True;self.process.stdout.close();reap_group(self.pid,time.monotonic()+2)
   raise
 def exited(self):return self.process.poll()is not None if self.pidfd is None else bool(select.select([self.pidfd],[],[],0)[0])
 def group_signal(self,sig):
  if self.reaped:raise Failure('refusing signal after owned group anchor reaped')
  try:os.killpg(self.pid,sig)
  except ProcessLookupError:pass
 def close(self):
  if self.pidfd is not None:
   fd=self.pidfd;self.pidfd=None;os.close(fd)
def reap_group(pgid,deadline):
 while time.monotonic()<deadline:
  try:pid,_=os.waitpid(-pgid,os.WNOHANG)
  except ChildProcessError:return
  if not pid:time.sleep(.01)
 raise Failure('owned descendant reaping deadline; cleanup incomplete')
def capture(command,timeout=3,pump=None,check=None,limit=65536):
 """Bound output/time; don't reap group anchor until all signalling is finished."""
 p=subprocess.Popen([sys.executable,str(Path(__file__).resolve()),'_exec',str(os.getpid()),*list(map(str,command))],stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,start_new_session=True);data=bytearray();fd=p.stdout.fileno();os.set_blocking(fd,False);end=time.monotonic()+timeout
 try:
  while True:
   if pump:pump(0)
   if check:check()
   if time.monotonic()>end:raise Failure('command deadline (outcome may be pending; not replayed): '+shlex.join(list(map(str,command))))
   if select.select([fd],[],[],.02)[0]:
    b=os.read(fd,8192)
    if len(data)+len(b)>limit:raise Failure('command output capacity exceeded')
    data.extend(b)
   gone=os.waitid(os.P_PID,p.pid,os.WEXITED|os.WNOHANG|os.WNOWAIT)
   if gone:
    while True:
     try:b=os.read(fd,8192)
     except BlockingIOError:break
     if not b:break
     if len(data)+len(b)>limit:raise Failure('command output capacity exceeded')
     data.extend(b)
    break
 finally:
  # Query processes don't create sessions; kill any accidental owned helper child.
  try:os.killpg(p.pid,signal.SIGKILL)
  except ProcessLookupError:pass
  rc=p.wait(timeout=2);p.stdout.close();reap_group(p.pid,time.monotonic()+2)
 return rc,data.decode(errors='backslashreplace')
def display_environment():
 keys=('DISPLAY','WAYLAND_DISPLAY','XDG_RUNTIME_DIR','SDL_VIDEO_DRIVER','LIBGL_ALWAYS_SOFTWARE','GALLIUM_DRIVER','WSL_DISTRO_NAME','WSL2_GUI_APPS_ENABLED')
 info=dict(platform=platform.platform(),wsl='microsoft'in platform.release().lower(),environment={k:os.environ[k]for k in keys if k in os.environ},visibility='unconfirmed')
 weston=tail('/mnt/wslg/weston.log',65536)
 info['wslg_versions']=tail('/mnt/wslg/versions.txt')
 info['weston_relevant_lines']=[x for x in weston.splitlines()if re.search(r'use_gfxredir|enable_copy_warning_title|rdp_allocate_shared_memory|Failed to open.*shared_memory',x)][-30:]
 info['shared_allocation_failure_observed']=any('Failed'in x and'shared_memory'in x for x in info['weston_relevant_lines'])
 info['note']='Warning-title enabled is not evidence of an allocation failure. COPY MODE concerns WSLg transport; changing the GL renderer is not a guaranteed fix. No global changes made.'
 return info
def gui_env(args,nvidia_present=None):
 env=os.environ.copy()
 if args.backend!='auto':env['SDL_VIDEO_DRIVER']=args.backend
 if args.software:
  env.update(LIBGL_ALWAYS_SOFTWARE='1',GALLIUM_DRIVER='llvmpipe')
  return env
 gpu=getattr(args,'gpu','auto')
 if not getattr(args,'headless',False)and not getattr(args,'legacy_2d',False):
  if nvidia_present is None:nvidia_present=Path('/dev/nvidia0').exists()
  if(gpu=='nvidia')or(gpu=='auto'and nvidia_present):
   if'__NV_PRIME_RENDER_OFFLOAD'not in env and'__GLX_VENDOR_LIBRARY_NAME'not in env:
    env['__NV_PRIME_RENDER_OFFLOAD']='1';env['__GLX_VENDOR_LIBRARY_NAME']='nvidia'
 return env
def resolve_pacing(args):
 pacing=getattr(args,'pacing','auto')
 if pacing in('realtime','max'):return pacing
 if not getattr(args,'headless',False)and getattr(args,'profile','pl')=='pl'and not getattr(args,'legacy_2d',False):return'realtime'
 return'max'
def supervisor_env(args):
 env=os.environ.copy()
 if getattr(args,'init_zero',False):env['VZLAB_INIT_MODE']='0'
 env['VZLAB_PL_PACING']=resolve_pacing(args)
 return env
def check_display(args):
 env=gui_env(args);driver=env.get('SDL_VIDEO_DRIVER','auto')
 if driver=='x11'and not env.get('DISPLAY'):raise Failure('X11 needs DISPLAY. Launch from a graphical login/WSLg shell; see docs/DESKTOP_DIAGNOSTICS.md')
 if driver=='wayland':
  name=env.get('WAYLAND_DISPLAY');runtime=env.get('XDG_RUNTIME_DIR')
  if not name or(not os.path.isabs(name)and not runtime):raise Failure('Wayland needs WAYLAND_DISPLAY and XDG_RUNTIME_DIR from the graphical login')
  path=Path(name)if os.path.isabs(name)else Path(runtime)/name
  if not path.exists()or not stat.S_ISSOCK(path.stat().st_mode):raise Failure('Wayland socket missing: '+str(path)+'; use an actual graphical session or explicit --backend x11')
 if driver=='auto'and not(env.get('DISPLAY')or env.get('WAYLAND_DISPLAY')):raise Failure('No display environment. Use --headless or launch inside a desktop session; doctor reports details')
def nearby_xdc(rtl):
 """The one .xdc in (or next to) the given HDL, as the studio's Open project does. None if unclear."""
 root=rtl if rtl.is_dir()else rtl.parent
 try:found=sorted(p for p in root.iterdir()if p.suffix.lower()=='.xdc'and p.is_file())
 except OSError:return None
 return found[0]if len(found)==1 else None
def project_args(args):
 """Lets the studio name the open project and rebuild it with the same options."""
 out=['--project',str(Path(args.rtl or args.xpr).resolve())];keep=[]
 for name in('top','xdc','vhdl_std'):
  value=getattr(args,name,None)
  if value:keep+=['--'+name.replace('_','-'),str(Path(value).resolve())if name=='xdc'else str(value)]
 for name,default in(('backend','auto'),('gpu','auto'),('pacing','auto')):
  value=getattr(args,name,default)
  if value!=default:keep+=['--'+name,value]
 for name in('software','init_zero','paused'):
  if getattr(args,name,False):keep.append('--'+name.replace('_','-'))
 for item in keep:out+=['--project-arg',item]
 return out
def select_bench(info,legacy_2d=False):
 if legacy_2d:
  if not info.get('bench'):raise Failure('Legacy 2D bench not built; configure VZLAB_BENCH=ON with pinned desktop dependencies, or use --headless')
  return info['bench'],'vzlab-bench'
 if not info.get('bench3d'):raise Failure('3D bench not built; configure VZLAB_BENCH=ON with pinned desktop dependencies, or use --headless')
 return info['bench3d'],'vzlab-bench-3d'
def preflight(build,profile,headless=False,backend='auto',software=False,legacy_2d=False):
 build=Path(build).resolve();ctl=build/'vzlabctl'
 if not ctl.is_file()or not os.access(ctl,os.X_OK):raise Failure('Missing executable '+str(ctl)+'; explicitly configure/build this directory first')
 rc,text=capture([ctl,'--launch-info'])
 try:info=json.loads(text)
 except ValueError as e:raise Failure('Controller launch metadata unavailable; reconfigure/build current source in '+str(build)+'\n'+text[-1024:])from e
 if rc or info.get('schema')!=1 or Path(info.get('build','')).resolve()!=build or Path(info.get('source','')).resolve()!=ROOT:raise Failure('Build/source identity mismatch; select the correct --build or reconfigure this checkout')
 if profile not in info.get('profiles',{}):raise Failure('Profile '+profile+' not built. Enable its optional target explicitly; available: '+', '.join(info.get('profiles',{})))
 files=list(info['profiles'][profile]['files'])+[dict(path=str(ctl),kind='executable')]
 bench_target=None
 if not headless:
  bench_path,bench_target=select_bench(info,legacy_2d)
  files.append(dict(path=bench_path,kind='executable'));check_display(argparse.Namespace(backend=backend,software=software))
  info['selected_bench']=bench_path;info['selected_bench_target']=bench_target
 for item in files:
  path=Path(item['path'])
  if not path.is_file()or not os.access(path,os.R_OK):raise Failure('Missing runtime '+item['kind']+': '+str(path)+'; build the selected target/bootstrap its pinned dependencies')
  if item['kind']=='executable'and not os.access(path,os.X_OK):raise Failure('Runtime executable is not executable: '+str(path))
  if item['kind']in('executable','library'):
   rc,output=capture(['ldd',path])
   if'not found'in output or rc:raise Failure('Runtime dependency check failed for '+str(path)+'\n'+output[-2048:])
 # Check compiled host identities without requiring compilers at launch time.
 for target in ['vzlabctl','vzlab-plsim']+([]if headless else[bench_target]):
  record=build/'phase1c_receipts'/target/'record.json'
  try:data=json.loads(record.read_text());actual=hashlib.sha256((build/target).read_bytes()).hexdigest()
  except(OSError,ValueError)as e:raise Failure('Missing build receipt: '+str(record)+'; complete the build')from e
  if data.get('artifact_sha256')!=actual:raise Failure('Stale/modified binary: '+target+'; reconfigure/build instead of mixing artifacts')
 info['checked_files']=files;info['artifact_sha256']={str(Path(item['path'])):hashlib.sha256(Path(item['path']).read_bytes()).hexdigest()for item in files};return info

def parse_status(text):
 header=re.search(r'^generation=(\d+).*?status=(-?\d+).*?boundary=(\d+)',text,re.M);snapshot=re.search(r'^snapshot state=(\d+) time_ps=(\d+).*?pid=(\d+).*?mode=(\d+).*?cpus=(\d+).*?qemu_pid=(\d+)',text,re.M)
 if not header or not snapshot:return None
 g,reply,b=map(int,header.groups());state,physical,worker,mode,cpus,qemu=map(int,snapshot.groups());u=re.search(r'^uart availability=(\d+) epoch=(\d+) endpoint=(\S*)',text,re.M);d=re.search(r'^diagnostic: (.*)',text,re.M)
 return dict(generation=g,reply_status=reply,boundary=b,state=state,time_ps=physical,worker_pid=worker,qemu_pid=qemu,mode=mode,cpus=cpus,uart_endpoint=u.group(3)if u else'',diagnostic=d.group(1)if d else'')
class Run:
 def __init__(self,args):
  self.cancel=0;self.original_handlers={sig:signal.signal(sig,lambda n,_:setattr(self,'cancel',n))for sig in(signal.SIGINT,signal.SIGTERM)}
  try:self.setup(args)
  except BaseException:
   for sig,handler in self.original_handlers.items():signal.signal(sig,handler)
   raise
 def setup(self,args):
  self.args=args;self.build=args.build.resolve();self.children=[];self.logs={};self.selector=selectors.DefaultSelector();self.info=None;self.last_status=None;self.last_gui=None;self.cleanup_errors=[];self.diagnostic_errors=[];self.commands=[]
  parent=self.build/'lab-sessions';parent.mkdir(parents=True,exist_ok=True)
  self.out=args.output.resolve()if args.output else parent/(time.strftime('%Y%m%d-%H%M%S')+'-'+secrets.token_hex(4));self.out.mkdir(mode=0o700,parents=True,exist_ok=False)
  self.runtime=Path(tempfile.mkdtemp(prefix='vzlab-launch-'));self.socket=self.runtime/'control';self.manifest=self.out/'session.json';self.report=self.runtime/'window.json';self.log=Log(self.out/'launcher.log')
  self.data=dict(command_count=0,commands_dropped=0,guest_failures=[],schema=1,run_id=secrets.token_hex(6),profile=args.profile,build=str(self.build),launcher_pid=os.getpid(),launcher_start=process_start(os.getpid()),runtime=str(self.runtime),socket=str(self.socket),phase='preflight',visibility='unconfirmed',commands=self.commands,children={},cleanup={})
  atomic_json(self.out/'display.json',display_environment());self.save()
 def record_command(self,record):
  self.commands.append(record);self.data['command_count']+=1
  if len(self.commands)>128:self.data['commands_dropped']+=len(self.commands)-128;del self.commands[:-128]
 def emit(self,message):print(message,flush=True);self.log.write((message+'\n').encode())
 def save(self):atomic_json(self.manifest,self.data)
 def check(self):
  if self.cancel:raise Cancelled('user cancellation signal '+str(self.cancel))
 def pump(self,timeout=.02):
  for key,_ in self.selector.select(timeout):
   child,log=key.data
   try:b=os.read(key.fd,8192)
   except BlockingIOError:continue
   if b:log.write(b)
   else:self.selector.unregister(key.fd);child.process.stdout.close()
 def spawn(self,role,command,env=None):
  child=Owned(role,command,env or os.environ.copy());self.children.append(child)
  self.data['children'][role]=dict(pid=child.pid,pgid=child.pid);self.record_command(dict(role=role,argv=list(map(str,command))))
  log=Log(self.out/(role+'.log'));self.logs[role]=log
  os.set_blocking(child.process.stdout.fileno(),False);self.selector.register(child.process.stdout,selectors.EVENT_READ,(child,log));self.save();return child
 def command(self,name,cleanup=False):
  command=[self.build/'vzlabctl','--socket',self.socket,name];self.record_command(dict(role='control',argv=list(map(str,command))))
  return capture(command,self.args.control_timeout,self.pump,None if cleanup else self.check)
 def status(self):
  rc,text=self.command('status');value=parse_status(text)
  if value:self.last_status=value;self.data['snapshot']=value
  return rc,text,value
 def wait_gui(self,child):
  end=time.monotonic()+self.args.frame_timeout
  while time.monotonic()<end:
   self.check();self.pump()
   if child.exited():raise Failure('GUI exited before first frame; '+self.logs['gui'].last.decode(errors='backslashreplace'))
   try:report=json.loads(self.report.read_text())
   except(OSError,ValueError):continue
   if report.get('schema')==1 and report.get('pid')==child.pid and report.get('frames',0)>0 and report.get('phase')in('first-frame','visible-confirmed'):
    self.last_gui=report;self.data['gui']=report;atomic_json(self.out/'window.json',report);self.save();return
  raise Failure('GUI first-frame deadline. Process/GL startup is not proof of a rendered or visible window. See gui.log and docs/DESKTOP_DIAGNOSTICS.md')
 def run(self):
  result=0;reason='normal close';old_handlers=self.original_handlers
  try:
   self.check()
   self.emit('Virtual ZedBoard Lab / '+self.args.profile+' / build '+str(self.build));self.emit('Session report: '+str(self.manifest));self.info=preflight(self.build,self.args.profile,self.args.headless,self.args.backend,self.args.software,getattr(self.args,'legacy_2d',False));atomic_json(self.out/'launch-info.json',self.info);self.check()
   user_rtl_res=None
   user_fw_res=None
   linux_app_res=None
   linux_boot_elf=None
   if any(getattr(self.args,k,None)for k in('rtl','xpr','firmware','linux_app')):
    if str(ROOT)not in sys.path:sys.path.insert(0,str(ROOT))
   if getattr(self.args,'rtl',None) or getattr(self.args,'xpr',None):
    from tools.user_rtl import UserRtlError,build_user_rtl,build_vivado_rtl
    rtl_mode='pl'if self.args.profile=='pl'else'arm'
    try:
     builder=build_vivado_rtl if getattr(self.args,"xpr",None) else build_user_rtl
     user_rtl_res=builder(self.args.rtl or self.args.xpr,self.build,top=getattr(self.args,'top',None),xdc_path=getattr(self.args,'xdc',None),vhdl_std=getattr(self.args,'vhdl_std',None),mode=rtl_mode,rebuild=getattr(self.args,'rebuild',False),cancel_check=self.check)
    except UserRtlError as e:
     raise Failure(str(e))from e
    self.data['user_rtl']=user_rtl_res.to_manifest_dict()
    if user_rtl_res.binding_report:self.emit(user_rtl_res.binding_report)
    self.emit(f"Custom RTL ({rtl_mode}) {'cached' if user_rtl_res.cache_hit else 'compiled'}: top={user_rtl_res.top_module} cache={user_rtl_res.cache_key[:12]} bindings={len(user_rtl_res.bindings)}")
    self.save();self.check()
   if getattr(self.args,'firmware',None):
    from tools.user_firmware import UserFirmwareError,prepare_bare_firmware
    try:
     user_fw_res=prepare_bare_firmware(self.args.firmware,self.build,rebuild=getattr(self.args,'rebuild',False),stop_event=self.check)
    except UserFirmwareError as e:
     raise Failure(str(e))from e
    self.data['user_firmware']=user_fw_res.to_manifest_dict()
    self.emit(f"Bare-metal firmware {'cached' if user_fw_res.cache_hit else 'prepared'}: kind={user_fw_res.source_kind} cache={user_fw_res.cache_key[:12]}")
    self.save();self.check()
   if getattr(self.args,'linux_app',None):
    from tools.user_firmware import UserFirmwareError,prepare_linux_app
    try:
     linux_app_res=prepare_linux_app(self.args.linux_app,self.build,custom_rtl=user_rtl_res is not None,rebuild=getattr(self.args,'rebuild',False),stop_event=self.check)
    except UserFirmwareError as e:
     raise Failure(str(e))from e
    self.data['user_linux_app']=linux_app_res.to_manifest_dict()
    self.emit(f"Linux app overlay {'cached' if linux_app_res.cache_hit else 'built'}: kind={linux_app_res.app_kind} cache={linux_app_res.cache_key[:12]}")
    self.save();self.check()
   elif self.args.profile=='linux'and user_rtl_res is not None:
    from tools.user_firmware import UserFirmwareError,prepare_linux_custom_pl_boot
    try:
     linux_boot_elf=prepare_linux_custom_pl_boot(self.build,rebuild=getattr(self.args,'rebuild',False),stop_event=self.check)
    except UserFirmwareError as e:
     raise Failure(str(e))from e
    self.data['user_linux_boot']=str(linux_boot_elf)
    self.emit(f"Linux custom-PL boot shim ready: {linux_boot_elf.name}")
    self.save();self.check()
   pacing=resolve_pacing(self.args)
   self.data['pl_pacing']=pacing
   if getattr(self.args,'init_zero',False):self.data['init_zero']=True
   gui=None
   if not self.args.headless:
    self.data['phase']='gui-starting';self.save()
    gui_cmd=[self.info['selected_bench'],'--socket',self.socket,'--launch-report',self.report,'--profile-label',self.args.profile+' / '+self.data['run_id']]
    if not getattr(self.args,'legacy_2d',False):gui_cmd+=['--pacing',pacing]
    if not getattr(self.args,'legacy_2d',False) and user_rtl_res is not None and user_rtl_res.pmod_ssd_hint:
     ssd_arg=user_rtl_res.pmod_ssd_hint.split(':',1)[1]if':'in user_rtl_res.pmod_ssd_hint else user_rtl_res.pmod_ssd_hint
     gui_cmd+=['--pmod-ssd',ssd_arg]
     self.data['pmod_ssd']=ssd_arg
    if not getattr(self.args,'legacy_2d',False) and user_rtl_res is not None and user_rtl_res.has_vga:
     gui_cmd+=['--vga-monitor']
     self.data['vga_monitor']=True
     self.emit('Custom RTL drives VGA (J10): Live VGA Monitor opened')
    if not getattr(self.args,'legacy_2d',False) and user_rtl_res is not None:
     bindings_tsv=getattr(user_rtl_res,'bindings_tsv_path',None)
     if bindings_tsv is not None and Path(bindings_tsv).is_file():gui_cmd+=['--rtl-bindings',str(bindings_tsv)]
    if not getattr(self.args,'legacy_2d',False) and user_rtl_res is not None and self.args.profile=='pl':gui_cmd+=project_args(self.args)
    gui=self.spawn('gui',gui_cmd,gui_env(self.args));self.wait_gui(gui)
    self.emit('First frame rendered; desktop visibility UNCONFIRMED. If visible, press F2 (3D bench: the Verify window visibility: F2 chip; legacy 2D bench: Window visible / F2). COPY MODE is a WSLg transport diagnostic, not a GPU success check.')
   args=[self.build/'vzlabctl','--socket',self.socket,*self.info['profiles'][self.args.profile]['args']]
   if self.args.profile!='pl':args+=['--uart-pty']
   if self.args.capture:args+=['--arm-evidence',self.out/'capture']
   if user_rtl_res is not None:args+=['--model',str(user_rtl_res.so_path)]
   if user_fw_res is not None:args+=['--firmware',str(user_fw_res.elf_path)]
   if linux_app_res is not None:
    args+=['--initramfs',str(linux_app_res.initramfs_path),'--guest-dtb',str(linux_app_res.dtb_path)]
    if linux_app_res.boot_elf_path is not None:args+=['--firmware',str(linux_app_res.boot_elf_path)]
   elif linux_boot_elf is not None:
    args+=['--firmware',str(linux_boot_elf)]
   args+=['serve'];self.data['phase']='supervisor-starting';self.save();sup=self.spawn('supervisor',args,supervisor_env(self.args));end=time.monotonic()+self.args.startup_timeout
   while True:
    self.check();self.pump()
    if sup.exited():raise Failure('Supervisor exited during startup; '+self.logs['supervisor'].last.decode(errors='backslashreplace'))
    if gui and gui.exited():raise Failure('GUI exited during supervisor startup')
    rc,text,snap=self.status()
    if snap and snap['boundary'] and snap['state']in(1,2):break
    if snap and snap['state']in(3,4):raise Failure('Worker startup failed: '+snap['diagnostic'])
    if time.monotonic()>end:raise Failure('Supervisor/settled-snapshot startup deadline; '+text[-2048:])
    self.pump(.03)
   if not self.args.paused:
    rc,text=self.command('resume')
    if rc:raise Failure('Resume not confirmed (not replayed): '+text[-2048:])
    self.data['initial_resume_outcome']=text[-4096:]
   self.data['phase']='active';self.save();self.emit('Owned session connected. Closing this window or Ctrl+C stops only this run.');self.emit('Inspect: '+shlex.join([sys.executable,str(Path(__file__).resolve()),'status',str(self.manifest)]))
   self.emit('Control: '+shlex.join([str(self.build/'vzlabctl'),'--socket',str(self.socket)])+' status|pause|resume|restart|shutdown')
   started=time.monotonic();next_status=0;good=time.monotonic();identity=None;visible=False;verdict='';last_frame=None;frame_progress=time.monotonic();stalled=False
   while True:
    self.check();self.pump(.05)
    if sup.exited():raise Failure('Supervisor exited; owned peers will be terminated/reaped. '+self.logs['supervisor'].last.decode(errors='backslashreplace'))
    if gui and gui.exited():
     status=os.waitid(os.P_PID,gui.pid,os.WEXITED|os.WNOWAIT|os.WNOHANG)
     if status.si_status:raise Failure('GUI failed: '+self.logs['gui'].last.decode(errors='backslashreplace'))
     break
    finished=self.args.duration and time.monotonic()-started>=self.args.duration
    if finished and gui:reason='requested duration completed';break
    if not finished and time.monotonic()<next_status:continue
    next_status=time.monotonic()+1
    rc,text,snap=self.status()
    if self.args.duration and self.args.headless:
     if snap and snap['state']in(3,4):
      raise Failure(('FAULTED'if snap['state']==3 else'SESSION LOST')+': '+snap['diagnostic'])
     if finished and (rc or not snap or snap['reply_status'] or not snap['boundary'] or snap['state']not in(1,2)):
      raise Failure('Final control status unavailable: '+text[-2048:])
    if not snap:
     if time.monotonic()-good>8:raise Failure('Control status unavailable; no pending command replayed. '+text[-2048:])
     continue
    good=time.monotonic();new=(snap['generation'],snap['state'],snap['uart_endpoint'])
    if new!=identity:
     self.emit('Generation '+str(snap['generation'])+' / '+{1:'paused',2:'running',3:'FAULTED',4:'SESSION LOST / stopped'}[snap['state']]+' / CPUs '+str(snap['cpus']))
     if snap['state']in(3,4):self.emit(snap['diagnostic']+'; use F9 or the printed control command restart, then explicitly resume the fresh paused session. Pending actions are not replayed.')
     if snap['uart_endpoint']:self.emit('UART (one reader, raw; fresh endpoint after restart): picocom --flow n --baud 115200 '+shlex.quote(snap['uart_endpoint']))
     identity=new;self.save()
    current='FAIL'if any(x in snap['diagnostic']for x in('VZLAB FAIL','Kernel panic','Oops:'))else'PASS'if'VZLAB PASS'in snap['diagnostic']else''
    if current and(current!=verdict or self.data.get('verdict_generation')!=snap['generation']):self.emit('Guest '+current+': '+snap['diagnostic']);verdict=current;self.data['verdict_generation']=snap['generation']
    if current=='FAIL'and not any(x['generation']==snap['generation']for x in self.data['guest_failures']):
     self.data['guest_failures'].append(dict(generation=snap['generation'],diagnostic=snap['diagnostic']));self.data['guest_failures']=self.data['guest_failures'][-16:]
    self.data['guest_verdict']=current or 'pending'if self.args.profile!='pl'else'not applicable'
    if finished:
     if any(x['generation']==snap['generation']for x in self.data['guest_failures']):
      self.data['guest_verdict']='FAIL'
      raise Failure('Guest failure retained for final generation')
     reason='requested duration completed'
     break
    if gui:
     try:report=json.loads(self.report.read_text())
     except(OSError,ValueError):report={}
     if report.get('pid')==gui.pid:
      self.data['gui']=report;atomic_json(self.out/'window.json',report)
      if report.get('frames')!=last_frame:last_frame=report.get('frames');frame_progress=time.monotonic();stalled=False
      self.data['render_stalled']=time.monotonic()-frame_progress>8
      if self.data['render_stalled']and not stalled:stalled=True;self.emit('GUI frame progress stalled; visibility/usability unconfirmed. Control remains independent; Ctrl+C cleans this owned run.')
      if report.get('visibility_confirmed')is True and not visible:visible=True;self.data['visibility']='operator-confirmed';self.emit('Operator confirmed visible window. This records the explicit acknowledgement, not an automated desktop proof.')
    self.save()
  except Cancelled as e:result=128+self.cancel;reason=str(e);self.emit(reason)
  except Exception as e:result=1;reason=str(e);self.emit('Launch failed: '+reason)
  finally:
   if not result and self.data.get('guest_verdict')=='FAIL':result=1;reason='guest reported failure; retained per-generation diagnostic'
   self.data['phase']='stopping';self.data['reason']=reason
   try:
    self.data['display_after_window']=display_environment();self.save()
    if self.report.exists():
     report=json.loads(self.report.read_text());gui_pid=self.data['children'].get('gui',{}).get('pid')
     if report.get('pid')==gui_pid:
      self.data['gui']=report;atomic_json(self.out/'window.json',report)
      if report.get('visibility_confirmed')is True:self.data['visibility']='operator-confirmed'
   except Exception as e:self.diagnostic_errors.append('retaining report: '+str(e))
   # A report/log I/O error must never bypass actual owned-process cleanup.
   try:self.cleanup()
   except Exception as e:self.cleanup_errors.append(str(e))
   if self.cleanup_errors or self.diagnostic_errors:result=1
   self.data['phase']='finished'if not result else'cancelled'if result>=128 else'failed';self.data['exit_code']=result;self.data['cleanup']=dict(complete=not self.cleanup_errors,errors=self.cleanup_errors,runtime_removed=not self.runtime.exists());self.data['diagnostic_errors']=self.diagnostic_errors;self.data['log_tails']={k:v.last.decode(errors='backslashreplace')for k,v in self.logs.items()}
   try:self.save()
   except Exception as e:result=1;print('Final report write failed: '+str(e),file=sys.stderr)
   try:self.emit('Session ended: '+reason+'; cleanup '+('complete'if not self.cleanup_errors else'INCOMPLETE')+'; report '+str(self.manifest))
   except OSError as e:result=1;print('Final log write failed: '+str(e),file=sys.stderr)
   self.log.close()
   for log in self.logs.values():log.close()
   self.selector.close()
   for sig,handler in old_handlers.items():signal.signal(sig,handler)
  return result
 def cleanup(self):
  def drain(timeout):
   try:self.pump(timeout)
   except OSError as e:
    message='cleanup log I/O: '+str(e)
    if message not in self.diagnostic_errors:self.diagnostic_errors.append(message)
    if timeout:time.sleep(min(timeout,.02))
  # Leader identities remain unreaped until all signals to their groups finish.
  for child in reversed(self.children):
   try:
    if child.role=='supervisor'and not child.exited():
     try:self.command('stop',cleanup=True)
     except Exception:pass
     end=time.monotonic()+1
     while not child.exited()and time.monotonic()<end:drain(.02)
    child.group_signal(signal.SIGTERM);child.group_signal(signal.SIGCONT);end=time.monotonic()+.7
    while not child.exited()and time.monotonic()<end:drain(.02)
    # Kill remaining owned descendants, including orphans after supervisor loss.
    child.group_signal(signal.SIGKILL);child.process.wait(timeout=2);child.reaped=True;self.data['children'][child.role]['exit_code']=child.process.returncode;reap_group(child.pid,time.monotonic()+2);drain(0)
   except Exception as e:self.cleanup_errors.append(child.role+': '+str(e))
   finally:
    try:child.close()
    except OSError as e:self.cleanup_errors.append(child.role+': pidfd close: '+str(e))
    stream=child.process.stdout
    if stream and not stream.closed:
     try:self.selector.unregister(stream)
     except KeyError:pass
     # Children are gone; drain the bounded remaining pipe, then close our FD.
     for _ in range(16):
      try:b=os.read(stream.fileno(),8192)
      except BlockingIOError:break
      if not b:break
      log=self.logs.get(child.role)
      if log is not None:
       try:log.write(b)
       except OSError as e:self.diagnostic_errors.append('log tail: '+str(e));break
     stream.close()
  if not self.cleanup_errors:
   for p in self.runtime.iterdir():p.unlink()
   self.runtime.rmdir()

def inspect_report(d,build):
 if not isinstance(d,dict) or type(d.get('schema'))is not int or d['schema']!=1:
  raise Failure('Expected a schema 1 session report')
 print(json.dumps(d,indent=2))
 if build is None:return 0
 # The report selects neither the executable nor the installation for a live probe.
 ctl=build.resolve(strict=True)/'vzlabctl'
 children=d.get('children')
 supervisor=children.get('supervisor')if isinstance(children,dict)else None
 pid=supervisor.get('pid')if isinstance(supervisor,dict)else None
 launcher=d.get('launcher_pid');start=d.get('launcher_start')
 if (d.get('phase')!='active' or d.get('profile')not in PROFILES or
     type(pid)is not int or pid<=0 or type(launcher)is not int or launcher<=0 or
     not isinstance(start,str) or not re.fullmatch(r'[0-9]+',start) or
     not isinstance(d.get('runtime'),str) or not isinstance(d.get('socket'),str) or
     not isinstance(d.get('run_id'),str) or not re.fullmatch(r'[0-9a-f]{12}',d['run_id'])):
  raise Failure('Invalid or inactive live session report')
 if process_start(launcher)!=start:raise Failure('Launcher identity unavailable or stale')
 runtime=Path(d['runtime']);endpoint=runtime/'control'
 if (not runtime.is_absolute() or runtime.resolve(strict=True)!=runtime or
     not runtime.name.startswith('vzlab-launch-') or str(endpoint)!=d['socket']):
  raise Failure('Invalid runtime or control socket path')
 directory=runtime.lstat();sock=endpoint.lstat()
 if (not stat.S_ISDIR(directory.st_mode) or directory.st_uid!=os.geteuid() or directory.st_mode&0o077 or
     not stat.S_ISSOCK(sock.st_mode) or sock.st_uid!=os.geteuid() or sock.st_mode&0o077):
  raise Failure('Untrusted control endpoint permissions')
 with socket.socket(socket.AF_UNIX,socket.SOCK_SEQPACKET)as probe:
  probe.settimeout(1);probe.connect(str(endpoint))
  peer,uid,_=struct.unpack('3i',probe.getsockopt(socket.SOL_SOCKET,socket.SO_PEERCRED,struct.calcsize('3i')))
  if peer!=pid or uid!=os.geteuid():raise Failure('Control endpoint owner mismatch')
  proc=Path('/proc')/str(peer)
  parent=int((proc/'stat').read_text().rsplit(')',1)[1].split()[1])
  if parent!=launcher or not (proc/'exe').samefile(ctl) or process_start(launcher)!=start:
   raise Failure('Supervisor does not belong to this launcher and trusted build')
 rc,text=capture([ctl,'--socket',endpoint,'status']);print(text);return rc

def main():
 if len(sys.argv)>1 and sys.argv[1]=='_exec':
  try:owned_exec(int(sys.argv[2]),sys.argv[3:])
  except Exception as e:print('owned exec:',e,file=sys.stderr);return 70
 if sys.platform!='linux':raise Failure('Launcher requires the existing Linux pidfd process-ownership profile')
 prctl(36,1) # This process adopts only its own descendants, never sibling agents.
 if len(sys.argv)>1 and sys.argv[1]=='status':
  p=argparse.ArgumentParser();p.add_argument('status');p.add_argument('manifest',type=Path)
  p.add_argument('--build',type=Path,help='trusted local installation for live interrogation (default: offline)')
  a=p.parse_args()
  return inspect_report(json.loads(a.manifest.read_text()),a.build)
 doctor=len(sys.argv)>1 and sys.argv[1]=='doctor'
 if doctor:sys.argv.pop(1)
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--build',type=Path,required=True);p.add_argument('--profile',choices=PROFILES+('arm',),default='pl');p.add_argument('--headless',action='store_true');p.add_argument('--legacy-2d',action='store_true',help='launch legacy 2D bench (vzlab-bench) instead of default 3D Studio bench (vzlab-bench-3d)');p.add_argument('--paused',action='store_true');p.add_argument('--output',type=Path);p.add_argument('--backend',choices=['auto','x11','wayland'],default='auto');p.add_argument('--software',action='store_true');p.add_argument('--init-zero',action='store_true',help='initialize PL registers/memories to deterministic 0 instead of hostile-init 1');p.add_argument('--pacing',choices=['auto','realtime','max'],default='auto',help='PL simulation pacing (auto=realtime in interactive PL GUI, max otherwise)');p.add_argument('--gpu',choices=['auto','nvidia','amd'],default='auto',help='GPU offload preference for interactive 3D bench (auto|nvidia|amd)');p.add_argument('--capture',action='store_true');p.add_argument('--duration',type=float,default=0);p.add_argument('--startup-timeout',type=float,default=12);p.add_argument('--frame-timeout',type=float,default=10);p.add_argument('--control-timeout',type=float,default=3);p.add_argument('--probe',action='store_true',help='doctor only: render a brief owned bench window, without simulation')
 inputs=p.add_mutually_exclusive_group()
 inputs.add_argument('--xpr',type=Path,help='Vivado .xpr or .xpr.zip project')
 inputs.add_argument('--rtl',type=Path,help='custom Verilog/SystemVerilog/VHDL file or directory');p.add_argument('--top',help='top module or entity name for --rtl or --xpr');p.add_argument('--xdc',type=Path,help='Digilent ZedBoard Rev D.2 .xdc constraint file for --rtl or --xpr');p.add_argument('--vhdl-std',choices=('08','93','93c'),help='VHDL standard for --rtl or --xpr (08|93|93c)');p.add_argument('--firmware',type=Path,help='custom bare-metal ARM ELF, C/ASM source, or directory for --profile bare');p.add_argument('--linux-app',type=Path,help='custom Linux user-space self-contained C file or non-PIE static ARM32 ET_EXEC ELF for --profile linux');p.add_argument('--rebuild',action='store_true',help='bypass user RTL/firmware/Linux overlay caches and recompile');a=p.parse_args()
 if a.profile=='arm':a.profile='bare'
 custom=a.rtl or a.xpr
 if a.firmware and a.linux_app:p.error('--firmware cannot be combined with --linux-app')
 if a.firmware and a.profile!='bare':p.error('--firmware requires --profile bare')
 if a.linux_app and a.profile!='linux':p.error('--linux-app requires --profile linux')
 if doctor and(custom or a.firmware or a.linux_app):p.error('--rtl, --firmware, and --linux-app cannot be used with doctor')
 if custom and a.profile not in('pl','bare','linux'):p.error('--rtl or --xpr is supported only for --profile pl, bare, or linux')
 if a.xdc and a.profile!='pl':p.error('--xdc is only supported with --profile pl')
 if not custom and(a.top or a.xdc or a.vhdl_std):p.error('--top, --xdc, and --vhdl-std require --rtl or --xpr')
 if a.rtl and not a.xdc and a.profile=='pl':
  a.xdc=nearby_xdc(a.rtl)
  if a.xdc:print(f'Using pin constraints from {a.xdc}',flush=True)
 if a.rebuild and not(custom or a.firmware or a.linux_app):p.error('--rebuild requires --rtl, --firmware, or --linux-app')
 if any(not math.isfinite(x)or x<=0 or x>120 for x in(a.startup_timeout,a.frame_timeout,a.control_timeout))or not math.isfinite(a.duration)or a.duration<0:p.error('timeouts must be finite in (0,120], duration finite/nonnegative')
 if a.capture and a.profile=='pl':p.error('--capture uses the existing ARM capture path; PL capture remains a headless runner feature')
 if a.probe and a.headless:p.error('--probe needs a desktop bench, without --headless')
 if a.probe and not doctor:p.error('--probe is for doctor; normal launches wait for their own first frame')
 if doctor:
  info=display_environment();rc=0
  try:info['build_info']=preflight(a.build,a.profile,a.headless,a.backend,a.software,a.legacy_2d)
  except Exception as e:info['error']=str(e);rc=1
  if a.probe and not rc:
   out=a.output.resolve()if a.output else a.build.resolve()/'lab-diagnostics'/('probe-'+secrets.token_hex(4));out.mkdir(mode=0o700,parents=True,exist_ok=False)
   probe=[info['build_info']['selected_bench'],'--display-probe',out/'window.json'];child=Owned('probe',probe,gui_env(a));log=Log(out/'probe.log');end=time.monotonic()+a.frame_timeout
   try:
    os.set_blocking(child.process.stdout.fileno(),False)
    while not child.exited()and time.monotonic()<end:
     if select.select([child.process.stdout],[],[],.05)[0]:log.write(os.read(child.process.stdout.fileno(),8192))
    if not child.exited():raise Failure('display probe deadline')
    report=json.loads((out/'window.json').read_text());
    if report.get('pid')!=child.pid or report.get('frames',0)<3:raise Failure('probe did not report three frames for its owned process')
    status=os.waitid(os.P_PID,child.pid,os.WEXITED|os.WNOWAIT|os.WNOHANG);
    if status.si_status:raise Failure('display probe exited with status '+str(status.si_status))
    info['probe']=report
   except Exception as e:info['probe_error']=str(e);rc=1
   finally:info['display_after_probe']=display_environment();child.group_signal(signal.SIGKILL);child.process.wait(timeout=2);child.reaped=True;reap_group(child.pid,time.monotonic()+2);child.close();child.process.stdout.close();log.close();atomic_json(out/'doctor.json',info)
  elif a.output:a.output.mkdir(mode=0o700,parents=True,exist_ok=False);atomic_json(a.output/'doctor.json',info)
  print(json.dumps(info,indent=2));return rc
 return Run(a).run()
if __name__=='__main__':
 try:sys.exit(main())
 except(KeyboardInterrupt,Failure,OSError,ValueError)as e:print('Lab:',e,file=sys.stderr);sys.exit(1)
