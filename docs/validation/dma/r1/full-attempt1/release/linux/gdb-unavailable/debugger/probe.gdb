python
import gdb,json,os,sys
BREAKPOINT=None
TARGET='/home/abdullah/projects/Virtual_ZedBoard_Lab/docs/validation/dma/r1/full-attempt1/release/linux/gdb-unavailable/unavailable-target'
ACK='/home/abdullah/projects/Virtual_ZedBoard_Lab/docs/validation/dma/r1/full-attempt1/release/linux/gdb-unavailable/debugger/stopped.json'
NONCE='b2d59501346f40c7a69beac49111213b'
stage="configuration"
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
        if int(gdb.newest_frame().read_register("pc"))!=expected:
            raise gdb.GdbError("did not stop at requested DMA-start PC")
    stage="stopped-target"
    inferior=gdb.selected_inferior()
    thread=gdb.selected_thread()
    if not inferior.is_valid() or inferior.connection is None or inferior.connection.type!="remote":
        raise gdb.GdbError("no connected remote inferior")
    if thread is None or not thread.is_valid() or not thread.is_stopped():
        raise gdb.GdbError("remote thread is not stopped")
    stage="registers"
    frame=gdb.newest_frame()
    pc=int(frame.read_register("pc"));cpsr=int(frame.read_register("cpsr"))
    if not (0<=pc<=0xffffffff and 0<=cpsr<=0xffffffff):
        raise gdb.GdbError("invalid ARM register width")
    gdb.execute("info registers pc cpsr")
    stage="pc-inspection"
    instructions=frame.architecture().disassemble(pc,count=1)
    if len(instructions)!=1 or instructions[0]["addr"]!=pc or not instructions[0]["asm"] or instructions[0]["length"]<=0:
        raise gdb.GdbError("PC instruction inspection failed")
    gdb.execute("x/i $pc")
    receipt=dict(nonce=NONCE,stopped=True,connection="remote",pc=pc,cpsr=cpsr,instruction=instructions[0],thread=thread.global_num)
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
