"""Exercise the simulator's lifted voxel shadow validation with bad section data."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1] / 'recomp/gen_yr/recomp_0047.c').read_text()
start = source.index('/* Skip a missing voxel section')
end = source.index('{ uint64_t _dividend', start)
program = '''
#include <assert.h>
#include <stdint.h>
#include <string.h>
static unsigned char memory[0x410000];
#define ADDR(x) (memory + (x))
#define MEM32(x) (*(uint32_t *)ADDR(x))
static int shadow(uint32_t esi) {
    uint32_t ebp=0x400000, ecx=0x401000, esp=0x100;
    memset(ADDR(esp), 0xff, 0x30);
''' + source[start:end] + '''
    return 1;
L_00707455:
    for(int i=0; i<0x30; ++i)
        assert(memory[esp+i] == (i>=16 && i<40 ? 0 : 255));
    return 0;
}
int main(void) {
    assert(!shadow(0));
    MEM32(0x400000)=0x402000;
    MEM32(0x401004)=1;
    MEM32(0x402010)=0x403000;
    MEM32(0x402014)=0x404000;
    assert(!shadow(0));
    MEM32(0x401008)=1;
    assert(shadow(0));
    assert(!shadow(1));
    MEM32(0x403000)=0xffffffff;
    assert(!shadow(0));
    MEM32(0x401004)=0xffffffff;
    assert(!shadow(0x40000000));
    MEM32(0x402010)=0xfffffff0;
    assert(!shadow(0));
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'shadow'
    subprocess.run(['cc','-Wall','-Werror','-x','c','-','-o',exe], input=program, text=True, check=True)
    subprocess.run([exe], check=True)
print('Voxel shadow bounds and output size passed')
