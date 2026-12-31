from PIL import Image,ImageDraw,ImageFont
from pathlib import Path
import json
fonts={}
for w,h,size in [(24,38,35),(40,60,58),(80,112,114)]:
 face='DejaVuSansCondensed-Bold' if w==24 else 'DejaVuSerif'
 font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/'+face+'.ttf',size)
 rows=[]
 for ch in '0123456789-':
  im=Image.new('1',(w,h))
  a,b,c,d=font.getbbox(ch)
  ImageDraw.Draw(im).text(((w-c-a)//2,(h-d-b)//2),ch,font=font,fill=1)
  rows.append(list(im.tobytes()))
 fonts['d'+str(w)]=rows
Path('web/digits.js').write_text('globalThis.Digits='+json.dumps(fonts)+';')
Path('main/digits.h').write_text(''.join('static const uint8_t %s[11][%d]=%s;\n'%(k,len(v[0]),json.dumps(v).replace('[','{').replace(']','}').replace('},','},\n')) for k,v in fonts.items()))
