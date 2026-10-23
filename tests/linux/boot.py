#!/usr/bin/env python3
import argparse,json,os,re,time
from pathlib import Path
from session import Session
def main():
    p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['boot','broken-mmio','broken-irq'],default='boot');p.add_argument('--output',type=Path);a=p.parse_args();b=a.build.resolve()
    out=a.output or(Path(os.environ['VZLAB_LINUX_TEST_OUTPUT'])/a.case if os.getenv('VZLAB_LINUX_TEST_OUTPUT')else b/'linux-tests'/a.case)
    extra=[];expected=None
    if a.case=='broken-mmio':extra=['--guest-dtb',b/'linux_generated/guest-bad-mmio.dtb'];expected='MMIO_BUS'
    if a.case=='broken-irq':extra=['--guest-dtb',b/'linux_generated/guest-bad-irq.dtb'];expected='IRQ_ROUTE'
    with Session(b,out,extra)as s:
        boot=s.boot(expected);uart=s.uart()
        if expected:
            assert 'VZLAB PASS LINUX-UIO'not in uart
            if expected=='MMIO_BUS':
                bus='\n'.join(p.read_text()for p in(s.out/'sessions').glob('*/bus.log'))
                assert re.search(r'op=R addr=43c01000 .*status=-2',bus),'MMIO failure must correlate with real GP0 decode error'
            if expected=='IRQ_ROUTE':
                assert 'global_timer'in uart and 'VZLAB LINUX USER'in uart
                assert any('level=1'in p.read_text()for p in(s.out/'sessions').glob('*/bus.log')),'missing independent RTL IRQ assertion'
        else:
            counts=list(map(int,re.findall(r'VZLAB LINUX IRQ \{"event":(\d+)',uart)));assert counts==list(range(1,9)),counts
            meta,signals,text=s.status();assert signals[18]==0xa5 and signals[16]==0 and signals[17]==0,(signals,text)
            for sw,buttons in[(0x5a,3),(0xff,31),(0,0)]:
                s.control('inputs',sw,buttons);deadline=time.monotonic()+8
                while time.monotonic()<deadline:
                    meta,signals,text=s.status()
                    if signals.get(18)==(sw^buttons)and f'"inputs":{sw+(buttons<<8)},"gpio":{sw^buttons}'in s.uart():break
                    time.sleep(.01)
                assert signals[18]==(sw^buttons),'Linux input-to-GPIO deadline'
            s.control('pause');before,_,_=s.status();time.sleep(.02);after,_,_=s.status();assert before['time_ps']==after['time_ps']
            assert 'T (stopped)'in Path(f"/proc/{before['qemu_pid']}/status").read_text()
            s.control('inputs',18,2);held,signals,_=s.status();assert signals[18]==0 and signals[16]==18 and signals[17]==2
            assert held['state']==1 and held['time_ps']>before['time_ps'],'paused external admission must be assigned later'
            s.control('resume');deadline=time.monotonic()+8
            while time.monotonic()<deadline:
                _,signals,_=s.status()
                if signals[18]==16:break
                time.sleep(.01)
            assert signals[18]==16,'guest resumes monitor after paused input admission'
            s.control('pause')
            bus='\n'.join(p.read_text()for p in(s.out/'sessions').glob('*/bus.log'))
            levels=list(map(int,re.findall(r'IRQ ps=\d+ level=(\d)',bus)));assert levels==[0]+[1,0]*8,levels
            assert 'addr=43c00000 data=565a4c32'in bus and 'addr=43c00004 data=20001'in bus
            for address,value in[(0x43c00008,0xa55a00a5),(0x43c00008,0x59),(0x43c00028,0x35a)]:
                assert f'addr={address:x} data={value:x}'in bus,'missing independent Linux/RTL bus observation'
        (s.out/'results.json').write_text(json.dumps(dict(passed=True,case=a.case,boot_wall_seconds=boot,expected_failure=expected),indent=2)+'\n')
        print('PASS production Linux',a.case,'boot_wall_seconds',boot,flush=True)
if __name__=='__main__':main()
