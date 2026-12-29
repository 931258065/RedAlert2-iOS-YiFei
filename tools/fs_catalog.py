"""Build a separate skirmish catalog from the two matching local mod catalogs."""
from pathlib import Path
import re
import sys

# Only expose missions verified in both mods. Keep the native cooperative entry.
STANDARD = (b'FS001 Desert Escape', b'FS003 Antarctic Explore',
            b'FS004 ALL Escape',
            b'FS005 Fangshou all', b'FS006 Fangshou sov',
            b'FS007 Smcg infantry', b'FS008 Smcg tank', b'FS009 Kirov defense',
            b'FS010 Mind guard')


def read_catalog(path):
    data = path.read_bytes()
    start = data.index(b'[MultiMaps]\r\n1=XMP29U2')
    end = data.index(b'\x00', start)
    return data[start:end].split(b';ZhanTianJi_', 1)[0]


def add_standard(data):
    names = re.findall(rb'(?m)^\d+=([^\r\n]+)', data.split(b'\n[', 1)[0])
    if len(names) != 657:
        raise ValueError('Unexpected custom map list')
    for name in STANDARD:
        if names.count(name) != 1:
            raise ValueError(name)
        pattern = rb'(?im)(^\[' + re.escape(name) + rb'\]\r?\n[^\[]*?^GameMode=)(cooperative)\r?$'
        data, count = re.subn(pattern, rb'\1standard, \2\r', data)
        if count != 1:
            raise ValueError(name)
    return data


if __name__ == '__main__':
    root = Path(sys.argv[1])
    data = read_catalog(root / 'yf_langmd.mix')
    if data != read_catalog(root / 'zb_langmd.mix'):
        raise ValueError('Custom map catalogs diverged')
    Path(sys.argv[2]).write_bytes(add_standard(data))
