"""Check the YR alliance mask used by hostile cheats."""
from pathlib import Path
import subprocess, tempfile
s = (Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
assert s.count('non_allied_house(player,') == 4
code = """
#include <stdint.h>
#include <assert.h>
#include <strings.h>
#include <string.h>
static uint32_t mem[0x400100];
#define hle_ptr(x) ((char*)&mem[x])
#define MEM32(x) mem[x]
""" + s[s.index('static int non_allied_house'):s.index('static void refresh_iron_timer')] + """
int main(void) {
    assert(!non_allied_house(1,0));
    assert(!non_allied_house(1,1));
    MEM32(1+0x30)=5;
    assert(!non_allied_house(1,2));
    MEM32(2+0x34)=0x400000;
    MEM32(0x400000)=0x7eab58;
    const char *names[]={"Neutral","SPECIAL","Civilian",""};
    for(int k=0;k<4;k++){
        strcpy(hle_ptr(0x400024),names[k]);
        assert(!non_allied_house(1,2));
    }
    strcpy(hle_ptr(0x400024),"Americans");
    for (unsigned i=0;i<=32;i++) {
        MEM32(2+0x30)=i;
        MEM32(1+0x5788)=0;
        assert(non_allied_house(1,2)==(i!=5 && i<32));
        MEM32(1+0x5788)=1u<<(i&31);
        assert(!non_allied_house(1,2));
    }
    MEM32(2+0x30)=UINT32_MAX;
    assert(!non_allied_house(1,2));
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('74 alliance checks passed')
