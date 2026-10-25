#!/usr/bin/env python3
"""Real Router/Engine/compiled RTL regression, with the actual reviewed Engine control."""
import argparse,hashlib,json,os,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);p.add_argument('--case',choices=['production','reviewed','policy'],required=True);a=p.parse_args();b=a.build.resolve()
 out=Path(os.getenv('VZLAB_SPI_TEST_OUTPUT',b/'spi-production'))/('r1-capture-'+a.case)
 if out.exists():out=out.with_name(out.name+'.attempt-'+str(time.time_ns()))
 out.mkdir(parents=True)
 target='vzlab-spi-capture-policy'if a.case=='policy'else'vzlab-spi-capture'+('-reviewed'if a.case=='reviewed'else'')
 executable=b/target;cmd=[str(executable)]
 if a.case=='policy':cmd+=[str(out)]
 else:cmd+=[str(b/'vzlab_spi_native.so'),str(b/'vzlab_spi_device_native.so'),str(out/'capture.log')]
 run=subprocess.run(cmd,capture_output=True,text=True,timeout=30);(out/'run.log').write_text(run.stdout+run.stderr)
 result=dict(author_execution=True,kind='actual SystemC production adapter; no QEMU'if a.case!='policy'else'shared stream policy unit',command=cmd,returncode=run.returncode,executable_sha256=sha(executable))
 if a.case=='reviewed':
  fixture=ROOT/'tests/spi/fixtures/reviewed_engine.cpp';origin=json.loads((fixture.with_suffix('.json')).read_text());assert sha(fixture)==origin['sha256'];result['reviewed_source']=origin
 if a.case!='policy':
  observed=json.loads((out/'capture.log.json').read_text());result['observations']=observed
  assert observed['failures']==4096 and observed['recoveries']==65 and observed['paused_and_resumed'],'stress did not reach functional recovery and pause assertions'
  result['models_sha256']={n:sha(b/n)for n in('vzlab_spi_native.so','vzlab_spi_device_native.so')}
  if a.case=='reviewed':
   assert run.returncode==1 and 'ASSERT SPI error diagnostics obey capture byte quota'in run.stdout+run.stderr,'reviewed implementation escaped specific quota assertion'
   assert observed['final_bytes']>1048576 and observed['after_burst']>observed['before_burst'],'reviewed error rows did not reproduce growth'
  else:
   assert not run.returncode,run.stdout+run.stderr
   assert observed['final_bytes']<=1048576 and observed['notices']==1 and observed['before_burst']==observed['after_burst']==observed['final_bytes']
 else:assert not run.returncode,run.stdout+run.stderr
 result['passed']=True;(out/'results.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS R1 capture',a.case,result.get('observations',{}))
if __name__=='__main__':main()
