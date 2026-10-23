#!/usr/bin/env python3
"""Fresh Phase 2B evidence, all historical gates and an independent PL-only build."""
import argparse,hashlib,json,os,subprocess,sys,time,xml.etree.ElementTree as ET
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from phase1c_provenance import sources
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path,required=True);p.add_argument('--skip-gui',action='store_true');a=p.parse_args()
    out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
    record=dict(status='running',baseline='75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4',source_commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),source_sha256=sources(),commands=[])
    def save():(out/'results.json').write_text(json.dumps(record,indent=2)+'\n')
    def run(cmd,name,timeout=1800):
        cmd=list(map(str,cmd));start=time.monotonic()
        with(out/name).open('w')as f:
            f.write('$ '+' '.join(cmd)+'\n');f.flush();r=subprocess.run(cmd,cwd=ROOT,stdout=f,stderr=subprocess.STDOUT,timeout=timeout)
        record['commands'].append(dict(command=cmd,log=name,returncode=r.returncode,wall_seconds=time.monotonic()-start));save()
        assert r.returncode==0,'Required gate failed; attempt retained: '+str(out/name)
    save()
    try:
        run(['python3','scripts/validate_linux_hardening.py','--build',ROOT/'build/vhdl-debug','--output',out/'reviewed-pr5-negative-controls'],'reviewed-pr5-negative-controls.log',timeout=180)
        run(['python3','scripts/validate_phase2a.py','--linux','--output',out/'full',*(['--skip-gui']if a.skip_gui else[])],'full.log',timeout=3600)
        # This separate cache has no ARM, Linux, GHDL or desktop dependency paths.
        b=ROOT/'build/linux-pl-only';core=ROOT/'build/linux-core-deps-only';core.mkdir(exist_ok=True)
        for name in('systemc','verilator'):
            if not(core/name).exists():(core/name).symlink_to(ROOT/'.deps/install'/name,target_is_directory=True)
        run(['cmake','-S',ROOT,'-B',b,'-G','Ninja','-DCMAKE_BUILD_TYPE=Debug','-DVZLAB_DEPS='+str(core),'-DVZLAB_ARM=OFF','-DVZLAB_LINUX=OFF','-DVZLAB_VHDL=OFF','-DVZLAB_BENCH=OFF'],'pl-configure.log')
        run(['cmake','--build',b,'-j4'],'pl-build.log')
        run(['ctest','--test-dir',b,'-j4','--output-on-failure','--output-junit',out/'pl-tests.xml'],'pl-tests.log',timeout=600)
        suite=ET.parse(out/'pl-tests.xml').getroot();assert int(suite.get('failures'))==0
        names={t.get('name')for t in suite.findall('testcase')}
        old=ET.parse(ROOT/'docs/validation/arm-pl/control-hardening/pl-only/tests.xml').getroot()
        assert {t.get('name')for t in old.findall('testcase')}<=names,'PL-only historical tests removed'
        record['pl_only']=dict(tests=int(suite.get('tests')),failures=0,targets='ARM/Linux/VHDL/desktop OFF')
        for name in ('CMakeCache.txt','compile_commands.json'):(out/('pl-'+name)).write_bytes((b/name).read_bytes())
        assert sources()==record['source_sha256'],'source changed during validation'
        record['status']='incomplete-gui-not-run'if a.skip_gui else'passed';save()
        (out/'evidence-sha256.json').write_text(json.dumps({str(f.relative_to(out)):sha(f)for f in sorted(out.rglob('*'))if f.is_file()and'work'not in f.relative_to(out).parts},indent=2)+'\n')
        print('Phase 2B gates',record['status'],out,flush=True)
    except BaseException as e:
        record['status']='failed';record['failure']=str(e);save();raise
if __name__=='__main__':main()
