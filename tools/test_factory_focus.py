"""Check the real production filter with mock factory and unit pointers."""
from pathlib import Path
import subprocess
import tempfile
src=(Path(__file__).resolve().parents[1]/"src/win32hle/cheats.c").read_text()
code="""
#include <assert.h>
#include <stdint.h>
static uint32_t data[0x400100];
#define MEM32(i) data[i]
#define ADDR_FACTORY_ARRAY 1
#define vec_count(x) 5
#define vec_item(x,i) (128*(i+1))
""" + src[src.index("#define OFF_FACTORY_PRODUCTION"):src.index("#define OFF_SUPER_OWNER")] + src[src.index("static void rush_matching"):src.index("static void ready_player_supers")] + """
int main(void){
    unsigned classes[]={0x7F5C70,0x7E22A4,0x7E3EBC,0x7EB058,0x7F5C70};
    for(int mode=0;mode<5;mode++) {
        for(int i=0;i<5;i++){
            int f=vec_item(1,i),obj=0x400000+i*4;
            MEM32(f+OFF_FACTORY_OWNER)=i==4?2:1;
            MEM32(f+OFF_FACTORY_OBJECT)=obj;
            MEM32(f+OFF_FACTORY_PRODUCTION)=3;
            MEM32(obj)=classes[i];
        }
        rush_matching(1,mode);
        for(int i=0;i<5;i++){
            int f=vec_item(1,i);
            int match=i<4 && (mode==0 || (mode<=4 && i+1==mode));
            assert(MEM32(f+OFF_FACTORY_PRODUCTION)==(match?53:3));
        }
    }
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/"test"
    subprocess.run(["cc","-x","c","-","-o",exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print("25 factory filter checks passed")
