#!/usr/bin/env python3
"""Actual display, pending-DMA strict direct GDB gate and production paired restart."""
import argparse,hashlib,json,os,re,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session
from debugger import GdbHalt

def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();b=a.build.resolve();out=a.output.resolve()
 assert os.getenv('DISPLAY')or os.getenv('WAYLAND_DISPLAY'),'Blocked: actual display unavailable; DMA GUI remains unqualified'
 gdb=None;bench=None
 with Session(b,out,['--smp'])as s:
  images=Path(s.temp.name)/'images';images.mkdir()
  with(out/'gui.log').open('w')as glog:
   try:
    cmd=[str(b/'vzlab-bench'),'--socket',s.socket,'--smp-smoke',str(images)];s.commands.append(cmd);bench=subprocess.Popen(cmd,stdout=glog,stderr=glog);end=time.monotonic()+600
    while bench.poll()is None and time.monotonic()<end:
     if(images/'gdb-request').exists()and gdb is None:
      paths=re.findall(r'gdb="([^"]+)"',(out/'supervisor.log').read_text());assert paths
      kernel=Path(json.loads((ROOT/'.deps/phase2d/receipt.json').read_text())['vmlinux'])
      gdb=GdbHalt(kernel,paths[-1],out/'debugger',breakpoint='lab_dma_started',cpu_count=2);s.commands.append(gdb.command)
     if gdb:gdb.publish(images/'gdb-halted',timeout=180)
     time.sleep(.01)
    text=(out/'gui.log').read_text();assert bench.poll()==0,text
    for expected in('DMA GUI PASS','external strict GDB confirms pending DMA breakpoint','real Linux DMA PASS','real Linux control-to-HDL-to-GPIO','DMA QEMU peer loss visible','fresh DMA generation PASS'):
     assert expected in text,(expected,text)
    assert gdb is not None;assert gdb.ready()['cpu_count']==2;gdb.close();gdb=None
    code='from PIL import Image;from pathlib import Path;import sys\nfor p in Path(sys.argv[1]).glob("*.ppm"): Image.open(p).save(Path(sys.argv[2])/(p.stem+".png"))'
    subprocess.run(['/usr/bin/python3','-c',code,str(images),str(out)],check=True,timeout=10)
    shots={f.name:hashlib.sha256(f.read_bytes()).hexdigest()for f in out.glob('dma-*.png')};assert len(shots)==7,shots
    pause=int(re.search(r'DMA GDB pause confirmation_ns=(\d+)',text).group(1));frames,gap=map(int,re.search(r'DMA GUI PASS frames=(\d+) max_frame_gap_ns=(\d+)',text).groups())
    (out/'results.json').write_text(json.dumps(dict(passed=True,author_execution=True,pause_ns=pause,frames=frames,max_frame_gap_ns=gap,screenshots_sha256=shots,backend=[l for l in text.splitlines()if l.startswith(('SDL driver=','OpenGL renderer=','OpenGL version='))],scope='Actual display/SDL input, two active CPUs, real Linux coherent DMA/RTL, strict GDB pending breakpoint and paired restart. No manual/Wayland/high-DPI qualification.'),indent=2)+'\n');print('PASS actual DMA GUI pause_ms',pause/1e6,'frames',frames)
   finally:
    if gdb:gdb.close(checked=False)
    if bench and bench.poll()is None:bench.terminate();bench.wait(timeout=3)
if __name__=='__main__':main()
