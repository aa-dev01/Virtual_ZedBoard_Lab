#!/usr/bin/env python3
"""Actual-display Linux/RTL bench, SDL controls, peer loss and real GDB halt."""
import argparse,hashlib,json,os,re,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session
def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();b=a.build.resolve();out=a.output.resolve();out.mkdir(parents=True,exist_ok=True)
    assert os.getenv('DISPLAY')or os.getenv('WAYLAND_DISPLAY'),'Blocked: no actual display; Linux GUI unqualified'
    gdb=None;bench=None
    with Session(b,out)as s:
        images=Path(s.temp.name)/'images';images.mkdir()
        with(out/'gui.log').open('w')as glog,(out/'gdb.log').open('w')as dbg:
            try:
                cmd=[str(b/'vzlab-bench'),'--socket',s.socket,'--linux-smoke',str(images)];s.commands.append(cmd)
                bench=subprocess.Popen(cmd,stdout=glog,stderr=glog);end=time.monotonic()+210
                while bench.poll()is None and time.monotonic()<end:
                    if(images/'gdb-request').exists()and gdb is None:
                        paths=re.findall(r'gdb="([^"]+)"',(out/'supervisor.log').read_text());assert paths
                        cmd=['gdb','-q','--nx',str(ROOT/'.deps/phase2b/install/vmlinux')];s.commands.append(cmd)
                        gdb=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=dbg,stderr=dbg,text=True)
                        gdb.stdin.write(f'set pagination off\nset confirm off\ntarget remote {paths[-1]}\ninfo registers pc cpsr\nx/i $pc\nprintf "VZLAB_LINUX_GDB_HALTED\\n"\n');gdb.stdin.flush()
                    if gdb and 'VZLAB_LINUX_GDB_HALTED'in(out/'gdb.log').read_text():(images/'gdb-halted').touch()
                    time.sleep(.01)
                text=(out/'gui.log').read_text();assert bench.poll()==0,text
                for expected in('Linux GUI PASS','real Linux PID1 UIO PASS','switch sampled by Linux through RTL','PL button sampled by Linux','external real Linux GDB halt confirmed','Linux QEMU peer loss visible'):
                    assert expected in text,(expected,text)
                code='from PIL import Image;from pathlib import Path;import sys\nfor p in Path(sys.argv[1]).glob("*.ppm"): Image.open(p).save(Path(sys.argv[2])/(p.stem+".png"))'
                subprocess.run(['/usr/bin/python3','-c',code,str(images),str(out)],check=True,timeout=10)
                shots={f.name:hashlib.sha256(f.read_bytes()).hexdigest()for f in out.glob('linux-*.png')};assert len(shots)==8,shots
                pause=int(re.search(r'Linux GDB pause confirmation_ns=(\d+)',text).group(1));frames,gap=map(int,re.search(r'Linux GUI PASS frames=(\d+) max_frame_gap_ns=(\d+)',text).groups())
                (out/'results.json').write_text(json.dumps(dict(passed=True,pause_ns=pause,frames=frames,max_frame_gap_ns=gap,screenshots_sha256=shots,backend=[l for l in text.splitlines()if l.startswith(('SDL driver=','OpenGL renderer=','OpenGL version='))],qualification='Actual display, SDL input, production Linux/RTL path and external GDB; no manual/Wayland/high-DPI qualification'),indent=2)+'\n')
                print('PASS actual Linux GUI',b.name,'pause_ms',pause/1e6,'frames',frames,flush=True)
            finally:
                if gdb and gdb.poll()is None:
                    try:gdb.stdin.write('quit\n');gdb.stdin.flush();gdb.wait(timeout=2)
                    except (BrokenPipeError,subprocess.TimeoutExpired):gdb.kill();gdb.wait()
                if bench and bench.poll()is None:bench.terminate();bench.wait(timeout=3)
if __name__=='__main__':main()
