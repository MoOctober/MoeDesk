"""Opt-in local cache of user-authorized lyric text, never audio.
Exact metadata keys, bounded SQLite, no credentials; no network access here."""
from pathlib import Path
from hashlib import sha256
from dataclasses import asdict
import sqlite3, json, time
from contextlib import contextmanager
from lrc import Lrc
from netease import Lookup
from prefs import ROOT
LIMIT = 256
MAX_BYTES = 262144
class LyricCache:
    def __init__(self, path=None):
        self.path = Path(path or ROOT/'lyric-cache.sqlite3')
        self.memo = {}
    @staticmethod
    def key(track):
        if not track.title or not track.artist:
            return None
        # Require stable provider ID or known album+duration, avoid cross-edition hits.
        if not track.netease_id and (not track.album or not track.duration):
            return None
        args = [track.source, track.title, track.artist, track.album, track.netease_id, track.duration]
        return sha256(json.dumps(args, ensure_ascii=False).encode()).hexdigest()
    @contextmanager
    def db(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        con = sqlite3.connect(self.path, timeout=2)
        try:
            with con:
                con.execute('PRAGMA max_page_count=20000')
                con.execute('CREATE TABLE IF NOT EXISTS lyrics (key TEXT PRIMARY KEY, body TEXT NOT NULL, used INTEGER NOT NULL)')
                yield con
        finally:
            con.close()
    def read(self, track):
        key = self.key(track)
        if not key:
            return None
        if key in self.memo:
            return self.memo[key]
        res = None
        try:
            with self.db() as con:
                row = con.execute('SELECT body FROM lyrics WHERE key=?', (key,)).fetchone()
                if row and isinstance(row[0], str) and len(row[0].encode()) <= MAX_BYTES:
                    d = json.loads(row[0])
                    t = d['times']
                    l = d['lines']
                    tr = d['translations']
                    if not isinstance(t, list) or not isinstance(l, list) or not isinstance(tr, list):
                        raise ValueError()
                    album = d.get('album', '')
                    duration = d.get('duration')
                    if not all(isinstance(x, str) for x in [album, d['title'], d['artist']]):
                        raise ValueError()
                    if duration is not None and (type(duration) is not int or not 0<duration <= 86400000):
                        raise ValueError()
                    if len(t) == len(l)>0 and len(t) <= 10000 and (not tr or len(tr) == len(t)) and all(type(x) is int and 0 <= x <= 86400000 for x in t) and t == sorted(t) and all(isinstance(x, str) for x in l+tr):
                        res = Lookup(Lrc(d['title'], d['artist'], tuple(t), tuple(l), tuple(tr), album, duration), '本地歌词缓存 · 精确匹配')
                        con.execute('UPDATE lyrics SET used=? WHERE key=?', (int(time.time()), key))
        except (OSError, ValueError, TypeError, KeyError, sqlite3.Error):
            pass
        if len(self.memo) >= 64:
            self.memo.pop(next(iter(self.memo)))
        self.memo[key] = res
        return res
    def save(self, track, result, refresh=False):
        key = self.key(track)
        if not key or not result.lrc or result.approximate or (not refresh and self.memo.get(key)):
            return
        try:
            body = json.dumps(asdict(result.lrc), ensure_ascii=False, separators=(',', ':'))
            if len(body.encode())>MAX_BYTES:
                return
            with self.db() as con:
                con.execute('INSERT OR REPLACE INTO lyrics VALUES(?,?,?)', (key, body, int(time.time())))
                con.execute('DELETE FROM lyrics WHERE key IN (SELECT key FROM lyrics ORDER BY used DESC,key LIMIT -1 OFFSET ?)', (LIMIT,))
            self.memo[key] = Lookup(result.lrc, '本地歌词缓存 · 精确匹配')
            if len(self.memo)>64:
                self.memo.pop(next(iter(self.memo)))
        except (OSError, ValueError, sqlite3.Error):
            pass
    def clear(self):
        self.memo.clear()
        # Remove only our cache; use SQLite transaction to coexist with other readers.
        try:
            if not self.path.exists():
                return True
            with self.db() as con:
                con.execute('DELETE FROM lyrics')
            return True
        except (OSError, sqlite3.Error):
            return False
