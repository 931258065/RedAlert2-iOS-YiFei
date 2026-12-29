"""Keep stock YR map indices stable, omit the unbundled bonus tail."""
from pathlib import Path
import re, struct, zlib
root = Path(__file__).resolve().parents[1]/"ra2-files"
catalog = (root/"MISSIONSMD.PKT").read_bytes()
mix = (root/"mapsmd03.mix").read_bytes()
count = struct.unpack_from("<H",mix,4)[0]
ids = {struct.unpack_from("<I",mix,10+12*i)[0] for i in range(count)}
bonus = re.compile(rb"(?m)^(20[1-9]|21[0-8])=(\w+)\r?$")
assert len(bonus.findall(catalog)) == 18
for _, name in bonus.findall(catalog):
    assert zlib.crc32(name.upper()+b".MAP") not in ids, name
assert zlib.crc32(b"XPOTOMAC.MAP") in ids
out = bonus.sub(rb";\g<0>",catalog)
assert out.split(b";201=")[0] == catalog.split(b"201=")[0]
(root/"yr_playable.pkt").write_bytes(out)
