#!/usr/bin/env python3
"""Finite wired-feedback fixture: native reference, seed comparison, independent assertions.
A compiled model paces MMIO/records the external stimulus, never supplies expected
values. Every path re-resolves its own output enables against those same drives.
The production C11 device is separately tested through SystemC and real QEMU.
"""
import argparse,ctypes as C,json,os,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tools'))
from vhdl_provenance import ghdl_identity
SEEDS=[1701,2111,3109,4111,5113,6101,7103,8111,9103,10111,11113,12101,13103,14107,15101,16111]
class Pins(C.Structure):_fields_=[(n,C.c_uint32)for n in ('awaddr','wdata','wstrb','araddr')]+[(n,C.c_uint8)for n in ('clk','reset','awvalid','wvalid','bready','arvalid','rready','scl','sda','ck','dk')]
NAMES='rdata status count error awready wready bvalid bresp arready rvalid rresp co ce do de sample high op reset'.split()
class Values(C.Structure):_fields_=[(n,C.c_uint32 if i<4 else C.c_uint8)for i,n in enumerate(NAMES)]
class Api(C.Structure):_fields_=[('version',C.c_uint32),('bytes',C.c_uint32),('create',C.CFUNCTYPE(C.c_void_p,C.c_uint32,C.c_uint32)),('destroy',C.CFUNCTYPE(None,C.c_void_p)),('eval',C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_uint64,C.POINTER(Pins),C.POINTER(Values),C.c_char_p,C.c_size_t))]
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--defect',choices=['native','edge','high','stretch','premature'],default='native');a=p.parse_args();b=a.build.resolve();out=Path(os.getenv('VZLAB_I2C_TEST_OUTPUT',b/'i2c-qualification'))/'vhdl'/a.defect
 if out.exists():out=out.with_name(out.name+'.attempt-'+str(time.time_ns()))
 out.mkdir(parents=True);lib=C.CDLL(str(b/'vzlab_i2c_native.so'));lib.vzlab_i2c_model_entry_v1.restype=C.POINTER(Api);api=lib.vzlab_i2c_model_entry_v1().contents;m=api.create(0,1);val=Values();err=C.create_string_buffer(256)
 initial=Pins();initial.reset=1;assert not api.eval(m,0,C.byref(initial),C.byref(val),err,256)
 v=[0]*15;v[11:]=[1,1,1,1];rows=[];checks=[];actor=None;physical=(1,1);rises=0;stretched=False;until=0;tick=0
 keys=dict(reset=1,awaddr=2,awvalid=3,data=4,strb=5,wvalid=6,bready=7,araddr=8,arvalid=9,rready=10,ec=11,ed=12,ck=13,dk=14)
 def half():
  nonlocal physical,rises
  pin=Pins(v[2],v[4],v[5],v[8],v[0],v[1],v[3],v[6],v[7],v[9],v[10],0,0,v[13],v[14])
  for _ in range(8):
   pin.scl=v[11]and not val.ce;pin.sda=v[12]and not val.de
   assert not api.eval(m,len(rows)*5000,C.byref(pin),C.byref(val),err,256),err.value
   if (pin.scl,pin.sda)==(bool(v[11]and not val.ce),bool(v[12]and not val.de)):break
  else:raise AssertionError('fixture feedback oscillation')
  new=(int(v[11]and not val.ce),int(v[12]and not val.de))
  if actor is not None and new[0]and not physical[0]:rises+=1
  physical=new;rows.append(v.copy())
 def cycle(**kw):
  nonlocal tick,stretched,until
  for k,n in kw.items():v[keys[k]]=n
  if actor is not None and not physical[0]:
   v[12]=(actor>>(7-rises))&1 if rises<8 and actor>=0 else 0 if rises==8 and actor<0 else 1
   if rises==8 and not stretched:stretched=True;until=tick+60
  if actor is not None:v[11]=int(tick>=until)
  v[0]=0;half();v[0]=1;half();tick+=1;return len(rows)-1
 def check(i,f,n,label):checks.append((i,f,n,label))
 def write(addr,data,response=0):
  cycle(awaddr=addr,awvalid=1,data=data,strb=15,wvalid=0,bready=0);cycle(awvalid=0);cycle(wvalid=1);i=cycle(wvalid=0);check(i,6,1,'B valid');check(i,7,response,'B response');cycle();cycle(bready=1);cycle(bready=0)
 def read(addr,n):
  i=cycle(araddr=addr,arvalid=1,rready=0);check(i,0,n,'independent register readback');check(i,9,1,'R valid');check(i,10,0,'R success');cycle(arvalid=0);cycle();cycle(rready=1);cycle(rready=0)
 def command(op,slave=None,error=0):
  nonlocal actor,rises,stretched,until
  actor=slave;rises=0;stretched=False;until=0;write(4,op)
  for _ in range(5000):
   if not val.status&1:break
   cycle()
  else:raise AssertionError('fixture finite deadline')
  read(16,4 if error else (2|(0 if op==2 else 16)));read(28,error);actor=None;v[11]=v[12]=1
 cycle();cycle();cycle(reset=1);read(0,0x56493231);read(16,0);read(20,4);read(32,4096)
 expected_count=0
 for tx,rx in [(0xa4,0x80),(0,1),(0xff,0xa5),(0x81,0x5a)]:
  command(1);write(8,tx);command(3,-1);expected_count+=1;command(1);write(8,0xa5);command(3,-1);expected_count+=1
  command(4,rx);expected_count+=1;read(12,rx);command(5,rx^255);expected_count+=1;read(12,rx^255);read(24,expected_count);command(2)
 # Known binary flags model unsupported active unknowns explicitly; never wildcard.
 command(1);cycle(dk=0);write(4,3);cycle();read(16,4);read(28,2);cycle(dk=1);write(4,7)
 # An external stuck-low source times out, then explicit reset and a new frame recover.
 write(32,32);cycle(ec=0);write(4,1)
 for _ in range(40):cycle()
 read(16,4);read(28,3);cycle(ec=1);write(4,7)
 for op in (6,7):
  command(1);write(20,16);actor=0x5a;rises=0;stretched=False;until=0;write(4,4)
  for _ in range(20):cycle()
  write(4,op);read(16,8 if op==6 else 0);actor=None;v[11]=v[12]=1;write(4,7)
 command(1);write(8,0xa4);command(3,-1);command(2)
 api.destroy(m);source=out/'external-pins.txt';source.write_text(''.join(' '.join(f'{n:08x}'for n in r)+'\n'for r in rows))
 ghdl=ghdl_identity()['path'];work=out/'work';work.mkdir();commands=[]
 def run(cmd):commands.append(list(map(str,cmd)));r=subprocess.run(cmd,capture_output=True,text=True,timeout=30);assert not r.returncode,r.stdout+r.stderr
 run([ghdl,'-a','--std=08',f'--workdir={work}',b/'i2c_generated/native/i2c_registers.vhd',ROOT/'designs/i2c/lab_i2c.vhd',ROOT/'tests/i2c/native_tb.vhd'])
 def load(path):
  try:return [[int(x,16)for x in l.split()]for l in path.read_text().splitlines()]
  except ValueError as e:raise AssertionError('unexpected unknown in expected-known window')from e
 def failures(actual):
  bad={label for i,f,n,label in checks if actual[i][f]!=n};prev=[0]*19;prev_lines=(1,1);rise=fall=0
  for i,r in enumerate(actual):
   c=int(rows[i][11]and not r[12]);d=int(rows[i][12]and not r[14])
   if rows[i][1]:
    if r[11]or r[13]:bad.add('open drain output zero')
    if not(prev[1]&1)and r[1]&1:rise=fall=0
    if r[17]>=3 and r[1]&1:
     if c and not prev_lines[0]:rise+=1
     if not c and prev_lines[0]:fall+=1
    if rows[i][0]:
     if r[15]and not prev_lines[0]:bad.add('sample only resolved high')
     if r[16]and not prev_lines[0]:bad.add('wait for resolved SCL high')
     if prev[1]&1 and not r[1]&1 and r[1]&2 and r[17]>=3:
      if rise!=9 or fall!=9:bad.add('completion after ninth fall')
    if r[17]>=3 and r[1]&1 and c and prev_lines[0]and d!=prev_lines[1]:bad.add('data stable high')
   prev=r;prev_lines=(c,d)
  return bad
 refpath=out/'reference.txt';run([ghdl,'-r','--std=08',f'--workdir={work}','i2c_native_tb',f'-gINPUT_FILE={source}',f'-gOUTPUT_FILE={refpath}']);ref=load(refpath);assert not failures(ref),failures(ref)
 defect={'native':0,'edge':1,'high':2,'stretch':3,'premature':4}[a.defect];specific={'edge':'sample only resolved high','high':'open drain output zero','stretch':'wait for resolved SCL high','premature':'completion after ninth fall'}
 if defect:
  path=out/'native-defect.txt';run([ghdl,'-r','--std=08',f'--workdir={work}','i2c_native_tb',f'-gDEFECT={defect}',f'-gINPUT_FILE={source}',f'-gOUTPUT_FILE={path}']);bad=failures(load(path));assert specific[a.defect]in bad,('native mutant escaped',bad)
 runs=[]
 for mode,seed in [(0,1),(1,1),*[(2,n)for n in SEEDS]]:
  path=out/f'compiled-{mode}-{seed}.txt';run([b/'vzlab-i2c-model-probe',b/f'vzlab_i2c_{a.defect}.so',str(mode),str(seed),source,path]);actual=load(path);assert len(actual)==len(ref);bad=failures(actual);mismatch=sum(x!=y for r,s in zip(ref,actual)for x,y in zip(r,s))
  if defect:assert specific[a.defect]in bad and mismatch,('compiled mutant escaped',bad)
  else:assert not mismatch and not bad,(mismatch,bad)
  runs.append(dict(mode=mode,seed=seed,comparisons=len(ref)*19,mismatches=mismatch,detected=sorted(bad)))
 (out/'results.json').write_text(json.dumps(dict(author_execution=True,defect=a.defect,commands=commands,runs=runs,assertions=len(checks),roles='19 expected-known outputs after asserted reset; external zero means pull-low and one means release. Known flags explicitly classify unsupported active unknown input. No reference unknown wildcards.',window='5ns settled half-cycles; external stimuli change on low FCLK. Fixed external drives, each model closes its own wired feedback.',fixture='Fresh scripted peer; real C11 device separately qualified through production SystemC adapter and live guest.'),indent=2)+'\n');print('PASS I2C native/compiled',a.defect,len(runs),'runs',sum(r['comparisons']for r in runs),'comparisons')
if __name__=='__main__':main()
