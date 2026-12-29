"""Check staged MO sidebar entries without changing gameplay data."""
from pathlib import Path
import re
import sys
from mo_sidebar import items, mix_key

root = Path(__file__).resolve().parents[1]
original = dict(items((root/'ra2-files/mode_MO.mix').read_bytes()))
built = dict(items((Path(sys.argv[1])/'mode_MO.mix').read_bytes()))
art = mix_key('artmd.ini')
rules = mix_key('rulesmd.ini')
supers = re.findall(rb'(?m)^SidebarImage=(MOSW\d{3})\r\n', built[rules])
assert len(set(supers)) == len(supers) == 95
assert re.sub(rb'(?m)^SidebarImage=MOSW\d{3}\r\n',b'',built[rules]) == original[rules]
assert re.search(rb'\[NukeSpecial\]\r\nSidebarImage=MOSW',built[rules])
for key, data in original.items():
    if key not in (art,rules):
        assert built[key] == data
icons = re.findall(rb'(?m)^Cameo=(MOUI\d{3})\r\n',built[art])
assert len(set(icons)) == len(icons) == 394
assert re.sub(rb'(?m)^Cameo=MOUI\d{3}\r\n',b'',built[art]) == original[art]
assert set(built)-set(original) == {mix_key(i.decode()+'.shp') for i in icons+supers}
for key in set(built)-set(original):
    assert len(built[key]) == 32+60*48
    assert len(set(built[key][32:])) >= 3
print('MO icons and unchanged gameplay settings verified')
