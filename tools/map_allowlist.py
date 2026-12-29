"""Emit only stock scenarios present byte-for-byte in RA2-compatible MIX."""
from pathlib import Path
import struct,zlib
root=Path(__file__).resolve().parents[1]
d=(root/'ra2-files/mapsmd03_ra2.mix').read_bytes()
n=struct.unpack_from('<H',d,4)[0]; start=10+n*12
ids={k:(o,l) for k,o,l in struct.iter_unpack('<III',d[10:start])}
names=[]
for p in sorted((root/'ra2-files/Maps/Standard').glob('*.map')):
 key=zlib.crc32(p.name.upper().encode('ascii'))
 if key in ids:
  o,l=ids[key]
  assert d[start+o:start+o+l]==p.read_bytes()
  names.append(p.name)
assert len(names)==n==103
(root/'src/win32hle/ra2_standard_maps.inc').write_text('/* Generated with tools/map_allowlist.py */\n'+''.join('    "'+name+'",\n' for name in names))
# Keep map mode sections intact. Remove only unavailable MultiMaps entries.
import re
catalog=(root/'ra2-files/yr_playable.pkt').read_bytes()
head,rest=catalog.split(b'[XMP01T4]',1)
def restrict(m):
 # GroundZe crashes legacy terrain loading even with one opponent.
 if m[1].lower()==b'groundze': return b';'+m[0]
 return m[0] if m[1].decode().lower()+'.map' in names else b';'+m[0]
head=re.sub(rb'(?m)^\d+=(\w+)\r?$',restrict,head)
active=re.findall(rb'(?m)^\d+=(\w+)',head)
assert len(active)>75 and all(n.decode().lower()+'.map' in names for n in active)
print('legacy catalog',len(active))
(root/'ra2-files/legacy_playable.pkt').write_bytes(head+b'[XMP01T4]'+rest)
