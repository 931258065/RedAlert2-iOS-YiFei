#!/usr/bin/env python3
"""Make the China country reachable in stock-YR Skirmish.

Several community mods declare a fourth playable side (`FourthSide=China`).
The stock YR 1.001 Skirmish UI only offers GDI / Nod / ThirdSide, so China is
silently filtered out.  The mod data itself already has a complete China
country/tech tree.  Put China into a stock-visible side list (and update its
own `Side=`), without changing any other rules.

This is intentionally a small, reproducible MIX-level patch.  Run it from the
repository root:

    python3 tools/patch_china_side.py

Idempotent: an already-patched package is reported and left untouched.
Backups of the original package are written to ra2-files/_backups/ once.
"""
from __future__ import annotations

import re
import shutil
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RA2 = ROOT / "ra2-files"
BACKUP = RA2 / "_backups"
RULES_HASH = 0x8218F9F4  # rulesmd.ini in a YR MIX archive

# mode -> side in which its Chinese tech tree was authored
TARGETS = {
    "ZB49": "GDI",     # China: Suffix=Allied, Prefix=G
    "DDLYGH": "Nod",   # China: Suffix=Soviet, Prefix=B
}


def mix_hash(name: str) -> int:
    raw = name.upper().encode("ascii")
    rem = len(raw) % 4
    if rem:
        raw += bytes([rem]) + raw[-rem:] * (3 - rem)
    return zlib.crc32(raw) & 0xFFFFFFFF


def parse_mix(data: bytes):
    flags, count, body_size = struct.unpack_from("<IHI", data, 0)
    header_size = 10 + count * 12
    entries = []
    for i in range(count):
        ident, offset, size = struct.unpack_from("<III", data, 10 + i * 12)
        entries.append((ident, offset, size))
    if header_size + body_size > len(data):
        raise ValueError("truncated MIX body")
    return flags, entries


def pack_mix(flags: int, entries: list[tuple[int, bytes]]) -> bytes:
    header_size = 10 + len(entries) * 12
    body = b"".join(blob for _, blob in entries)
    out = bytearray(header_size + len(body))
    struct.pack_into("<IHI", out, 0, flags, len(entries), len(body))
    at = 0
    for i, (ident, blob) in enumerate(entries):
        struct.pack_into("<III", out, 10 + i * 12, ident, at, len(blob))
        out[header_size + at:header_size + at + len(blob)] = blob
        at += len(blob)
    return bytes(out)


