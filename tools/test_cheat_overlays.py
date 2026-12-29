"""Run the actual temporary multiplier functions against mock house memory."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

src = (Path(__file__).resolve().parents[1]/"src/win32hle/cheats.c").read_text()
code = """
#include <assert.h>
#include <stdint.h>
static double mem[32];
#define MEMD(i) mem[i]
#define MEM32(i) 4
#define OFF_HOUSE_MULT_COST 1
#define OFF_HOUSE_MULT_FIREPOWER 2
""" + src[src.index("static int g_freebuild_saved"):src.index("void hle_cheats_tick(")] + """
int main(void) {
    mem[5]=0.35; mem[6]=2;
    for (int i=0;i<1000;i++) {
        reset_overlays(4);
        assert(mem[5]==0.35 && mem[6]==2);
        boost_firepower(4); free_build_apply(4);
        assert(mem[5]==0 && mem[6]==200);
    }
    reset_overlays(4);
    assert(mem[5]==0.35 && mem[6]==2);
    boost_firepower(4); free_build_apply(4);
    mem[5]=mem[6]=7;
    reset_overlays(8);
    assert(mem[5]==7 && mem[6]==7 && !boost_house && !g_freebuild_saved);
}
"""
with TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print("1000 multiplier cycles and house change passed")
