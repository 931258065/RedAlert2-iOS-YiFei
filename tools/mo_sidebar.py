"""Supply text SHP cameos for MO's PCX-only sidebar entries in staged MIX."""
from pathlib import Path
import re
import sys
from zb49_art import items, text_button, mix_key, pack_mix, parse_mix
from patch_zb49_display import parse_csf

def entries(data):
    return re.finditer(rb'(?ms)^\[([^\]\r\n]+)\][^\n]*\n(.*?)(?=^\[|\Z)',data)

def prepare(raw, csf):
    labels = {k.upper():v[0][1].split('\0')[0].strip() for k,v in parse_csf(csf)[1] if v}
    layers = dict(items(raw))
    names = {}
    for section in entries(layers[mix_key('rulesmd.ini')]):
        keys = dict(re.findall(rb'(?im)^(uiname|image)\s*=\s*([^;\r\n]+)',section[2].upper()))
        label = labels.get(keys.get(b'UINAME',b'').strip().decode('ascii','ignore'))
        if label:
            name = section[1].upper()
            names.setdefault(keys.get(b'IMAGE',name).strip(),label)
            names[name] = label
    key = mix_key('artmd.ini')
    art = layers[key]
    additions = []
    for section in entries(art):
        if not re.search(rb'(?im)^CameoPCX=',section[2]) or re.search(rb'(?im)^Cameo=',section[2]):
            continue
        label = names.get(section[1].upper())
        if not label or len(label)>14 or not label.isprintable():
            continue
        icon = 'MOUI%03d'%len(additions)
        dest = mix_key(icon+'.shp')
        if dest in layers:
            raise ValueError(icon)
        layers[dest] = text_button(label)
        additions.append((section.start(2),b'Cameo='+icon.encode()+b'\r\n'))
    for pos,entry in reversed(additions):
        art = art[:pos]+entry+art[pos:]
    layers[key] = art
    # Superweapons look up SidebarImage directly in rules, bypassing art.
    rules_key = mix_key('rulesmd.ini')
    rules = layers[rules_key]
    supers = []
    for section in entries(rules):
        if not re.search(rb'(?im)^SidebarPCX=', section[2]) or re.search(rb'(?im)^SidebarImage=', section[2]):
            continue
        label = names.get(section[1].upper())
        if not label or len(label)>14 or not label.isprintable():
            continue
        icon = 'MOSW%03d'%len(supers)
        dest = mix_key(icon+'.shp')
        if dest in layers:
            raise ValueError(icon)
        layers[dest] = text_button(label)
        supers.append((section.start(2),b'SidebarImage='+icon.encode()+b'\r\n'))
    for pos,entry in reversed(supers):
        rules = rules[:pos]+entry+rules[pos:]
    layers[rules_key] = rules
    print('MO superweapon labels:',len(supers))
    print('MO sidebar labels:',len(additions))
    return pack_mix(parse_mix(raw)[0],sorted(layers.items()))

if __name__ == '__main__':
    src,dst = map(Path,sys.argv[1:])
    if src.resolve()==dst.resolve():
        raise ValueError('Separate output required')
    data = prepare(src.read_bytes(),src.with_name('mo_ra2md.csf').read_bytes())
    if not dst.exists() or dst.read_bytes()!=data:
        dst.write_bytes(data)
