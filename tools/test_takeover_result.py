"""Exercise local ownership and the two lifted elimination scans."""
from pathlib import Path
import subprocess, tempfile

root=Path(__file__).resolve().parents[1]
src=(root/'src/win32hle/cheats.c').read_text()
lift=(root/'recomp/gen_yr/recomp_0017.c').read_text()
fn=src[src.index('int hle_local_build_rules('):src.index('static void ai_write_flags')]
code='''
#include <stdint.h>
#include <assert.h>
static struct { int ai_takeover; } g_cheats;
static struct { int saved, is_human; uint32_t house; } g_ai;
static uint32_t player;
#define MEM32(addr) player
''' + fn
for start,branch,yes,skip,count in [('004FC40A','004FC41F','004FC439','004FC449',3),
                                    ('004FC632','004FC63B','004FC655','004FC665',8)]:
    pieces=lift.split('L_'+start+':\n')[1:]
    assert len(pieces)==count
    for part in pieces:
        check=part.split('L_'+branch+':\n',1)[0]
        assert 'MEM8(eax + 0x1F5)' in check and 'goto L_'+skip+';' in check
        assert len(check)<1500
        body=part.split('L_'+branch+':\n',1)[1].split('    /* test ',1)[0]
        assert 'if (hle_local_build_rules(eax)) goto L_'+yes+';' in body
        assert 'SET_LO8(eax, 1)' in part.split('L_'+yes+':\n',1)[1][:80]
    code+='int scan'+branch+'(uint32_t eax){\n'+body+'return 0; L_'+yes+': return 1; }\n'
code+='''
int main(void){
    for(int flags=0; flags<32; flags++){
        g_cheats.ai_takeover=flags&1;
        g_ai.saved=flags&2;
        g_ai.is_human=flags&4;
        g_ai.house=flags&8 ? 1 : 2;
        player=flags&16 ? 1 : 3;
        assert(scan004FC41F(1)==(flags==31));
        assert(scan004FC63B(1)==(flags==31));
        assert(!scan004FC41F(0) && !scan004FC63B(0));
    }
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'takeover'
    subprocess.run(['cc','-Wall','-Werror','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Takeover identity, defeated-house filters and both result scans passed')
