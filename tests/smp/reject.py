#!/usr/bin/env python3
"""Actual direct GDB rejects a single CPU; mismatched hardware rolls back startup."""
import argparse,json,os,re,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests/linux'))
from session import Session
from debugger import GdbHalt,DebuggerFailure
p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['gdb-count','startup-count'],required=True);a=p.parse_args();b=a.build.resolve()
out=(Path(os.environ['VZLAB_SMP_TEST_OUTPUT'])if os.getenv('VZLAB_SMP_TEST_OUTPUT')else b/'smp-production')/a.case
if a.case=='gdb-count':
 with Session(b,out,['--dma'])as s:
  s.control('resume');path=re.findall(r'gdb="([^"]+)"',(s.out/'supervisor.log').read_text())[-1];kernel=Path(json.loads((ROOT/'.deps/phase2c/receipt.json').read_text())['vmlinux'])
  g=GdbHalt(kernel,path,s.out/'debugger',cpu_count=2)
  try:
   try:g.publish(s.out/'gdb-halted');g.wait();raise AssertionError('single CPU incorrectly passed two-CPU debugging gate')
   except DebuggerFailure:
    log=g.log.read_text();assert 'expected 2 CPU contexts, got 1'in log and '"stage": "CPU contexts"'in log,log
    assert not g.ack.exists()and not(s.out/'gdb-halted').exists()
  finally:g.close(checked=False)
  assert not Path('/proc/'+str(g.process.pid)).exists(),'GDB not reaped'
  (s.out/'results.json').write_text(json.dumps(dict(author_execution=True,detected='expected 2 CPU contexts, got 1',reaped=True))+'\n')
else:
 try:
  with Session(b,out,['--smp','--hardware',str(b/'dma_generated/linux/hardware.dtb')]):raise AssertionError('mismatched hardware accepted')
 except RuntimeError as e:
  text=(out/'supervisor.log').read_text();assert 'expected 2' in text,text
  # A failed start must roll back QEMU and worker, including their runtime directory.
  pids=[int(x)for x in re.findall(r'(?:qemu_pid|worker_pid|pid)=(\d+)',text)]
  assert all(not Path('/proc/'+str(x)).exists()for x in pids)
  paths=re.findall(r'gdb="([^"]+)"',text)
  assert all(not Path(x).parent.exists()for x in paths)
  (out/'results.json').write_text(json.dumps(dict(author_execution=True,detected='CPU inventory mismatch',observed_pids=pids,runtime_paths=paths))+'\n')
print('PASS',a.case)
