"""Compare RGB565 swirl pixels and CPU state against the original lifted loop."""
from pathlib import Path
import subprocess,tempfile
def func(i,addr):
 s=Path(f'recomp/gen_yr/recomp_{i:04}.c').read_text()
 start=s.index(f'void sub_{addr}(void) {{')
 return s[start:s.index('\n}',start)+2]+'\n'
s='''#define RECOMP_GENERATED_CODE
#include "recomp_types.h"
#include <assert.h>
#include <time.h>
uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_cur_func;
double g_st[8]; int g_fp_top; uint16_t g_fpu_cw;
static unsigned char memory[0x1100000];
ptrdiff_t g_mem_base;
'''
for n,a in [(58,'007C5F00'),(13,'004CB150'),(13,'004CB1A0')]:s+=func(n,a)
raw=func(21,'0053C0A0')
include='    #include "yr_swirl_row.inc"\n'
assert raw.count(include)==1
assert '0x0053C121:' in Path('tools/run_lift.py').read_text()
s+=raw.replace(include,'').replace('sub_0053C0A0','reference')
s+=raw
s+=Path(__file__).with_name('test_swirl_row.inc').read_text()
with tempfile.TemporaryDirectory() as tmp:
 exe=Path(tmp)/'pixel'
 subprocess.run(['cc','-x','c','-','-O2','-DRECOMP_LOCAL_REGS','-DRECOMP_RETADDR=0u','-fno-strict-aliasing','-Isrc/win32hle','-o',exe],input=s,text=True,check=True)
 subprocess.run([exe],check=True)
