"""Ensure only the discarded owner-index query is skipped for ownerless objects."""
import ast
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'recomp/gen_yr/recomp_0032.c').read_text()
generator=Path(__file__).with_name('run_lift.py').read_text()
assert '**COOP_OWNER_PATCH,' in generator
tree=ast.parse(generator)
tree.body=[n for n in tree.body if
           (isinstance(n,ast.Assign) and getattr(n.targets[0],'id','')=='COOP_OWNER_PATCH') or
           (isinstance(n,ast.FunctionDef) and n.name=='apply_patches')]
ns={}
exec(compile(tree,'run_lift.py','exec'),ns)
call='    RECOMP_ICALL(MEM32(eax + 0x38)); /* 0x005F58CF: call dword ptr [eax + 0x38] */\n'
guard=ns['apply_patches'](call,ns['COOP_OWNER_PATCH'])
assert guard!=call and source.count(guard)==1
test="""
#include <assert.h>
static unsigned target,owner,called,reads;
#define MEM32(a) ((a)==0x38 ? target : (++reads,owner))
#define RECOMP_ICALL(t) do {assert((t)==target);called++;} while(0)
static void run(void){
 unsigned eax=0,edi=0;
"""+guard+"""
}
int main(void){
 target=0x006F9DB0;run();assert(!called && reads==1);
 owner=1;run();assert(called==1 && reads==2);
 target=123;owner=0;run();assert(called==2 && reads==2);
}
"""
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'check'
 subprocess.run(['cc','-x','c','-','-o',exe],input=test,text=True,check=True)
 subprocess.run([exe],check=True)
print('Cooperative owner check and generator passed')

# A missing scenario takes the same path as a zero-length string.
scenario=(root/'recomp/gen_yr/recomp_0023.c').read_text()
lookup='    ecx = edx + 0x48; /* 0x00553350: lea ecx, [edx + 0x48] */\n'
patched=ns['apply_patches'](lookup,ns['COOP_OWNER_PATCH'])
assert scenario.count(patched)==1 and 'if (!edx) goto L_005533C5;' in patched
assert 'goto L_005533C5;' in scenario.split(patched)[1].split('L_0055335C:')[0]
print("Missing cooperative scenario uses empty-string path")

placement=(root/'recomp/gen_yr/recomp_0046.c').read_text()
push='    PUSH32(esp, eax); /* 0x006F6CAD: push eax */\n'
entry=ns['apply_patches'](push,ns['COOP_OWNER_PATCH'])
assert placement.count(entry)==1 and entry.index('goto L_006F6F29') < entry.index('PUSH32')
assert 'MEM32(ecx) == 0x007E22A4u && !MEM32(ecx + 0x21C)' in entry
print("Ownerless aircraft placement uses native failure before argument pushes")

aircraft=(root/'recomp/gen_yr/recomp_0002.c').read_text()
load='    ecx = MEM32(edi + 0x21C); /* 0x004140C3: mov ecx, dword ptr [edi + 0x21c] */\n'
guard=ns['apply_patches'](load,ns['COOP_OWNER_PATCH'])
assert aircraft.count(guard)==1 and 'if (!ecx) goto L_00414121;' in guard
assert '0x007E22A4u;' in aircraft.split('0x0041408A:')[0][-60:]
print("Aircraft cleanup retains native removal when house is missing")

planes=(root/'recomp/gen_yr/recomp_0037.c').read_text()
counter='    MEM32(0xA8E7AC) = ebx; /* 0x0065DBCA: mov dword ptr [0xa8e7ac], ebx */\n'
guard=ns['apply_patches'](counter,ns['COOP_OWNER_PATCH'])
assert planes.count(guard)==2
assert guard.index('if (!MEM32(ebp + 0x21C)) goto L_0065DB9C;') < guard.index(counter)
print("Both paradrop paths check house before committing the counter")

