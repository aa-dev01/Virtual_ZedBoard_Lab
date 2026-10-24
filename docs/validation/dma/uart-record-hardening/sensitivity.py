"""Run the fresh complete-record regression against the pre-fix harness bytes."""
import hashlib,json,runpy,subprocess,sys,types
from pathlib import Path
ROOT=Path(__file__).resolve().parents[4];old_commit='47258d879c03adf966dbf0a9d9da1f7fcd725872'
source=subprocess.check_output(['git','show',old_commit+':tests/linux/session.py'],cwd=ROOT,text=True)
m=types.ModuleType('session');m.__file__=str(ROOT/'tests/linux/session.py');exec(compile(source,m.__file__,'exec'),m.__dict__);sys.modules['session']=m;sys.argv=['records.py']
try:runpy.run_path(str(ROOT/'tests/dma/records.py'),run_name='__main__')
except AssertionError as error:
 assert 'ASSERT fixture waits for complete UART record'in str(error),str(error)
 result=dict(passed=True,author_execution=True,old_commit=old_commit,old_session_sha256=hashlib.sha256(source.encode()).hexdigest(),specific_assertion=str(error))
 Path(__file__).with_name('sensitivity.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS new UART fixture regression specifically detects pre-fix harness')
else:raise AssertionError('pre-fix UART harness escaped new regression')
