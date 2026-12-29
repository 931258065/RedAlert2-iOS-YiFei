"""Expose stock skirmish maps in MO, which lacks navalwar and teamgame."""
from pathlib import Path
import re
import sys

# Preserve map order, filenames, slots, and all other map metadata.
EXTRA_STANDARD = {
    # MO has none of the alternative modes on these team maps either.
    b'AustinTX': 4, b'MountMoras': 5, b'TripleCrossed': 6, b'XMP22S8': 8,
    b'XMP21S2': 2, b'XMP10S4': 4,
    # Team-only stock maps otherwise silently fall back to the first map.
    b'DoubleTrouble': 4, b'OffenseDefense': 4, b'EastVsBest': 6,
    b'TourOfEgypt': 6, b'TrailerPark': 8, b'TopOTheHill': 3,
    b'DeathValleyGirl': 4, b'XSeaofIso': 4, b'XAMAZON01': 4,
    b'TurfWar': 4, b'XPotomac': 6, b'XBermuda': 6, b'XTerritor': 8,
}


def for_mo(catalog):
    for name, slots in EXTRA_STANDARD.items():
        sections = list(re.finditer(rb'(?ims)^\[' + re.escape(name) + rb'\]\r?\n([^\[]*)', catalog))
        if len(sections) != 1:
            raise ValueError(f'Expected a single section for {name!r}')
        section = sections[0]
        block = section[1]
        if not re.search(rb'(?im)^MaxPlayers=' + str(slots).encode() + rb'\r?$', block):
            raise ValueError(f'Unexpected capacity for {name!r}')
        modes = re.findall(rb'(?im)^GameMode=([^\r\n]+)', block)
        if len(modes) != 1:
            raise ValueError(f'Unexpected mode list for {name!r}')
        values = {value.strip().lower() for value in modes[0].split(b',')}
        if b'standard' in values:
            continue
        if values not in ({b'teamgame'}, {b'navalwar', b'nukewar'},
                          {b'meatgrind', b'teamgame'},
                          {b'teamgame', b'airwar', b'nukewar', b'navalwar'}):
            raise ValueError(f'Unexpected rules for {name!r}')
        block = re.sub(rb'(?im)^GameMode=', b'GameMode=standard, ', block)
        catalog = catalog[:section.start(1)] + block + catalog[section.end(1):]
    return catalog


if __name__ == '__main__':
    source, dest = map(Path, sys.argv[1:])
    if source.resolve() == dest.resolve():
        raise ValueError('Keep the original YR catalog unchanged')
    dest.write_bytes(for_mo(source.read_bytes()))
