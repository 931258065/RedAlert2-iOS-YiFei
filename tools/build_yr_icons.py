"""Stage only sidebar images referenced by YR art, using the local MIX files."""
from pathlib import Path
import re
import struct
import sys
import zlib


def entries(path):
    raw = path.read_bytes()
    flags, count, size = struct.unpack_from('<IHI', raw)
    base = 10 + count * 12
    if flags & 0x20000 or base + size > len(raw):
        raise ValueError(f'Invalid plain MIX: {path}')
    for key, offset, length in struct.iter_unpack('<III', raw[10:base]):
        if offset + length > size:
            raise ValueError(f'Invalid MIX entry: {path}')
        yield key, raw[base + offset:base + offset + length]


def mix_key(name):
    data = name.upper().encode('ascii')
    tail = len(data) % 4
    if tail:
        data += bytes([tail]) + bytes([data[-tail]]) * (3 - tail)
    return zlib.crc32(data)


def stage(root, dest):
    art = dict(entries(root / 'mode_YR.mix'))[mix_key('artmd.ini')]
    icons = dict(entries(root / 'cameo.mix'))
    icons.update(entries(root / 'cameomd.mix'))
    names = re.findall(rb'(?im)^[ \t]*(?:Alt)?Cameo[ \t]*=[ \t]*([a-z0-9_-]+)', art)
    wanted = {n.decode('ascii').lower() + '.shp' for n in names}
    found = {n: icons[mix_key(n)] for n in wanted if mix_key(n) in icons}
    if 'powricon.shp' not in found:
        raise ValueError('Missing Allied power plant cameo')
    dest.mkdir(parents=True, exist_ok=True)
    for name, data in found.items():
        path = dest / name
        if not path.exists() or path.read_bytes() != data:
            path.write_bytes(data)
    print(f'{len(found)} YR icons staged. Unmatched: {sorted(wanted - found.keys())}')


if __name__ == '__main__':
    stage(Path(sys.argv[1]), Path(sys.argv[2]))
