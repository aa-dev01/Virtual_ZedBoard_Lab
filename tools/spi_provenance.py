#!/usr/bin/env python3
"""Bind the SPI RTL, public C11 plugin and actual guest/ELF/DT inputs."""
import argparse,hashlib,json
from pathlib import Path
from phase1c_provenance import sources
ROOT=Path(__file__).resolve().parents[1]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def inputs(settings):
 d=dict(schema=1,source_sha256=sources(),settings=settings,dependency_receipts={n:sha(ROOT/n)for n in ['.deps/phase2a/receipt.json','.deps/phase2b/receipt.json']+(['.deps/phase2c/receipt.json']if settings['dma']=='ON'else[])+(['.deps/phase2d/receipt.json']if settings['smp']=='ON'else[])})
 d['id']=hashlib.sha256(json.dumps(d,sort_keys=True).encode()).hexdigest();return d
def main():
 p=argparse.ArgumentParser();p.add_argument('action',choices=['inputs','seal','verify']);p.add_argument('--build',type=Path,required=True);p.add_argument('--setting',action='append',default=[]);a=p.parse_args();b=a.build.resolve();out=b/'spi_receipts';out.mkdir(exist_ok=True)
 if a.action=='inputs':
  d=inputs(dict(s.split('=',1)for s in a.setting));(out/'inputs.json').write_text(json.dumps(d,indent=2)+'\n');(out/'identity.cpp').write_text('extern "C" { __attribute__((used,visibility("hidden"))) extern const char vzlab_spi_identity[] = "VZLAB_SPI_ID:'+d['id']+'"; }\n');return
 d=json.loads((out/'inputs.json').read_text());assert d==inputs(d['settings']),'SPI inputs changed: reconfigure/rebuild'
 cache={line.split(':',1)[0]:line.split('=',1)[1]for line in(b/'CMakeCache.txt').read_text().splitlines()if'='in line and':'in line.split('=',1)[0]and not line.startswith('//')}
 for key in('SPI','ARM','LINUX'):assert cache['VZLAB_'+key]=='ON'
 for key,c in [('build_type','CMAKE_BUILD_TYPE'),('ubsan','VZLAB_UBSAN'),('bench','VZLAB_BENCH'),('smp','VZLAB_SMP'),('dma','VZLAB_DMA')]:assert d['settings'][key]==cache[c]
 guest=json.loads((b/'spi_generated/linux/receipt.json').read_text());assert guest['dependency_receipt_sha256']==sha(ROOT/'.deps/phase2b/receipt.json')
 for n,h in guest['source_sha256'].items():assert sha(ROOT/n)==h,('SPI stale guest input',n)
 for n,h in guest['artifacts_sha256'].items():assert sha(b/'spi_generated/linux'/n)==h,('SPI stale guest artifact',n)
 targets=['vzlabctl','vzlab-plsim','vzlab_spi_native.so','vzlab_spi_edge.so','vzlab_spi_corrupt.so','vzlab_spi_premature.so','vzlab_spi_device_native.so','vzlab_spi_device_corrupt.so']+(['vzlab-bench']if d['settings']['bench']=='ON'else[])
 for n in targets:assert ('VZLAB_SPI_ID:'+d['id']).encode()+b'\0'in(b/n).read_bytes(),n
 generated={}
 for variant in('native','edge','corrupt','premature'):
  directory=b/'spi_generated'/variant;receipt=json.loads((directory/'provenance.json').read_text())
  assert sha(directory/'model.v')==receipt['netlist_sha256']
  for path,h in receipt['source_sha256'].items():assert sha(Path(path))==h,('stale SPI generated input',path)
  generated[variant]=dict(receipt=receipt,files={f.name:sha(f)for f in directory.iterdir()if f.is_file()})
 record=dict(generated=generated,inputs_id=d['id'],artifacts_sha256={n:sha(b/n)for n in targets},guest=guest,compile_commands=json.loads((b/'compile_commands.json').read_text()))
 if a.action=='seal':(out/'record.json').write_text(json.dumps(record,indent=2)+'\n')
 else:assert record==json.loads((out/'record.json').read_text()),'SPI artifact seal mismatch';print('PASS SPI source/host/guest/toolchain/ELF/DT provenance')
if __name__=='__main__':main()
