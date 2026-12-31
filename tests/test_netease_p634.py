import sys
from pathlib import Path
from dataclasses import replace
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from media import TimelineClock, Track
from netease import lyric_for, fetch_lrclib, parse_yrc, Lookup
import netease
from lrc import parse,with_translation
from sync import Sync

now=[0.]
clock=TimelineClock(lambda:now[0])
key=('song',)
def tick(t,raw=0,playing=True,key=key,projected=None):
    now[0]=t
    return clock.update(key,raw,projected,playing,60000)
assert tick(0)==(0,False)
assert tick(4)==(4000,True)
assert tick(8)==(8000,True)
assert tick(8,playing=False)[0]==8000
assert tick(12,playing=False)[0]==8000
assert tick(12)[0]==8000
assert tick(14)[0]==10000
assert tick(15,raw=40000)[0]==40000
assert tick(16,raw=0)[0]==0
assert tick(17,key=('other',))[0]==0
assert tick(100,key=('other',))[0]==60000
tr=Track('cloudmusic','Synthetic song','Synthetic artist',0,True,'Example',180000)
assert tr.id==replace(tr,duration=None).id
sample='[00:00]Original sample A\n[00:04]Original sample B\n[00:09]Original sample C'
translated='[00:00.100]原创示例甲\n[00:04.400]原创示例乙\n[00:09]原创示例丙'
def api(path,params):
    assert params['tv']==-1 and params['yv']==-1
    return {'lrc':{'lyric':sample},'tlyric':{'lyric':translated}}
lrc=lyric_for('12',api)
assert lrc.display_at(4200)==('Original sample B','原创示例乙')
assert lrc.display_at(10000)==('Original sample C','原创示例丙')
assert parse(sample.replace('\n','\\n')).times==(0,4000,9000)
assert parse('[00:04]first\n[00:04]second').lines==('first\nsecond',)
assert parse_yrc('[0,1000](0,500,0)ABC(500,500,0)DEF\n[4000,500](4000,500,0)G').times==(0,4000)
assert lyric_for('1',lambda *a:{'lrc':{'lyric':'[00:00]only one'}}) is None
assert lyric_for('1',lambda *a:{'lrc':{'lyric':'[00:00]one'},'yrc':{'lyric':'[0,100](0,100,0)A\n[1000,300](1000,300,0)B'}}).lines==('A','B')
row={'trackName':tr.title,'artistName':tr.artist,'albumName':tr.album,'duration':180,'syncedLyrics':sample}
assert fetch_lrclib(tr,lambda p:[dict(row,artistName='Other'),row]).lrc
assert not fetch_lrclib(tr,lambda p:[dict(row,duration=230)]).lrc
netease.fetch=lambda t:Lookup(None,'missing')
netease.fetch_lrclib=lambda t:Lookup(lrc,'fallback')
assert not netease.automatic_fetch(tr,False).lrc
assert netease.automatic_fetch(tr,True).lrc==lrc
class Device:
    def __init__(self):self.frames=[]
    def send(self,bits,mode):self.frames.append((bits,mode))
d=Device()
s=Sync(d,clock=lambda:now[0])
s.update(tr,lrc)
s.update(replace(tr,position=4000),lrc)
s.update(replace(tr,position=9000),lrc)
assert len(d.frames)==3 and len({x[0] for x in d.frames})==3
assert all(len(x[0])==11200 for x in d.frames)
print('P6.3.4: frozen SMTC clock, pause/resume, seek, track switch, bilingual alignment, YRC, fallback matching, changed 1-bit frames OK')
