"""Stage a 4.9 compatibility layer without modifying the source archive."""
from pathlib import Path
import re
import sys, struct
from build_yr_icons import mix_key
from patch_china_side import pack_mix, parse_mix

# Only change Image, never transfer cost, faction or tech prerequisites.
BUILDINGS = {
    b'CACNST': b'GACNST',
    b'CABPOWR': b'GAPOWR', b'CAHAND': b'GAPILE',
    b'CAREFN': b'GAREFN', b'CAWEAP': b'GAWEAP',
    b'CARADR': b'GAAIRC', b'CADEPT': b'GADEPT',
    b'CATECH': b'GATECH', b'CAROBO': b'GAROBO',
    b'CACPOWR': b'NANRCT', b'CASPEED': b'NAINDP',
    b'CASTGE': b'GAGAP', b'CAECM': b'NARADR',
    b'CACSPH': b'GACSPH', b'CAMCD': b'GAWETH',
    b'CABNKR': b'NABNKR', b'CAYARD': b'GAYARD',
}


# Original 60x48 text buttons. Use the local 4.9 string table, without
# importing names baked into cameos from other factions.
CAMEOS = dict(zip('CBMIN CBMON CBLTNK PHAL STNK CBSMECH CBCMHE CBROBO HVR CBMMCH CBSCHP CBFIGT CBJAMR CBJUGG CBWRYTNK CBBFRT CBMCV CBRPLN CBGEIE CBHK47 CBION HWTZ DF41 NBZBKC'.split(),
                   'CBMIN CBMON CBLTNK CBEMPT CBSTNK CBSMECH CBCMHE CBROBO CBMLRS CBMMCH CBSCHP CBFIGT CBJAMR CBJUGG CBWRYTNK CBBFRT CBMCV9 CBRPLN CBGEIE CBHK47 CBION CBHOWI DF41 NBZBKC'.split()))


# Buildings whose own art section lacks a stock sidebar entry. All four
# offshore oil wells share ZAHOIL, so use the same neutral label for each.
BUILDING_CAMEOS = """
CATORP YARIREFN YARADR GATEK NATEK YATEK ZATEK CAWALL CAMINE CAPILL CATBNK
CASNT CAAGUN CALASR CASAM CAGUNT CAMAAA NAGAP YAGAP CAGAP NASPYSAT YASPYSAT
GACBALL YABEACON CASENS ZAHOIL GAHSILO NAABOMB CACAFGL GALIBERTY NATTOW
GATIMEOUT NATSAM GAMETEOR GASTORM NAMAYAN GAIONTOWER NALWMISL YARBGR CABIGBERTHA
""".split()
CAMEOS.update((name, name) for name in BUILDING_CAMEOS)
# Shared civilian art is also used by several faction-specific variants.
CAMEOS.update({'CAOILD':'ZAOIL4', 'CASLAB':'ZASLAB'})
SHARED_LABELS = {'ZAHOIL':'海洋油井','CAOILD':'科技炼油厂','CASLAB':'秘密实验室'}
AIRCRAFT_IMAGES = {'CDPLN':'BEAG', 'CDH6':'BPLN'}
CAMEOS.update((name,name) for name in AIRCRAFT_IMAGES)

# Missing infantry sidebar art. Keep the existing vehicle and building IDs stable.
INFANTRY_CAMEOS = dict(SHKD='SHK', SNIPED='SNIPE', NCBORIS='BORIS')
INFANTRY_CAMEOS.update((name, name) for name in """
YCDOG NCFSHK GCPRSTR CCPLA CCJET CCBAZC CCFLAM CCENG CCVOLKOV CCDOG
CCPARASITE MEDIC GCFRIEZA NCSHOCKT YCRAHN NCFM GCBIO NCQIBING NCVOLKOV
NCANT GARG YCFIREMAN YBVISLRG GCYCOM NCCMDER YCREAPER NCHGUN GCGUN
NCHOP YCLONG CCTEKKA GCCMDER NCTMTOR NCYBORG NCRMNV
""".split())
CAMEOS.update(INFANTRY_CAMEOS)


