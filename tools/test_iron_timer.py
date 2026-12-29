"""Check timer layout and expiry using the engine's frame calculation."""
from pathlib import Path
import tempfile, subprocess
s=(Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
code="""
#include <assert.h>
#include <stdint.h>
#define OFF_TECHNO_IRON_TIMER 396
static uint32_t memory[600];
#define MEM32(i) memory[i]
""" + s[s.index('static void refresh_iron_timer'):s.index('static void damage_all_enemies')] + """
int main(void){
    memory[500]=42;
    for(uint32_t frame=500;frame<2000;frame++){
        refresh_iron_timer(100,frame);
        assert(memory[496]==frame && memory[504]==15 && memory[500]==42);
    }
    memory[504]=500;
    refresh_iron_timer(100,2100);
    assert(memory[496]==1999 && memory[504]==500);
    refresh_iron_timer(100,2500);
    assert(memory[496]==2500 && memory[504]==15);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print("Iron timer refresh and native duration checks passed")
