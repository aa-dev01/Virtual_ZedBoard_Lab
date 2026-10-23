#!/usr/bin/env python3
"""Actual-display ARM/PL GUI, real QEMU loss and direct GDB halt."""
import argparse,hashlib,json,os,re,subprocess,tempfile,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    b=a.build.resolve();out=a.output.resolve();out.mkdir(parents=True,exist_ok=True)
    if not(os.getenv('DISPLAY')or os.getenv('WAYLAND_DISPLAY')):raise SystemExit('Blocked: no actual display; ARM GUI not qualified')
    with tempfile.TemporaryDirectory(prefix='vzag-')as d:
        sock=d+'/control';images=Path(d)/'images';images.mkdir();children=[];gdb=None
        launch=[str(b/'vzlabctl'),'--socket',sock,'--arm','serve'];gui=[str(b/'vzlab-bench'),'--socket',sock,'--arm-smoke',str(images)];commands=[launch,gui]
        with(out/'supervisor.log').open('w')as log,(out/'gui.log').open('w')as glog,(out/'gdb.log').open('w')as dbg:
            try:
                supervisor=subprocess.Popen(launch,stdout=log,stderr=log);children.append(supervisor)
                bench=subprocess.Popen(gui,stdout=glog,stderr=glog);children.append(bench)
                end=time.monotonic()+50
                while time.monotonic()<end and bench.poll()is None:
                    if(images/'gdb-request').exists()and gdb is None:
                        paths=re.findall(r'gdb="([^"]+)"',(out/'supervisor.log').read_text());assert paths
                        cmd=['gdb','-q','--nx',str(b/'arm_generated/firmware.elf')];commands.append(cmd)
                        gdb=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=dbg,stderr=dbg,text=True);children.append(gdb)
                        gdb.stdin.write(f'set pagination off\nset confirm off\ntarget remote {paths[-1]}\ninfo registers pc cpsr\nprintf "VZLAB_GDB_HALTED\\n"\n');gdb.stdin.flush()
                    if gdb and 'VZLAB_GDB_HALTED'in(out/'gdb.log').read_text():(images/'gdb-halted').touch()
                    time.sleep(.01)
                assert bench.poll()==0,(out/'gui.log').read_text()
                text=(out/'gui.log').read_text();assert 'ARM GUI PASS'in text
                assert 'real firmware UART PASS'in text and 'external real GDB halt confirmed'in text
                r=subprocess.run([str(b/'vzlabctl'),'--socket',sock,'stop'],capture_output=True,text=True,timeout=3);assert r.returncode==0,r.stdout+r.stderr
                assert supervisor.wait(timeout=3)==0
            finally:
                if gdb and gdb.poll()is None:
                    gdb.stdin.write('quit\n');gdb.stdin.flush()
                for child in reversed(children):
                    if child.poll()is None:child.terminate()
                for child in reversed(children):
                    try:child.wait(timeout=3)
                    except subprocess.TimeoutExpired:child.kill();child.wait()
        code='from PIL import Image;from pathlib import Path;import sys\nfor p in Path(sys.argv[1]).glob("*.ppm"): Image.open(p).save(Path(sys.argv[2])/(p.stem+".png"))'
        subprocess.run(['/usr/bin/python3','-c',code,str(images),str(out)],check=True,timeout=10)
        screenshots={p.name:hashlib.sha256(p.read_bytes()).hexdigest()for p in out.glob('arm-*.png')};assert len(screenshots)==6,screenshots
        pause=int(re.search(r'ARM GDB pause confirmation_ns=(\d+)',text).group(1));frames,gap=map(int,re.search(r'ARM GUI PASS frames=(\d+) max_frame_gap_ns=(\d+)',text).groups())
        result=dict(passed=True,commands=commands,pause_ns=pause,frames=frames,max_frame_gap_ns=gap,screenshots_sha256=screenshots,
                    backend=[l for l in text.splitlines()if l.startswith(('SDL driver=','OpenGL renderer=','OpenGL version='))],
                    qualification='Actual display; SDL-injected input; real ARM/RTL, supervisor, peer death and GDB; no manual or Wayland qualification claim')
        (out/'results.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS ARM actual-display GUI',b.name,'pause_ms',pause/1e6,'frames',frames)
if __name__=='__main__':main()
