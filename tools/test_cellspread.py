"""Verify the bundled CellSpread table and exercise the lifted index guards."""
from pathlib import Path
import re, struct, subprocess, sys, tempfile

root = Path(__file__).resolve().parents[1]
exe = (Path(sys.argv[1]) / 'gamemd.exe').read_bytes()
pe = struct.unpack_from('<I', exe, 60)[0]
sections = pe + 24 + struct.unpack_from('<H', exe, pe+20)[0]
for i in range(struct.unpack_from('<H', exe, pe+6)[0]):
    va, size, offset = struct.unpack_from('<III', exe, sections+40*i+12)
    if va <= 0x3ed3d0 < va+size:
        counts = struct.unpack_from('<31I', exe, offset+0x3ed3d0-va)
        break
else:
    raise AssertionError('missing CellSpread table')
assert counts[:12] == (1,9,21,37,61,89,121,161,205,253,309,369)
assert counts[30] > 0x38adc  # crash: 0xabd490 + 4 * 0x38adc = 0xba0000
exprs = []
for file in (root/'recomp/gen_yr').glob('recomp_*.c'):
    for line in file.read_text().splitlines():
        if '0x7ED3D0' in line:
            exprs.append(line.split('MEM32(',1)[1].split(');',1)[0].replace('edx','eax'))
assert len(exprs)==20 and len(set(exprs))==1
src = '''
#include <assert.h>
#include <stdint.h>
static uint32_t addr(uint32_t eax) { return %s; }
int main(void) {
    for(uint32_t i=0; i<256; ++i)
        assert(addr(i)==0x7ED3D0+4*(i>11?11:i));
    assert(addr(0xffffffff)==0x7ED3D0);
}
''' % exprs[0]
with tempfile.TemporaryDirectory() as tmp:
    test = Path(tmp)/'spread'
    subprocess.run(['cc','-Wall','-Werror','-x','c','-','-o',test],input=src,text=True,check=True)
    subprocess.run([test],check=True)
print('20 CellSpread lookups verified against bundled table, radii 0..255 and -1')
