"""Verify Yuri's opening, bounded factory rebuilds and miner production."""
from pathlib import Path
import tempfile,subprocess
s=(Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
code="""
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
static unsigned data[0x402000];
static const char *name;
#define MEM32(i) data[i]
#define vec_count(x) 1
#define vec_item(x,i) 128
#define hle_ptr(x) name
#define SDL_GetTicks() 0u
"""+s[s.index('#define OFF_FACTORY_PRODUCTION'):s.index('#define OFF_SUPER_OWNER')]+s[s.index('static unsigned opening_power'):s.index('static void watch_mcv')]+s[s.index('static void advance_yuri_vehicle'):s.index('/* Use idle factory time')]+"""
static void check(const char *id,unsigned owner,unsigned yes) {
    name=id;
    MEM32(128+OFF_FACTORY_PRODUCTION)=2;
    yuri_opening(owner);
    assert(MEM32(128+OFF_FACTORY_PRODUCTION)==(yes?45:2));
}
int main(void) {
    MEM32(128+OFF_FACTORY_OWNER)=1;
    MEM32(128+OFF_FACTORY_OBJECT)=0x400000;
    MEM32(0x400000)=0x007E3EBC;
    MEM32(0x400520)=0x401000;
    check("YAPOWR",2,0);
    check("YAPOWR",1,1);
    check("YAPOWR",1,0);
    check("YABRCK",1,1);
    check("GAFWLL",1,0);
    for(int i=0;i<5;i++) check("YAREFN",1,i<4);
    check("YAWEAP",1,1);
    yuri_opening(1);
    assert(opening_factory==1);
    check("YAWEAP",2,0);
    check("YAWEAP",1,1);
    check("YAWEAP",1,1);
    check("YAWEAP",1,0);
    opening_factory=1;
    MEM32(0x400000)=0x7F5C70;
    MEM32(0x4006C4)=0x401000;
    MEM32(0x401000)=0x7F6218;
    name="LTNK";
    advance_yuri_vehicle(1);
    assert(MEM32(128+OFF_FACTORY_PRODUCTION)==2);
    const char *advanced[]={"MIND","TELE","DISK"};
    for(int i=0;i<3;i++){
        name=advanced[i];
        MEM32(128+OFF_FACTORY_PRODUCTION)=2;
        advance_yuri_vehicle(2);
        assert(MEM32(128+OFF_FACTORY_PRODUCTION)==2);
        advance_yuri_vehicle(1);
        assert(MEM32(128+OFF_FACTORY_PRODUCTION)==30);
    }
    MEM32(128+OFF_FACTORY_PRODUCTION)=37;
    advance_yuri_vehicle(1);
    assert(MEM32(128+OFF_FACTORY_PRODUCTION)==37);
    MEM32(128+OFF_FACTORY_PRODUCTION)=2;
    name="SMIN";
    advance_yuri_vehicle(2);
    assert(MEM32(128+OFF_FACTORY_PRODUCTION)==2);
    advance_yuri_vehicle(1);
    assert(MEM32(128+OFF_FACTORY_PRODUCTION)==45);
    MEM32(128+OFF_FACTORY_PRODUCTION)=52;
    advance_yuri_vehicle(1);
    assert(MEM32(128+OFF_FACTORY_PRODUCTION)==52);
    MEM32(0x400000)=0x007E3EBC;
    opening_power=0;
    check("YAPOWR",1,0);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'opening'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Yuri opening owner, building filter, limits and cutoff passed')
