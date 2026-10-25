#!/usr/bin/env python3
"""Fresh Phase 3D author execution: full profiles, retained names, PL-only and real display/GDB."""
import argparse,hashlib,json,os,shutil,subprocess,sys,time,xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from phase1c_provenance import sources
BASE='588f1994746fcd8d246ff4af300426ab3f3277fd'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,required=True);p.add_argument('--profiles',nargs='+',choices=['debug','release','ubsan'],default=['debug','release','ubsan']);p.add_argument('--jobs',type=int,default=8);p.add_argument('--skip-gui',action='store_true');p.add_argument('--focused',action='store_true',help='Development only, not milestone completion');a=p.parse_args()
 out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
 r=dict(status='running',author_execution=True,baseline=BASE,source_commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),source_sha256=sources(),baseline_tag=subprocess.check_output(['git','rev-parse','phase-1a-baseline'],cwd=ROOT,text=True).strip(),profiles={},commands=[],scope='focused development'if a.focused else'full qualification',sanitizer_scope='Project C/C++, generated Verilator models and locally compiled RP/ImGui sources instrumented by UBSan profile. Pinned installed SystemC/QEMU/SDL3, graphics driver, kernel, guest code and toolchain are ordinary builds. Separate retained focused control fixtures use ASan.')
 def save():(out/'results.json').write_text(json.dumps(r,indent=2)+'\n')
 def run(cmd,path,env=None,timeout=1800):
  cmd=list(map(str,cmd));dest=out/path;dest.parent.mkdir(parents=True,exist_ok=True);start=time.monotonic()
  try:
   with dest.open('w')as f:
    f.write('$ '+' '.join(cmd)+'\n');f.flush();result=subprocess.run(cmd,cwd=ROOT,env=env,stdout=f,stderr=subprocess.STDOUT,timeout=timeout)
   rc=result.returncode
  except subprocess.TimeoutExpired:rc='timeout';raise
  finally:
   r['commands'].append(dict(command=cmd,log=str(path),returncode=locals().get('rc','exception'),wall_seconds=time.monotonic()-start));save()
  if rc:raise RuntimeError('Required command failed; attempt preserved: '+str(dest))
 def copy_inputs(b,dest):
  for directory in('phase1c_receipts','i2c_receipts','i2c_generated','spi_receipts','spi_generated','uart_receipts','uart_generated','smp_receipts','smp_generated','dma_receipts','dma_generated','arm_receipts','linux_receipts','linux_generated'):
   for f in(b/directory).rglob('*'):
    if not f.is_file()or'work'in f.relative_to(b).parts or f.suffix not in('.json','.v','.vhd','.h','.dts','.cpp'):continue
    target=dest/f.relative_to(b);target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,target)
  for name in('CMakeCache.txt','compile_commands.json','build-provenance.txt'):shutil.copyfile(b/name,dest/name)
 save()
 try:
  run(['git','merge-base','--is-ancestor',BASE,'HEAD'],'ancestry.log')
  for phase,script in [('phase2a','bootstrap_arm.py'),('phase2b','bootstrap_linux.py'),('phase2c','bootstrap_dma.py'),('phase2d','bootstrap_smp.py')]:
   run(['python3','scripts/'+script,'--verify-only'],phase+'-verify.log');shutil.copyfile(ROOT/'.deps'/phase/'receipt.json',out/(phase+'-dependencies.json'))
  run(['uname','-a'],'platform.log');run(['gdb','--version'],'gdb-version.log')
  previous='docs/validation/i2c/full-attempt2/debug/tests.xml'
  reviewed='c39a08be6250f6f3d5517721affb5dd6a4dc69ec'
  assert (ROOT/previous).read_bytes()==subprocess.check_output(['git','show',reviewed+':'+previous],cwd=ROOT),'reviewed test-name inventory changed'
  old=ET.parse(ROOT/previous).getroot();required={t.get('name')for t in old.findall('testcase')};assert len(required)==267
  r['required_previous_tests']=dict(commit=reviewed,path=previous,sha256=sha(ROOT/previous),names=sorted(required));save()
  guest_ids=[];i2c_ids=[]
  for profile in a.profiles:
   dest=out/profile;dest.mkdir();b=ROOT/'build'/('launch-'+profile)
   env={**os.environ,'VZLAB_ARM_TEST_OUTPUT':str(dest/'arm'),'VZLAB_LINUX_TEST_OUTPUT':str(dest/'linux'),'VZLAB_DMA_TEST_OUTPUT':str(dest/'dma'),'VZLAB_SMP_TEST_OUTPUT':str(dest/'smp'),'VZLAB_LAUNCH_TEST_OUTPUT':str(dest/'launch'),'VZLAB_I2C_TEST_OUTPUT':str(dest/'i2c'),'VZLAB_SPI_TEST_OUTPUT':str(dest/'spi'),'VZLAB_UART_TEST_OUTPUT':str(dest/'uart'),'VZLAB_TEST_UART_PTY':'1'}
   run(['cmake','-S',ROOT,'-B',b,'-G','Ninja','-DCMAKE_BUILD_TYPE='+('Release'if profile=='release'else'Debug'),'-DVZLAB_VHDL=ON','-DVZLAB_ARM=ON','-DVZLAB_LINUX=ON','-DVZLAB_DMA=ON','-DVZLAB_SMP=ON','-DVZLAB_UART=ON','-DVZLAB_SPI=ON','-DVZLAB_I2C=ON','-DVZLAB_BENCH=ON','-DVZLAB_UBSAN='+('ON'if profile=='ubsan'else'OFF')],Path(profile)/'configure.log')
   run(['cmake','--build',b,'-j'+str(a.jobs)],Path(profile)/'build.log')
   cmd=['ctest','--test-dir',b,'-j3','--output-on-failure','--output-junit',dest/'tests.xml']
   if a.focused:cmd+=['-R',r'^launch\.']
   run(cmd,Path(profile)/'tests.log',env=env,timeout=1800)
   suite=ET.parse(dest/'tests.xml').getroot();names={t.get('name')for t in suite.findall('testcase')};assert int(suite.get('failures'))==0
   if not a.focused:assert required<=names,('previous tests removed',sorted(required-names))
   r['profiles'][profile]=dict(tests=int(suite.get('tests')),failures=0,preserved_previous_tests=0 if a.focused else 267);save()
   copy_inputs(b,dest);i2c_ids.append(json.loads((b/'i2c_generated/linux/receipt.json').read_text())['artifacts_sha256']);guest_ids.append(json.loads((b/'uart_generated/receipt.json').read_text())['artifacts_sha256'])
   if not a.skip_gui:
    for part in ('profiles','failures','probes'):
     run(['python3','tests/launch/live.py','--build',b,'--part',part,'--output',dest/('launch-'+part)],Path(profile)/('launch-'+part+'.log'),env=env,timeout=1800)
     r['profiles'][profile]['launch_'+part]=json.loads((dest/('launch-'+part)/'results.json').read_text());save()
    run(['python3','scripts/validate_i2c_gui.py','--build',b,'--output',dest/'gui-i2c'],Path(profile)/'gui-i2c.log',env=env,timeout=660)
    r['profiles'][profile]['gui_i2c']=json.loads((dest/'gui-i2c/results.json').read_text());save()
    run(['python3','scripts/validate_spi_gui.py','--build',b,'--output',dest/'gui-spi'],Path(profile)/'gui-spi.log',env=env,timeout=660)
    r['profiles'][profile]['gui_spi']=json.loads((dest/'gui-spi/results.json').read_text());save()
    run(['python3','scripts/validate_uart_gui.py','--build',b,'--output',dest/'gui-smp'],Path(profile)/'gui-smp.log',env=env,timeout=660)
    r['profiles'][profile]['gui_smp']=json.loads((dest/'gui-smp/results.json').read_text());save()
    if profile=='release':
     for kind,script in [('dma','validate_dma_gui.py'),('linux','validate_linux_gui.py'),('arm','validate_arm_gui.py'),('pl','validate_gui.py')]:
      run(['python3','scripts/'+script,'--build',b,'--output',dest/('gui-'+kind)],Path(profile)/('gui-'+kind+'.log'),env=env,timeout=300)
   print(profile,r['profiles'][profile]['tests'],'tests passed',flush=True)
  if len(guest_ids)>1:
   for n in('init','initramfs.cpio.gz','single.dtb','smp.dtb','firmware.elf'):assert len({g[n]for g in guest_ids})==1,('UART guest artifact differs across profiles',n)
  if len(i2c_ids)>1:
   for n in('init','initramfs.cpio.gz','single.dtb','smp.dtb'):assert len({g[n]for g in i2c_ids})==1,('I2C guest artifact differs across profiles',n)
  if not a.focused:
   b=ROOT/'build/launch-pl-only';prefix=ROOT/'build/launch-core-deps-only';prefix.mkdir(exist_ok=True)
   for name in('systemc','verilator'):
    if not(prefix/name).exists():(prefix/name).symlink_to(ROOT/'.deps/install'/name,target_is_directory=True)
   run(['cmake','-S',ROOT,'-B',b,'-G','Ninja','-DCMAKE_BUILD_TYPE=Debug','-DVZLAB_DEPS='+str(prefix),'-DVZLAB_ARM=OFF','-DVZLAB_LINUX=OFF','-DVZLAB_DMA=OFF','-DVZLAB_SMP=OFF','-DVZLAB_UART=OFF','-DVZLAB_SPI=OFF','-DVZLAB_I2C=OFF','-DVZLAB_VHDL=OFF','-DVZLAB_BENCH=OFF'],'pl-configure.log')
   run(['cmake','--build',b,'-j'+str(a.jobs)],'pl-build.log');run(['ctest','--test-dir',b,'-j4','--output-on-failure','--output-junit',out/'pl-tests.xml'],'pl-tests.log',timeout=600)
   suite=ET.parse(out/'pl-tests.xml').getroot();assert not int(suite.get('failures'))
   prior_pl='docs/validation/i2c/full-attempt2/pl-tests.xml';assert (ROOT/prior_pl).read_bytes()==subprocess.check_output(['git','show',reviewed+':'+prior_pl],cwd=ROOT)
   prior_names={t.get('name')for t in ET.parse(ROOT/prior_pl).getroot().findall('testcase')};assert len(prior_names)==97 and prior_names<={t.get('name')for t in suite.findall('testcase')},'PL-only baseline names removed'
   r['pl_only']=dict(tests=int(suite.get('tests')),failures=0,dependencies='SystemC/Verilator prefix only; DMA/ARM/Linux/VHDL/desktop OFF')
  if not a.focused:
   b=ROOT/'build/launch-up-headless';dest=out/'up-headless';dest.mkdir()
   run(['cmake','-S',ROOT,'-B',b,'-G','Ninja','-DCMAKE_BUILD_TYPE=Debug','-DVZLAB_VHDL=ON','-DVZLAB_ARM=ON','-DVZLAB_LINUX=ON','-DVZLAB_I2C=ON','-DVZLAB_BENCH=OFF','-DVZLAB_DMA=OFF','-DVZLAB_SMP=OFF','-DVZLAB_SPI=OFF','-DVZLAB_UART=OFF'],Path('up-headless')/'configure.log')
   run(['cmake','--build',b,'-j'+str(a.jobs)],Path('up-headless')/'build.log')
   env={**os.environ,'VZLAB_I2C_TEST_OUTPUT':str(dest/'i2c'),'VZLAB_LAUNCH_TEST_OUTPUT':str(dest/'launch')}
   run(['ctest','--test-dir',b,'-j3','-R',r'^(i2c|launch)\.','--output-on-failure','--output-junit',dest/'tests.xml'],Path('up-headless')/'tests.log',env=env,timeout=600)
   suite=ET.parse(dest/'tests.xml').getroot();names={n.get('name')for n in suite.findall('testcase')};old_up='docs/validation/i2c/optional-up-attempt2/tests.xml'
   assert (ROOT/old_up).read_bytes()==subprocess.check_output(['git','show',reviewed+':'+old_up],cwd=ROOT)
   prior={n.get('name')for n in ET.parse(ROOT/old_up).getroot().findall('testcase')};assert len(prior)==29 and prior<=names and not any(n in names for n in('i2c.smp','i2c.smp-gdb'))and not int(suite.get('failures'))
   r['up_headless']=dict(tests=int(suite.get('tests')),failures=0,preserved_i2c=29)
  assert r['source_sha256']==sources(),'implementation inputs changed during qualification'
  r['status']='development-only'if a.focused else'incomplete-gui-not-run'if a.skip_gui else'passed';save()
  (out/'evidence-sha256.json').write_text(json.dumps({str(f.relative_to(out)):sha(f)for f in sorted(out.rglob('*'))if f.is_file()and'work'not in f.relative_to(out).parts},indent=2)+'\n')
  print('Phase 3D gates',r['status'],out,flush=True)
 except BaseException as e:r['status']='failed';r['failure']=str(e);save();raise
if __name__=='__main__':main()
