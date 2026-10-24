"""Bounded production Linux sessions, shared by headless and display checks."""
import hashlib,json,os,re,subprocess,tempfile,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
def complete_console(text):
    """A UART read/file append can end at any byte, including inside a verdict."""
    end=text.rfind('\n')
    return text[:end+1] if end>=0 else ''

class Session:
    def __init__(self,build,out,extra=(),launch_mode="--linux"):
        self.build=Path(build).resolve();self.out=Path(out).resolve()
        # QEMU logs append within a generation. A repeated local invocation must
        # never mistake an earlier run's PASS or IRQ events for current evidence.
        # Preserve that attempt beside the fresh destination rather than deleting it.
        if self.out.exists() and any(self.out.iterdir()):
            self.out.rename(self.out.with_name(self.out.name+'.previous-'+str(time.time_ns())))
        self.out.mkdir(parents=True,exist_ok=True)
        self.temp=tempfile.TemporaryDirectory(prefix='vzlinux-');self.socket=str(Path(self.temp.name)/'control');self.base=[str(self.build/'vzlabctl'),'--socket',self.socket];self.extra=list(map(str,extra));self.launch_mode=launch_mode;
        if os.getenv("VZLAB_TEST_UART_PTY")=="1" and "--uart-pty"not in self.extra:self.extra.append("--uart-pty")
        self.commands=[];self.measurements=[]
    def __enter__(self):
        self.log=(self.out/'supervisor.log').open('w');cmd=self.base+[self.launch_mode,'--arm-evidence',str(self.out/'sessions'),*self.extra,'serve'];self.commands.append(cmd)
        self.process=subprocess.Popen(cmd,stdout=self.log,stderr=self.log);end=time.monotonic()+8
        try:
            while 'worker_started'not in(self.out/'supervisor.log').read_text():
                if self.process.poll()is not None:raise RuntimeError((self.out/'supervisor.log').read_text())
                if time.monotonic()>end:raise RuntimeError('Linux pair setup deadline')
                time.sleep(.01)
        except BaseException as e:
            self.__exit__(type(e),e,e.__traceback__);raise
        return self
    def control(self,*args,ok=True,timeout=5):
        cmd=self.base+list(map(str,args));self.commands.append(cmd);start=time.monotonic();r=subprocess.run(cmd,capture_output=True,text=True,timeout=timeout)
        self.measurements.append(dict(command=list(map(str,args)),returncode=r.returncode,wall_ms=(time.monotonic()-start)*1000))
        with(self.out/'control.log').open('a')as f:f.write('$ '+' '.join(cmd)+'\n'+r.stdout+r.stderr)
        if ok and r.returncode:raise RuntimeError(r.stdout+r.stderr)
        return r.stdout+r.stderr
    def status(self):
        text=self.control('status');meta={k:int(v)for k,v in re.findall(r'(generation|pid|qemu_pid|time_ps|state|mode|cpus)=(\d+)',text)}
        signals={int(n):int(v)for n,v in re.findall(r'signal=(\d+) bits=(\d+)',text)}
        return meta,signals,text
    def uart(self):return '\n'.join(p.read_text()for p in sorted((self.out/'sessions').glob('*/uart.log')))
    def boot(self,expect=None,timeout=180):
        generation=self.status()[0]['generation'];self.control('resume');start=time.monotonic();end=start+timeout
        while time.monotonic()<end:
            # Latest boot must be checked alone after a cold restart.
            path=self.out/'sessions'/str(generation)/'uart.log';text=complete_console(path.read_text())if path.exists()else''
            if expect and 'VZLAB FAIL LINUX-UIO'in text:
                assert '"assertion":"'+expect+'"'in text,text[-2000:];return time.monotonic()-start
            if 'VZLAB PASS LINUX-UIO'in text:
                assert expect is None,'deliberate defect passed Linux';return time.monotonic()-start
            if 'VZLAB FAIL'in text or 'Kernel panic'in text or 'Oops:'in text:raise AssertionError(text[-3500:])
            assert self.process.poll()is None,'Linux supervisor exited during boot';time.sleep(.05)
        raise AssertionError('Linux boot/test deadline; last UART:\n'+text[-3500:])
    def __exit__(self,kind,value,tb):
        try:
            if self.process.poll()is None:self.control('stop',timeout=8);self.process.wait(timeout=3)
        except Exception as e:
            (self.out/'cleanup-diagnostic.txt').write_text(str(e)+'\n')
            if kind is None:raise
        finally:
            if self.process.poll()is None:self.process.terminate()
            try:self.process.wait(timeout=3)
            except subprocess.TimeoutExpired:self.process.kill();self.process.wait()
            self.log.close();self.temp.cleanup()
            (self.out/'session.json').write_text(json.dumps(dict(commands=self.commands,measurements=self.measurements,success=kind is None),indent=2)+'\n')
