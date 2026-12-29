"""Recovery only advances a native Yuri rebuild after the plant is lost."""
from pathlib import Path
import subprocess,tempfile
s=(Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
src="""
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
static uint32_t data[0x410000],opening_factory;
#define MEM32(x) data[x]
#define ADDR_FACTORY_ARRAY 1
#define ADDR_TECHNO_ARRAY 2
#define vec_count(x) ((x)==1?1:3)
#define vec_item(x,i) ((x)==1?128:0x400000+(i)*0x1000)
#define OFF_TECHNO_OWNER 0x21c
#define OFF_TECHNO_HEALTH 108
#define OFF_HOUSE_CREDITS 0x30c
#define hle_ptr(a) ((char*)&data[a])
"""+s[s.index('#define OFF_FACTORY_PRODUCTION'):s.index('#define OFF_SUPER_OWNER')]+s[s.index('static int yuri_has_building'):s.index('/* UnitClass +1E8')]+"""
static void check(unsigned stage,unsigned expected){
 MEM32(128+OFF_FACTORY_PRODUCTION)=stage;
 recover_yuri_plant(1);
 assert(MEM32(128+OFF_FACTORY_PRODUCTION)==expected);
}
int main(void){
 for(int i=0;i<3;i++){
  unsigned obj=vec_item(2,i),type=obj+0x800;
  MEM32(obj)=0x7E3EBC;
  MEM32(obj+0x520)=type;
  MEM32(obj+108)=100;
  MEM32(obj+0x21c)=1;
  strcpy(hle_ptr(type+0x24),i==0?"YACNST":"YAWEAP");
 }
 MEM32(128+OFF_FACTORY_OBJECT)=0x402000;
 MEM32(128+OFF_FACTORY_OWNER)=1;
 MEM32(1+OFF_HOUSE_CREDITS)=4000;
 MEM32(0x401000+108)=0;
 check(1,1);
 opening_factory=1;
 check(1,45);
 check(49,49);
 MEM32(0x401000+108)=100;
 check(1,1);
 MEM32(0x401000+0x21c)=2;
 strcpy(hle_ptr(0x402824),"YAREFN");
 check(1,45);
 MEM32(128+OFF_FACTORY_OWNER)=2;
 check(1,1);
 MEM32(128+OFF_FACTORY_OWNER)=1;
 MEM32(0x400000+108)=0;
 check(1,1);
 MEM32(0x400000+108)=100;
 MEM32(1+OFF_HOUSE_CREDITS)=3999;
 check(1,1);
 MEM32(1+OFF_HOUSE_CREDITS)=4000;
 strcpy(hle_ptr(0x402824),"YAPPET");
 check(1,1);
 assert(!yuri_needs_pcv(1));
 MEM32(128+OFF_FACTORY_OBJECT)=0;
 MEM32(0x401000+0x21c)=1;
 strcpy(hle_ptr(0x401824),"YAWEAP");
 strcpy(hle_ptr(0x402824),"YAGRND");
 assert(!yuri_needs_pcv(1));
 MEM32(0x400000+108)=0;
 assert(yuri_needs_pcv(1));
 MEM32(1+OFF_HOUSE_CREDITS)=2999;
 assert(!yuri_needs_pcv(1));
 MEM32(1+OFF_HOUSE_CREDITS)=3000;
 MEM32(0x402000+108)=0;
 assert(!yuri_needs_pcv(1));
 MEM32(0x402000+108)=100;
 MEM32(0x400000)=0x7F5C70; MEM32(0x400000+108)=100;
 MEM32(0x400000+0x6C4)=0x400800; MEM32(0x400800)=0x7F6218;
 strcpy(hle_ptr(0x400824),"PCV");
 assert(!yuri_needs_pcv(1));
 MEM32(0x400000+0x21c)=2;
 assert(yuri_needs_pcv(1));
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=src,text=True,check=True)
    subprocess.run([exe],check=True)
print('Yuri recovery checks passed')
