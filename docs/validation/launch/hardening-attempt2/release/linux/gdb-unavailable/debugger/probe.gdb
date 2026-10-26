python
import gdb,json,os,sys
EXPECTED_CPUS=1
BREAKPOINT=None
TARGET='/home/abdullah/projects/Virtual_ZedBoard_Lab/docs/validation/launch/hardening-attempt2/release/linux/gdb-unavailable/unavailable-target'
ACK='/home/abdullah/projects/Virtual_ZedBoard_Lab/docs/validation/launch/hardening-attempt2/release/linux/gdb-unavailable/debugger/stopped.json'
NONCE='26b6198db29640cf8bad8af30c08178a'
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
    if sys.stdin.readline()!="release\n":raise gdb.GdbError("premature debugger stdin EOF")
except BaseException as error:
    print("VZLAB_GDB_ERROR "+json.dumps(dict(stage=stage,error=str(error))),flush=True)
    gdb.execute("quit 1")
gdb.execute("quit 0")
end
