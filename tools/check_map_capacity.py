"""Read-only check of spawn positions and preview blocks in plain map MIX files."""
import re
import struct
from pathlib import Path

def inspect(path):
    data = path.read_bytes()
    flags, n, size = struct.unpack_from("<IHI", data)
    base = 10 + n * 12
    assert not flags and size in (len(data)-base, len(data)-10), path
    if size != len(data)-base:
        print(path.name, "declared size includes directory", size, "actual", len(data)-base)
    size = len(data)-base
    counts = {}
    for i in range(n):
        key, offset, length = struct.unpack_from("<III", data, 10 + 12*i)
        assert offset + length <= size
        raw = data[base+offset:base+offset+length]
        waypoints = re.search(rb"(?ims)^\[Waypoints\]\s*(.*?)(?=^\[|\Z)", raw)
        starts = set(re.findall(rb"(?m)^([0-7])\s*=\s*[1-9]\d*", waypoints[1])) if waypoints else set()
        preview = re.search(rb"(?ims)^\[PreviewPack\]\s*\d+=\S+", raw)
        counts[len(starts)] = counts.get(len(starts), 0) + 1
        if len(starts)<2 or not preview:
            print(f"{path.name} {key:08X} starts={len(starts)} preview={bool(preview)}")
    print(path.name, n, "entries, start position counts", sorted(counts.items()))

if __name__ == "__main__":
    for name in ("mapsmd03.mix", "mapsmd03_ra2.mix"):
        inspect(Path(__file__).resolve().parents[1]/"ra2-files"/name)
