"""Exercise the MO profile preservation without loading game assets."""
from pathlib import Path
import subprocess, tempfile
src=(Path(__file__).resolve().parents[1]/'src/win32hle/modeswitch.c').read_text()
assert 'recover_mo_legacy' not in src
fn=src[src.index('static int recover_closed_slots'):src.index('static void mode_settings_activate')]
code="""#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <limits.h>
#include <unistd.h>
""" + fn + 'int main(int argc,char **argv){return recover_closed_slots(argv[1],1);}'
with tempfile.TemporaryDirectory() as t:
    exe=Path(t)/'check'
    subprocess.run(['cc','-Wall','-Werror','-x','c','-','-o',exe],input=code,text=True,check=True)
    p=Path(t)/'profile.ini'
    def check(before,after):
        p.write_bytes(before)
        assert subprocess.run([exe,p]).returncode==int(before!=after)
        assert p.read_bytes()==after
        assert subprocess.run([exe,p]).returncode==0
        assert p.read_bytes()==after
    for nl in ('\n','\r\n'):
        raw=nl.join(['[MultiPlayer]','Side=Chinese','[Skirmish]','GameMode=1','ScenIndex=33',
            *[f'Slot0{i+1}=6,{i},-2' for i in range(3)],*[f'Slot0{i}=1,-2,-2' for i in range(4,8)],
            '[LAN]','ScenIndex=33']).encode()
        check(raw,raw)
        for a,b in [(b'Chinese',b'Americans'),(b'Index=33',b'Index=34'),(b'Mode=1',b'Mode=9'),(b'Slot03=6',b'Slot03=1')]:
            other=raw.replace(a,b,1)
            check(other,other)
print('MO scenario 33 and preservation checks passed')
