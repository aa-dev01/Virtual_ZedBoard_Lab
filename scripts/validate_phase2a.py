#!/usr/bin/env python3
"""Fresh, source-bound Phase 2A evidence. Existing evidence is never replaced."""
import argparse,hashlib,json,os,re,shutil,subprocess,time,xml.etree.ElementTree as ET
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from phase1c_provenance import sources
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--profiles',nargs='+',default=['vhdl-debug','vhdl-release','vhdl-ubsan']);p.add_argument('--output',type=Path,required=True);p.add_argument('--skip-gui',action='store_true');p.add_argument('--linux',action='store_true',help='Also qualify the optional Phase 2B Linux profile');a=p.parse_args()
    out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
    record=dict(status='running',baseline='75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4'if a.linux else'954f0a06c24150e614d0d9804f65b625a57e1664',source_commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),source_sha256=sources(),profiles={},commands=[])
    def save():(out/'results.json').write_text(json.dumps(record,indent=2)+'\n')
    def run(cmd,path,env=None,timeout=1200):
        cmd=list(map(str,cmd));path=out/path;path.parent.mkdir(parents=True,exist_ok=True);start=time.monotonic()
        with path.open('w')as f:
            f.write('$ '+' '.join(cmd)+'\n');f.flush()
            r=subprocess.run(cmd,cwd=ROOT,stdout=f,stderr=subprocess.STDOUT,env=env,timeout=timeout)
        record['commands'].append(dict(command=cmd,log=str(path.relative_to(out)),returncode=r.returncode,wall_seconds=time.monotonic()-start));save()
        if r.returncode:raise RuntimeError('Required command failed; partial attempt retained: '+str(path))
    save()
    try:
        run(['python3','scripts/bootstrap_arm.py','--verify-only'],Path('dependency-verification.log'))
        shutil.copyfile(ROOT/'.deps/phase2a/receipt.json',out/'integration-dependencies.json')
        for name in ('qemu-configure.log','qemu-clean.log','qemu-build.log'):
            shutil.copyfile(ROOT/'.deps/phase2a/logs'/name,out/name)
        run(['rpm','-q','gcc','gcc-c++','glibc','cmake','ninja-build','meson','glib2-devel','pixman-devel','libfdt-devel','dtc','libgcrypt-devel','arm-none-eabi-gcc-cs','arm-none-eabi-binutils-cs','gdb','python3','libubsan','libasan'],Path('host-packages.log'))
        run(['uname','-a'],Path('host-platform.log'))
        old=ET.parse(ROOT/'docs/validation/native-bench/final/vhdl-debug/tests.xml').getroot()
        old_names={t.get('name')for t in old.findall('testcase')};assert len(old_names)==108
        reviewed=ET.parse(ROOT/'docs/validation/arm-pl/final-current/vhdl-debug/tests.xml').getroot()
        reviewed_names={t.get('name')for t in reviewed.findall('testcase')};assert len(reviewed_names)==124
        hardened=ET.parse(ROOT/'docs/validation/arm-pl/control-hardening/final/vhdl-debug/tests.xml').getroot()
        hardened_names={t.get('name')for t in hardened.findall('testcase')};assert len(hardened_names)==130
        if a.linux:
            prior_linux=ET.parse(ROOT/'docs/validation/linux/final/full/vhdl-debug/tests.xml').getroot()
            prior_linux_names={t.get('name')for t in prior_linux.findall('testcase')};assert len(prior_linux_names)==138
            run(['python3','scripts/bootstrap_linux.py','--verify-only','--verify-sources'],Path('linux-dependency-verification.log'))
            shutil.copyfile(ROOT/'.deps/phase2b/receipt.json',out/'linux-dependencies.json')
            shutil.copyfile(ROOT/'.deps/phase2b/install/kernel.config',out/'linux-kernel.config')
            for f in (ROOT/'.deps/phase2b/logs').glob('*.log'):shutil.copyfile(f,out/('linux-'+f.name))
            run(['rpm','-q','bc','flex','bison','openssl-devel'],Path('linux-host-packages.log'))
        for profile in a.profiles:
            dest=out/profile;dest.mkdir();b=ROOT/'build'/profile
            env={**os.environ,'VZLAB_ARM_TEST_OUTPUT':str(dest/'arm')}
            if a.linux:env['VZLAB_LINUX_TEST_OUTPUT']=str(dest/'linux')
            run(['cmake','--preset',profile,'-DVZLAB_ARM=ON','-DVZLAB_BENCH=ON','-DVZLAB_LINUX='+('ON'if a.linux else'OFF')],Path(profile)/'configure.log')
            run(['cmake','--build','--preset',profile],Path(profile)/'build.log')
            run(['ctest','--preset',profile,'--output-junit',str(dest/'tests.xml')],Path(profile)/'tests.log',env=env,timeout=600)
            suite=ET.parse(dest/'tests.xml').getroot();names={t.get('name')for t in suite.findall('testcase')}
            assert old_names<=names,'prior Phase 1C test removed';assert int(suite.get('failures'))==0
            assert reviewed_names<=names,'reviewed Phase 2A test removed'
            assert hardened_names<=names,'reviewed hardening test removed'
            result=dict(tests=int(suite.get('tests')),failures=0,previous_tests_preserved=108,reviewed_tests_preserved=124)
            result['hardened_tests_preserved']=130
            if a.linux:
                assert prior_linux_names<=names,'reviewed Phase 2B test removed'
                result['reviewed_linux_tests_preserved']=138
                result['linux_hardening_artifacts_sha256']={'vzlab-arm-console-tests':sha(b/'vzlab-arm-console-tests')}
            control_tests={name for name in names if name.startswith(('control.','arm.control-'))}
            result['control_hardening_tests']=sorted(control_tests)
            result['control_hardening_artifacts_sha256']={name:sha(b/name)for name in('vzlab-control-failure-tests','vzlab-control-failure-asan','vzlab-arm-controls')if(b/name).is_file()}
            if 'control.asan-disconnect-pause'in names:
                run(['ldd',b/'vzlab-control-failure-asan'],Path(profile)/'focused-asan-runtime.log')
            for repeat in range(2):
                extra_env={**os.environ,'VZLAB_ARM_TEST_OUTPUT':str(dest/'gdb-repeats'/str(repeat))}
                run(['python3','tests/arm/pair.py','--build',b,'--case','gdb'],Path(profile)/f'gdb-repeat-{repeat}.log',env=extra_env,timeout=30)
            for tool in ('phase1c_provenance.py','arm_provenance.py'):
                run(['python3',ROOT/'tools'/tool,'verify','--build',b],Path(profile)/(tool+'.log'))
            if a.linux:
                run(['python3','tools/linux_provenance.py','verify','--build',b],Path(profile)/'linux-provenance.log')
                for directory in ('linux_receipts','linux_generated'):
                    for f in (b/directory).rglob('*'):
                        if f.is_file()and f.suffix in('.json','.dts','.h','.vhd','.cpp'):
                            target=dest/directory/f.relative_to(b/directory);target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,target)
                result['linux']={str(f.relative_to(dest/'linux')):json.loads(f.read_text())for f in(dest/'linux').rglob('results.json')}
                assert len(result['linux'])==9,'missing Linux functional/control/debugger evidence'
            run(['python3','tools/plugin_provenance.py','verify','--build',b,'--output',b/'public_plugins/manifest.json'],Path(profile)/'public-plugins-provenance.log')
            for directory in ('arm_receipts','phase1c_receipts','arm_generated','bench_generated'):
                for f in (b/directory).rglob('*'):
                    if not f.is_file()or'work'in f.relative_to(b/directory).parts or f.suffix in('.elf','.dtb','.o','.so','.a'):continue
                    target=dest/directory/f.relative_to(b/directory);target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(f,target)
            for name in ('CMakeCache.txt','compile_commands.json','build-provenance.txt'):shutil.copyfile(b/name,dest/name)
            run(['ninja','-C',b,'-t','commands','vzlab-arm-firmware'],Path(profile)/'firmware-build-commands.log')
            # Repeated runs use real paired supervision; all logs live in this
            # fresh attempt, with signed cross-domain timestamp differences.
            measured=[]
            for session in sorted((dest/'arm/paired/firmware/sessions').iterdir()):
                bus=(session/'bus.log').read_text();qemu=(session/'qemu.log').read_text();uart=(session/'uart.log').read_text()
                assertions=[tuple(map(int,x))for x in re.findall(r'IRQ ps=(\d+) level=1 rtl_ticks=(\d+)',bus)]
                receipts=[tuple(map(int,x))for x in re.findall(r'VZLAB_IRQ_RECEIPT qemu_ns=(\d+) raw_qemu_ns=(\d+) pl_ns=(\d+) dev=9 line=0 level=1',qemu)]
                entries=[int(x)for x in re.findall(r'VZLAB_IRQ_ENTRY qemu_ns=(\d+)',qemu)]
                isr=[int(x,16)for x in re.findall(r'isr_observed_tick=([0-9a-f]+)',uart)]
                assert len(assertions)==len(receipts)==len(entries)==len(isr)==3,(session,assertions,receipts,entries,isr)
                for mode,(physical,ticks),(normalized,raw,packet),entry,observed in zip(('RAM','MMIO','WFI'),assertions,receipts,entries,isr):
                    measured.append(dict(session=session.name,mode=mode,pl_assert_ps=physical,rtl_assert_tick=ticks,qemu_receipt_normalized_ns=normalized,qemu_receipt_raw_ns=raw,rp_packet_pl_ns=packet,qemu_irq_exception_entry_ns=entry,firmware_isr_observed_rtl_tick=observed,
                        apparent_cross_domain_receipt_minus_assert_ns=normalized-physical/1000,qemu_entry_after_receipt_ns=entry-raw,isr_observation_after_assert_fclk_ticks=observed-ticks))
            assert len(measured)==9;result['interrupt_measurements']=measured
            (dest/'interrupt-measurements.json').write_text(json.dumps(measured,indent=2)+'\n')
            if not a.skip_gui:
                run(['python3','scripts/validate_gui.py','--build',b,'--output',dest/'gui-pl-only'],Path(profile)/'gui-pl-validation.log',timeout=90)
                run(['python3','scripts/validate_arm_gui.py','--build',b,'--output',dest/'gui-arm'],Path(profile)/'gui-arm-validation.log',timeout=90)
                result['gui_arm']=json.loads((dest/'gui-arm/results.json').read_text());result['gui_pl_only']=json.loads((dest/'gui-pl-only/results.json').read_text())
                if a.linux:
                    run(['python3','scripts/validate_linux_gui.py','--build',b,'--output',dest/'gui-linux'],Path(profile)/'gui-linux-validation.log',timeout=240)
                    result['gui_linux']=json.loads((dest/'gui-linux/results.json').read_text())
            record['profiles'][profile]=result;save();print(profile,result['tests'],'tests passed; IRQ observations',len(measured),flush=True)
        run(['python3','scripts/validate_control_hardening.py','--build',ROOT/'build'/a.profiles[0],
             '--output',out/'reviewed-negative-controls'],Path('reviewed-negative-controls.log'),timeout=120)
        identities={}
        for profile in a.profiles:
            sealed=json.loads((out/profile/'arm_receipts/record.json').read_text())['artifacts_sha256']
            identities[profile]={name:sealed['arm_generated/'+name]for name in('firmware.elf','hardware.dtb')}
        assert len({x['firmware.elf']for x in identities.values()})==1,'firmware ELF is not reproducible across equivalent builds'
        assert len({x['hardware.dtb']for x in identities.values()})==1,'hardware DTB differs across builds'
        record['reproducible_boot_artifacts']=identities
        if a.linux:
            linux_ids={profile:json.loads((out/profile/'linux_generated/receipt.json').read_text())['artifacts_sha256']for profile in a.profiles}
            for name in ('boot.elf','init','initramfs.cpio.gz','guest.dtb','guest-bad-irq.dtb','guest-bad-mmio.dtb','hardware.dtb'):
                assert len({v[name]for v in linux_ids.values()})==1,('Linux boot asset differs across equivalent profiles',name)
            record['reproducible_linux_artifacts']=linux_ids
        assert sources()==record['source_sha256'],'source changed during evidence run'
        record['status']='incomplete-gui-not-run'if a.skip_gui else'passed';save()
        # Integrity inventory of this completed attempt, including XML/screenshots.
        (out/'evidence-sha256.json').write_text(json.dumps({str(f.relative_to(out)):sha(f)for f in sorted(out.rglob('*'))if f.is_file()and'work'not in f.relative_to(out).parts},indent=2)+'\n')
        print('Phase 2B evidence:'if a.linux else'Phase 2A evidence:',out,flush=True)
    except BaseException as e:
        record['status']='failed';record['failure']=str(e);save();raise
if __name__=='__main__':main()
