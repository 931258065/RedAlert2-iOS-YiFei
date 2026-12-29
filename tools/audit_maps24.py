"""Read-only inventory of loose maps and accessible MIX directories."""
from pathlib import Path
import struct,re,base64,csv,collections,zlib
root=Path(__file__).resolve().parents[1]
src=root/'ra2-files'
out=root/'docs/verification/1224'
out.mkdir(exist_ok=True,parents=True)
rows=[]; packs=[]
def section(d,key):
 m=re.search(rb'(?ims)^\['+key+rb'\][ \t]*\r?\n(.*?)(?=^\[|\Z)',d)
 return m[1] if m else b''
def inspect(name,d):
 starts=dict(re.findall(rb'(?m)^([0-7])\s*=\s*([1-9]\d*)',section(d,b'Waypoints')))
 flags=[]
 if len(set(starts.values()))<2:flags.append('starts')
 if not section(d,b'Map'):flags.append('metadata')
 if not section(d,b'IsoMapPack5'):flags.append('terrain')
 block=section(d,b'PreviewPack')
 if not block: flags.append('preview-absent')
 else:
  try:
   raw=base64.b64decode(b''.join(re.findall(rb'(?m)^\d+\s*=\s*(\S+)',block)),validate=True)
   pos=total=0
   while pos<len(raw):
    n,r=struct.unpack_from('<HH',raw,pos);pos+=4+n;total+=r
    if not n or not r: raise ValueError()
   dims=re.search(rb'(?im)^Size=\d+,\d+,(\d+),(\d+)',section(d,b'Preview'))
   if pos!=len(raw) or not total or (dims and total!=3*int(dims[1])*int(dims[2])):raise ValueError()
  except (ValueError,struct.error):flags.append('preview-size')
 rows.append((name,len(d),len(starts),','.join(flags) or 'structure-ok'))
for p in sorted(src.rglob('*')):
 if p.suffix.lower() in ('.map','.yrm','.mpr') and p.is_file():inspect(str(p.relative_to(src)),p.read_bytes())
print('loose',len(rows),collections.Counter(x[3] for x in rows))
for p in sorted(src.glob('*.mix')):
 with p.open('rb') as f:
  h=f.read(10)
  if len(h)<10:continue
  flags,n,size=struct.unpack('<IHI',h)
  if flags not in (0,65536) or 10+n*12>p.stat().st_size:
   packs.append((p.name,'unparsed',0));continue
  idx=f.read(n*12);base=10+n*12;found=0
  for key,off,l in struct.iter_unpack('<III',idx):
   if off+l+base>p.stat().st_size or l<4000 or l>8000000:continue
   f.seek(base+off);d=f.read(l)
   if b'[Waypoints]' in d and b'[Map]' in d:
    inspect(f'{p.name}/{key:08X}',d);found+=1
  packs.append((p.name,'plain-directory',found))
for file,fields,data in [('maps.csv',['resource','bytes','starts','check'],rows),('packs.csv',['archive','scope','scenarios'],packs)]:
 with (out/file).open('w',encoding='utf-8-sig') as f:
  w=csv.writer(f);w.writerow(fields);w.writerows(data)
print('all entries including copies',len(rows),collections.Counter(x[3] for x in rows))
print('archives',collections.Counter(x[1] for x in packs))
