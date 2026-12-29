#!/usr/bin/env python3
"""Fix the leftover Korea flag/text after exposing China in 红警争霸 4.9.

The stock YR Skirmish dialog indexes flags and PlayerSide/LoadBrief strings by
the low [Countries] slot.  ZB49 puts China in slot 1, whose original occupant
was Korea (Alliance).  The resulting China country works, but the dialog draws
Korea's flag and asks for STT:PlayerSideKorea / LoadBrief:Korea.

Stock YR also does not implement Phobos' File.Flag field, so setting File.Flag
alone is not enough for the flag.  We therefore:
  * add the already-present 4.9 flag-capable mod's china.pcx resource (47x23,
    same size as the stock skirmish flag icons) to mode_ZB49.mix;
  * add File.Flag=china.pcx + China load-screen text fields to [China];
  * replace the no-longer-selectable Korea slot strings in zb_ra2md.csf with
    Chinese text, so the indexed lookups show China's description.

Idempotent.  Original CSF is backed up once.
"""
from __future__ import annotations

import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import patch_china_side as pc  # noqa: E402

ROOT = pc.ROOT
RA2 = pc.RA2
BACKUP = RA2 / "_backups"
RULES_HASH = pc.RULES_HASH
FLAG_NAME = "china.pcx"
FLAG_HASH = pc.mix_hash(FLAG_NAME)

# Stock YR's Skirmish dialog does NOT read the Ares/Phobos File.Flag field.
# It indexes a hard-coded table by the [Countries] slot: slot 1 (Korea) is
# japi.pcx and slot 7 (Cuba) is lati.pcx.  We add these keys to the mode layer
# so this mode's indexed lookup gets a China flag instead of the old country's.
FLAG43_NAME = "japi.pcx"
FLAG43_HASH = pc.mix_hash(FLAG43_NAME)
FLAG43_PATH = Path(__file__).resolve().parent / "assets" / "zb49_china_flag_43x21.pcx"

STR_CHANGES = {
    # skirmish "player side" description at the bottom of the setup dialog
    "STT:PlayerSideKorea": "中国科技，武器特色：两栖、火焰、离子！",
    # full / short text used by the load screen path (indexed, not File.*)
    "LoadBrief:Korea": "中国\n中国科技，武器特色：两栖、火焰、离子！",
    "LoadBriefShort:Korea": "中国可以训练中国特种兵。",
    # not selectable any more, but keep a consistent fallback for old refs
    "Name:Alliance": "中国",
}


def parse_csf(data: bytes):
    """Parse a RA2/YR CSF.  All string values are bitwise-NOT UTF-16LE.

    Returns (header24, [(name, [(signature, text)])]).
    """
    if data[:4] != b" FSC":
        raise ValueError("not a CSF file")
    count = struct.unpack_from("<I", data, 8)[0]
    pos = 24
    labels = []
    for _ in range(count):
        if data[pos:pos + 4] != b" LBL":
            raise ValueError("bad label magic at %d" % pos)
        pos += 4
        nvals, nlen = struct.unpack_from("<II", data, pos)
        pos += 8
        name = data[pos:pos + nlen].decode("ascii")
        pos += nlen
        vals = []
        for _ in range(nvals):
            sig = data[pos:pos + 4]
            pos += 4
            clen = struct.unpack_from("<I", data, pos)[0]
            pos += 4
            raw = data[pos:pos + 2 * clen]
            pos += 2 * clen
            text = bytes(x ^ 0xFF for x in raw).decode("utf-16le")
            if sig in (b"STRW", b"WRTS"):
                elen = struct.unpack_from("<I", data, pos)[0]
                pos += 4
                extra = data[pos:pos + elen]
                pos += elen
                text = text + "\x00EXTRA" + extra.hex()
            vals.append((sig, text))
        labels.append((name, vals))
    if pos != len(data):
        raise ValueError("CSF trailing bytes: %d of %d" % (pos, len(data)))
    return data[:24], labels


