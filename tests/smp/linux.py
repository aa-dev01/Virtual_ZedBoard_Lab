#!/usr/bin/env python3
"""Two real guest CPUs, shared handoff, serialized managed DMA and IRQ affinity."""
import argparse,json,os,re,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session

def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['linux','missing-secondary','corrupt-handoff'],default='linux');a=p.parse_args();b=a.build.resolve()
 out=(Path(os.environ['VZLAB_SMP_TEST_OUTPUT'])if os.getenv('VZLAB_SMP_TEST_OUTPUT')else b/'smp-production')/a.case
 extra=['--smp'];expected=None
 if a.case=='missing-secondary':extra+=['--guest-dtb',str(b/'smp_generated/guest-no-secondary.dtb')];expected='SMP_two_cpu_participation'
 if a.case=='corrupt-handoff':extra+=['--guest-dtb',str(b/'smp_generated/guest-corrupt.dtb'),'--initramfs',str(b/'smp_generated/initramfs-corrupt.cpio.gz')];expected='SMP_shared_forward_data'
 with Session(b,out,extra)as s:
  start=time.monotonic();elapsed=s.boot(expect=expected);uart=s.uart();meta,values,text=s.status();assert meta['mode']==3 and meta['cpus']==2
  if expected:
   assert '"assertion":"'+expected+'"'in uart and 'VZLAB SMP PASS'not in uart
   (s.out/'results.json').write_text(json.dumps(dict(author_execution=True,detected=expected,wall_seconds=elapsed),indent=2)+'\n');print('PASS specific defect detected',expected);return
  summary=json.loads(re.search(r'VZLAB SMP PASS (\{[^\n]+\})',uart).group(1))
  assert summary['online']==2 and summary['progress0']==summary['progress1']==32 and summary['dma_jobs']==20
  assert summary['max_active']==1 and summary['contentions']>0 and (summary['dma_irq0'],summary['dma_irq1'])==(18,2) and summary['uio_affinity_jobs']==4
  jobs=[json.loads(x)for x in re.findall(r'VZLAB SMP DMA (\{[^\n]+\})',uart)];assert len(jobs)==20 and [j['irq']for j in jobs]==list(range(1,21))
  lengths=[1024,4,16,64,256,4,16,1024];expected_jobs={(0x2d000000+(c<<16)+i):(c,n,i)for c in range(2)for i,n in enumerate(lengths)}
  expected_jobs.update({0x2d000000+(c<<16)+i:(c,16,i)for c in range(2)for i in (32,33)})
  assert {j['tag']for j in jobs}==set(expected_jobs)
  for j in jobs:assert(j['cpu'],j['bytes'])==expected_jobs[j['tag']][:2]and j['guest_ns']>0
  assert values[19]==0 and values[20]==16,'last DMA fully acknowledged'
  # Functional input still reaches the guest through the existing RTL register.
  s.control('inputs',1,0);end=time.monotonic()+4
  while time.monotonic()<end:
   if s.status()[1][18]==1:break
   time.sleep(.01)
  assert s.status()[1][18]==1,'real guest input monitor GPIO response'
  s.control('pause');s.control('shutdown')
  bus='\n'.join(f.read_text()for f in(s.out/'sessions').glob('*/bus.log'))
  beats=[(int(ps),int(tag),int(off),op,int(addr,16),int(data,16),int(err))for ps,tag,off,op,addr,data,err in re.findall(r'DMA ps=(\d+) tag=(\d+) offset=(\d+) op=([RW]) addr=([0-9a-f]+) data=([0-9a-f]+) error=(\d+)',bus)]
  assert len(beats)==2440,'all and only required RTL reads/writes'
  for r,w in zip(beats[::2],beats[1::2]):
   assert r[3]=='R'and w[3]=='W'and r[1:3]==w[1:3]and r[5]==w[5]and not(r[6]or w[6])
   c,n,i=expected_jobs[r[1]];offset=16+c*4+r[2]
   independent=sum((((k*71+c*29+i*13+(k>>3))&255)<<(8*j))for j,k in enumerate(range(offset,offset+4)))
   assert r[5]==independent and r[2]<n,'independent exact payload at managed boundary'
   assert 0<=r[4]<=0x8000000-4 and 0<=w[4]<=0x8000000-4 and r[4]!=w[4]
  terminals=[tuple(map(int,x))for x in re.findall(r'DMA_TERMINAL ps=(\d+) tag=(\d+) outcome=2 bytes=(\d+)',bus)]
  assert len(terminals)==20 and [t[1]for t in terminals]==[j['tag']for j in jobs]
  for ps,tag,n in terminals:
   writes=[x for x in beats if x[1]==tag and x[3]=='W'];assert len(writes)==n//4 and writes[-1][0]<=ps
  qemu='\n'.join(f.read_text()for f in(s.out/'sessions').glob('*/qemu.log'))
  irq=[tuple(map(int,x))for x in re.findall(r'VZLAB_IRQ_RECEIPT qemu_ns=(\d+) raw_qemu_ns=\d+ pl_ns=(\d+) dev=9 line=1 level=([01])',qemu)]
  assert len(irq)==40 and [x[2]for x in irq]==[1,0]*20
  assert all(t[0]<=level[1]*1000 for t,level in zip(terminals,irq[::2]))
  (s.out/'results.json').write_text(json.dumps(dict(author_execution=True,summary=summary,jobs=jobs,managed_beats=len(beats),terminals=terminals,irq_receipts=irq,boot_test_wall_seconds=elapsed,payload_bytes=4880,boot_inclusive_bytes_per_wall_second=4880/elapsed,compared_buffer_bytes=20*8192,timing_limits='Guest monotonic and approximate RP time; boot-inclusive observed throughput, no hardware or cache timing claim.'),indent=2)+'\n')
  print('PASS two CPU participation/shared data/20 serialized DMA jobs/2440 exact beats/affinity both CPUs')
if __name__=='__main__':main()
