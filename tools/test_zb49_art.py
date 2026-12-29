"""Verify 4.9 changes only the intended building image references."""
import re
import sys
from pathlib import Path
from zb49_art import items, restore, mix_key, BUILDINGS, CAMEOS
src = Path(__file__).resolve().parents[1]/'ra2-files/mode_ZB49.mix'
original = src.read_bytes()
staged = (Path(sys.argv[1])/'mode_ZB49.mix').read_bytes()
assert restore(original) == staged == restore(staged)
before, after = dict(items(original)), dict(items(staged))
key = mix_key('rulesmd.ini')
old, new = before.pop(key), after.pop(key)
art = mix_key('artmd.ini')
base_art, new_art = before.pop(art), after.pop(art)
for i, name in enumerate(CAMEOS):
    icon=f'ZBUI{i:03d}'
    data=after.pop(mix_key(icon+'.shp'))
    assert len(data)==2912 and len(set(data[32:]))>=3
    line=f'Cameo={icon}\r\n'.encode()
    assert new_art.count(line)==1
    if name=='CBMCV':
        section=re.search(rb'(?ms)^\[CBMCV\]\r?\n(.*?)(?=^\[|\Z)',new_art)
        assert section and line in section[1], 'China MCV icon attached to wrong section'
    new_art=new_art.replace(line,b'')
assert new_art.startswith(base_art)
assert before == after
def sections(data):
    return {m[1]:m[2] for m in re.finditer(rb'(?ms)^\[([^\]]+)\][^\n]*\n(.*?)(?=^\[|\Z)',data)}
a,b = sections(old),sections(new)
mapped={k for k in a if b'CACNST' in a[k] and b'AIBasePlanningSide=3' in a[k]}
assert {b'CABPOWR',b'CAHAND',b'CAREFN',b'CAWEAP'} <= mapped
for k in mapped:
    assert b'AIBasePlanningSide=0' in b[k], k
    b[k]=b[k].replace(b'AIBasePlanningSide=0',b'AIBasePlanningSide=3')
assert b'Image=CBMCV' in b[b'CBMCV'].splitlines()
assert b[b'CBMCV']==a[b'CBMCV'].replace(b'Image=MCV',b'Image=CBMCV')
b[b'CBMCV']=a[b'CBMCV']
assert b'Cameo=MCVICON' in sections(new_art)[b'MCV'].splitlines()
for stage in (b'CBMCV3',b'CBMCV9'):
    assert b'Image=CBMCV' in b[stage].splitlines()
    assert b[stage]==a[stage]
truck = sections(new_art)[b'CBMCV'].splitlines()
assert all(x in truck for x in (b'Image=MCV', b'Voxel=yes', b'Remapable=yes'))
for stage in (b'CACNST2', b'CACNST3', b'CACNST9'):
    assert b'Image=GACNST' in b[stage]
    assert b[stage] == a[stage].replace(b'Image=CACNST', b'Image=GACNST')
    b[stage] = a[stage]
assert {k for k in a if a[k]!=b[k]} == set(BUILDINGS)
for name,target in BUILDINGS.items():
    assert b'Image='+target+b'\r\n' in b[name]
    strip=lambda data:re.sub(rb'(?m)^Image=[^\n]*\n',b'',data)
    assert strip(a[name])==strip(b[name])
print(f'{len(BUILDINGS)} ZB49 building images verified, {len(mapped)} planner entries, owners and prerequisites preserved')

from zb49_art import INFANTRY_CAMEOS
assert {'CCPLA','CCBAZC','CCENG','CCDOG'} <= INFANTRY_CAMEOS.keys()
catalog = sections(dict(items(staged))[art])
for image, unit in INFANTRY_CAMEOS.items():
    body = a[unit.encode()]
    target = re.search(rb'(?im)^Image=([^;\r\n]+)', body)
    assert (target[1].strip() if target else unit.encode()) == image.encode(), unit
    assert image.encode() not in sections(base_art)
    expected = f'Cameo=ZBUI{list(CAMEOS).index(image):03d}'.encode()
    assert catalog[image.encode()].strip().splitlines() == [expected], image
print(f'{len(INFANTRY_CAMEOS)} ZB49 infantry button mappings verified')