# 275, ZB49: missing secondary type during placement must not push the owner.
push='    PUSH32(esp, edx); /* 0x004407C0: push edx */\n'
placement=ns['apply_patches'](push,ns['COOP_OWNER_PATCH'])
buildings=(root/'recomp/gen_yr/recomp_0005.c').read_text()
assert placement!=push and buildings.count(placement)==3
assert placement.index('if (!ecx) goto L_00440926;') < placement.index('PUSH32')
for part in buildings.split(placement)[1:]:
    assert '0x004407CB: je 0x440926' in part[:650]
    assert 'L_00440926:' in part.split('RECOMP_ENTER(',1)[0]
print('Building placement skips null secondary type before owner push in all three entries')

# Exercise the generated branch and the original load/call with a mock vtable.
call_path = placement + buildings.split(placement,1)[1].split('    RECOMP_FLAGS_IN();',1)[0]
assert '0x004407C3:' in call_path
test = """
#include <assert.h>
static unsigned pushed, called, reads;
static unsigned load(unsigned a) {
    ++reads;
    assert(a==0x1000 || a==0x208c);
    return a==0x1000 ? 0x2000 : 0x3000;
}
#define MEM32(a) load(a)
#define PUSH32(sp,v) do { (sp)-=4; pushed=(v); } while(0)
#define RECOMP_ICALL(t) do { assert((t)==0x3000); ++called; esp+=4; } while(0)
static int place(unsigned ecx) {
    unsigned edx=0x1234, esp=128, eax=0;
""" + call_path + """
    assert(esp==128);
    return 1;
L_00440926:
    assert(esp==128);
    return 0;
}
int main(void) {
    assert(!place(0) && !pushed && !called && !reads);
    assert(place(0x1000) && pushed==0x1234 && called==1 && reads==2);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'placement'
    subprocess.run(['cc','-x','c','-','-o',exe],input=test,text=True,check=True)
    subprocess.run([exe],check=True)
print('Null placement skips reads and pushes, valid placement retains owner and dispatch')

# Rapa Nui: the list pointer can be absent on both custom versions.
line='    MEM32(esi + 0xEC) = 9; /* 0x006F1FBC: mov dword ptr [esi + 0xec], 9 */\n'
guard=ns['apply_patches'](line,ns['COOP_OWNER_PATCH'])
source=(root/'recomp/gen_yr/recomp_0046.c').read_text()
assert guard!=line and source.count(guard)==1
body=source.split('L_006F1FA0:',1)[1].split('L_006F2020:',1)[0]
assert body.index(guard)<body.index('0x006F1FC6:')<body.index('PUSH32(esp, ebp)')
assert 'goto L_006F2020; /* 0x006F1FCC:' in body
assert 'if (!eax) goto L_006F2020;' in guard
print('Rapa Nui missing list takes zero-count path before first count read')

# Execute the generated initialization and first count read with bounded memory.
probe = guard + body.split(guard,1)[1].split('    _cf =',1)[0]
assert 'MEM32(eax + 0x9C)' in probe
test = """
#include <assert.h>
#include <stdint.h>
static uint32_t memory[256], reads;
static uint32_t *cell(unsigned addr) {
    assert(addr==0x1EC || addr==0x29C);
    reads += addr==0x29C;
    return &memory[addr/4];
}
#define MEM32(addr) (*cell(addr))
static unsigned first_count(unsigned eax) {
    unsigned esi=0x100, ebx=0, _flag_a, _flag_b;
""" + probe + """
    return _flag_a;
L_006F2020:
    return 0;
}
int main(void) {
    assert(first_count(0)==0 && reads==0 && memory[0x1EC/4]==9);
    memory[0x29C/4]=3;
    assert(first_count(0x200)==3 && reads==1);
    memory[0x29C/4]=0;
    assert(first_count(0x200)==0 && reads==2);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'rapa'
    subprocess.run(['cc','-x','c','-','-o',exe],input=test,text=True,check=True)
    subprocess.run([exe],check=True)
print('Missing, populated and empty list checks passed')
