"""Exercise the reserve code with isolated HouseClass memory."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
src = (Path(__file__).resolve().parents[1]/"src/win32hle/cheats.c").read_text()
code = """
#include <stdint.h>
#include <assert.h>
static uint32_t mem[16];
#define vec_count(a) 1
#define vec_item(a,i) 8
#define MEM32(i) mem[i]
#define OFF_HOUSE_CREDITS 0
#define OFF_HOUSE_POWER_OUT 1
#define OFF_HOUSE_POWER_DRAIN 2
""" + src[src.index("static uint32_t reserve_house"):src.index("/* Free Build modifies")] + """
int main(void) {
    release_blackouts(4);
    mem[9]=700;
    suppress_output(8);
    assert(!mem[9]);
    mem[9]=500;
    hle_cheats_power_recomputed(8);
    assert(!mem[9]);
    release_blackouts(4);
    assert(mem[9]==500);
    suppress_output(8);
    mem[9]=400;
    release_blackouts(4);
    assert(mem[9]==400);
    suppress_output(8);
    release_blackouts(0);
    assert(!mem[9]);
    mem[4]=100; mem[5]=200; mem[6]=600;
    update_reserves(4,0,0,0);
    assert(mem[4]==100 && mem[5]==200);
    for(int i=0;i<500;i++) update_reserves(4,1,0,0);
    assert(mem[4]==12000 && mem[5]==1100 && mem[6]==600);
    mem[5]=300;
    hle_cheats_power_recomputed(4);
    assert(mem[5]==1100);
    hle_cheats_power_recomputed(8);
    assert(mem[9]==0);
    update_reserves(4,0,0,0);
    assert(mem[5]==300);
    mem[5]=200;
    mem[4]=200000;
    update_reserves(4,1,1,1);
    assert(mem[4]==200000 && mem[5]==50600);
    update_reserves(4,0,0,0);
    assert(mem[5]==200 && mem[6]==600);
    update_reserves(4,1,0,0);
    mem[5]=950;
    update_reserves(4,0,0,0);
    assert(mem[5]==950);
    update_reserves(4,1,0,0);
    update_reserves(0,0,0,0);
    mem[5]=800;
    update_reserves(4,0,0,0);
    assert(mem[5]==800);
}
"""
with TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('AI reserve tests passed')
