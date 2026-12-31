"""Regression for frequent '歌词版本有差异，等待可靠匹配' using synthetic data."""
import sys
from pathlib import Path
from dataclasses import replace
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from media import Track
from lrc import parse
from netease import fetch_lrclib, fetch, choose_version, Lookup, automatic_fetch
import netease
tr=Track('cloudmusic','Example','Artist',0,True,'Original album',180000)
a='[00:10]Synthetic example starts\n[00:20]A different line appears\n[00:35]Original sample continues'
b='[00:11]Synthetic example\n[00:12]starts\n[00:21]A different line appears\n[00:36]Original sample continues'
c='[00:07]Unrelated example text\n[00:35]A second line'
def row(text,duration=180,album='Compilation',artist='Artist',title='Example'):
    return {'trackName':title,'artistName':artist,'albumName':album,'duration':duration,'syncedLyrics':text}
# Missing duration and differing uploads: auto-select compatible lyrics.
r=fetch_lrclib(replace(tr,duration=None),lambda p:[row(a),row(b),row(c)])
assert r.lrc and r.approximate and '近似版本' in r.message
assert r.lrc.lines==parse(b).lines, r
# Album or substantial duration evidence trumps superficial completeness.
r=fetch_lrclib(tr,lambda p:[row(b),row(a,album='Original album')])
assert r.lrc.lines==parse(a).lines and not r.approximate
r=fetch_lrclib(tr,lambda p:[row(b,184),row(a,180)])
assert r.lrc.lines==parse(a).lines and not r.approximate
# Incompatible metadata is still rejected.
assert not fetch_lrclib(tr,lambda p:[row(a,artist='Other'),row(a,220),row(a,title='Example (Live)')]).lrc
assert not fetch_lrclib(tr,lambda p:[row('[00:01]one line')]).lrc
# Cross-provider: verified backup replaces approximate primary, but failed
# backup doesn't strand a compatible song.
primary=Lookup(parse(a),'网易云 · 近似版本',True)
verified=Lookup(parse(b),'LRCLIB · 自动补查')
netease.fetch=lambda t:primary;netease.fetch_lrclib=lambda t:verified
assert automatic_fetch(tr,True)==verified
assert automatic_fetch(tr,False)==primary
netease.fetch_lrclib=lambda t:Lookup(None,'missing')
assert automatic_fetch(tr,True)==primary
netease.fetch_lrclib=lambda t:Lookup(parse(c),'LRCLIB · 近似版本',True)
assert automatic_fetch(tr,True)==primary
print('P6.3.6: conflicting uploads auto selected, line segmentation tolerance, metadata boundaries, album/duration prioritization, cross-provider fallback OK')
