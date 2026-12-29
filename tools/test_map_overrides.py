"""Check MIX enumeration against actual resource sizes without launching iOS."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = root / "src/win32hle"
paths = (src / "hle_path.c").read_text()
kernel = (src / "kernel32_ext.c").read_text()
code = r"""
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <dirent.h>
#define st_mtim st_mtimespec
#define st_atim st_atimespec
static uint32_t buf[80];
#define hle_ptr(o) ((char*)buf+(o))
#define MEM32(o) buf[(o)/4]
#define attrs_of(s) 1
#define put_ft(a,b) ((void)0)
"""
code += paths[paths.index("#define MAX_FILE_OVERRIDES"):paths.index("void hle_set_overlay(")]
code += kernel[kernel.index("typedef struct { char name[260]; int base;"):kernel.index("static void find_closer")]
code += kernel[kernel.index("static void fill_find"):kernel.index("static int listed")]
code += kernel[kernel.index("static int find_next"):kernel.index("static void k_FindFirstFileA")]
code += r"""
int main(void) {
    found_t names[] = {{"hidden.mix",0},{"MAPSMD03.MIX",0},{"multimd.mix",0}};
    hfind f = {.names=names,.n=3,.game_root=1,.dir="ra2-files"};
    hle_file_override_set("hidden.mix",NULL);
    const char *aliases[]={"ra2-files/mapsmd03_ra2.mix","ra2-files/stock_mapsmd03.mix"};
    for (int i=0;i<2;i++) {
        hle_file_override_set("mapsmd03.mix",aliases[i]);
        f.at=0;
        struct stat st;
        assert(!stat(aliases[i], &st));
        assert(find_next(&f,0) && f.at==2);
        assert(!strcmp(hle_ptr(44),"MAPSMD03.MIX"));
        assert(MEM32(32)==st.st_size);
        assert(find_next(&f,0) && MEM32(32)>0);
        assert(!find_next(&f,0));
    }
}
"""
with tempfile.TemporaryDirectory() as work:
    exe = Path(work) / "check"
    subprocess.run(["cc", "-x", "c", "-", "-o", exe], input=code, text=True, check=True)
    subprocess.run([exe], cwd=root, check=True)
print("MIX aliases, hidden entries, original filenames and sizes passed")
