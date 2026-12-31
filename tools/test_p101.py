"""P10.1: compile the real panel renderer, test pixels and optionally export 1-bit frames."""
from pathlib import Path
import base64,io,os,subprocess,sys,tempfile,re
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
os.chdir(ROOT)
sys.path.insert(0,str(ROOT/'windows'))
from render import compose

def run(args, **kwargs):
    return subprocess.run(args,check=True,timeout=60,**kwargs)
def state(page,variant=5,hh=16,mm=32):
    if page==20:variant=0
    return [page,1,26,12,30,hh,mm,1,2,12,63,1,1,88,1,variant]
def draw(rows):
    raw=run([str(exe),str(card)],input=''.join(' '.join(map(str,s))+'\n' for s in rows).encode(),
            stdout=subprocess.PIPE).stdout.splitlines()
    assert len(raw)==len(rows)
    out=[bytes.fromhex(line.decode()) for line in raw]
    assert all(len(b)==15000 for b in out)
    return out
def region(data,x,y,w,h):
    return bytes((data[t*50+j//8]>>(7-j%8))&1 for t in range(y,y+h) for j in range(x,x+w))
def png(bits):
    # The panel uses set bits for ink while PNG uses set bits for white.
    return Image.frombytes('1',(400,300),bytes(byte^255 for byte in bits))
def export(frames):
    folder=ROOT/'previews'/'p101'
    folder.mkdir(parents=True,exist_ok=True)
    for name,bits in frames.items():png(bits).save(folder/(name+'.png'),optimize=True)
    print('Exported',len(frames),'native C frames',folder.name)

with tempfile.TemporaryDirectory() as d:
    tmp=Path(d)
    exe=tmp/'panel'
    cc=['gcc','-std=c11','-O1','-ffunction-sections','-Wl,--gc-sections',
        '-Itests/host_stubs','-Icomponents/rlcd','-Imain']
    if '--sanitize' in sys.argv:cc+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']
    run(cc+['tests/test_theme_settings.c','-o',str(tmp/'settings')])
    run([str(tmp/'settings')])
    run(cc+['tests/web_parity.c','-lm','-o',str(exe)])
    card=tmp/'card.bin'
    packet,_=compose('午後の記録','MoeDesk  /  Demo','窓のそばに白い本があります','窗边有一本白色的书')
    assert len(packet)==11200
    card.write_bytes(packet)
    cases={'homeA':0,'homeB':1,'homeC':2,'homeD':11,'homeE':12,'homeF':13,
           'homeG':20,'clock':6,'lyrics':23,'waiting':7,'daily':10,'wallpaper':22,
           'wallpaper-empty':21,'work':17,'network':18,'pc':19}
    rows={name:state(page) for name,page in cases.items()}
    rows.update({'network-loss':state(18,3),'work-long':state(17,3),'pc-missing':state(19,3),
                 'offline':state(18,0),'daily-one':state(10,2),'daily-five':state(10,4)})
    frames=dict(zip(rows,draw(rows.values())))
    assert len(set(frames.values()))==len(rows)
    assert frames['lyrics'][40*50:264*50]==packet
    cover=bytes((j*31)&255 for j in range(15000))
    assert frames['wallpaper']==cover
    # G must keep a fixed name and respect the weather switch.
    samples=[]
    for h in range(24):
        st=state(20,5,h,59-h)
        st[8:14]=[95 if h%2 else 2,-50,100,h%2,1,100]
        samples.append(st)
    missing=state(20);missing[1]=missing[7]=missing[11]=missing[12]=0
    hidden=state(20);hidden[14]=0
    hours=draw(samples+[missing,hidden])
    assert len({region(b,20,51,360,112) for b in hours[:24]})==24
    name=region(frames['homeG'],164,250,72,24)
    assert any(name) and all(region(data,164,250,72,24)==name for data in hours)
    assert not any(region(hours[-1],0,0,160,35))
    assert any(region(hours[-2],0,0,160,35))
    assert frames["network"][40*50:264*50]!=frames["offline"][40*50:264*50]
    assert draw([state(19,0)])[0][40*50:264*50]==frames['offline'][40*50:264*50]
    # The live status footer must not intersect either primary or secondary text.
    for secondary in ('','一段较长的演示说明。'*12):
        packet,_=compose('Title'*80,'Author'*60,'示例内容 Test '*50,secondary)
        assert len(packet)==11200
        assert not any(region(packet,0,216,400,8))
        assert not any(region(packet,0,0,8,224)) and not any(region(packet,392,0,8,224))
        assert any(region(packet,10,65,380,86))
        assert bool(any(region(packet,0,183,400,32)))==bool(secondary)
        card.write_bytes(packet)
        assert draw([state(23)])[0][2000:13200]==packet
    variants=draw([state(20)[:-1]+[i] for i in range(8)])
    assert len(set(variants))==8 and variants[0]==frames['homeG']
    assert not any(variants[7][:94*50]+variants[7][206*50:])
    free=draw([state(24,i) for i in range(16,24)])
    assert len(set(free))==2 and free[0]!=free[-1]
    wire="".join(" ".join(map(str,state(24,i)))+chr(10) for i in range(16,24)).encode()
    preview=run(["node","tests/web_parity.js"],input=wire,stdout=subprocess.PIPE).stdout.splitlines()
    assert free==[bytes.fromhex(x.decode()) for x in preview], "Custom layout pixel mismatch"
    print("PASS custom wallpaper clock, date and status, C/JS parity")
    overlays=draw([state(24,i) for i in range(16)])
    assert len(set(overlays[:8]))==8 and all(x==variants[0] for x in overlays[8:])
    for i,data in enumerate(overlays[:8]):
        w,h=(124,48) if i<4 else (196,70)
        x,y=(390-w if i&1 else 10),(290-h if i&2 else 10)
        for j,(a,b) in enumerate(zip(data,cover)):
            if a==b:continue
            for bit in range(8):
                if (a^b)&(128>>bit):assert x<=j%50*8+bit<x+w and y<=j//50<y+h
    print("PASS 8 wallpaper clocks, missing-background fallback, zero changes outside clock")
    if '--export' in sys.argv:
        export(frames)
        folder=ROOT/'previews/p102'
        folder.mkdir(parents=True,exist_ok=True)
        for i,bits in enumerate(variants):png(bits).save(folder/f'G-{i}.png')
    if '--thumbnails' in sys.argv:
        html=Path('console/index.html').read_text(encoding='utf-8')
        for i,letter in enumerate('ABCDEFG'):
            match=re.search(r'id="layout-thumb-%d" src="data:image/png;base64,([^"]+)"'%i,html)
            im=Image.open(io.BytesIO(base64.b64decode(match.group(1))))
            assert im.size==(400,300) and im.mode=='1'
            assert im.tobytes()==png(frames['home'+letter]).tobytes(),letter
    print('PASS G clock/weather/name, preview states, wallpaper passthrough, lyrics wire pixels, stale data and margins')
