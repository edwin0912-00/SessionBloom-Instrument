"""Verify the exact packaged assets, binaries, WAV files and create a SHA-256 receipt."""
import hashlib
import json
import subprocess
import sys
from pathlib import Path
import numpy as np
import soundfile as sf

root=Path(sys.argv[1]).resolve()
assert root.is_dir() and (root/'Content/presets.json').is_file()
bank=json.loads((root/'Content/presets.json').read_text())
assert len(bank)==32 and len({p['id'] for p in bank})==32
manifest=json.loads((root/'Content/manifest.json').read_text())
assert len(manifest['samples'])==392
for sample in manifest['samples']:
    path=root/'Content'/sample['file']
    assert hashlib.sha256(path.read_bytes()).hexdigest()==sample['sha256'],path
for extension in ('vst3','component','app'):
    bundle=root/f'SessionBloom.{extension}'
    subprocess.run(['codesign','--verify','--deep','--strict',str(bundle)],check=True)
    binary=bundle/'Contents/MacOS/SessionBloom'
    arch=subprocess.check_output(['lipo','-archs',str(binary)],text=True).strip()
    assert arch=='arm64',arch
    libs=subprocess.check_output(['otool','-L',str(binary)],text=True)
    assert '/opt/homebrew' not in libs and '/Users/' not in '\n'.join(libs.splitlines()[1:])
demos=list((root/'Demos').glob('*.wav'))
assert len(demos)==9,len(demos)
for file in demos:
    data,rate=sf.read(file,dtype='float32',always_2d=True)
    assert len(data)>0 and rate==48000 and data.shape[1]==2
    assert np.isfinite(data).all() and .001<float(np.max(np.abs(data)))<.9
    assert sf.info(file).subtype=='PCM_24'
files=sorted(p for p in root.rglob('*') if p.is_file() and p.name!='SHA256SUMS.txt')
receipt=''.join(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+str(p.relative_to(root))+'\n' for p in files)
(root/'SHA256SUMS.txt').write_text(receipt)
print(json.dumps(dict(presets=32,samples=392,demos=9,files=len(files),package_mib=round(sum(p.stat().st_size for p in files)/2**20,2),status='passed')))