def text_button(text):
    from PIL import ImageFont
    palette = (Path(__file__).resolve().parents[1]/'ra2-files/cameo.pal').read_bytes()
    def color(rgb):
        return min(range(2,256), key=lambda i: sum((palette[i*3+j]*4-c)**2 for j,c in enumerate(rgb)))
    bg,edge,fg = map(color, [(19,32,48),(223,171,71),(248,249,250)])
    buf = bytearray([bg]*2880)
    buf[:120] = bytes([edge])*120
    buf[-60:] = bytes([edge])*60
    split = min(4, len(text)-2)
    lines = [text] if len(text)<=4 else [text[:split],text[split:]]
    for i,line in enumerate(lines):
        font=ImageFont.truetype('/System/Library/Fonts/STHeiti Medium.ttc',min(16,56//len(line)))
        mask=font.getmask(line,mode='L')
        w,h=mask.size
        assert w<=60 and h<=22
        top=(48-h)//2 if len(lines)==1 else (24-h)//2+i*23
        for j,v in enumerate(bytes(mask)):
            if v>=80:buf[(top+j//w)*60+(60-w)//2+j%w]=fg
    return struct.pack('<8H4I',0,60,48,1,0,0,60,48,1,0,0,32)+buf

def items(raw):
    _, index = parse_mix(raw)
    base = 10 + len(index) * 12
    for key, offset, length in index:
        if base + offset + length > len(raw):
            raise ValueError('Invalid MIX offset')
        yield key, raw[base + offset:base + offset + length]


# Upgraded yards point to the base art ID, not their own section.
YARD_STAGES = (b'CACNST2', b'CACNST3', b'CACNST9')


def restore(archive):
    flags, _ = parse_mix(archive)
    layers = dict(items(archive))
    key = mix_key('rulesmd.ini')
    rules = layers[key]
    art = layers[mix_key('artmd.ini')].upper()
    for name, target in BUILDINGS.items():
        if b'[' + target + b']' not in art:
            raise ValueError(f'Missing fallback art {target!r}')
        if b'[' + name + b']' in art:
            continue
        match = re.search(rb'(?ms)^\[' + name + rb'\][^\n]*\n(.*?)(?=^\[|\Z)', rules)
        if not match:
            raise ValueError(f'Missing rules for {name!r}')
        body = match[1]
        image = re.search(rb'(?im)^Image=([^;\r\n]+)', body)
        if image and image[1].strip().upper() != name:
            continue
        if image:
            body = body[:image.start(1)] + target + body[image.end(1):]
        else:
            body = b'Image=' + target + b'\r\n' + body
        rules = rules[:match.start(1)] + body + rules[match.end(1):]
    # MCVICON has an Allied caption baked into it. Share the upgraded
    # China cameo while retaining the existing MCV voxel fallback.
    if b'[CBMCV]' not in art:
        rules = re.sub(rb'(?ms)(^\[CBMCV\][^\[]*?^Image=)MCV(?=\r?$)',
                       rb'\g<1>CBMCV', rules)
    if b'[CACNST]' not in art:
        for stage in YARD_STAGES:
            rules = re.sub(rb'(?ms)(^\[' + stage + rb'\][^\[]*?^Image=)CACNST(?=\r?$)',
                           rb'\g<1>GACNST', rules)
    from patch_zb49_display import parse_csf
    csf = (Path(__file__).resolve().parents[1]/'ra2-files/zb_ra2md.csf').read_bytes()
    labels = {k.upper(): v[0][1] for k,v in parse_csf(csf)[1] if v}
    artkey = mix_key('artmd.ini')
    for i,(name,unit) in enumerate(CAMEOS.items()):
        icon = f'ZBUI{i:03d}'
        section = re.search(rb'(?ms)^\['+unit.encode()+rb'\][^\[]+',rules)[0]
        label = re.search(rb'(?im)^UIName=([^;\r\n]+)',section)[1].strip().decode().upper()
        button = text_button(SHARED_LABELS.get(name) or labels[label])
        dest = mix_key(icon+'.shp')
        if dest in layers and layers[dest]!=button:
            raise ValueError('Conflicting sidebar resource')
        layers[dest] = button
        header = b'['+name.encode()+b']'
        entry = f'Cameo={icon}\r\n'.encode()
        if name in AIRCRAFT_IMAGES:
            entry += f'Image={AIRCRAFT_IMAGES[name]}\r\nVoxel=yes\r\nRemapable=yes\r\n'.encode()
        # Both upgraded trucks use CBMCV. Keep the China sidebar label
        # and use the same voxel as the starter when no native art exists.
        if name == 'CBMCV' and header not in art:
            entry += b'Image=MCV\r\nVoxel=yes\r\nRemapable=yes\r\n'
        if header not in layers[artkey].upper():
            layers[artkey] += b'\r\n'+header+b'\r\n'+entry
        elif entry not in layers[artkey]:
            pos=layers[artkey].index(b'\n',layers[artkey].upper().index(header))+1
            layers[artkey]=layers[artkey][:pos]+entry+layers[artkey][pos:]
    # Both DF41 and DF42 use this aircraft image for their launched missile.
    if b'[DF41ROCKET]' not in layers[artkey].upper():
        layers[artkey] += (b'\r\n[DF41ROCKET]\r\nImage=V3ROCKET\r\nVoxel=yes\r\n'
                           b'Remapable=no\r\nCanBeHidden=no\r\n')
    # China is registered as GDI. Align the planner for its yard's
    # buildings without restricting owners or captured-yard prerequisites.
    def align_planner(section):
        data = section[0]
        if re.search(rb'(?im)^Prerequisite=[^;\r\n]*\bCACNST[0-9]*\b', data):
            return re.sub(rb'(?m)^AIBasePlanningSide=3(?=[; \t\r\n]|$)',
                          b'AIBasePlanningSide=0', data)
        return data
    layers[key] = re.sub(rb'(?ms)^\[([^\]]+)\][^\n]*\n(.*?)(?=^\[|\Z)', align_planner, rules)
    return pack_mix(flags, sorted(layers.items()))


if __name__ == '__main__':
    src, dst = map(Path, sys.argv[1:])
    if src.resolve() == dst.resolve():
        raise ValueError('Use a separate output')
    data = restore(src.read_bytes())
    if not dst.exists() or dst.read_bytes() != data:
        dst.write_bytes(data)
