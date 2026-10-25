#!/usr/bin/env python3
"""Actual display with I2C guest, active-transfer direct GDB and paired restart."""
import sys,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tests/linux'))
import validate_linux_gui as gui
from session import Session
from debugger import GdbHalt
CURRENT=None
class SpiSession(Session):
 def __init__(self,*args,**kwargs):super().__init__(*args,**kwargs);self.extra+=['--i2c','--uart-pty']
 def __enter__(self):
  global CURRENT
  result=super().__enter__();CURRENT=self;return result
class SpiGdb(GdbHalt):
 def __init__(self,elf,target,directory,**kw):
  build=Path(sys.argv[sys.argv.index('--build')+1]).resolve()
  super().__init__(build/'i2c_generated/linux/init',target,directory,breakpoint='vzlab_i2c_active')
 def ready(self,timeout=6):
  data=super().ready(timeout)
  if data and not getattr(self,'observed_active',False):
   meta,values,_=CURRENT.status();assert values[8]&1,'display debugger did not stop an active I2C transfer'
   (self.out/'i2c-active.json').write_text(json.dumps(dict(meta=meta,signals=values,stopped=data),indent=2)+'\n');self.observed_active=True
  return data
gui.Session=SpiSession;gui.GdbHalt=SpiGdb
if __name__=='__main__':gui.main()
