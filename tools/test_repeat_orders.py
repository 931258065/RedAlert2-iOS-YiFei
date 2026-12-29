"""Exercise actual repeat scheduling against busy, idle and unrelated factories."""
from pathlib import Path
import subprocess, tempfile
s=(Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
code="""
#include <assert.h>
#include <stdint.h>
static unsigned faction=1;
#include <stdlib.h>
#include <stdio.h>
static unsigned data[0x400100], ticks, calls[8];
#define MEM32(i) data[i]
#define SDL_GetTicks() ticks
#define vec_count(x) 2
#define vec_item(x,i) (128*(i+1))
#define queue_order(h,i) (++calls[i] > ((i)==7 ? 1u : 0u))
""" + s[s.index('#define OFF_FACTORY_PRODUCTION'):s.index('#define OFF_SUPER_OWNER')] + s[s.index('static const char *order_ids'):s.index('static const char *order_zh')] + s[s.index('static uint32_t repeat_house'):s.index('static int yuri_has_building(')] + """
int main(void) {
    repeat_house=1; repeat_choice[0]=2; repeat_choice[1]=5;
    MEM32(128+OFF_FACTORY_OWNER)=1;
    MEM32(128+OFF_FACTORY_OBJECT)=0x400000;
    MEM32(0x400000)=0x7F5C70;
    MEM32(256+OFF_FACTORY_OWNER)=2;
    MEM32(256+OFF_FACTORY_OBJECT)=0x400004;
    MEM32(0x400004)=0x7E22A4;
    run_production_orders(1);
    assert(!calls[1] && calls[4]==1);
    MEM32(128+OFF_FACTORY_OBJECT)=0;
    MEM32(128+OFF_FACTORY_PENDING)=1;
    MEM32(128+OFF_FACTORY_QUEUE)=0x400008;
    MEM32(0x400008)=0x40000c;
    MEM32(0x40000c)=0x7F6218;
    assert(factory_busy(1,0) && !factory_busy(1,1));
    MEM32(0x40000c)=0x7EB610;
    assert(factory_busy(1,2) && !factory_busy(1,0));
    MEM32(0x40000c)=0x7E2868;
    assert(factory_busy(1,1) && !factory_busy(1,2));
    MEM32(128+OFF_FACTORY_QUEUE)=0;
    assert(factory_busy(1,0));
    MEM32(128+OFF_FACTORY_PENDING)=0;
    assert(!factory_busy(1,0));
    for(ticks=1;ticks<5000;ticks++) run_production_orders(1);
    assert(calls[1]==1 && calls[4]==1);
    MEM32(256+OFF_FACTORY_OWNER)=1;
    ticks=6000; run_production_orders(1);
    assert(calls[1]==2 && calls[4]==1);
    repeat_choice[0]=8;
    ticks=11000; run_production_orders(1);
    assert(calls[7]==1 && repeat_choice[0]==8);
    ticks=16000; run_production_orders(1);
    assert(calls[7]==2 && repeat_choice[0]==0);
    ticks=21000; run_production_orders(1);
    assert(calls[7]==2 && repeat_choice[1]==5);
    faction=5;
    repeat_choice[2]=7;
    MEM32(0x400004)=0x7EB058;
    ticks=27000; run_production_orders(1);
    assert(!calls[6]);
    MEM32(256+OFF_FACTORY_OBJECT)=0;
    ticks=28000; run_production_orders(1);
    assert(calls[6]==1);
    run_production_orders(0);
    assert(!repeat_choice[2]);
    assert(!repeat_house && !repeat_choice[0] && !repeat_choice[1]);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Repeat order scheduling passed')
