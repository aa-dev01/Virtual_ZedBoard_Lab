"""Direct GDB qualification with a conditional, per-process stopped-target receipt.

The GDB Python block propagates errors and only writes its receipt after attach,
thread state, target-register reads and instruction inspection succeed. The
parent also requires GDB to remain alive. stdin is a release token, not a list
of fall-through GDB commands. No custom RSP or SystemC calls are involved.
"""
import hashlib,json,os,shutil,subprocess,time,uuid
from pathlib import Path
class DebuggerFailure(RuntimeError):pass
class GdbHalt:
    def __init__(self,elf,target,directory,breakpoint=None,cpu_count=1):
        if cpu_count not in (1,2):raise ValueError("unsupported debugger CPU count")
        self.cpu_count=cpu_count
        self.out=Path(directory);self.out.mkdir(parents=True,exist_ok=False)
        self.nonce=uuid.uuid4().hex;self.ack=self.out/'stopped.json';self.log=self.out/'gdb.log';self.script=self.out/'probe.gdb'
        self.executable=Path(shutil.which('gdb')).resolve();self.started=time.monotonic();self.closed=False
        self.command=[str(self.executable),'-q','--nx','--batch','-iex','set debuginfod enabled off','-x',str(self.script),str(elf)]
        code='''python
import gdb,json,os,sys
stage="configuration"
def word(frame,name):
    value=frame.read_register(name)
    if value.type.sizeof!=4:raise gdb.GdbError("unexpected ARM register width: "+name)
    return int(value.cast(gdb.lookup_type("unsigned int")))
try:
    gdb.execute("set pagination off")
    gdb.execute("set confirm off")
    gdb.execute("set remotetimeout 3")
    stage="attach"
    gdb.execute("target remote "+TARGET)
    if BREAKPOINT is not None:
        stage="DMA-start breakpoint"
        expected=int(gdb.parse_and_eval("(unsigned int)&"+BREAKPOINT))
        gdb.Breakpoint("*"+str(expected),internal=True)
        gdb.execute("continue")
        if word(gdb.newest_frame(),"pc")!=expected:
            raise gdb.GdbError("did not stop at requested DMA-start PC")
    stage="stopped-target"
    inferior=gdb.selected_inferior()
    thread=gdb.selected_thread()
    if not inferior.is_valid() or inferior.connection is None or inferior.connection.type!="remote":
        raise gdb.GdbError("no connected remote inferior")
    if thread is None or not thread.is_valid() or not thread.is_stopped():
        raise gdb.GdbError("remote thread is not stopped")
    stage="CPU contexts"
    threads=inferior.threads()
    if len(threads)!=EXPECTED_CPUS:raise gdb.GdbError("expected "+str(EXPECTED_CPUS)+" CPU contexts, got "+str(len(threads)))
    contexts=[]
    for candidate in threads:
        if not candidate.is_valid() or not candidate.is_stopped():raise gdb.GdbError("CPU context is not stopped")
        candidate.switch();current=gdb.newest_frame()
        cpc=word(current,"pc");ccpsr=word(current,"cpsr")
        instruction=current.architecture().disassemble(cpc,count=1)
        if not(0<=cpc<=0xffffffff and 0<=ccpsr<=0xffffffff) or len(instruction)!=1 or instruction[0]["addr"]!=cpc or not instruction[0]["asm"]:raise gdb.GdbError("CPU register/PC inspection failed "+str((candidate.global_num,candidate.name,cpc,ccpsr,instruction)))
        contexts.append(dict(thread=candidate.global_num,ptid=candidate.ptid,name=candidate.name,pc=cpc,cpsr=ccpsr,instruction=instruction[0],stopped=True))
    if len({tuple(c["ptid"])for c in contexts})!=EXPECTED_CPUS:raise gdb.GdbError("duplicate CPU contexts")
    thread.switch()
    stage="registers"
    frame=gdb.newest_frame()
    pc=word(frame,"pc");cpsr=word(frame,"cpsr")
    if not (0<=pc<=0xffffffff and 0<=cpsr<=0xffffffff):
        raise gdb.GdbError("invalid ARM register width")
    gdb.execute("info registers pc cpsr")
    stage="pc-inspection"
    instructions=frame.architecture().disassemble(pc,count=1)
    if len(instructions)!=1 or instructions[0]["addr"]!=pc or not instructions[0]["asm"] or instructions[0]["length"]<=0:
        raise gdb.GdbError("PC instruction inspection failed")
    gdb.execute("x/i $pc")
    receipt=dict(nonce=NONCE,stopped=True,connection="remote",pc=pc,cpsr=cpsr,instruction=instructions[0],thread=thread.global_num,cpu_count=EXPECTED_CPUS,contexts=contexts)
    with open(ACK+".tmp","w") as stream:json.dump(receipt,stream)
    os.replace(ACK+".tmp",ACK)
    print("VZLAB_LINUX_GDB_HALTED "+json.dumps(receipt),flush=True)
    stage="hold"
    if sys.stdin.readline()!="release\\n":raise gdb.GdbError("premature debugger stdin EOF")
except BaseException as error:
    print("VZLAB_GDB_ERROR "+json.dumps(dict(stage=stage,error=str(error))),flush=True)
    gdb.execute("quit 1")
gdb.execute("quit 0")
end
'''
        definitions='EXPECTED_CPUS='+repr(cpu_count)+'\n'+'BREAKPOINT='+repr(breakpoint)+'\nTARGET='+repr(str(target))+'\nACK='+repr(str(self.ack))+'\nNONCE='+repr(self.nonce)+'\n'
        self.script.write_text(code.replace('import gdb,json,os,sys\n','import gdb,json,os,sys\n'+definitions))
        (self.out/'invocation.json').write_text(json.dumps(dict(command=self.command,gdb_sha256=hashlib.sha256(self.executable.read_bytes()).hexdigest(),gdb_version=subprocess.check_output([self.executable,'--version'],text=True).splitlines()[0],nonce=self.nonce),indent=2)+'\n')
        self.stream=self.log.open('w')
        try:self.process=subprocess.Popen(self.command,stdin=subprocess.PIPE,stdout=self.stream,stderr=self.stream,text=True)
        except BaseException:self.stream.close();raise
    def ready(self,timeout=6):
        # Exit code zero alone is never evidence. A formerly valid receipt must
        # also become unusable immediately if this debugger process exits.
        if self.process.poll()is not None:
            raise DebuggerFailure(f'debugger exited before release (status {self.process.returncode}): '+self.log.read_text()[-3000:])
        if self.ack.exists():
            data=json.loads(self.ack.read_text())
            if data.get('nonce')!=self.nonce or data.get('stopped')is not True or data.get('connection')!='remote' or not isinstance(data.get('pc'),int) or not isinstance(data.get('cpsr'),int) or data.get('instruction',{}).get('addr')!=data['pc']:
                raise DebuggerFailure('invalid stopped-target receipt')
            if data.get("cpu_count")!=self.cpu_count or len(data.get("contexts",[]))!=self.cpu_count or not all(c.get("stopped")for c in data["contexts"]):raise DebuggerFailure("incomplete CPU-context receipt")
            return data
        if time.monotonic()-self.started>timeout:raise DebuggerFailure('debugger attach/inspection deadline: '+self.log.read_text()[-3000:])
        return None
    def wait(self,timeout=6):
        while True:
            data=self.ready(timeout=timeout)
            if data:return data
            time.sleep(.01)
    def publish(self,path,timeout=6):
        data=self.ready(timeout=timeout)
        if data:Path(path).write_text(json.dumps(data)+'\n')
        return data
    def close(self,checked=True):
        if self.closed:return
        self.closed=True;error=None
        try:
            if self.process.poll()is None:
                self.process.stdin.write('release\n');self.process.stdin.flush();self.process.wait(timeout=3)
            if checked and self.process.returncode!=0:error=DebuggerFailure('debugger failed at release: '+self.log.read_text()[-3000:])
        except (BrokenPipeError,subprocess.TimeoutExpired)as e:error=e
        finally:
            if self.process.poll()is None:self.process.kill();self.process.wait(timeout=3)
            self.process.stdin.close();self.stream.close()
            (self.out/'cleanup.json').write_text(json.dumps(dict(pid=self.process.pid,returncode=self.process.returncode,reaped=self.process.poll()is not None),indent=2)+'\n')
        if checked and error:raise error
