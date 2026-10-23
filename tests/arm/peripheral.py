#!/usr/bin/env python3
"""Native VHDL/compiled RTL comparisons plus independent register assertions."""
import argparse, json, subprocess, sys, os
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tools'))
from vhdl_provenance import ghdl_identity
SEEDS=[1701,2111,3109,4111,5113,6101,7103,8111,9103,10111,11113,12101,13103,14107,15101,16111]
def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--detect-broken',action='store_true');a=p.parse_args()
    b=a.build.resolve();out=(Path(os.environ['VZLAB_ARM_TEST_OUTPUT'])/'peripheral' if os.getenv('VZLAB_ARM_TEST_OUTPUT') else b/'arm-peripheral-qualification')/('broken' if a.detect_broken else 'native');out.mkdir(parents=True,exist_ok=True)
    v=[0,0,0,0,0,0,0,0,0,0,0,0xa5,0x12];rows=[];checks=[]
    def cycle(**kw):
        keys={'reset':1,'awaddr':2,'awvalid':3,'wdata':4,'wstrb':5,'wvalid':6,'bready':7,'araddr':8,'arvalid':9,'rready':10}
        for k,n in kw.items():v[keys[k]]=n
        v[0]=0;rows.append(v.copy());v[0]=1;rows.append(v.copy());return len(rows)-1
    def check(i,f,n,label):checks.append((i,f,n,label))
    def write(addr,data,strobes=15,delay_a=0,delay_w=0,response=0):
        for n in range(max(delay_a,delay_w)+1):cycle(awaddr=addr,awvalid=int(n==delay_a),wdata=data,wstrb=strobes,wvalid=int(n==delay_w),bready=0)
        i=cycle(awvalid=0,wvalid=0);check(i,6,1,'write response valid');check(i,7,response,'write response code')
        for _ in range(3):i=cycle();check(i,6,1,'held B under backpressure');check(i,7,response,'stable B response')
        cycle(bready=1);cycle(bready=0);return i
    def read(addr,expected,response=0):
        i=cycle(araddr=addr,arvalid=1,rready=0)
        check(i,9,1,'read valid');check(i,10,response,'read response')
        if expected is not None:check(i,0,expected,'independent register readback')
        for _ in range(3):
            i=cycle(arvalid=0);check(i,9,1,'held R under backpressure');check(i,10,response,'stable R response')
            if expected is not None:check(i,0,expected,'stable R data')
        cycle(rready=1);cycle(rready=0);return i
    cycle();cycle();i=cycle(reset=1);check(i,1,0,'GPIO reset');check(i,2,0,'counter reset');check(i,11,0,'IRQ reset')
    read(0,0x565a4c32);read(4,0x20001)
    for addr in (8,12,16,20,24,28):read(addr,0)
    read(40,0x12a5)
    write(8,0x11223344,delay_w=4);i=read(8,0x11223344);check(i,1,0x11223344,'GPIO output path')
    write(8,0x00aa0000,strobes=4,delay_a=4);read(8,0x11aa3344)
    write(8,0xffffffff,strobes=0);read(8,0x11aa3344)
    write(0,0xdeadbeef,response=2);read(0,0x565a4c32);write(0x80,123,response=3);read(0x80,0,response=3)
    write(12,0x77);read(12,0x77);write(12,0);write(20,4);write(28,1);i=write(16,1)
    i=cycle();check(i,11,1,'real counter compare IRQ');read(24,1);write(16,0);write(32,1);i=read(24,0);check(i,11,0,'IRQ acknowledged')
    # Reset discards a separately accepted AW without W and clears all state.
    cycle(awvalid=1,awaddr=8);cycle(awvalid=0);cycle(reset=0);cycle(reset=1)
    read(8,0);read(12,0);read(24,0);write(8,0xa5);i=read(8,0xa5);check(i,1,0xa5,'post-reset valid write/read')
    source=out/'pins.txt';source.write_text(''.join(' '.join(f'{n:08x}' for n in r)+'\n' for r in rows))
    ghdl=ghdl_identity()['path'];work=out/'work';work.mkdir(exist_ok=True)
    commands=[[ghdl,'-a','--std=08',f'--workdir={work}',str(b/'arm_generated/native/registers.vhd'),str(ROOT/'designs/arm/lab_axil.vhd'),str(ROOT/'tests/arm/native_tb.vhd')],
      [ghdl,'-r','--std=08',f'--workdir={work}','native_tb',f'-gINPUT_FILE={source}',f'-gOUTPUT_FILE={out}/reference.txt']]
    for cmd in commands:
        result=subprocess.run(cmd,capture_output=True,text=True,timeout=30)
        if result.returncode:raise RuntimeError(result.stdout+result.stderr)
    def load(path):
        # U/X/Z never act as wildcards in these expected-known observations.
        try:return [[int(n,16) for n in line.split()] for line in path.read_text().splitlines()]
        except ValueError as e:raise AssertionError('unexpected unknown in expected-known window') from e
    reference=load(out/'reference.txt')
    for i,f,n,label in checks:
        assert reference[i][f]==n,(label,i,f,hex(reference[i][f]),hex(n))
    runs=[];model=b/('vzlab_arm_broken.so' if a.detect_broken else 'vzlab_arm_native.so')
    for mode,seed in [(0,1),(1,1),*[(2,n) for n in SEEDS]]:
        dest=out/f'compiled-{mode}-{seed}.txt';cmd=[str(b/'vzlab-arm-model-probe'),str(model),str(mode),str(seed),str(source),str(dest)];commands.append(cmd)
        subprocess.run(cmd,check=True,timeout=20);actual=load(dest);assert len(actual)==len(reference)
        mismatches=sum(x!=y for r,s in zip(reference,actual) for x,y in zip(r,s))
        defects=[label for i,f,n,label in checks if actual[i][f]!=n]
        if a.detect_broken:assert mismatches and 'GPIO output path' in defects,'deliberate GPIO mutant escaped'
        else:assert not mismatches and not defects,(mismatches,defects)
        runs.append(dict(mode=mode,seed=seed,comparisons=len(reference)*12,mismatches=mismatches,assertions=len(checks)))
    (out/'results.json').write_text(json.dumps(dict(runs=runs,commands=commands,role='all outputs expected-known after explicit reset',boundary='5 ns after each pin batch; control established on low clock',broken=a.detect_broken),indent=2)+'\n')
    print('PASS native/compiled peripheral',len(runs),'initializations',sum(r['comparisons'] for r in runs),'comparisons; independent assertions',len(checks))
if __name__=='__main__':main()
