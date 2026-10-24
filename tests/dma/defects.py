#!/usr/bin/env python3
"""Specific real-Linux corruption and production-worker early-IRQ defect controls."""
import argparse,json,os,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session

def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['corrupt','premature'],required=True);a=p.parse_args();b=a.build.resolve()
 out=(Path(os.environ['VZLAB_DMA_TEST_OUTPUT'])if os.getenv('VZLAB_DMA_TEST_OUTPUT')else b/'dma-production')/('detect-production-'+a.case)
 with Session(b,out,['--dma','--dma-model',b/('vzlab_dma_'+a.case+'.so')])as s:
  if a.case=='corrupt':
   s.boot(expect='DMA_whole_result_and_sentinels');assert 'VZLAB DMA TRANSFER'not in s.uart(),'corrupted first transfer was accepted'
   result=dict(specific_assertion='DMA_whole_result_and_sentinels',observed=s.uart()[-500:])
  else:
   s.control('resume');end=time.monotonic()+180
   while time.monotonic()<end:
    text=s.control('status',ok=False)
    if 'state=4'in text:break
    time.sleep(.02)
   assert 'state=4'in text and 'ASSERT DMA premature completion'in text,('early IRQ escaped independent response monitor',text)
   assert 'VZLAB DMA PASS'not in s.uart();result=dict(specific_assertion='ASSERT DMA premature completion',diagnostic=text[-600:])
  result.update(passed=True,author_execution=True,negative_control=a.case)
 (s.out/'results.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS production DMA defect detected',a.case,result['specific_assertion'])
if __name__=='__main__':main()
