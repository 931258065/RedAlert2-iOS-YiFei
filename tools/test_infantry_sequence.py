"""Check every lifted entry point for bounded infantry sound iteration."""
from pathlib import Path
import re
s=(Path(__file__).resolve().parents[1]/'recomp/gen_yr/recomp_0019.c').read_text()
loops=s.split('L_00520E9A:\n')[1:]
assert len(loops)==3
for loop in loops:
    body=loop.split('L_00520EF4:',1)[0]
    guard=re.search(r'if \(\(uint32_t\)ebx >= (\d+)u\) goto L_00520EF4;',body)
    assert guard and guard.start()<body.index('SET_LO8(eax, MEM8(esi + 0xFC))')
    limit=int(guard[1])
    assert limit==(36-20)//8
    for count in (-1,0,1,2,3,0x7fffffff):
        offsets=[20+8*i for i in range(min(count,limit))]
        assert all(i+8<=36 for i in offsets)
        if count<=2: assert len(offsets)==max(0,count)
print('Three infantry sequence paths bounded, both valid sound slots preserved')

# Exercise the real patch emitter without loading a game binary or running a lift.
import ast
generator=Path(__file__).with_name('run_lift.py').read_text()
tree=ast.parse(generator)
tree.body=[n for n in tree.body if
           (isinstance(n,ast.Assign) and getattr(n.targets[0],'id','')=='INFANTRY_SEQUENCE_PATCH') or
           (isinstance(n,ast.FunctionDef) and n.name=='apply_patches')]
ns={}
exec(compile(tree,'run_lift.py','exec'),ns)
for loop in loops:
    emitted=loop[:loop.index('\n',loop.index('0x00520E9A:'))+1]
    original=emitted.splitlines(keepends=True)[-1]
    assert ns['apply_patches'](original,ns['INFANTRY_SEQUENCE_PATCH'])==emitted
assert generator.count('**INFANTRY_SEQUENCE_PATCH')==1
print('Regenerated sound guard matches all compiled paths')
