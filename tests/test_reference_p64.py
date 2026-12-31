"""Desk-Beam-style metadata and raw snapshots, using synthetic inputs only."""
import sys,asyncio,types
from datetime import timedelta
from pathlib import Path
from dataclasses import replace
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from media import Track,WindowsMedia,timespan_ms,duration_ms,TimelineClock
from netease import fetch,fetch_lrclib
from lrc import parse
lrc='[00:02]Synthetic example one\n[00:06]Synthetic example two'
assert timespan_ms(timedelta(seconds=8))==8000
assert timespan_ms(80000000)==8000
assert timespan_ms(types.SimpleNamespace(duration=80000000))==8000
assert timespan_ms(-1) is None
assert timespan_ms(10**16) is None
assert duration_ms(1800000000)==180000
# Exercise actual async polling path with WinRT stubs: never read broken timestamp.
class Status:
    PLAYING=1;PAUSED=2
class Timeline:
    end_time=1800000000
    position=30000000
    @property
    def last_updated_time(self):raise AssertionError('do not access absolute timestamp')
class Session:
    source_app_user_model_id='cloudmusic'
    def __init__(self):self.t=Timeline()
    def get_playback_info(self):return types.SimpleNamespace(playback_status=1,playback_rate=1)
    def get_timeline_properties(self):return self.t
    async def try_get_media_properties_async(self):
        return types.SimpleNamespace(title='Example',artist='Artist',album_title='Album',genres=['BetterLyrics.NetEaseCloudMusicTrackID:123'])
session=Session()
manager=types.SimpleNamespace(get_current_session=lambda:session,get_sessions=lambda:[session])
class Manager:
    @staticmethod
    async def request_async():return manager
module=types.ModuleType('winrt.windows.media.control')
module.GlobalSystemMediaTransportControlsSessionManager=Manager
module.GlobalSystemMediaTransportControlsSessionPlaybackStatus=Status
sys.modules['winrt.windows.media.control']=module
clock=[0.]
m=WindowsMedia();m.timeline=TimelineClock(lambda:clock[0])
t=m.poll();assert t.position==3000 and t.duration==180000 and t.netease_id=='123'
clock[0]=4
assert m.poll().position==7000
session.t.position=400000000
clock[0]=5
assert m.poll().position==40000
m.close()
tr=replace(t,netease_id='')
def row(artist='Artist',album='Album',duration=180):
    return {'trackName':'Example','artistName':artist,'albumName':album,'duration':duration,'syncedLyrics':lrc}
calls=[]
def exact(params):calls.append(('exact',params));return row()
def search(params):calls.append(('search',params));return [row()]
r=fetch_lrclib(tr,search,exact)
assert r.lrc and '精确' in r.message and calls==[('exact',{'track_name':'Example','artist_name':'Artist','album_name':'Album','duration':180})]
calls.clear()
r=fetch_lrclib(tr,search,lambda p:row(duration=240))
assert r.lrc and calls[0][0]=='search'
calls.clear()
r=fetch_lrclib(replace(tr,album='',duration=None),search,exact)
assert r.lrc and calls[0][0]=='search'
# Full-token artist fallback, not arbitrary substring or unrelated song.
r=fetch_lrclib(tr,lambda p:[row(artist='Artist / Guest')])
assert r.lrc and r.approximate
assert not fetch_lrclib(tr,lambda p:[row(artist='Other Artist')]).lrc
nrows=[{'id':2,'name':'Example','artists':[{'name':'Artist'},{'name':'Guest'}],'duration':180000,'album':{'name':'Album'}}]
requests=[]
def net(path,params):
    requests.append((path,params))
    if path=='/api/search/get':return {'result':{'songs':nrows}}
    if params['id']=='123':raise TimeoutError()
    return {'lrc':{'lyric':lrc}}
r=fetch(replace(tr,netease_id='123'),net)
assert r.lrc and r.approximate
assert requests[0][1]['id']=='123' and requests[-1][1]['id']=='2'
print('P6.4: native ticks, raw media polls, ID failure -> artist fallback, exact LRCLIB get + search, metadata guard OK')
