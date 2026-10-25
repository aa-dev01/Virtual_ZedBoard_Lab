#!/usr/bin/env python3
"""Fresh finite SPI role-aware observations and independent edge/data assertions."""
import argparse,json,os,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tools'))
from vhdl_provenance import ghdl_identity
SEEDS=[1701,2111,3109,4111,5113,6101,7103,8111,9103,10111,11113,12101,13103,14107,15101,16111]
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--defect',choices=['native','edge','corrupt','premature'],default='native');a=p.parse_args();b=a.build.resolve();out=(Path(os.getenv('VZLAB_SPI_TEST_OUTPUT',b/'spi-qualification'))/'vhdl'/a.defect)
 if out.exists():out=out.with_name(out.name+'.attempt-'+str(time.time_ns()))
 out.mkdir(parents=True);rows=[];checks=[];v=[0]*13;keys=dict(reset=1,awaddr=2,awvalid=3,data=4,strb=5,wvalid=6,bready=7,araddr=8,arvalid=9,rready=10,miso=11,known=12)
 def cycle(**kw):
  for k,n in kw.items():v[keys[k]]=n
  v[0]=0;rows.append(v.copy());v[0]=1;rows.append(v.copy());return len(rows)-1
 def check(i,f,n,label):checks.append((i,f,n,label))
 def write(addr,data,response=0):
  cycle(awaddr=addr,awvalid=1,data=data,strb=15,wvalid=0,bready=0);cycle(awvalid=0);cycle(wvalid=1);i=cycle(wvalid=0);check(i,6,1,'B valid');check(i,7,response,'B response');cycle();cycle(bready=1);cycle(bready=0)
 def read(addr,value):
  i=cycle(araddr=addr,arvalid=1,rready=0);check(i,0,value,'independent SPI readback');check(i,9,1,'R valid');check(i,10,0,'R success');cycle(arvalid=0);cycle();cycle(rready=1);cycle(rready=0)
 cycle();cycle();cycle(reset=1,known=1,miso=1);read(0,0x56535031);read(16,0);read(20,2);read(24,0)
 sent=[]
 for tx in [0x80,1,0xa5,0x5a,0,255]:
  write(20,1 if tx in(0x80,0xa5,0)else 2);write(4,1);write(8,tx);write(4,3);sent.append(tx)
  for k in range(40):cycle()
  read(12,255);read(16,18);write(4,2);write(4,6)
 # Active invalid MISO terminates with a declared error; deselected release is not sampled.
 cycle(known=0,miso=0);write(4,1);write(8,7);write(4,3)
 for _ in range(40):cycle()
 read(16,4);read(28,2);write(4,6);cycle(known=1)
 # Explicit cancellation/reset mid-byte, followed by a complete recovery byte.
 for command in (4,5):
  write(20,8);write(4,1);write(8,0x81);write(4,3);write(4,command)
  for _ in range(140):cycle()
  read(16,8 if command==4 else 0);write(4,6)
 write(20,2);write(4,1);write(8,0x3c);write(4,3);sent.append(0x3c)
 for _ in range(50):cycle()
 read(16,18);read(12,0);write(4,2)
 # Final falling edge is cycle35 relative to the START AW cycle.
 # The cancellation command commits3 clocks after its own AW capture.
 for clocks in (24,25,26):
  write(4,5);write(4,1);write(8,0xa5);write(4,3)
  for _ in range(clocks):cycle()
  write(4,4,response=0 if clocks<=25 else 2)
  for _ in range(8):cycle()
  read(16,8 if clocks<=25 else 18);read(24,0 if clocks<=25 else 1)
  if clocks==26:sent.append(0xa5)
 source=out/'pins.txt';source.write_text(''.join(' '.join(f'{n:08x}'for n in r)+'\n'for r in rows))
 ghdl=ghdl_identity()['path'];work=out/'work';work.mkdir();commands=[]
 def run(cmd):commands.append(list(map(str,cmd)));r=subprocess.run(cmd,capture_output=True,text=True,timeout=30);assert not r.returncode,r.stdout+r.stderr
 run([ghdl,'-a','--std=08',f'--workdir={work}',str(b/'spi_generated/native/spi_registers.vhd'),str(ROOT/'designs/spi/lab_spi.vhd'),str(ROOT/'tests/spi/native_tb.vhd')])
 def load(path):
  try:return [[int(x,16)for x in l.split()]for l in path.read_text().splitlines()]
  except ValueError as e:raise AssertionError('unexpected metavalue in expected-known SPI observation window')from e
 def failures(actual):
  bad={label for i,f,n,label in checks if actual[i][f]!=n};old=[0]*15;rises=falls=decoded=0;completed=[]
  for i,r in enumerate(actual):
   if not rows[i][1]:old=r;continue
   if not rows[i][0]:old=r;continue
   if not(old[1]&1)and(r[1]&1):rises=falls=decoded=0
   if r[11]and r[12]:bad.add('idle SCLK low')
   if old[12]and r[12]and old[13]!=r[13]:bad.add('MOSI stable while SCLK high')
   if not old[12]and r[12]:rises+=1;decoded=(decoded<<1)|r[13]
   if old[12]and not r[12]:falls+=1
   if r[14]and not(not old[12]and r[12]):bad.add('sample only rising SCLK')
   if not(old[1]&2)and(r[1]&2):
    if r[12]or rises!=8 or falls!=8:bad.add('completion after eighth falling edge')
    completed.append(decoded)
   old=r
  if completed!=sent:bad.add('MSB first complete MOSI bytes')
  return bad
 reference=out/'reference.txt';run([ghdl,'-r','--std=08',f'--workdir={work}','spi_native_tb',f'-gINPUT_FILE={source}',f'-gOUTPUT_FILE={reference}']);ref=load(reference);assert not failures(ref),failures(ref)
 defect={'native':0,'edge':1,'corrupt':2,'premature':3}[a.defect];specific={'edge':'sample only rising SCLK','corrupt':'independent SPI readback','premature':'completion after eighth falling edge'}
 if defect:
  dest=out/'native-defect.txt';run([ghdl,'-r','--std=08',f'--workdir={work}','spi_native_tb',f'-gDEFECT={defect}',f'-gINPUT_FILE={source}',f'-gOUTPUT_FILE={dest}']);bad=failures(load(dest));assert specific[a.defect]in bad,('native mutant escaped',bad)
 runs=[]
 for mode,seed in [(0,1),(1,1),*[(2,n)for n in SEEDS]]:
  dest=out/f'compiled-{mode}-{seed}.txt';run([str(b/'vzlab-spi-model-probe'),str(b/f'vzlab_spi_{a.defect}.so'),str(mode),str(seed),str(source),str(dest)]);actual=load(dest);assert len(actual)==len(ref);bad=failures(actual);mismatch=sum(x!=y for r,s in zip(ref,actual)for x,y in zip(r,s))
  if defect:assert specific[a.defect]in bad and mismatch,('compiled mutant escaped',bad)
  else:assert not mismatch and not bad,(mismatch,bad)
  runs.append(dict(mode=mode,seed=seed,comparisons=len(ref)*15,mismatches=mismatch,detected=sorted(bad)))
 (out/'results.json').write_text(json.dumps(dict(author_execution=True,defect=a.defect,commands=commands,runs=runs,assertions=len(checks),roles='all15 outputs expected-known after asserted reset; MISO known flag explicitly marks unsupported active X/Z; deselected release accepted',window='5ns settled half-cycles; inputs established on low clock, no edge-coincident reference input'),indent=2)+'\n');print('PASS SPI native/compiled',a.defect,len(runs),'runs',sum(r['comparisons']for r in runs),'comparisons')
if __name__=='__main__':main()
