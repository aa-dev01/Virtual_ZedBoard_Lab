#!/usr/bin/env python3
"""Actual qualification harness waits for UART record completion across appends."""
import argparse,json,sys,tempfile,threading,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session
class Alive:
 def poll(self):return None
class Fixture:
 def __init__(self,out):self.out=out;self.process=Alive()
 def status(self):return ({'generation':1},{},'')
 def control(self,*args):assert args==('resume',)
def main():
 p=argparse.ArgumentParser();p.add_argument('--output',type=Path);a=p.parse_args();results=[]
 for kind in('PASS','FAIL'):
  with tempfile.TemporaryDirectory(prefix='vzrecord-')as tmp:
   out=Path(tmp);path=out/'sessions/1/uart.log';path.parent.mkdir(parents=True)
   if kind=='PASS':prefix='VZLAB PASS LINUX-UIO';suffix=' {"result":"PASS"}'
   else:prefix='VZLAB FAIL LIN';suffix='UX-UIO {"result":"FAIL","assertion":"DMA_whole_result_and_sentinels"}'
   path.write_text(prefix)
   def append():
    time.sleep(.12)
    with path.open('a')as f:f.write(suffix);f.flush();time.sleep(.12);f.write('\n');f.flush()
   writer=threading.Thread(target=append);writer.start()
   try:
    elapsed=Session.boot(Fixture(out),expect=None if kind=='PASS'else'DMA_whole_result_and_sentinels',timeout=2)
    assert elapsed>=.22,'ASSERT fixture waits for complete UART record, not its marker prefix'
    assert elapsed<1.5,'ASSERT completed UART record is promptly recognized'
    results.append(dict(kind=kind,elapsed=elapsed,passed=True))
   finally:writer.join(timeout=1);assert not writer.is_alive(),'fixture writer leaked'
 if a.output:a.output.write_text(json.dumps(results,indent=2)+'\n')
 print('PASS actual Session.boot partial PASS, split FAIL and delayed newline')
if __name__=='__main__':main()