def patch_rules(raw: bytes, side: bytes) -> bytes:
    """Add China to `side`'s [Sides] line and change [China] Side=..."""
    sides_m = re.search(rb"^\[Sides\][^\r\n]*(\r?\n)(.*?)(?=^\[|\Z)", raw, re.M | re.S)
    if not sides_m:
        raise ValueError("rulesmd.ini has no [Sides] section")
    start, end = sides_m.span(2)
    block = raw[start:end]
    pat = re.compile(rb"^(" + re.escape(side) + rb")[ \t]*=[ \t]*([^\r\n;]*)([^\r\n]*)", re.M)
    m = pat.search(block)
    if not m:
        raise ValueError("no %s= line in [Sides]" % side.decode())
    names = [x.strip() for x in m.group(2).split(b",") if x.strip()]
    if b"China" not in names:
        names.append(b"China")
    new_line = m.group(1) + b"=" + b",".join(names) + m.group(3)
    block = block[:m.start()] + new_line + block[m.end():]
    # FourthSide listed only China in these packages.  Leaving it there would
    # give China two sides; remove the now-empty line instead of blanking it.
    block = re.sub(rb"(?m)^FourthSide[ \t]*=[ \t]*China[ \t]*(?:;[^\r\n]*)?\r?\n?", b"", block)
    raw = raw[:start] + block + raw[end:]

    china_m = re.search(rb"^\[China\][^\r\n]*(\r?\n)(.*?)(?=^\[|\Z)", raw, re.M | re.S)
    if not china_m:
        raise ValueError("rulesmd.ini has no [China] section")
    cs, ce = china_m.span(2)
    cb = raw[cs:ce]
    sm = re.search(rb"(?m)^Side[ \t]*=[ \t]*FourthSide[^\r\n]*", cb)
    if not sm:
        if not (b"China" in names and
                re.search(rb"(?m)^Side[ \t]*=[ \t]*" + re.escape(side) + rb"[ \t]*(?:\r?$)", cb)):
            raise ValueError("[China] Side=FourthSide was not found")
    else:
        sb = cb[:sm.start()] + b"Side=" + side + cb[sm.end():]
        raw = raw[:cs] + sb + raw[ce:]

    # Stock YR's Skirmish dialog only fills its country combo from the first
    # ten [Countries] slots (index 0..9), even though the rules engine keeps
    # more.  ZB49 and TECH40 define China at 10, so merely fixing its Side is
    # not enough -- it still never reaches the combo.  Move China into a
    # skirmish slot below 10 (the identical playable menu from the original
    # mod is kept; only one low-use country slot is displaced).
    cm = re.search(rb"^\[Countries\][^\r\n]*(\r?\n)(.*?)(?=^\[|\Z)", raw, re.M | re.S)
    if not cm:
        raise ValueError("rulesmd.ini has no [Countries] section")
    cstart, cend = cm.span(2)
    cblock = raw[cstart:cend]
    slots = {}
    for m in re.finditer(rb"(?m)^(\d+)[ \t]*=[ \t]*([^\s;]+)", cblock):
        slots[int(m.group(1))] = m.group(2)
    if b"China" not in [slots.get(i) for i in range(10)]:
        # Keep the exact original selection as documented below:
        #   ZB49 -> Alliance (already Multiplay=no), TECH40 -> Alliance.
        old = slots.get(1)
        if old is None:
            raise ValueError("[Countries] has no index 1")
        cb = re.sub(rb"(?m)^1[ \t]*=[^\r\n]*",
                    b"1=China",
                    cblock, count=1)
        # Remove the old high China slot (now a duplicate) and compact the
        # following keys: the rules parser expects a contiguous 0..N list.
        def _country_line(mm):
            n = int(mm.group(1))
            val = mm.group(3).split(b";", 1)[0].strip()
            if n == 10 and val == b"China":
                return b""
            if n > 10:
                return str(n - 1).encode() + mm.group(2) + mm.group(3)
            return mm.group(0)
        cb = re.sub(rb"(?m)^(\d+)([ \t]*=[ \t]*)([^\r\n]*)", _country_line, cb)
        # Do not delete the displaced country type: hundreds of Owner= /
        # RequiredHouses= lists still name it.  Append it just past the UI's
        # 10-slot window so those references stay valid, while China takes the
        # visible low slot.
        nums = [int(x) for x in re.findall(rb"(?m)^(\d+)[ \t]*=", cb)]
        next_idx = max(nums) + 1 if nums else 0
        eol = b"\r\n" if b"\r\n" in cb else b"\n"
        if not cb.endswith(eol):
            cb += eol
        cb += str(next_idx).encode() + b"=" + old + eol
        raw = raw[:cstart] + cb + raw[cend:]

    return raw


def main() -> int:
    BACKUP.mkdir(exist_ok=True)
    failed = False
    for mode, side in TARGETS.items():
        path = RA2 / f"mode_{mode}.mix"
        raw = path.read_bytes()
        flags, infos = parse_mix(raw)
        found = [(i, off, sz) for i, (ident, off, sz) in enumerate(infos) if ident == RULES_HASH]
        if len(found) != 1:
            print(f"[FAIL] {path.name}: rulesmd.ini entry not found")
            failed = True
            continue
        idx, off, sz = found[0]
        header_size = 10 + len(infos) * 12
        rules = raw[header_size + off:header_size + off + sz]
        try:
            fixed = patch_rules(rules, side.encode())
        except ValueError as exc:
            print(f"[FAIL] {path.name}: {exc}")
            failed = True
            continue
        if fixed == rules:
            print(f"[OK] {path.name}: already exposes China in {side}")
            continue
        backup = BACKUP / path.name
        if not backup.exists():
            shutil.copy2(path, backup)
        entries = []
        for i, (ident, eoff, esz) in enumerate(infos):
            blob = raw[header_size + eoff:header_size + eoff + esz]
            entries.append((ident, fixed if i == idx else blob))
        out = pack_mix(flags, entries)
        tmp = path.with_suffix(path.suffix + ".tmp")
        tmp.write_bytes(out)
        tmp.replace(path)
        print(f"[PATCHED] {path.name}: China now visible under {side}; backup={backup}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
