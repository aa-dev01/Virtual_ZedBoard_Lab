#!/usr/bin/env python3
"""Regressions against the exact PR #5 reviewed console and debugger gates."""
import argparse,ast,hashlib,json,shutil,subprocess,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tests/linux'))
from debugger_checks import reject_confirmation
REVIEWED='5dd65a739520a4941d07fde2a1e6dd30a1eff8e9'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--build',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args();b=a.build.resolve();out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
    record=dict(status='running',reviewed_head=REVIEWED,current_head=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),reviewed_sources={},current_fixture_sha256={n:sha(ROOT/n)for n in('tests/control/arm_console.cpp','tests/linux/debugger.py','tests/linux/debugger_checks.py')},commands=[],findings={})
    def save():(out/'results.json').write_text(json.dumps(record,indent=2)+'\n')
    def run(cmd,name,stdin=None):
        cmd=list(map(str,cmd));r=subprocess.run(cmd,cwd=ROOT,input=stdin,capture_output=True,text=True,timeout=60)
        (out/name).write_text('$ '+' '.join(cmd)+'\n'+r.stdout+r.stderr);record['commands'].append(dict(command=cmd,log=name,returncode=r.returncode));save();return r
    save()
    try:
        with tempfile.TemporaryDirectory(prefix='vz-pr5-negative-')as tmp:
            tmp=Path(tmp);old=tmp/'reviewed'
            for n in('src/control/arm_pair.cpp','src/control/arm_pair.hpp','src/ipc/transport.cpp','src/ipc/transport.hpp','src/ipc/protocol.hpp','tests/linux/lifecycle.py','scripts/validate_linux_gui.py'):
                data=subprocess.check_output(['git','show',REVIEWED+':'+n],cwd=ROOT);f=old/n;f.parent.mkdir(parents=True,exist_ok=True);f.write_bytes(data);record['reviewed_sources'][n]=sha(f)
            # Macro changes fixture header access only. Reviewed production .cpp
            # and every extracted file remain byte-identical to the reviewed Git tree.
            record['access_seam']='VZLAB_REVIEWED_PRIVATE_ACCESS changes private access in the fixture header include only; no reviewed source is edited.'
            for name,flags in [('Debug',['-O0','-g']),('Release',['-O2']),('UBSan',['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all'])]:
                exe=tmp/('console-'+name);r=run(['/usr/bin/g++','-std=c++20','-pthread',*flags,'-DVZLAB_REVIEWED_PRIVATE_ACCESS','-I'+str(old/'src'),ROOT/'tests/control/arm_console.cpp',old/'src/control/arm_pair.cpp',old/'src/ipc/transport.cpp','-o',exe],name+'-compile.log');assert r.returncode==0,r.stderr
                r=run([exe,'burst',b,ROOT],name+'-reviewed-console.log');assert r.returncode!=0 and 'ASSERT split failure survives eviction'in r.stderr,'regression did not detect F1 specifically'
            record['findings']['F1']='new pipe regression rejects reviewed collect() in Debug/Release/UBSan builds with the specific split-failure assertion'
            gdb=Path(shutil.which('gdb')).resolve();record['gdb']=dict(path=str(gdb),sha256=sha(gdb),version=subprocess.check_output([gdb,'--version'],text=True).splitlines()[0])
            for n in('tests/linux/lifecycle.py','scripts/validate_linux_gui.py'):
                tree=ast.parse((old/n).read_text());writes=[node for node in ast.walk(tree)if isinstance(node,ast.Call)and isinstance(node.func,ast.Attribute)and node.func.attr=='write'and node.args and isinstance(node.args[0],ast.JoinedStr)and 'VZLAB_LINUX_GDB_HALTED'in ast.unparse(node.args[0])];assert len(writes)==1
                # Evaluate only the pinned f-string with the same path variables;
                # this executes the exact reviewed stdin sequence, not a surrogate.
                missing=str(tmp/'unavailable-target');commands=eval(compile(ast.Expression(writes[0].args[0]),'<reviewed-gdb-stdin>','eval'),{'__builtins__':{}},{'path':missing,'paths':[missing]})
                name=Path(n).stem;(out/(name+'-reviewed-stdin.gdb')).write_text(commands)
                r=run([gdb,'-q','--nx',ROOT/'.deps/phase2b/install/vmlinux'],name+'-reviewed-gdb.log',commands)
                combined=r.stdout+r.stderr;accepted='VZLAB_LINUX_GDB_HALTED'in r.stdout
                assert r.returncode==0 and accepted and ('No registers'in combined or 'no registers'in combined),'reviewed false confirmation not reproduced'
                try:reject_confirmation(accepted)
                except AssertionError as e:assert str(e)=='ASSERT unavailable target cannot confirm halt'
                else:raise AssertionError('new confirmation regression failed to reject reviewed gate')
                record['findings'][n]=dict(old_gate_accepted_failed_attach=True,gdb_returncode=r.returncode,new_regression_rejection='ASSERT unavailable target cannot confirm halt')
        record['status']='passed-specific-defects-detected';save();print('PASS reviewed F1 three-profile sensitivity and both exact F2 GDB stdin gates')
    except BaseException as e:
        record['status']='failed';record['failure']=str(e);save();raise
if __name__=='__main__':main()
