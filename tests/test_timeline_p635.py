"""Regressions for the user-reported 224041360:26 invalid clock.
All lyrics and media metadata are synthetic."""
import sys
from pathlib import Path
from datetime import datetime,timedelta,timezone
from dataclasses import replace
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from media import position_ms, TimelineClock, Track, MAX_MEDIA_MS
from sync import Sync
from lrc import parse
now=datetime(2026,12,23,6,tzinfo=timezone.utc)
sentinel=datetime(1601,1,1,tzinfo=timezone.utc)
zero=timedelta(0)
known=timedelta(seconds=240)
# The exact failure class: timestamp zero and missing duration.
assert position_ms(zero,sentinel,True,1,None,now)==0
assert position_ms(zero,sentinel,True,1,zero,now)==0
assert position_ms(timedelta(seconds=18),sentinel,True,1,known,now)==18000
# Both valid timestamps and plausible recent snapshots still extrapolate.
assert position_ms(timedelta(seconds=10),now-timedelta(seconds=4),True,1,known,now)==14000
assert position_ms(zero,now-timedelta(seconds=30),True,1,None,now)==30000
# No invalid time anchored to end when duration is known.
assert position_ms(zero,now-timedelta(hours=12),True,1,known,now)==0
assert position_ms(zero,now+timedelta(seconds=5),True,1,None,now)==0
assert position_ms(timedelta(days=1000),now,True,1,None,now) is None
assert position_ms(timedelta(seconds=300),now,True,1,known,now) is None
t=[0.]
clock=TimelineClock(lambda:t[0])
key=('song',)
huge=224041360*60000+26000
assert clock.update(key,0,huge,True,None)[0]==0
t[0]=4
assert clock.update(key,0,huge,True,None)[0]==4000
t[0]=8
assert clock.update(key,0,huge,True,None)[0]==8000
assert clock.update(key,0,huge,False,None)[0]==8000
t[0]=20
assert clock.update(key,0,huge,False,None)[0]==8000
assert clock.update(key,0,huge,True,None)[0]==8000
t[0]=21
assert clock.update(key,20000,huge,True,None)[0]==20000
t[0]=22
assert clock.update(key,0,huge,True,None)[0]==0
assert clock.update(('new',),huge,huge,True,None)[0]==0
assert clock.update(('known',),0,huge,True,240000)[0]==0
# The real sync engine consumes the corrected clock and sends changing 1-bit frames.
class D:
    def __init__(self):self.frames=[]
    def send(self,bits,mode):self.frames.append(bits)
d=D();s=Sync(d,clock=lambda:t[0])
lrc=parse('[00:00]First synthetic line\n[00:04]Second synthetic line\n[00:08]Third synthetic line\n[03:50]')
tr=Track('cloudmusic','Synthetic song','Artist',0,True)
clock.reset()
for seconds in (0,4,8):
    t[0]=seconds
    pos=clock.update(tr.id,0,position_ms(zero,sentinel,True,1,None,now),True,None)[0]
    s.update(replace(tr,position=pos),lrc)
assert len(d.frames)==3 and len(set(d.frames))==3
assert all(len(frame)==11200 for frame in d.frames)
# Defense-in-depth for a caller accidentally passing a corrupted absolute position.
calls=[]
s=Sync(d,clock=lambda:t[0],renderer=lambda *args:(calls.append(args) or (b'x',None)))
s.update(replace(tr,position=huge),lrc)
assert calls[-1][3]=='播放时间轴异常，等待校准'
print('P6.3.5: 1601 FILETIME sentinel, missing duration, future/stale clocks, bounds, pause/seek, three real frame changes, downstream guard OK')