def build_csf(header: bytes, labels) -> bytes:
    out = bytearray(header)
    for name, vals in labels:
        nb = name.encode("ascii")
        out += b" LBL" + struct.pack("<II", len(vals), len(nb)) + nb
        for sig, text in vals:
            if "\x00EXTRA" in text:
                text, hx = text.split("\x00EXTRA", 1)
                extra = bytes.fromhex(hx)
            else:
                extra = b""
            raw = text.encode("utf-16le")
            out += sig + struct.pack("<I", len(raw) // 2)
            out += bytes(x ^ 0xFF for x in raw)
            if sig in (b"STRW", b"WRTS"):
                out += struct.pack("<I", len(extra)) + extra
    return bytes(out)


def patch_csf(path: Path) -> bool:
    orig = path.read_bytes()
    header, labels = parse_csf(orig)
    changed = 0
    newlabels = []
    for name, vals in labels:
        if name in STR_CHANGES and vals:
            sig, old = vals[0]
            if old != STR_CHANGES[name]:
                vals[0] = (sig, STR_CHANGES[name])
                changed += 1
        newlabels.append((name, vals))
    if not changed:
        print("[OK] zb_ra2md.csf: China display strings already applied")
        return False
    out = build_csf(header, newlabels)
    backup = BACKUP / "zb_ra2md.csf.before_display_fix"
    if not backup.exists():
        backup.write_bytes(orig)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_bytes(out)
    tmp.replace(path)
    print("[PATCHED] zb_ra2md.csf: %d display strings -> China" % changed)
    return True


def patch_rules_display(rules: bytes) -> bytes:
    """Add persistent display fields to the [China] country block."""
    m = re.search(rb"^\[China\][^\r\n]*(\r?\n)(.*?)(?=^\[|\Z)", rules, re.M | re.S)
    if not m:
        raise ValueError("no [China] section")
    block = m.group(2)
    adds = []
    for key, val in (
        ("File.Flag", "china.pcx"),
        ("LoadScreenText.Name", "Name:China"),
        ("LoadScreenText.SpecialName", "Name:China"),
        ("LoadScreenText.Brief", "STT:China"),
    ):
        if not re.search(rb"(?m)^" + key.encode() + rb"[ \t]*=", block, re.I):
            adds.append(key.encode() + b"=" + val.encode() + b"\r\n")
    if not adds:
        print("[OK] mode_ZB49.mix: China display fields already present")
        return rules
    eol = b"\r\n" if b"\r\n" in block else b"\n"
    block2 = block.rstrip(b"\r\n") + eol + b"".join(adds)
    return rules[:m.start(2)] + block2 + rules[m.end(2):]


def patch_artmd_display(artmd: bytes) -> bytes:
    """YCHULK (绿巨人) has rules but no art block -> static card-like walking.
    Let it reuse the vanilla Brute's animated SHP sequence."""
    if b"[YCHULK]" in artmd:
        return artmd
    return artmd.rstrip(b"\r\n") + b"\r\n[YCHULK]\r\nImage=BRUTE\r\n"


def get_flag_pcx() -> bytes:
    """Take the 47x23 China flag from the sibling DDLYGH mod package."""
    d = (RA2 / "mode_DDLYGH.mix").read_bytes()
    _fl, infos = pc.parse_mix(d)
    hit = [x for x in infos if x[0] == FLAG_HASH]
    if not hit:
        raise FileNotFoundError("mode_DDLYGH.mix has no china.pcx")
    _ident, off, sz = hit[0]
    hdr = 10 + len(infos) * 12
    blob = d[hdr + off:hdr + off + sz]
    # PCX header: xmax-xmin+1=47, ymax-ymin+1=23 expected by the skirmish UI
    xmin, ymin, xmax, ymax = struct.unpack_from("<HHHH", blob, 4)
    if (xmax - xmin + 1, ymax - ymin + 1) != (47, 23):
        raise ValueError("unexpected china.pcx dimensions")
    return blob



def patch_cbmcv_image(rules: bytes) -> bytes:
    """CBMCV* rules have no Image=, and artmd has no [CBMCV] section -> the
    unit is created but invisible.  Reuse the existing MCV artwork."""
    for nm in (b"CBMCV", b"CBMCV2", b"CBMCV3", b"CBMCV9"):
        hdr = b"[" + nm + b"]"
        i = rules.find(hdr)
        if i < 0:
            continue
        j = rules.find(b"\n[", i + len(hdr))
        if j < 0:
            j = len(rules)
        seg = rules[i:j]
        if b"\nImage=" not in seg:
            k = rules.find(b"\n", i) + 1
            rules = rules[:k] + b"Image=MCV\r\n" + rules[k:]
    return rules

def main() -> int:
    BACKUP.mkdir(exist_ok=True)
    path = RA2 / "mode_ZB49.mix"
    raw = path.read_bytes()
    flags, infos = pc.parse_mix(raw)
    found = [(i, off, sz) for i, (ident, off, sz) in enumerate(infos) if ident == RULES_HASH]
    if len(found) != 1:
        print("[FAIL] mode_ZB49.mix: rulesmd.ini not found")
        return 1
    idx, off, sz = found[0]
    hdr = 10 + len(infos) * 12
    rules = raw[hdr + off:hdr + off + sz]
    fixed = patch_cbmcv_image(patch_rules_display(rules))

    art_idx = None
    artfixed = None
    art_h = pc.mix_hash("artmd.ini")
    for _i, (_ident, _off, _sz) in enumerate(infos):
        if _ident == art_h:
            art_idx = _i
            artfixed = patch_artmd_display(raw[hdr + _off:hdr + _off + _sz])
            break

    entries = []
    for i, (ident, eoff, esz) in enumerate(infos):
        blob = raw[hdr + eoff:hdr + eoff + esz]
        if i == idx:
            blob = fixed
        if i == art_idx and artfixed is not None:
            blob = artfixed
        entries.append((ident, blob))
    has_flag = any(ident == FLAG_HASH for ident, _off, _sz in infos)
    if not has_flag:
        entries.append((FLAG_HASH, get_flag_pcx()))
    add_flag43 = FLAG43_PATH.is_file() and not any(ident == FLAG43_HASH for ident, _off, _sz in infos)
    if add_flag43:
        entries.append((FLAG43_HASH, FLAG43_PATH.read_bytes()))

    art_src = (raw[hdr + infos[art_idx][1]:hdr + infos[art_idx][1] + infos[art_idx][2]]
               if art_idx is not None else None)
    art_changed = art_src is not None and artfixed != art_src
    if (fixed != rules or not has_flag or
            add_flag43 or art_changed):
        out = pc.pack_mix(flags, entries)
        tmp = path.with_suffix(path.suffix + ".tmp")
        tmp.write_bytes(out)
        tmp.replace(path)
        print("[PATCHED] mode_ZB49.mix: china.pcx + China display fields")
    else:
        print("[OK] mode_ZB49.mix: display patch already present")

    patch_csf(RA2 / "zb_ra2md.csf")
    return 0


if __name__ == "__main__":
    sys.exit(main())
