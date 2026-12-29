"""Check that custom skirmish aliases only add a mode to verified entries."""
from pathlib import Path
import sys
from fs_catalog import STANDARD, add_standard, read_catalog

app = Path(sys.argv[1])
original = read_catalog(app / 'yf_langmd.mix')
assert original == read_catalog(app / 'zb_langmd.mix')
actual = (app / 'fs_playable.dat').read_bytes()
assert add_standard(original) == actual
assert actual.count(b'GameMode=standard, cooperative') == len(STANDARD)
assert actual.replace(b'GameMode=standard, cooperative', b'GameMode=cooperative') == original
assert len(set(STANDARD)) == len(STANDARD)
for name in STANDARD:
    section = actual.split(b'[' + name + b']', 1)[1].split(b'[', 1)[0]
    assert b'GameMode=standard, cooperative' in section
try:
    add_standard(original.replace(b'[FS001 Desert Escape]', b'[missing]'))
except ValueError:
    pass
else:
    raise AssertionError('Missing map section accepted')
print(len(STANDARD), 'custom mode additions, original catalog otherwise unchanged')
