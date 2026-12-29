"""Run the actual lifted guard branches with missing and valid references."""
from pathlib import Path
import subprocess, tempfile

root=Path(__file__).resolve().parents[1]/'recomp/gen_yr'
def guard(file, start, end, count=1):
    src=(root/file).read_text()
    chunks=[s.split(end,1)[0] for s in src.split(start+':\n')[1:]]
    assert len(chunks)==count and len(set(chunks))==1 and len(chunks[0])<800
    return chunks[0]

impact=guard('recomp_0006.c','L_00469C4E','    PUSH32(esp, 0x1C8u)',2)
bullet=guard('recomp_0006.c','L_00468104','    SET_LO8(ecx, MEM8(eax + 0x236))')
air=guard('recomp_0002.c','L_004145B0','    eax = MEM32(ebp + 0x538)')
burst=guard('recomp_0006.c','L_00469ECE','    edi = MEM32(eax + 0x2B0)',2)
event=guard('recomp_0049.c','L_00726511','    ecx = MEM32(esp + 0x28)')
source=(root/'recomp_0006.c').read_text()
def scatter(label):
    lines=[line for line in source.splitlines() if line.endswith('goto '+label+';') and 'MEM32(esp + 0x98)' in line]
    assert len(lines)==2 and lines[0]==lines[1]
    return lines[0]
code='''
#include <stdint.h>
#include <assert.h>
static uint32_t words[4096];
#define MEM32(x) words[(x)/4]
#define PUSH32(sp,v) do { (sp)-=4; MEM32(sp)=(v); } while(0)
void hle_trace_aircraft_fallback(uint32_t type) { (void)type; }
static int aircraft(uint32_t esi) {
    uint32_t esp=0x2000,edi=123;
    MEM32(esp+0xd0)=456;
''' + air + '''
    return 1;
L_004149E5:
    assert(esp==0x1ffc && MEM32(esp)==123 && esi==456);
    return 0;
}
static int airburst(uint32_t eax) {
''' + burst + '''
    return 1;
L_0046A290: return 0;
}
static int condition(uint32_t esi) {
    uint32_t eax=123;
''' + event + '''
    return 1;
L_00726549: assert(eax==0); return 0;
}
#define MEM8(x) (((unsigned char*)words)[x])
static int draw(uint32_t eax) {
''' + bullet + '''
    return 1;
L_00468422: return 0;
}
static int scatter_a(uint32_t esi, uint32_t esp) {
''' + scatter('L_0046A8D1') + '''
    return 1;
L_0046A8D1: return 0;
}
static int scatter_b(uint32_t esi, uint32_t esp) {
''' + scatter('L_0046ADBE') + '''
    return 1;
L_0046ADBE: return 0;
}
static int impact(uint32_t ebx) {
''' + impact + '''
    return 1;
L_00469D06: return 0;
}
int main(void) {
    assert(!impact(0) && !impact(0x31) && !impact(0xffffffff));
    assert(impact(0xc996200));
    for(unsigned mask=0; mask<8; ++mask) {
        uint32_t weapon=(mask&1) ? 0x1000 : 0;
        MEM32(0x2098)=(mask&2) ? 0x3000 : 0;
        MEM32(0x10ac)=(mask&4) ? 0x3100 : 0;
        assert(scatter_a(weapon,0x2000)==(mask==7));
        assert(scatter_b(weapon,0x2000)==(mask==7));
    }
    assert(draw(0x3000));
    MEM8(0x3236)=1;
    assert(!draw(0x3000));
    MEM32(0x30b0)=0x1000;
    assert(!draw(0x3000));
    MEM32(0x30b4)=0x2000;
    assert(draw(0x3000));
    assert(!aircraft(0) && !aircraft(0x1000));
    MEM32(0x10b4)=0x2000;
    assert(aircraft(0x1000));
    assert(!airburst(0x1000));
    MEM32(0x12b0)=0x2000;
    assert(!airburst(0x1000));
    MEM32(0x20a0)=0x3000;
    assert(airburst(0x1000));
    MEM32(0x1024)=0x2000;
    MEM32(0x20a4)=0x61;
    assert(!condition(0x1000));
    MEM32(0x20a4)=0x900000;
    assert(condition(0x1000));
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'guards'
    subprocess.run(['cc','-Wall','-Werror','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Projectile drawing, aircraft stack, airburst, scatter, impact and scenario guard branches passed')
