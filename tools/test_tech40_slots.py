"""Run the actual C profile recovery against isolated fixtures."""
from pathlib import Path
import tempfile
import subprocess

source = (Path(__file__).resolve().parents[1] / "src/win32hle/modeswitch.c").read_text()
fn = source[source.index("static int recover_closed_slots"):source.index("static void mode_settings_activate")]
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    src = root / "test.c"
    src.write_text("#include <stdio.h>\n#include <limits.h>\n#include <strings.h>\n#include <string.h>\n#include <unistd.h>\n" + fn +
                   "int main(int argc, char **argv) { return recover_closed_slots(argv[1],argc-2); }")
    exe = root / "test"
    subprocess.run(["cc", "-Wall", "-Werror", str(src), "-o", str(exe)], check=True)
    p = root / "settings.ini"
    for eol in ("\n", "\r\n"):
        slots = [f"Slot0{i}=1,-2,-2" for i in range(1, 8)]
        base = eol.join(["[Skirmish]", "GameMode=1", "ScenIndex=40", *slots, "[LAN]", *slots])
        for data in (base, base.replace("=40", "=33"), base.replace("Mode=1", "Mode=41"),
                     base.replace(slots[2], "Slot03=6,2,-2"), base.replace(slots[1], "")):
            p.write_bytes(data.encode())
            expected = data.replace("ScenIndex=40", "ScenIndex=33").replace(slots[0], "Slot01=6,0,-2", 1) if data == base else data
            for run in range(2):
                assert subprocess.run([str(exe), str(p)]).returncode == int(run == 0 and data == base)
                assert p.read_bytes() == expected.encode()
        yr = base.replace("GameMode=1","GameMode=9").replace("Index=40","Index=151")
        for data in (yr, yr.replace("=151","=bad"), yr.replace("Mode=9","Mode=41"),
                     yr.replace(slots[2],"Slot03=4,-2,-2"),yr.replace(slots[1],"")):
            p.write_bytes(data.encode())
            expected = data.replace(slots[0],"Slot01=4,-2,-2",1) if data == yr else data
            for run in range(2):
                assert subprocess.run([str(exe),str(p),"YR"]).returncode == int(run == 0 and data == yr)
                assert p.read_bytes() == expected.encode()
        for data in (base, yr, base.replace("Mode=1", "Mode=41"), base.replace(slots[1], "Slot02=6,2,-2")):
            p.write_bytes(data.encode())
            expected = data.replace(slots[0],"Slot01=4,-2,-2",1) if data == base else data
            for run in range(2):
                assert subprocess.run([str(exe),str(p),"standard","only"]).returncode == int(run==0 and data==base)
                assert p.read_bytes() == expected.encode()
print("56 checks passed")
