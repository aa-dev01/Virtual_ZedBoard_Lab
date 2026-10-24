"""Supplemental author verification of retained dependency trees and baseline identity."""
import json,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[5];sys.path.insert(0,str(ROOT/'scripts'));sys.path.insert(0,str(ROOT/'tools'))
from bootstrap_linux import tree,sha
from phase1c_provenance import sources
out=Path(__file__).resolve().parent
record=json.loads((out/'results.json').read_text());assert record['source_sha256']==sources()
r=json.loads((ROOT/'.deps/phase2c/receipt.json').read_text());actual=tree(Path(r['attempt'])/'kernel');assert actual==r['kernel_source']
base=ROOT/'.deps/phase2b';old=json.loads((base/'receipt.json').read_text());assert tree(base/'src/kernel')==old['kernel_source'];assert tree(base/'src/toolchain')==old['toolchain_source']
archive=base/'downloads/linux-6.12.114.tar.xz';assert sha(archive)==r['kernel_archive_sha256']
assert subprocess.check_output(['git','rev-parse','phase-1a-baseline'],cwd=ROOT,text=True).strip()=='9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52'
subprocess.run(['git','merge-base','--is-ancestor','212b6d9a8935643625228b9dd703048493b8af3b','3b2b8d3859e44fc624728bae76fb0f28e7ac995d'],cwd=ROOT,check=True)
result=dict(passed=True,author_execution=True,command=['python3',str(Path(__file__))],implementation_hashes_matched=len(sources()),dma_kernel_source=actual,phase2b_kernel_source=old['kernel_source'],toolchain_source=old['toolchain_source'],kernel_archive_sha256=sha(archive),dma_receipt_sha256=sha(ROOT/'.deps/phase2c/receipt.json'),baseline_tag_unchanged=True,approved_phase2b_ancestor=True)
(out/'deep-source-check.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS deep DMA/kernel/SDK sources, archive,',len(sources()),'implementation hashes and approved baseline/tag')
