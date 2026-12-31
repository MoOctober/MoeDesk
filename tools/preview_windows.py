"""Generate actual Windows-rendered frame and full 400x300 firmware preview."""
from pathlib import Path
import sys,subprocess,tempfile
from PIL import Image
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'windows'))
from render import compose
bits,img=compose('Snowlight','MoeDesk · 原创示例','微风轻轻吹过窗边','雪落无声，今天也慢慢来')
img.save(root/'previews/windows-card.png')
script="""
require('./web/digits.js');
const P=require('./web/preview-core.js'),fs=require('fs');
const s=P.defaultState();s.time={year:26,mon:12,day:22,hour:20,min:32};s.lyricsMode='playing';
s.lyricsBits=Uint8Array.from(fs.readFileSync(0));
const b=P.render('lyrics',s).fb, bytes=Buffer.alloc(15000);
for(let i=0;i<b.length;i++)if(b[i])bytes[i>>3]|=128>>(i%8);
process.stdout.write(Buffer.concat([Buffer.from('P4\\n400 300\\n'),bytes]));
"""
with tempfile.TemporaryDirectory() as d:
 path=Path(d)/'screen.pbm'
 path.write_bytes(subprocess.check_output(['node','-e',script],input=bits,cwd=root))
 Image.open(path).save(root/'previews/windows-lyrics.png')
print('Windows card and 400x300 firmware preview saved')
