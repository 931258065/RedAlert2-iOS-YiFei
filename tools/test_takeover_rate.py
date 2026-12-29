"""Check Brutal scales the reload period and handicap resets do not stack."""
from pathlib import Path
import tempfile,subprocess
s=(Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
code="""
#include <stdint.h>
#include <assert.h>
enum {OFF_HOUSE_MULT_ROF,OFF_HOUSE_MULT_COST,OFF_HOUSE_MULT_BUILD,
      OFF_HOUSE_MULT_FIREPOWER,OFF_HOUSE_MULT_ARMOR,FUNC_ASSIGN_HANDICAP};
static double values[2][5];
#define MEMD(i) values[(i)/10][(i)%10]
static void hle_call_guest_method(unsigned fn,unsigned h,unsigned count,uint32_t *diff){
 assert(fn==FUNC_ASSIGN_HANDICAP && count==1 && *diff<=2);
 for(int i=0;i<5;i++) MEMD(h+i)=1.;
}
"""+s[s.index('static void ai_apply_strength'):s.index('static void ai_restore(')]+"""
int main(void){
 for(int i=0;i<3;i++){
   ai_apply_strength(0,i);
   assert(100*MEMD(OFF_HOUSE_MULT_ROF)==100);
 }
 for(int i=0;i<2;i++){
   ai_apply_strength(0,3);
   ai_apply_strength(10,3);
   assert(100*MEMD(OFF_HOUSE_MULT_ROF)==80);
   assert(MEMD(OFF_HOUSE_MULT_ROF)==MEMD(10+OFF_HOUSE_MULT_ROF));
 }
 ai_apply_strength(0,2);
 assert(MEMD(OFF_HOUSE_MULT_ROF)==1.);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'rate'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Brutal reload interval and level switching passed')
