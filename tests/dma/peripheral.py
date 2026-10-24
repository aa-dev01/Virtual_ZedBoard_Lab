#!/usr/bin/env python3
"""Fresh role-aware native/compiled DMA qualification, independent beat assertions."""
import argparse,json,os,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tools'))
from vhdl_provenance import ghdl_identity
SEEDS=[1701,2111,3109,4111,5113,6101,7103,8111,9103,10111,11113,12101,13103,14107,15101,16111]
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--defect',choices=['native','premature','corrupt'],default='native');a=p.parse_args();b=a.build.resolve()
 out=(Path(os.environ['VZLAB_DMA_TEST_OUTPUT']) if os.getenv('VZLAB_DMA_TEST_OUTPUT') else b/'dma-qualification')/a.defect;
 if out.exists() and any(out.iterdir()):
  import time
  out.rename(out.with_name(out.name+".previous-"+str(time.time_ns())))
 out.mkdir(parents=True,exist_ok=True)
 rows=[];checks=[];v=[0]*16
 keys=dict(reset=1,active=2,awaddr=3,awvalid=4,data=5,strb=6,wvalid=7,bready=8,araddr=9,arvalid=10,rready=11,ready=12,response=13,error=14,read_data=15)
 def cycle(**kw):
  for k,n in kw.items():v[keys[k]]=n
  v[0]=0;rows.append(v.copy());v[0]=1;rows.append(v.copy());return len(rows)-1
 def check(i,f,n,label):checks.append((i,f,n,label))
 def write(addr,data,response=0):
  cycle(awaddr=addr,awvalid=1,data=data,strb=15,wvalid=0,bready=0)
  cycle(awvalid=0);cycle(wvalid=1);i=cycle(wvalid=0);check(i,13,1,'B valid');check(i,14,response,'B response')
  cycle();cycle(bready=1);cycle(bready=0)
 def read(addr,value):
  i=cycle(araddr=addr,arvalid=1,rready=0);check(i,0,value,'independent register readback');check(i,16,1,'R valid');check(i,17,0,'R success')
  i=cycle(arvalid=0);check(i,0,value,'held read data');cycle(rready=1);cycle(rready=0)
 def request(write,address,offset,data=None):
  for _ in range(3):
   i=cycle();check(i,18,1,'held request under backpressure');check(i,19,write,'request direction');check(i,1,address,'RTL address sequence');check(i,6,offset,'RTL byte offset')
   check(i,21,0,'no premature IRQ')
   if data is not None:check(i,2,data,'RTL copied word')
  cycle(ready=1,active=1);cycle(ready=0)
 def response(data=0,error=0):
  for _ in range(4):i=cycle();check(i,20,1,'response wait');check(i,21,0,'no premature IRQ')
  i=cycle(response=1,read_data=data,error=error);cycle(response=0,active=0);return i
 cycle();cycle();cycle(reset=1);read(0,0x56444d31);read(20,0);read(24,0);read(40,0)
 for n in (4,16,64):
  write(4,0x1000);write(8,0x4000);write(12,n);write(28,n+91);write(32,1);write(16,1)
  for offset in range(0,n,4):
   value=((offset*777)^0x76543210)&0xffffffff
   request(0,0x1000+offset,offset);response(value);request(1,0x4000+offset,offset,value)
   response()
  i=cycle();check(i,8,2,'success after final write');check(i,9,n,'exact progress');check(i,21,1,'completion IRQ');read(20,2)
  write(16,1,response=2);write(36,1);read(20,0);i=cycle();check(i,21,0,'acknowledged IRQ')
 # Read error stops further work, then reset during response waits.
 write(16,1);request(0,0x1000,0);response(error=2);read(20,4);read(40,2);write(36,1)
 write(16,1);request(0,0x1000,0);cycle(reset=0,response=0,active=1);cycle(reset=1);read(20,16)
 write(16,1,response=2);cycle(active=0);read(20,0);write(4,0x1000);write(8,0x4000);write(12,4);write(16,1);request(0,0x1000,0);response(error=1);read(20,4)
 source=out/'pins.txt';source.write_text(''.join(' '.join(f'{x:08x}'for x in row)+'\n'for row in rows))
 ghdl=ghdl_identity()['path'];work=out/'work';work.mkdir(exist_ok=True)
 commands=[[ghdl,'-a','--std=08',f'--workdir={work}',str(b/'dma_generated/native/dma_registers.vhd'),str(ROOT/'designs/dma/lab_dma.vhd'),str(ROOT/'tests/dma/native_tb.vhd')],
 [ghdl,'-r','--std=08',f'--workdir={work}','dma_native_tb',f'-gINPUT_FILE={source}',f'-gOUTPUT_FILE={out}/reference.txt']]
 for cmd in commands:
  r=subprocess.run(cmd,capture_output=True,text=True,timeout=30);assert not r.returncode,r.stdout+r.stderr
 def load(path):
  try:return [[int(n,16)for n in line.split()]for line in path.read_text().splitlines()]
  except ValueError as e:raise AssertionError('unexpected unknown in expected-known DMA window')from e
 ref=load(out/'reference.txt')
 for i,f,n,label in checks:assert ref[i][f]==n,(label,i,f,hex(ref[i][f]),hex(n))
 runs=[]
 for mode,seed in [(0,1),(1,1),*[(2,s)for s in SEEDS]]:
  dest=out/f'compiled-{mode}-{seed}.txt';cmd=[str(b/'vzlab-dma-model-probe'),str(b/f'vzlab_dma_{a.defect}.so'),str(mode),str(seed),str(source),str(dest)];commands.append(cmd);subprocess.run(cmd,check=True,timeout=20)
  actual=load(dest);assert len(actual)==len(ref);mismatches=sum(x!=y for r,s in zip(ref,actual)for x,y in zip(r,s));failures={label for i,f,n,label in checks if actual[i][f]!=n}
  if a.defect=='native':assert not mismatches and not failures,(mismatches,failures)
  else:assert mismatches and ('no premature IRQ' if a.defect=='premature' else 'RTL copied word')in failures,('mutant escaped specific assertion',failures)
  runs.append(dict(mode=mode,seed=seed,comparisons=len(ref)*22,mismatches=mismatches,assertions=len(checks),detected=sorted(failures)))
 (out/'results.json').write_text(json.dumps(dict(commands=commands,runs=runs,roles='all outputs expected-known after explicit cold reset',window='5ns settled half-cycles; stimulus set on low clock, not edge-coincident',defect=a.defect),indent=2)+'\n')
 print('PASS DMA native/compiled',a.defect,len(runs),'initializations',sum(r['comparisons']for r in runs),'comparisons')
if __name__=='__main__':main()
