"""Optional direct, anonymous NetEase lyric lookup, inspired by desk-beam.
No media account cookies or passwords are used. Results stay in memory.
"""
from __future__ import annotations
from dataclasses import dataclass
from urllib import request, parse, error
from collections import OrderedDict
from lrc import Lrc, parse as parse_lrc, norm, with_translation
import json, re, threading, time

HOST = 'https://music.163.com'
TRACK_ID = re.compile(r'[1-9][0-9]{0,18}\Z')
class NoRedirect(request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None

def query(path, params):
    assert path in ('/api/search/get', '/api/song/lyric')
    url = HOST+path+'?'+parse.urlencode(params)
    req = request.Request(url, headers={'User-Agent':'MoeDesk-MusicBridge/0.9.0', 'Accept':'application/json'})
    with request.build_opener(NoRedirect()).open(req, timeout=5) as response:
        raw = response.read(1048577)
    if len(raw)>1048576:
        raise ValueError('response too large')
    result = json.loads(raw)
    if not isinstance(result, dict) or result.get('code') != 200:
        raise ValueError('lookup unavailable')
    return result

def track_id(genres):
    for value in genres or ():
        value = str(value)
        prefix = 'BetterLyrics.NetEaseCloudMusicTrackID:'
        if value.startswith(prefix):
            candidate = value[len(prefix):].strip()
            if TRACK_ID.fullmatch(candidate):
                return candidate
    return ''

def same_artist(value, artists):
    target = norm(value)
    names = [norm(x.get('name', '')) for x in artists if isinstance(x, dict) and isinstance(x.get('name'), str)]
    if len(artists) == 1 and isinstance(artists[0], dict):
        aliases = []
        for k in ('alias', 'aliases', 'trans', 'transNames'):
            field = artists[0].get(k) or []
            aliases.extend([field] if isinstance(field, str) else field if isinstance(field, list) else [])
        if target and any(isinstance(v, str) and norm(v) == target for v in aliases):
            return True
    names = [x for x in names if x]
    if not target or not names:
        return False
    if target == ''.join(names):
        return True
    parts = [norm(s) for s in re.split(r'\s*(?:/|、|;|，|,| feat\. | & )\s*', value, flags=re.I) if norm(s)]
    return len(parts) == len(names) and sorted(parts) == sorted(names)

def artist_parts(value):
    return {norm(x) for x in re.split(r'\s*(?:/|、|;|，|,| feat\.? | ft\.? | & )\s*', value, flags=re.I) if norm(x)}

def partial_artist(value, artists):
    """Accept a complete shared artist token, not a substring of a name."""
    names = set()
    for a in artists:
        if isinstance(a, dict) and isinstance(a.get('name'), str):
            names.update(artist_parts(a['name']))
    target = artist_parts(value)
    return bool(target and names and (target <= names or names <= target))

def candidates_for(track, songs, partial=False):
    """Score only matching title and artists; duration/album distinguish releases."""
    candidates = {}
    for row in songs:
        if not isinstance(row, dict) or not isinstance(row.get('name'), str):
            continue
        titles = [row['name']]
        for k in ('alias', 'alia', 'transNames', 'tns'):
            v = row.get(k) or []
            titles.extend([v] if isinstance(v, str) else [x for x in v if isinstance(x, str)] if isinstance(v, list) else [])
        if not any(norm(title) == norm(track.title) for title in titles):
            continue
        artists = row.get('artists') or row.get('ar') or []
        if not isinstance(artists, list) or not (same_artist(track.artist, artists) or partial and partial_artist(track.artist, artists)):
            continue
        sid = str(row.get('id', ''))
        if not TRACK_ID.fullmatch(sid):
            continue
        duration = row.get('duration', row.get('dt'))
        album = row.get('album') or row.get('al') or {}
        album_name = album.get('name', '') if isinstance(album, dict) else ''
        album_match = bool(track.album and isinstance(album_name, str) and norm(track.album) == norm(album_name))
        diff = None
        if track.duration and isinstance(duration, (int, float)) and not isinstance(duration, bool) and duration>0:
            diff = abs(track.duration-duration)
            if diff>max(8000, track.duration*.04):
                continue
        candidates[sid] = (album_match, diff)
    return candidates

def rank_candidates(candidates):
    return sorted(candidates, key=lambda sid:(not candidates[sid][0], candidates[sid][1] is None, candidates[sid][1] or 0))

def match_song(track, songs):
    """Return a unique strong metadata match; equivalent releases are handled by fetch()."""
    candidates = candidates_for(track, songs)
    if not candidates:
        return None
    if len(candidates) == 1:
        return next(iter(candidates))
    albums = [sid for sid, (hit, _) in candidates.items() if hit]
    if albums:
        candidates = {sid:candidates[sid] for sid in albums}
    if len(candidates) == 1:
        return next(iter(candidates))
    if all(diff is not None for _, diff in candidates.values()):
        ordered = rank_candidates(candidates)
        if candidates[ordered[1]][1]-candidates[ordered[0]][1] >= 1500:
            return ordered[0]
    return None

def parse_song_link(value):
    value = value.strip()
    if TRACK_ID.fullmatch(value):
        return value
    # Accept copied song links embedded in share text; never follow a URL or send its extra parameters.
    for url in re.findall(r'https?://[^\s<>"]+', value):
        try:
            u = parse.urlsplit(url)
            if u.hostname not in ('music.163.com', 'y.music.163.com') or u.username or u.password:
                continue
            target = parse.urlsplit(u.fragment) if u.fragment.startswith('/song') else u
            if target.path.rstrip('/') not in ('/song', '/m/song'):
                continue
            sid = parse.parse_qs(target.query).get('id', [''])[0]
            if TRACK_ID.fullmatch(sid):
                return sid
        except ValueError:
            pass
    raise ValueError('请粘贴网易云歌曲链接（含 song?id=数字）或歌曲 ID。暂不支持短链接。')

@dataclass(frozen=True)
class Lookup:
    lrc:Lrc|None
    message:str
    approximate:bool = False

def parse_yrc(text):
    if not isinstance(text, str) or len(text)>500000:
        return None
    rows = []
    for row in text.splitlines():
        m = re.match(r'\[(\d{1,9}),(\d{1,9})\](.*)', row)
        if not m:
            continue
        ms = int(m[1])
        line = re.sub(r'\(\d+,\d+,\d+\)', '', m[3]).strip()
        if not line:
            continue
        rows.append(f'[{ms//60000:02d}:{ms//1000%60:02d}.{ms%1000:03d}]{line}')
    try:
        return parse_lrc('\n'.join(rows))
    except ValueError:
        return None

def lyric_for(sid, get):
    data = get('/api/song/lyric', {'id':sid, 'lv':-1, 'kv':-1, 'tv':-1, 'yv':-1, 'ytv':-1})
    if data.get('nolyric') or data.get('uncollected'):
        return None
    text = (data.get('lrc') or {}).get('lyric', '')
    original = None
    if isinstance(text, str) and text.strip():
        try:
            original = parse_lrc(text)
        except ValueError:
            pass
    if original is None or sum(bool(x.strip()) for x in original.lines)<2:
        word = parse_yrc((data.get('yrc') or {}).get('lyric', ''))
        if word and len(word.times) >= 2:
            original = word
    if not original:
        return None
    for k in ('tlyric', 'ytlrc', 'ytlyric'):
        translated = (data.get(k) or {}).get('lyric', '')
        if not isinstance(translated, str) or not translated.strip():
            continue
        try:
            translation = parse_lrc(translated)
        except ValueError:
            translation = parse_yrc(translated)
            if not translation:
                continue
        original = with_translation(original, translation)
        if all(a or not b for a, b in zip(original.translations, original.lines)):
            break
    # Singular timestamp often means an instrumental notice or incomplete result.
    if len([t for t, line in zip(original.times, original.lines) if line.strip()])<2:
        return None
    return original

def equivalent(a, b):
    # Ignore punctuation and blank time stamps, but verify both actual words and timing.
    def meaningful(lrc):
        return [(t, norm(line)) for t, line in zip(lrc.times, lrc.lines) if norm(line)]
    x, y = meaningful(a), meaningful(b)
    return bool(x) and len(x) == len(y) and all(a[1] == b[1] and abs(a[0]-b[0]) <= 1800 for a, b in zip(x, y))

def meaningful_lines(lrc):
    return [(t, norm(line)) for t, line in zip(lrc.times, lrc.lines) if norm(line)]

def text_shingles(lrc):
    # Ignore differences in punctuation, timestamps, and line segmentation.
    # Bound work on very long uploads.
    content = ''.join(line for _, line in meaningful_lines(lrc))[:12000]
    return {content[i:i+4] for i in range(max(1, len(content)-3))} if content else set()

def choose_version(entries):
    """Entries (album_match, duration_difference_ms, lyric).
    Choose a metadata-compatible recording instead of indefinitely rejecting
    normal differences in lyric timing, line splitting or uploader credits.
    Only callers that already checked title and artist may use this.
    """
    if not entries:
        return None, False
    # Exact album evidence remains primary; near-identical duration scores
    # are treated as ties so a more complete lyric can win.
    best_album = any(x[0] for x in entries)
    pool = [x for x in entries if x[0] == best_album]
    known = [x[1] for x in pool if x[1] is not None]
    if known:
        best = min(known)
        pool = [x for x in pool if x[1] is not None and x[1] <= best+1500]
    if len(pool) == 1:
        entry = pool[0]
        # If several versions existed but album/duration distinguished this
        # candidate, use it normally. Without evidence a sole entry is fine.
        return entry[2], False
    fingerprints = [text_shingles(x[2]) for x in pool]
    counts = [len(meaningful_lines(x[2])) for x in pool]
    def rank(i):
        support = sum(1 for j, b in enumerate(fingerprints) if j != i and b and fingerprints[i] and len(b & fingerprints[i])/max(len(b), len(fingerprints[i])) >= .70)
        lyric = pool[i][2]
        # Prefer a widely corroborated version, then usable translation and
        # completeness. API order is only the final tie breaker.
        return (support, sum(bool(x) for x in lyric.translations), counts[i], -(pool[i][1] or 0), -i)
    i = max(range(len(pool)), key=rank)
    lyric = pool[i][2]
    uncertain = any(not equivalent(lyric, x[2]) for x in pool if x[2] is not lyric)
    return lyric, uncertain

def fetch(track, get=query):
    try:
        sid = track.netease_id
        if TRACK_ID.fullmatch(sid or ''):
            try:
                lyric = lyric_for(sid, get)
            except Exception:
                lyric = None
            if lyric:
                return Lookup(lyric, '网易云 · ID直查')
        if not track.title or not track.artist:
            return Lookup(None, '缺少歌名或歌手，无法查询')
        # Search more editions than in P6.3.2. If combined search misses, try title alone.
        songs = []
        for q in (f'{track.title[:160]} {track.artist[:160]}', track.title[:160]):
            data = get('/api/search/get', {'s':q, 'type':1, 'limit':30})
            rows = data.get('result', {}).get('songs') or []
            if isinstance(rows, list):
                songs.extend(rows)
            candidates = candidates_for(track, songs)
            if candidates:
                break
        partial = False
        if not candidates:
            candidates = candidates_for(track, songs, partial=True)
            partial = bool(candidates)
        if not candidates:
            return Lookup(None, '网易云未找到匹配歌曲')
        best = match_song(track, songs) if not partial else (next(iter(candidates)) if len(candidates) == 1 else None)
        ranked = rank_candidates(candidates)
        if best:
            ranked = [best]+[sid for sid in ranked if sid != best]
        # A metadata winner may be a no-lyric compilation entry; try matching editions.
        checked = []
        found = []
        errors = 0
        for sid in ranked[:4]:
            try:
                lyric = lyric_for(sid, get)
            except Exception:
                errors += 1
                continue
            checked.append(sid)
            if not lyric:
                continue
            if sid == best:
                return Lookup(lyric, '网易云 · 歌手近似匹配' if partial else '网易云 · 自动歌词', partial)
            found.append((sid, lyric))
        if not found:
            return Lookup(None, '网易云查询暂不可用，稍后重试' if errors else '匹配歌曲暂无同步歌词')
        # Same title and artist with compatible duration: select the best
        # available version. In ambiguous cases mark it as approximate, and
        # allow the alternate provider to offer a more reliable match.
        entries = [(*candidates[sid], lyric) for sid, lyric in found]
        lyric, uncertain = choose_version(entries)
        if len(found) == 1:
            album, diff = candidates[found[0][0]]
            uncertain = not album and (diff is None or diff>8000)
        uncertain = uncertain or partial
        return Lookup(lyric, '网易云 · 近似版本' if uncertain else '网易云 · 匹配版本歌词', uncertain)
    except Exception:
        return Lookup(None, '网易云查询暂不可用，稍后重试')

LRCLIB = 'https://lrclib.net'
_lrclib_retry_at = 0.
def lrclib_request(path, params):
    assert path in ('/api/get', '/api/search')
    global _lrclib_retry_at
    if time.monotonic()<_lrclib_retry_at:
        return []
    # Official anonymous API; a single search per uncached track, respecting service rate limits.
    req = request.Request(LRCLIB+path+'?'+parse.urlencode(params), headers={'User-Agent':'MoeDeskBridge/0.9.0', 'Accept':'application/json'})
    try:
        with request.build_opener(NoRedirect()).open(req, timeout=5) as response:
            raw = response.read(1048577)
        if len(raw)>1048576:
            raise ValueError('response too large')
        data = json.loads(raw)
        return data if isinstance(data, (dict, list)) else []
    except error.HTTPError as exc:
        if exc.code == 429:
            try:
                wait = max(120, min(86400, int(exc.headers.get('Retry-After', '300'))))
            except (ValueError, TypeError):
                wait = 300
            _lrclib_retry_at = time.monotonic()+wait
        return []

def lrclib_query(params):
    return lrclib_request('/api/search', params)

def lrclib_exact(params):
    return lrclib_request('/api/get', params)

def lrclib_candidate(track, row, partial=False):
    if not isinstance(row, dict) or norm(str(row.get('trackName', ''))) != norm(track.title):
        return None
    artist = str(row.get('artistName', ''))
    same = norm(artist) == norm(track.artist)
    if not same and not (partial and partial_artist(track.artist, [{'name':artist}])):
        return None
    text = row.get('syncedLyrics')
    if row.get('instrumental') or not isinstance(text, str) or not text:
        return None
    duration = row.get('duration')
    diff = abs(duration*1000-track.duration) if track.duration and isinstance(duration, (int, float)) and not isinstance(duration, bool) and duration>0 else None
    if diff is not None and diff>max(5000, track.duration*.03):
        return None
    album = bool(track.album and norm(str(row.get('albumName', ''))) == norm(track.album))
    try:
        lyric = parse_lrc(text)
    except ValueError:
        return None
    if len(meaningful_lines(lyric))<2:
        return None
    return album, diff, lyric

def fetch_lrclib(track, get=lrclib_query, exact_get=None):
    if not track.title or not track.artist:
        return Lookup(None, '未找到同步歌词')
    params = {'track_name':track.title[:160], 'artist_name':track.artist[:160]}
    # Like Desk-Beam, attempt the provider's track-signature lookup first
    # with both album and duration. Validate the actual returned metadata.
    if exact_get is None and get is lrclib_query:
        exact_get = lrclib_exact
    if exact_get and track.album and track.duration:
        try:
            entry = lrclib_candidate(track, exact_get({**params, 'album_name':track.album[:160], 'duration':round(track.duration/1000)}))
            if entry and entry[0] and entry[1] is not None and entry[1] <= 3000:
                return Lookup(entry[2], 'LRCLIB · 精确匹配')
        except Exception:
            pass
    try:
        rows = get(params)
        if not isinstance(rows, list):
            rows = []
        candidates = [entry for row in rows[:20] if (entry:=lrclib_candidate(track, row))]
        partial = False
        if not candidates:
            candidates = [entry for row in rows[:20] if (entry:=lrclib_candidate(track, row, True))]
            partial = bool(candidates)
        if not candidates:
            return Lookup(None, '未找到同步歌词（网易云 / LRCLIB）')
        lyric, uncertain = choose_version(candidates)
        uncertain = uncertain or partial
        return Lookup(lyric, 'LRCLIB · 近似版本' if uncertain else 'LRCLIB · 自动补查', uncertain)
    except Exception:
        return Lookup(None, '歌词查询暂不可用，稍后重试')

def automatic_fetch(track, allow_lrclib=False):
    result = fetch(track)
    if not allow_lrclib or (result.lrc and not result.approximate):
        return result
    backup = fetch_lrclib(track)
    if not result.lrc:
        return backup
    if backup.lrc and not backup.approximate:
        if equivalent(result.lrc, backup.lrc) and any(result.lrc.translations):
            return Lookup(result.lrc, '网易云 · 双源核对歌词')
        return backup
    if backup.lrc and any(backup.lrc.translations) and not any(result.lrc.translations):
        return backup
    return result

class OnlineLyrics:
    """Two outstanding requests at most. An old track may not block a new one.
    No queue of skipped titles. Playback polls only request the current song.
    """
    def __init__(self, fetcher=fetch, clock=time.monotonic):
        self.fetcher = fetcher
        self.clock = clock
        self.cache = OrderedDict()
        self.pending = {}
        self.lock = threading.Lock()
        self.last_start = None
    @staticmethod
    def key(track):
        return track.id, track.duration
    def forget(self, track=None):
        with self.lock:
            keys = [self.key(track)] if track else list(self.cache)+list(self.pending)
            for key in keys:
                self.cache.pop(key, None)
                # A running request still occupies a slot, but cannot publish.
                if key in self.pending:
                    self.pending[key] = None
    def _run(self, key, track, token):
        try:
            result = self.fetcher(track)
        except Exception:
            result = Lookup(None, '网易云查询暂不可用，稍后重试')
        with self.lock:
            if self.pending.pop(key, None) is not token:
                return
            self.cache[key] = (self.clock(), result)
            self.cache.move_to_end(key)
            while len(self.cache)>64:
                self.cache.popitem(last=False)
    def get(self, track):
        key = self.key(track)
        with self.lock:
            if key in self.cache:
                when, result = self.cache[key]
                lifetime = 43200 if result.lrc else 30 if '暂不可用' in result.message else 120
                if self.clock()-when<lifetime:
                    self.cache.move_to_end(key)
                    return result
                del self.cache[key]
            # Debounce a rapid skip. The normal 300 ms poll is already
            # slower than this window. Playback never waits for the lock on I/O.
            if key not in self.pending and len(self.pending)<2 and (
                    not self.pending or self.last_start is None or self.clock()-self.last_start >= .15):
                token = object()
                self.pending[key] = token
                self.last_start = self.clock()
                task = threading.Thread(target=self._run, args=(key, track, token), daemon=True, name='netease-lyrics')
                try:
                    task.start()
                except RuntimeError:
                    del self.pending[key]
                    return Lookup(None, '网易云查询暂不可用，稍后重试')
            return Lookup(None, '正在查询网易云歌词…')
