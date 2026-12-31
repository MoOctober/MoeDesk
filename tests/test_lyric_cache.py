from pathlib import Path
from tempfile import TemporaryDirectory
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from lyric_cache import LyricCache
from media import Track
from lrc import parse
from netease import Lookup
with TemporaryDirectory() as d:
    path=Path(d)/'cache.db'
    t=Track('test','原创演示','MoeDesk',0,True,'demo',24000)
    lyric=parse('[ti:原创演示]\n[ar:MoeDesk]\n[00:00]早安桌面\n[00:04]今日加油')
    c=LyricCache(path);assert c.read(t) is None
    c.save(t,Lookup(lyric,'approx',True));assert c.read(t) is None
    c.save(t,Lookup(lyric,'exact'));assert c.read(t).lrc==lyric
    c=LyricCache(path);assert c.read(t).lrc==lyric
    assert c.read(Track('test','原创演示','MoeDesk',0,True,'different',24000)) is None
    assert c.clear() and LyricCache(path).read(t) is None
print('P8.6 opt-in local lyric cache: exact match, no approximate entry, restart, edition isolation, clear passed')
