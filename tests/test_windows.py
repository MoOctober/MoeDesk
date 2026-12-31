"""Windows client tests with actual host HTTP socket and firmware C lease code."""
import sys,subprocess,tempfile,ctypes,http.client,http.server,threading,json
from pathlib import Path
from datetime import datetime,timedelta,timezone
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'windows'))
from lrc import parse,load,Library
from render import compose
from media import Track,position_ms
from protocol import Device,DeviceError,address
from sync import Sync
import prefs
def check(condition):
    assert condition
lrc=load(root/'tests/lrc.fixture')
assert lrc.title=='雪光' and lrc.times==(1100,3300,5300,8900)
assert lrc.at(1099)==('♪','第一句') and lrc.at(5300)==('第二句','第三句')
with tempfile.TemporaryDirectory() as d:
    p=Path(d);(p/'sample.lrc').write_text('[ti:雪光]\n[ar:MoeDesk]\n[00:01.0]你好',encoding='utf-8')
    library=Library();library.scan(p)
    assert library.match('雪光','MOEDESK')
    assert library.match('雪光','其他') is None
    (p/'sample2.lrc').write_text('[ti:雪光]\n[ar:MoeDesk]\n[00:01]重复',encoding='utf-8')
    library.scan(p);assert library.match('雪光','MoeDesk') is None
    (p/'gb.lrc').write_bytes('[00:01]早安'.encode('gb18030'))
    assert load(p/'gb.lrc').lines==('早安',)
    (p/'utf16.lrc').write_bytes('[00:01]晚安'.encode('utf-16'))
    assert load(p/'utf16.lrc').lines==('晚安',)
    old_root,old_file=prefs.ROOT,prefs.FILE
    prefs.ROOT=p;prefs.FILE=p/'prefs.json'
    prefs.write({'ip':'192.168.4.1','password':'test-plaintext','remember':False,'mode':'auto'})
    assert 'test-plaintext' not in prefs.FILE.read_text() and prefs.read()['ip']=='192.168.4.1'
    prefs.ROOT, prefs.FILE=old_root,old_file
