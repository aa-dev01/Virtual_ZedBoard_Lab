"""Measure supervisor resources after actual accepted-controller sockets close.

Peer declares its socket before Shared, so C++ destroys Shared before closing the
accepted socket. No accepted controller sockets therefore means its per-client
mappings/eventfds have also been released. Never allow extra persistent FDs.
"""
import os,time
from pathlib import Path

def quiescent_fds(pid,control_path,timeout=2):
    end=time.monotonic()+timeout;directory=Path(f'/proc/{pid}/fd');last=[]
    while time.monotonic()<end:
        connections={}
        for line in Path(f'/proc/{pid}/net/unix').read_text().splitlines()[1:]:
            fields=line.split(maxsplit=7)
            if len(fields)==8 and fields[7]==str(control_path) and not(int(fields[3],16)&0x10000):connections[fields[6]]=fields[7]
        links={}
        for fd in directory.iterdir():
            try:links[fd.name]=os.readlink(fd)
            except FileNotFoundError:pass
        if {p.name for p in directory.iterdir()}!=set(links):continue
        last=[link for link in links.values()if link.startswith('socket:[')and link[8:-1]in connections]
        if not last:return len(links)
        time.sleep(.005)
    raise AssertionError('ASSERT controller peers did not quiesce: '+repr(last))

def no_fd_growth(pid,control_path,baseline):
    count=quiescent_fds(pid,control_path)
    assert count<=baseline,('ASSERT persistent descriptor growth',baseline,count)
    return count
