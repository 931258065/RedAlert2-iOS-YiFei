"""Exercise both lifted animation paths without modifying live game memory."""
from pathlib import Path
import re, subprocess, tempfile
s=(Path(__file__).resolve().parents[1]/'recomp/gen_yr/recomp_0003.c').read_text()
cases=re.findall(r'    if \(TEST_Z\(_flag_a, _flag_b\)\) \{\n        /\* The stock retry.*?goto L_00424B23;\n    \}',s,re.S)
assert len(cases)==2 and cases[0]==cases[1]
src=r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
static uint32_t obj, type, table, freed;
static const char *name;
#define TEST_Z(a,b) failed
#define MEM32(x) ((x)==edi ? obj : (x)==edi+0x6C0 ? type : table)
#define ADDR(x) name
#define PUSH32(sp,arg) assert((arg)==1)
#define RECOMP_CALL(fn) do { assert(ecx==edi); ++freed; } while (0)
#define RECOMP_FLAGS_IN() ((void)0)
static int place(int failed) {
    uint32_t edi=0x800000,ecx=0;
""" + cases[0] + r"""
    return 1;
L_00424B23: return -1;
L_00424B0A: return 0;
}
int main(void) {
    obj=0x7EB058; type=0x500000; table=0x7EB610; name="BRUTE";
    assert(place(0)==1 && !freed);
    name="OTHER"; assert(place(1)==-1 && !freed);
    name="BRUTE"; type=0; assert(place(1)==-1 && !freed);
    type=0x500000; assert(place(1)==0 && freed==1);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'brute'
    subprocess.run(['cc','-x','c','-','-o',exe],input=src,text=True,check=True)
    subprocess.run([exe],check=True)
print('Blocked Brute path, success and unrelated infantry checks passed')
