import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from media import Track
from netease import fetch,parse_song_link,equivalent
from lrc import parse
track=Track('cloudmusic','Dance Monkey','Tones and I',1000,True,'New Pop Hits',209000)
# Synthetic API replies, not a live query or actual lyrics.
rows=[{'id':31,'name':'Dance Monkey','artists':[{'name':'Tones and I'}],'duration':209000,'album':{'name':'Single'}},
      {'id':32,'name':'Dance Monkey','artists':[{'name':'Tones and I'}],'duration':209400,'album':{'name':'Compilation'}},
      {'id':33,'name':'Dance Monkey','artists':[{'name':'Other artist'}],'duration':209000}]
sample='[00:01]原创测试一句\n[00:04]原创测试二句'
def mock(path,params):
    if path=='/api/search/get':return {'code':200,'result':{'songs':rows}}
    assert params['id'] in ('31','32')
    return {'code':200,'lrc':{'lyric':sample}}
assert fetch(track,mock).lrc and '匹配版本' in fetch(track,mock).message
# Same exact metadata but conflicting versions -> show labeled approximation (P6.3.6).
def conflict(path,params):
    if path=='/api/search/get':return {'code':200,'result':{'songs':rows}}
    return {'code':200,'lrc':{'lyric':sample if params['id']=='31' else '[00:02]完全不同的原创示例\n[00:05]另一行'}}
assert fetch(track,conflict).lrc and fetch(track,conflict).approximate
# Exact album exists but has no timed lyrics; next matched release succeeds.
rows[0]['album']['name']='New Pop Hits'
def album_missing(path,params):
    if path=='/api/search/get':return {'code':200,'result':{'songs':rows}}
    return {'code':200,'nolyric':True} if params['id']=='31' else {'code':200,'lrc':{'lyric':sample}}
assert fetch(track,album_missing).lrc
# Combined search misses, title-only retry works.
queries=[]
def title_search(path,params):
    if path=='/api/search/get':
        queries.append(params['s'])
        return {'code':200,'result':{'songs':rows if len(queries)>1 else []}}
    return {'code':200,'lrc':{'lyric':sample}}
assert fetch(track,title_search).lrc and queries==['Dance Monkey Tones and I','Dance Monkey']
assert parse_song_link('分享歌曲 https://music.163.com/#/song?id=12345&userid=6789')=='12345'
assert parse_song_link('https://music.163.com/song?id=12345')=='12345'
assert parse_song_link('12345')=='12345'
for bad in ('https://example.com/song?id=12345','https://music.163.com/user/home?id=12345','https://music.163.com@evil.test/song?id=12345','https://163cn.tv/abc'):
    try:parse_song_link(bad);raise AssertionError(bad)
    except ValueError:pass
print('NetEase editions: Dance Monkey-shaped fixtures, duplicate agreement, labeled conflict fallback, no-lyric fallback, title retry, safe link parsing OK')
