"""Local preflight only. Never uploads, signs or modifies the bundle."""
import sys,plistlib,json
from pathlib import Path
app=Path(sys.argv[1]).resolve()
meta=plistlib.loads((app/'Info.plist').read_bytes())
assert meta['CFBundleIdentifier']=='com.yifei.yurisrevenge'
sizes={str(p.relative_to(app)):p.stat().st_size for p in app.rglob('*') if p.is_file()}
total=sum(sizes.values())
mo=sum(v for k,v in sizes.items() if k.lower().startswith(('mo_','mo9')) and k.endswith('.mix'))
missing=[n for n in ('legacy_playable.pkt','yr_playable.pkt','4SA.yrm') if n not in sizes]
result=dict(build=meta['CFBundleVersion'],bytes=total,mo_mix_bytes=mo,estimated_base_without_mo_mix=total-mo,missing=missing,largest=sorted(sizes.items(),key=lambda x:-x[1])[:12])
print(json.dumps(result,indent=2))
if missing or total>4*1024**3:
 sys.exit('Preflight blocked: oversized bundle or missing required resources')
