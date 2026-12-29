"""A direct order should not replace active/manual missions or touch other owners."""
from pathlib import Path
import subprocess,tempfile
s=(Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
src="""
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
static uint32_t data[0x800000];
#define MEM32(x) data[x]
static int stock_yuri;
#define vec_count(x) 10
#define vec_item(x,i) (0x400000+(i)*0x1000)
#define OFF_TECHNO_OWNER 0x21c
#define OFF_TECHNO_HEALTH 108
#define hle_ptr(a) (&data[a])
static void hle_call_guest_method(uint32_t fn,uint32_t obj,int n,uint32_t *args){
 assert(fn==0x5B35E0 && n==2 && args[0]==15 && args[1]==1 && (obj==0x400000 || obj==0x407000 || obj==0x408000 || obj==0x409000));
 data[obj+0xac]=15;
}
""" + s[s.index("static int send_idle_tanks"):s.index("static void advance_yuri_vehicle")] + """
int main(void){
 data[0x7f5c70+0x1e8]=0x5b35e0;
 for(int i=0;i<10;i++){
   unsigned o=vec_item(0,i), t=o+0x800;
   data[o]=0x7f5c70; data[o+0x21c]=i==1?2:1; data[o+108]=i==2?0:100;
   data[o+0xac]=i==3?2:5; data[o+0xb4]=i==4?1:UINT32_MAX;
   data[o+0x6c4]=t; data[t]=i==5?0:0x7f6218;
   strcpy((char*)hle_ptr(t+0x24),i==6?"CMIN":i==7?"YTNK":i==8?"DISK":i==9?"MIND":"MTNK");
 }
 assert(send_idle_tanks(1)==1);
 assert(send_idle_tanks(1)==0);
 stock_yuri=1;
 unsigned disc=vec_item(0,8);
 data[disc+0xac]=21;
 assert(send_idle_tanks(1)==2);
 const unsigned active[]={UINT32_MAX,1,2,21};
 for(unsigned i=0;i<4;i++){
   data[disc+0xac]=active[i];
   assert(send_idle_tanks(1)==0 && data[disc+0xac]==active[i]);
 }
 data[disc+0xac]=5;
 data[disc+0xb4]=2;
 assert(send_idle_tanks(1)==0 && data[disc+0xb4]==2);
 data[disc+0xb4]=UINT32_MAX;
 assert(send_idle_tanks(1)==1 && data[disc+0xac]==15);
 assert(send_idle_tanks(1)==0);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=src,text=True,check=True)
    subprocess.run([exe],check=True)
print('Hunt mission checks passed')
