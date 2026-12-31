"""Refresh A–G home thumbnails from compiled C panel output. No client repack."""
from pathlib import Path
import base64,re,subprocess,sys
root=Path(__file__).resolve().parents[1]
subprocess.run([sys.executable,'tools/test_p101.py','--export'],cwd=root,check=True)
p=root/'console/index.html'
html=p.read_text(encoding='utf-8')
for i,letter in enumerate('ABCDEFG'):
    data=(root/f'previews/p101/home{letter}.png').read_bytes()
    pattern=rf'(id="layout-thumb-{i}"\s+src=")data:image/png;base64,[^"]+(")'
    html,n=re.subn(pattern,lambda m:m[1]+'data:image/png;base64,'+base64.b64encode(data).decode()+m[2],html)
    if n!=1:raise SystemExit(f'Unexpected thumbnail {i}: {n} replacements; no file written')
p.write_text(html,encoding='utf-8')
print('Updated all 7 native-resolution home thumbnails')
