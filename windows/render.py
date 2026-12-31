"""Native-size 400x224 monochrome lyric card, identical wire packing to P3."""
from PIL import Image, ImageFont, ImageDraw, ImageOps
from functools import lru_cache
from pathlib import Path
import os
W, H = 400, 224
@lru_cache(maxsize=12)
def font(size, bold=False):
    win = Path(os.environ.get('WINDIR', 'C:/Windows'))/'Fonts'
    paths = [win/('msyhbd.ttc' if bold else 'msyh.ttc'), win/'msyh.ttc', win/'msgothic.ttc', win/'simhei.ttf',
        Path('/usr/share/fonts/opentype/noto')/('NotoSansCJK-Bold.ttc' if bold else 'NotoSansCJK-Regular.ttc')]
    for p in paths:
        try:
            return ImageFont.truetype(str(p), size, index=2 if p.name.startswith('NotoSansCJK') else 0)
        except OSError:
            continue
    return ImageFont.load_default(size=size)
def wrap(text, f, width, limit):
    rows = []
    row = ''
    for ch in str(text or '')[:500]:
        if ch == '\n' or f.getlength(row+ch)>width:
            rows.append(row)
            row = '' if ch == '\n' else ch
            if len(rows) == limit:
                last = rows[-1]
                while last and f.getlength(last+'…')>width:
                    last = last[:-1]
                rows[-1] = last+'…'
                return rows
        else:
            row += ch
    if row or not rows:
        rows.append(row)
    return rows
def compose(title, artist, line, nextline):
    im = Image.new('L', (W, H), 255)
    d = ImageDraw.Draw(im)
    def txt(x, y, text, f, anchor='ls'):
        d.text((x, y), text, font=f, fill=0, anchor=anchor)
    # The metadata has a fixed channel, with a small monochrome record icon.
    for radius, ink in ((17, 0), (12, 255), (10, 0), (6, 255), (2, 0)):
        d.ellipse((34-radius, 28-radius, 34+radius, 28+radius), fill=ink)
    f = font(19, True)
    txt(64, 24 if artist else 35, wrap(title or 'MoeDesk Music', f, 318, 1)[0], f)
    if artist:
        f = font(14)
        txt(64, 45, wrap(artist, f, 318, 1)[0], f)
    d.rectangle((16, 56, 383, 56), fill=0)
    def block(value, sizes, bold, single, double, step):
        for size in sizes:
            f = font(size, bold)
            rows = wrap(value, f, 364, 2)
            if not rows[-1].endswith('…'):
                break
        for i, row in enumerate(rows):
            txt(200, single if len(rows) == 1 else double+i*step, row, f, 'ms')
    secondary = str(nextline or '').strip()
    shift = 0 if secondary else 36
    block(str(line or '').strip() or '♪', (27, 23, 20), True, 113+shift, 96+shift, 34)
    if secondary:
        d.rectangle((176, 148, 194, 148), fill=0)
        d.rectangle((205, 148, 223, 148), fill=0)
        d.rectangle((198, 147, 201, 150), fill=0)
        block(secondary, (18, 16, 14), False, 191, 178, 25)
    # White bits in the stored packet are ink. Pillow mode 1 uses MSB-first rows.
    folded = im.point(lambda p:255 if p<170 else 0).convert('1')
    packet = folded.tobytes()
    return packet, ImageOps.invert(folded.convert('L'))
