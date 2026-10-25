#!/usr/bin/env python3
"""Strict independently built C11 plugin and the real exported DSO boundary."""
import argparse,hashlib,json,os,subprocess,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
def main():
 p=argparse.ArgumentParser();p.add_argument('--build',type=Path,required=True);a=p.parse_args();b=a.build.resolve();out=Path(os.getenv('VZLAB_I2C_TEST_OUTPUT',b/'i2c-production'))/('boundary-'+str(time.time_ns()));out.mkdir(parents=True)
 cache={line.split(':',1)[0]:line.split('=',1)[1]for line in(b/'CMakeCache.txt').read_text().splitlines()if'='in line and':'in line.split('=',1)[0]and not line.startswith('//')}
 cmd=[cache['CMAKE_C_COMPILER'],'-std=c11','-pedantic-errors','-Wall','-Wextra','-Werror','-fPIC','-shared','-fvisibility=hidden','-I',str(ROOT/'include'),str(ROOT/'plugins/i2c/register_device.c'),'-Wl,--version-script='+str(ROOT/'src/plugin/exports.map'),'-o',str(out/'external.so')]
 if cache.get('VZLAB_UBSAN')=='ON':cmd+=['-fsanitize=undefined','-fno-sanitize-recover=all']
 subprocess.run(cmd,check=True,timeout=20)
 for path,name in [(out/'external.so','vzlab_plugin_entry_v1'),(b/'vzlab_i2c_device_native.so','vzlab_plugin_entry_v1'),(b/'vzlab_i2c_native.so','vzlab_i2c_model_entry_v1')]:
  r=subprocess.check_output(['nm','-D','--defined-only',path],text=True);assert {l.split()[-1]for l in r.splitlines()}=={name},('unexpected DSO export',r)
 result=subprocess.run([b/'vzlab-i2c-adapter',b/'vzlab_i2c_native.so',out/'external.so','data'],capture_output=True,text=True,timeout=30);(out/'run.log').write_text(result.stdout+result.stderr);assert result.returncode==0,result.stdout+result.stderr
 (out/'results.json').write_text(json.dumps(dict(author_execution=True,passed=True,command=cmd,artifact_sha256=hashlib.sha256((out/'external.so').read_bytes()).hexdigest(),public_header_sha256=hashlib.sha256((ROOT/'include/vzlab/plugin_v1.h').read_bytes()).hexdigest()),indent=2)+'\n')
 print('PASS independent strict C11 I2C plugin, sole exports and resolved feedback')
if __name__=='__main__':main()
