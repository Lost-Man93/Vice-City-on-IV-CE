#!/usr/bin/env python3
"""Reproduce Build279 from its exact277 mixed IMG, without installing."""
from pathlib import Path
import argparse, hashlib, json, struct, sys
sys.dont_write_bytecode=True
sys.path.insert(0,str(Path(__file__).resolve().parent))
from repage_wad import repage, EXPECTED, ff, sha
BASE='e4db2bde6c8ce1a261634b7426daa0dec993788b2388a13f22ab43d5152e03fd'
RESULT='69b55542bcd25366415166441065ffb086ab23c88cb63c4c4fa3105a0888a421'
def main():
 p=argparse.ArgumentParser(description=__doc__)
 p.add_argument('--resources-from',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
 a=p.parse_args();src=a.resources_from.resolve(strict=True);out=a.out.resolve()
 root=Path(__file__).resolve().parents[2]
 if out.exists() or out.is_relative_to(root) or src.is_relative_to(out):p.error('Choose a new output directory outside Source and the input.')
 original=src.read_bytes();assert sha(original)==BASE,'Expected original277 script.img'
 archive=ff.ImgArchive.from_path(src,crypto=ff.GTAIVCrypto());assert len(archive.entries)==4296
 rebuilt=bytearray(original);reports=[];outputs={};changed=[]
 for name in EXPECTED:
  index,entry=next((i,e) for i,e in enumerate(archive.entries) if e.name==name)
  raw=entry.read();wad,report=repage(raw,name);repeat,again=repage(raw,name)
  assert wad==repeat and report==again
  outputs[name]=wad;reports.append(report);field=20+16*index
  row=list(struct.unpack_from('<IIIHH',original,field));assert row[0]==struct.unpack_from('<I',raw,8)[0] and row[1]==1 and row[2]*2048==entry.offset
  pos=len(rebuilt);assert pos%2048==0
  allocation=(len(wad)+2047)//2048*2048
  rebuilt.extend(wad);rebuilt.extend(bytes(allocation-len(wad)))
  row[0]=struct.unpack_from('<I',wad,8)[0];row[2]=pos//2048;row[3]=allocation//2048;row[4]=(row[4]&~0x7ff)|(allocation-len(wad));assert row[4]&0x2000
  struct.pack_into('<IIIHH',rebuilt,field,*row);changed.append(field)
 cursor=0
 for field in sorted(changed):assert original[cursor:field]==rebuilt[cursor:field];cursor=field+16
 assert original[cursor:]==rebuilt[cursor:len(original)]
 assert sha(rebuilt)==RESULT and len(rebuilt)==863561728,'Output differs from reviewed279 image'
 out.mkdir(parents=True,exist_ok=False)
 for n,data in outputs.items():
  with (out/n).open('xb') as f:f.write(data)
 with (out/'script.img').open('xb') as f:f.write(rebuilt)
 report=dict(result='PASS',before_sha256=BASE,after_sha256=RESULT,bytes=len(rebuilt),resources=reports,repeat_builds_exact=True,all_other_members_and_original_bytes_except_two_rows_exact=True,installed=False)
 with (out/'build-report.json').open('x') as f:json.dump(report,f,indent=2);f.write('\n')
 print('PASS: two WADs and complete279 IMG reproduced exactly; no installation')
if __name__=='__main__':main()
