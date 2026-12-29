"""Grant only matching local superweapons and never duplicate icons."""
import tempfile,subprocess
from pathlib import Path
s=(Path(__file__).resolve().parents[1]/"src/win32hle/cheats.c").read_text()
code="""
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
static unsigned char data[0x402000];
#define MEM32(x) (*(uint32_t*)(data+(x)))
#define MEM8(x) data[x]
#define hle_ptr(x) (data+x)
#define OFF_SUPER_OWNER 44
#define OFF_SUPER_IS_READY 111
static unsigned count=4;
#define vec_count(x) count
#define vec_item(x,i) (256*((i)+1))
static unsigned icons,grants,charges;
void hle_call_guest_method(unsigned method,unsigned self,int n,unsigned *args) {
 if(method==0x6cb560){assert(n==3 && args[0]==1 && self>=256 && self<=256*6); grants++; MEM8(self+109)=1;}
 else if(method==0x6a6300){assert(n==2 && args[0]==31 && args[1]>=7 && args[1]<=12);icons++;}
 else {assert(method==0x6cc080 && n==1 && (self>=256 && self<=256*6));charges++;MEM8(self+111)=1;}
}
"""+s[s.index("static void ready_player_supers"):s.index("return granted;")+len("return granted;")]+"""
}
int main(void){
 const char *ids[]={"NukeSpecial","IronCurtainSpecial","Custom","NukeSpecial"};
 for(unsigned i=0;i<4;i++){
  unsigned sc=vec_item(0,i),t=0x400000+256*i;
  MEM32(sc+44)=i==3?2:1;MEM32(sc+40)=t;MEM32(t+152)=i+7;
  strcpy((char*)hle_ptr(t+36),ids[i]);
 }
 MEM8(512+109)=1;
 assert(grant_specials(0,0)==0);
 assert(grant_specials(1,1)==1 && charges==1);
 assert(grant_specials(1,2)==1 && charges==2);
 assert(grant_specials(1,3)==0);
 assert(grant_specials(1,0)==2 && grant_specials(1,0)==2);
 assert(icons==1 && grants==1 && charges==2);
 const char *all[]={"NukeSpecial","IronCurtainSpecial","LightningStormSpecial",
   "ChronoSphereSpecial","PsychicDominatorSpecial","GeneticConverterSpecial",
   "NukeSpecialExtra","GeneticConverterSpecial"};
 count=8;
 for(unsigned selected=0;selected<=7;selected++){
  memset(data,0,sizeof data);
  icons=grants=charges=0;
  for(unsigned i=0;i<count;i++){
   unsigned sc=vec_item(0,i),t=0x400000+256*i;
   MEM32(sc+44)=i==7?2:1; MEM32(sc+40)=t; MEM32(t+152)=i+7;
   strcpy((char*)hle_ptr(t+36),all[i]);
  }
  unsigned expected=selected==0?6:selected<=6;
  assert(grant_specials(1,selected)==expected);
  assert(grant_specials(1,selected)==expected);
  assert(icons==expected && charges==expected && grants==expected);
  for(unsigned i=0;i<count;i++){
   unsigned sc=vec_item(0,i);
   int target=i<6 && (!selected || selected==i+1);
   assert(MEM8(sc+109)==target && MEM8(sc+111)==target);
  }
  if(expected){
   unsigned sc=vec_item(0,selected?selected-1:0);
   MEM8(sc+111)=0;
   assert(grant_specials(1,selected)==expected);
   assert(charges==expected+1 && icons==expected && grants==expected);
  }
 }
}
"""
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/"test"
 subprocess.run(["cc","-x","c","-","-o",exe],input=code,text=True,check=True)
 subprocess.run([exe],check=True)
print("Special grant, owner and duplicate checks passed")