now=datetime.now(timezone.utc);base=timedelta(seconds=4);duration=timedelta(seconds=10)
assert position_ms(base,now-timedelta(seconds=2),True,1,duration,now)==6000
assert position_ms(base,now-timedelta(seconds=2),False,1,duration,now)==4000
assert position_ms(base,now-timedelta(seconds=10),True,1,duration,now)==10000
assert position_ms(None,now,True,1,duration,now) is None
bits,im=compose('雪光','MoeDesk','微风轻轻吹过窗边','雪落无声，今天也慢慢来')
assert len(bits)==11200 and im.size==(400,224)
for y in range(224):
    for x in range(400):
        assert (im.getpixel((x,y))==0)==bool(bits[y*50+x//8]&(128>>(x%8)))
assert sum(1 for y in range(80,150) for x in range(20,380) if im.getpixel((x,y))==0)>50
for invalid in ('8.8.8.8','https://192.168.1.1','127.0.0.1','192.168.1.1:80','192.168.01.01'):
    try:address(invalid);raise AssertionError(invalid)
    except ValueError:pass
# Simulated clock and device with C code from main/pet_lyrics.c;
# this verifies host packet transport and race arbitration without using real hardware.
with tempfile.TemporaryDirectory() as tmp:
    lib=Path(tmp)/'lease.so'
    subprocess.run(['gcc','-std=c11','-shared','-fPIC','-I'+str(root/'main'),str(root/'main/pet_lyrics.c'),str(root/'tests/lease_bridge.c'),'-o',str(lib)],check=True)
    c=ctypes.CDLL(str(lib));c.submit.argtypes=(ctypes.c_int,ctypes.c_char_p,ctypes.c_int,ctypes.c_char_p,ctypes.c_uint64)
    c.select_source.argtypes=(ctypes.c_int,ctypes.c_uint64)
    c.owner.argtypes=c.mode.argtypes=(ctypes.c_uint64,);c.revision.restype=ctypes.c_uint
    c.pixels.restype=ctypes.POINTER(ctypes.c_ubyte)
    clock=[1000];policy=[0];page=['home'];requests=[]
    names={'auto':0,'windows':1,'android':2,'web':3,'legacy':4}
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self,*a):pass
        def answer(self,status,body):
            b=json.dumps(body).encode();self.send_response(status);self.send_header('Content-Length',str(len(b)));self.end_headers();self.wfile.write(b)
        def handle_req(self):
            if self.headers.get('X-MoeDesk-Password')!='demo-password':return self.answer(401,{'error':'unauthorized'})
            n=int(self.headers.get('Content-Length','0'));body=self.rfile.read(n)
            requests.append((self.command,self.path,n))
            if self.path=='/api/status':
                return self.answer(200,{'device':{'version':'0.7.0-p4'},'page':page[0],'lyrics_source':next((name for name,i in names.items() if i==c.owner(clock[0]) and i),'none')})
            if self.path=='/api/page':
                page[0]=json.loads(body)['page'];return self.answer(200,{'ok':True})
            if self.path=='/api/lyrics/source':
                p=names[json.loads(body)['source']]
                if not c.select_source(p,clock[0]):return self.answer(400,{'error':'invalid'})
                policy[0]=p;return self.answer(200,{'ok':True})
            if self.path!='/api/lyrics':return self.answer(404,{})
            s=names.get(self.headers.get('X-Lyrics-Source','legacy'),-1);client=self.headers.get('X-Lyrics-Client','legacy').encode()
            m={'playing':1,'paused':2}.get(self.headers.get('X-Lyrics-State'),0 if self.command=='DELETE' else -1)
            if (self.command=='PUT' and (n!=11200 or m<=0)) or (self.command=='DELETE' and n):return self.answer(400,{})
            ok=c.submit(s,client,m,body if n else None,clock[0]);return self.answer(200 if ok else 409,{'ok':bool(ok)})
        do_GET=do_PUT=do_DELETE=handle_req
    server=http.server.HTTPServer(('127.0.0.1',0),Handler)
    th=threading.Thread(target=server.serve_forever,daemon=True);th.start()
    connect=lambda host:http.client.HTTPConnection('127.0.0.1',server.server_port,timeout=2)
    device=Device('192.168.4.1','demo-password',connect)
    second=Device('192.168.4.1','demo-password',connect)
    try:
        device.page();assert page[0]=='lyrics'
        sync=Sync(device,clock=lambda:clock[0]/1000)
        tr=Track('player','雪光','MoeDesk',5300,True)
        sync.update(tr,lrc);assert c.owner(clock[0])==1 and c.mode(clock[0])==1 and sync.owned
        assert ctypes.string_at(c.pixels(),11200)==sync.bits
        before=len(requests);r=c.revision()
        clock[0]+=300;sync.update(tr,lrc);assert len(requests)==before
        clock[0]+=5000;sync.update(tr,lrc);assert c.revision()==r and len(requests)==before+1
        paused=Track('player','雪光','MoeDesk',5300,False);sync.update(paused,lrc)
        assert c.mode(clock[0])==2 and c.revision()==r+1
        for fn in (lambda:second.send(bits,'playing'),second.clear):
            try:fn();raise AssertionError('second client seized lease')
            except DeviceError as e:assert e.status==409
        # Android takeover denied in auto until explicit selection or timeout.
        try:second.request('PUT','/api/lyrics',bits,{'X-Lyrics-Source':'android','X-Lyrics-Client':'a'*32,'X-Lyrics-State':'playing'});raise AssertionError()
        except DeviceError as e:assert e.status==409
        device.request('PUT','/api/lyrics/source',b'{"source":"android"}',{'Content-Type':'application/json'})
        assert c.owner(clock[0])==0
        try:device.send(bits,'playing');raise AssertionError()
        except DeviceError as e:assert e.status==409
        second.request('PUT','/api/lyrics',bits,{'X-Lyrics-Source':'android','X-Lyrics-Client':'a'*32,'X-Lyrics-State':'playing'})
        device.select();assert c.owner(clock[0])==0 and policy[0]==1
        sync.update(Track('player','雪光','MoeDesk',8900,True),lrc)
        assert c.owner(clock[0])==1
        clock[0]+=20000;assert c.owner(clock[0])==0
        second.send(bits,'playing');assert c.owner(clock[0])==1
        sync.stop();assert c.owner(clock[0])==1 # old sender cannot clear new owner
        second.clear();assert c.owner(clock[0])==0
        assert device.status()['device']['version']=='0.7.0-p4'
        try:Device('192.168.4.1','wrong',connect).status();raise AssertionError()
        except DeviceError as e:assert e.status==401
    finally:server.shutdown();server.server_close();th.join()
# Failed changed-frame send must never poison the existing successful key.
class FakeDevice:
    def __init__(self):self.sent=[];self.fail=False
    def send(self,bits,mode):
        if self.fail:raise OSError('offline')
        self.sent.append((bits,mode))
    def clear(self):pass
d=FakeDevice();t=[0.]
e=Sync(d,clock=lambda:t[0],renderer=lambda title,artist,line,nextline:(line.encode(),line))
a=Track('x','雪光','MoeDesk',1100,True);b=Track('x','雪光','MoeDesk',3300,True)
e.update(a,lrc);d.fail=True;t[0]=1;e.update(b,lrc);d.fail=False;t[0]=6;e.update(a,lrc)
assert d.sent[-1][0]=='第一句'.encode()
print('Windows: LRC matching/encoding, timeline, prefs, real bitmap packing, HTTP + firmware C lease integration OK')
