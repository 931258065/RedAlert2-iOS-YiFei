"""Compare packaged sidebar art with the local MIX data and exercise lookup isolation."""
from pathlib import Path
import sys
import tempfile
import subprocess
from build_yr_icons import stage

root = Path(__file__).resolve().parents[1]
app = Path(sys.argv[1]).resolve()
source = (root / 'src/win32hle/hle_path.c').read_text()
lookup = source[source.index('static int yr_icons;'):source.index('/* The game\'s own path')]
code = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
static int g_overlay;
#define hle_file_override_lookup(a,b,c) 0
#define hle_overlay_of(a,b,c) 0
static int host_path_plain(const char *name,char *out,size_t n){
    snprintf(out,n,"%s",name);
    return access(out,F_OK)==0;
}
""" + lookup + r"""
int main(void){
    char out[1024];
    hle_use_standard_maps(3);
    assert(compatible_map("2Peaks.MAP"));
    assert(!compatible_map("austintx.map"));
    assert(hle_host_path("2peaks.map",out,sizeof out));
    assert(!strcmp(out,"YRStandard/2peaks.map"));
    assert(!hle_host_path("austintx.map",out,sizeof out));
    assert(!hle_host_path("c1a01md.map",out,sizeof out));
    hle_use_standard_maps(2);
    assert(!hle_host_path("c1a01md.map",out,sizeof out));
    hle_use_standard_maps(1);
    assert(hle_host_path("c1a01md.map",out,sizeof out));
    assert(!strcmp(out,"YRStandard/c1a01md.map"));
    assert(!hle_host_path("powricon.shp",out,sizeof out));
    hle_use_yr_icons(1);
    assert(hle_host_path("powricon.shp",out,sizeof out));
    assert(!strcmp(out,"YRIcons/powricon.shp"));
    assert(!hle_host_path("absent.shp",out,sizeof out));
    hle_use_yr_icons(0);
    assert(!hle_host_path("powricon.shp",out,sizeof out));
}
"""
with tempfile.TemporaryDirectory() as work:
    tmp=Path(work)
    stage(root/'ra2-files',tmp)
    for f in tmp.glob('*.shp'):
        assert (app/'YRIcons'/f.name).read_bytes()==f.read_bytes(), f.name
    exe=tmp/'check'
    subprocess.run(['cc','-I',root/'src/win32hle','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],cwd=app,check=True)
print('YR sidebar package and mode isolation passed')
