"""Check stock map resources against the original MIX payload and packaged app."""
from pathlib import Path
import re, struct, sys, zlib
assets = Path(__file__).resolve().parents[1]/'ra2-files'
app = Path(sys.argv[1])
mix = (assets/'mapsmd03.mix').read_bytes()
count = struct.unpack_from('<H',mix,4)[0]
base = 10+count*12
index = {key:(off,n) for key,off,n in struct.iter_unpack('<III',mix[10:base])}
maps = list((assets/'Maps/Standard').glob('*.map'))
assert len(maps)==count==131
assert (app/'yr_playable.pkt').read_bytes()==(assets/'yr_playable.pkt').read_bytes()
for p in maps:
    key = zlib.crc32(p.name.upper().encode('ascii'))
    off,n = index[key]
    raw = (app/'YRStandard'/p.name).read_bytes()
    assert raw == p.read_bytes() == mix[base+off:base+off+n], p
    section = re.search(rb'(?ims)^\[Waypoints\]\s*(.*?)(?=^\[|\Z)',raw)
    assert section and len(set(re.findall(rb'(?m)^([0-7])\s*=\s*[1-9]\d*',section[1])))>=2, p
    assert re.search(rb'(?ims)^\[PreviewPack\]\s*\d+=\S+',raw),p
print('131 stock scenarios match MIX, preview blocks and starts verified')

# The extra standard-mode entries must not leak into the YR catalog.
from mo_catalog import for_mo
stock = (app/'yr_playable.pkt').read_bytes()
coop = {p.stem.lower(): p for p in (assets/'Maps/Cooperative').glob('*.map')}
listed = {m[1].decode().lower() for m in re.finditer(
    rb'(?im)^\[(\w+)\]\r?\n(?=[^\[]*?^GameMode=cooperative[ \t]*\r?$)', stock)}
assert len(coop) == 10 and listed == set(coop)
for name, source in coop.items():
    raw = (app/'YRStandard'/source.name).read_bytes()
    assert raw == source.read_bytes() and not (app/source.name).exists(), name
    points = re.search(rb'(?ims)^\[Waypoints\]\s*(.*?)(?=^\[|\Z)',raw)[1]
    assert len(set(re.findall(rb'(?m)^[0-7]\s*=\s*([1-9]\d*)',points))) >= 4, name
    assert all(key in raw for key in (b'[PreviewPack]', b'[IsoMapPack5]', b'[Triggers]')), name
print('10 cooperative maps match local source and catalog')
mo = (app/'mo_playable.dat').read_bytes()
assert for_mo(stock) == mo == for_mo(mo)
changed = [(a,b) for a,b in zip(stock.splitlines(),mo.splitlines()) if a!=b]
assert len(changed)==19 and len(stock.splitlines())==len(mo.splitlines())
assert all(b==a.replace(b'GameMode=',b'GameMode=standard, ') for a,b in changed)
for line in re.findall(rb'(?im)^GameMode=([^\r\n]+)', mo):
    modes = {mode.strip().lower() for mode in line.split(b',')}
    if b'teamgame' in modes:
        assert b'standard' in modes, line
assert all((assets/'Maps/Standard'/(name.decode().lower()+'.map')).is_file()
           for name in re.findall(rb'(?im)^\[([^\]]+)\]\r?\n(?=[^\[]*?^GameMode=teamgame\r?$)', stock))
print('MO catalog has 19 extra standard-mode flags, including all team-only maps')
