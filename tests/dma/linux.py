#!/usr/bin/env python3
"""Real Linux -> compiled VHDL -> Remote-Port -> managed QEMU DDR acceptance."""
import argparse,json,os,re,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session,complete_console

def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);a=p.parse_args();b=a.build.resolve()
 out=(Path(os.environ['VZLAB_DMA_TEST_OUTPUT']) if os.getenv('VZLAB_DMA_TEST_OUTPUT') else b/'dma-production')/'linux'
 with Session(b,out,['--dma'])as s:
  s.control('resume');start=time.monotonic();previous=start;begin=None;done=None
  while time.monotonic()-start<180:
   now=time.monotonic();uart=complete_console(s.uart())
   assert 'VZLAB FAIL'not in uart and 'Kernel panic'not in uart,uart[-2000:]
   if begin is None and 'VZLAB DMA BEGIN'in uart:begin=(previous,now)
   if 'VZLAB DMA PASS'in uart and done is None:done=(previous,now)
   if 'VZLAB PASS LINUX-UIO'in uart:break
   assert s.process.poll()is None,'supervisor exited';previous=now;time.sleep(.01)
  assert begin and done and 'VZLAB PASS LINUX-UIO'in uart,'missing real DMA guest acceptance'
  elapsed=time.monotonic()-start
  phase_low=max(0,done[0]-begin[1]);phase_high=done[1]-begin[0]
  transfers=[json.loads(x)for x in re.findall(r'VZLAB DMA TRANSFER (\{[^\n]+\})',uart)]
  assert len(transfers)==15 and [x['bytes']for x in transfers]==[4,16,64,256,1024]*3
  assert [x['irqs']for x in transfers]==list(range(1,16)),'each accepted job needs one completion IRQ'
  assert all(x['guest_ns']>0 for x in transfers)
  meta,signals,text=s.status();assert meta['mode']==2 and signals[19]==0 and signals[20]==1024,'DMA quiescent acknowledged snapshot'
  s.control('pause');s.control('shutdown')
  bus='\n'.join(f.read_text()for f in (s.out/'sessions').glob('*/bus.log'))
  beats=[(int(tag),int(off),op,int(addr,16),int(data,16),int(error))for tag,off,op,addr,data,error in re.findall(r'DMA ps=\d+ tag=(\d+) offset=(\d+) op=([RW]) addr=([0-9a-f]+) data=([0-9a-f]+) error=(\d+)',bus)]
  assert len(beats)==2046,('exact RTL beat count',len(beats))
  for r,w in zip(beats[::2],beats[1::2]):
   assert r[2]=='R' and w[2]=='W' and r[:2]==w[:2] and r[4]==w[4] and not r[5] and not w[5],'real read/write data correlation'
   assert r[3]+4<=0x08000000 and w[3]+4<=0x08000000 and r[3]!=w[3],'managed DDR addresses'
  qemu='\n'.join(f.read_text()for f in(s.out/'sessions').glob('*/qemu.log'))
  receipts=[(int(q),int(pl),int(level))for q,pl,level in re.findall(r'VZLAB_IRQ_RECEIPT qemu_ns=(\d+) raw_qemu_ns=\d+ pl_ns=(\d+) dev=9 line=1 level=([01])',qemu)]
  assert len(receipts)==30 and [x[2]for x in receipts]==[1,0]*15,'actual DMA GIC input assertion/deassertion and rearm'
  terminals=[tuple(map(int,x))for x in re.findall(r'DMA_TERMINAL ps=(\d+) tag=(\d+) outcome=2 bytes=(\d+)',bus)]
  final_writes={int(tag):int(ps)for ps,tag in re.findall(r'DMA ps=(\d+) tag=(\d+) offset=\d+ op=W[^\n]*error=0',bus)}
  assert len(terminals)==15
  for (ps,tag,n),(_,irq_pl,_)in zip(terminals,receipts[::2]):
   assert final_writes[tag]<=ps<=irq_pl*1000,'success/IRQ preceded required successful final write response'
  result=dict(author_execution=True,irq_receipts_qemu_ns_pl_ns_level=receipts,rtl_terminal_ps_tag_bytes=terminals,transfers=transfers,managed_beats=len(beats),compared_destination_bytes=15*4096,source_guard_bytes=15*4096,
    payload_bytes=sum(x['bytes']for x in transfers),boot_and_test_wall_seconds=elapsed,boot_inclusive_bytes_per_wall_second=sum(x['bytes']for x in transfers)/elapsed,
    dma_phase_wall_seconds_bounds=[phase_low,phase_high],dma_phase_bytes_per_wall_second_bounds=[4092/phase_high,4092/phase_low if phase_low else None],guest_transfer_ns=sum(x['guest_ns']for x in transfers),timing_limits='Boot-inclusive rate includes Linux/UIO; DMA-phase rate includes driver/ioctl/buffer setup and is bounded by 10ms console polling. Guest monotonic time is approximate co-simulation time. No hardware bandwidth claim.')
 (s.out/'results.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS real managed DDR DMA',len(transfers),'jobs',len(beats),'bus beats')
if __name__=='__main__':main()
