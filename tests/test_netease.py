"""Test anonymous lookup/matching, exact SMTC ID and stale-result isolation without external requests."""
import sys,threading,time,queue
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from media import Track
from netease import track_id,match_song,fetch,Lookup,OnlineLyrics
from lrc import parse
assert track_id(['Rock','BetterLyrics.NetEaseCloudMusicTrackID:123456'])=='123456'
assert track_id(['BetterLyrics.NetEaseCloudMusicTrackID:../123'])==''
tr=Track('cloudmusic','雪光','MoeDesk',1000,True,'原创专辑',180000)
rows=[
 {'id':1,'name':'别的歌','artists':[{'name':'MoeDesk'}],'duration':180000},
 {'id':2,'name':'雪光','artists':[{'name':'别人'}],'duration':180000},
 {'id':3,'name':'雪光','artists':[{'name':'MoeDesk'}],'duration':180000,'album':{'name':'原创专辑'}},
 {'id':4,'name':'雪光','artists':[{'name':'MoeDesk'}],'duration':240000},
]
assert match_song(tr,rows)=='3'
assert match_song(tr,rows+[dict(rows[2],id=5)]) is None
assert match_song(tr,rows[:2]) is None
calls=[]
def fake(path,params):
    calls.append((path,params))
    if path=='/api/search/get':return {'code':200,'result':{'songs':rows}}
    assert params['id']=='3'
    return {'code':200,'lrc':{'lyric':'[00:00]原创示例甲\n[00:04]原创示例乙'}}
r=fetch(tr,fake);assert r.lrc.at(4000)==('原创示例乙','') and len(calls)==2
calls.clear();direct=Track('cloudmusic','雪光','MoeDesk',1000,True,netease_id='3')
assert fetch(direct,fake).lrc and len(calls)==1 and calls[0][0]=='/api/song/lyric'
assert not fetch(direct,lambda *x:{'code':200,'nolyric':True}).lrc
assert not fetch(direct,lambda *x:{'code':200,'lrc':{'lyric':'no timestamps'}}).lrc
def fail(*x):raise TimeoutError()
assert '暂不可用' in fetch(tr,fail).message
# Async cache: switch while first lookup is outstanding. No wrong-song hit.
gate=threading.Event();jobs=[]
def get(t):
    jobs.append(t.title)
    if t.title=='雪光':gate.wait(1)
    return Lookup(parse('[00:00]'+t.title),'ok')
q=OnlineLyrics(get)
other=Track('cloudmusic','新曲','MoeDesk',0,True,netease_id='8')
assert q.get(tr).lrc is None
assert q.get(other).lrc is None
gate.set()
deadline=time.monotonic()+2
while time.monotonic()<deadline:
    result=q.get(other)
    if result.lrc:break
    time.sleep(.02)
assert result.lrc.lines==('新曲',)
assert q.get(tr).lrc.lines==('雪光',) and jobs==['雪光','新曲']
print('NetEase: SMTC ID, exact metadata/duration/album match, ambiguous rejection, LRC parse, async isolation and cache OK')
import worker
class TestDevice:
    def __init__(self,*args):self.sent=[]
    def status(self):return {'lyrics_policy':'auto'}
    def page(self):pass
    def send(self,bits,mode):self.sent.append(bits)
    def clear(self):pass
class TestMedia:
    def __init__(self):self.track=tr
    def poll(self,f):return self.track
worker.Device=TestDevice;worker.WindowsMedia=TestMedia
class TestOnline:
    def __init__(self):self.calls=[]
    def get(self,track):self.calls.append(track.id);return Lookup(parse('[00:00]远程原创示例'),'网易云 · 自动歌词')
worker.OnlineLyrics=TestOnline
w=worker.Worker(queue.Queue(),queue.Queue())
cfg={'ip':'192.168.1.5','password':'test','mode':'auto','filter':'','offset':0,'title':'','artist':'','position':0,'auto_page':True}
w.command('start',cfg);w.poll();assert not w.remote.calls
w.command('start',{**cfg,'online':True});w.poll();assert len(w.remote.calls)==1
with __import__('tempfile').TemporaryDirectory() as d:
    (Path(d)/'snow.lrc').write_text('[ti:雪光]\n[ar:MoeDesk]\n[00:00]本地原创示例',encoding='utf-8')
    w.command('start',{**cfg,'online':True,'folder':d});w.poll();assert w.match and not w.remote.calls
print('NetEase integration: opt-in enforced, remote fallback, local LRC precedence OK')
