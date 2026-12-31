"""Local UTF-8/GB18030 LRC parser and conservative song matching."""
from __future__ import annotations
from dataclasses import dataclass, replace
from pathlib import Path
import bisect, os, re, unicodedata
STAMP = re.compile(r'\[(\d{1,3}):([0-5]\d)(?:[.:](\d{1,3}))?\]')
def norm(value:str)->str:
    return ''.join(ch for ch in unicodedata.normalize('NFKC', value).casefold() if ch.isalnum())
@dataclass(frozen=True)
class Lrc:
    title:str
    artist:str
    times:tuple[int, ...]
    lines:tuple[str, ...]
    translations:tuple[str, ...] = ()
    album:str = ''
    duration:int|None = None
    def index(self, ms):
        return bisect.bisect_right(self.times, ms)-1
    def at(self, ms:int)->tuple[str, str]:
        i = self.index(ms)
        return ('♪' if i<0 else self.lines[i], self.lines[i+1] if i+1<len(self.lines) else '')
    def display_at(self, ms:int)->tuple[str, str]:
        i = self.index(ms)
        line, nextline = self.at(ms)
        # Many bilingual LRCs store both texts at one timestamp. Keep the
        # raw .at() result intact, but give each text its own display region.
        if i >= 0 and '\n' in line:
            first, second = line.split('\n', 1)
            return first, second
        if i >= 0 and i<len(self.translations) and self.translations[i]:
            return line, self.translations[i]
        return line, nextline.partition('\n')[0]

def with_translation(original:Lrc, translation:Lrc)->Lrc:
    """Assign a translation to the closest original, not the earliest in range.
    Preserve existing matches and prefer an omission to a shifted line.
    """
    rows = list(original.translations) if original.translations else ['']*len(original.times)
    indices = [i for i, line in enumerate(original.lines) if line.strip()]
    times = [original.times[i] for i in indices]
    best = {}
    for t, line in zip(translation.times, translation.lines):
        if not line.strip() or not times:
            continue
        k = bisect.bisect_left(times, t)
        choices = [(abs(times[j]-t), indices[j]) for j in (k-1, k) if 0 <= j<len(times)]
        choices.sort()
        delta, i = choices[0]
        if delta>800 or len(choices)>1 and choices[1][0] == delta:
            continue
        if rows[i] or '\n' in original.lines[i] or norm(original.lines[i]) == norm(line):
            continue
        if i not in best or delta<best[i][0]:
            best[i] = (delta, line)
    for i, (_, line) in best.items():
        rows[i] = line
    return replace(original, translations=tuple(rows))

def tagged_length(text):
    m = re.fullmatch(r'(\d{1,3}):([0-5]\d)(?:[.:](\d{1,3}))?', text)
    if not m:
        return None
    n = int(m[1])*60000+int(m[2])*1000+int((m[3] or '').ljust(3, '0'))
    return n or None

def parse(text:str)->Lrc:
    if len(text)>262144:
        raise ValueError('LRC 文件太大')
    if '\n' not in text and '\\n' in text:
        text = text.replace('\\r\\n', '\n').replace('\\n', '\n')
    def tag(key):
        m = re.search(r'\['+key+r':([^\]\r\n]*)\]', text, re.I)
        return m.group(1).strip() if m else ''
    try:
        offset = max(-60_000_000, min(60_000_000, int(tag('offset') or 0)))
    except ValueError:
        offset = 0
    rows = []
    for line in text.splitlines():
        stamps = list(STAMP.finditer(line))
        if not stamps:
            continue
        content = line[stamps[-1].end():].strip()[:240]
        for m in stamps:
            ms = int(m[1])*60000+int(m[2])*1000+int((m[3] or '').ljust(3, '0'))+offset
            rows.append((max(0, ms), content))
            if len(rows)>10000:
                raise ValueError('LRC 行数过多')
    if not rows:
        raise ValueError('未发现有效 LRC 时间戳')
    rows.sort(key=lambda row:row[0])
    merged = {}
    for t, s in rows:
        if t in merged and s and s not in merged[t].split('\n'):
            merged[t] = (merged[t]+'\n'+s).strip()
        elif t not in merged:
            merged[t] = s
    return Lrc(tag('ti'), tag('ar'), tuple(merged), tuple(merged.values()), album=tag('al'), duration=tagged_length(tag('length')))
def load(path)->Lrc:
    p = Path(path)
    with p.open('rb') as f:
        data = f.read(524289)
    if len(data)>524288:
        raise ValueError('LRC 文件太大')
    if data.startswith((b'\xff\xfe', b'\xfe\xff')):
        text = data.decode('utf-16')
    else:
        try:
            text = data.decode('utf-8-sig')
        except UnicodeDecodeError:
            text = data.decode('gb18030')
    return parse(text)
@dataclass(frozen=True)
class Entry:
    path:Path
    lrc:Lrc
class Library:
    def __init__(self):
        self.entries = []
        self.skipped = 0
        self.ambiguous = False
        self.paired = 0
    def scan(self, folder, strict=False):
        entries = []
        skipped = 0
        seen = 0
        total_rows = 0
        def failed(err):
            if strict:
                raise err
        for root, dirs, files in os.walk(folder, followlinks=False, onerror=failed):
            dirs[:] = sorted(d for d in dirs if not d.startswith('.'))
            for name in sorted(files):
                if not name.lower().endswith('.lrc'):
                    continue
                seen += 1
                if seen>3000:
                    raise ValueError('歌词目录超过 3000 首，请选择更小目录')
                p = Path(root, name)
                if p.is_symlink():
                    continue
                try:
                    parsed = load(p)
                except (OSError, ValueError):
                    skipped += 1
                    continue
                total_rows += len(parsed.lines)
                if total_rows>200000:
                    raise ValueError('歌词行数超过 20 万，请选择较小目录')
                entries.append(Entry(p, parsed))
        bases = {}
        sidecars = {}
        for entry in entries:
            p = entry.path
            m = re.fullmatch(r'(.+)\.(zh|zh-cn|zh-hans|trans|translation)', p.stem, re.I)
            group = sidecars if m else bases
            group.setdefault((p.parent, (m[1] if m else p.stem).casefold()), []).append(entry)
        catalog = []
        paired = 0
        for key, group in bases.items():
            for entry in group:
                original = entry.lrc
                for candidate in (sidecars.get(key, []) if len(group) == 1 else []):
                    tr = candidate.lrc
                    if any(a and b and norm(a) != norm(b) for a, b in
                           [(original.title, tr.title), (original.artist, tr.artist), (original.album, tr.album)]):
                        continue
                    if original.duration and tr.duration and abs(original.duration-tr.duration)>2000:
                        continue
                    original = with_translation(original, tr)
                if any(original.translations):
                    paired += 1
                catalog.append(Entry(entry.path, original))
        self.entries = catalog
        self.skipped = skipped
        self.paired = paired
        self.ambiguous = False
    def match(self, title, artist, album='', duration=None)->Entry|None:
        self.ambiguous = False
        t, a = norm(title), norm(artist)
        if not t:
            return None
        scores = []
        for e in self.entries:
            et, ea, stem = norm(e.lrc.title), norm(e.lrc.artist), norm(e.path.stem)
            if et and et != t:
                continue
            if a and ea and a != ea:
                continue
            if et == t:
                score = 4 if a and ea == a else 2
            elif a and stem in (a+t, t+a):
                score = 3
            elif stem == t:
                score = 1
            else:
                continue
            album_hit = bool(album and e.lrc.album and norm(album) == norm(e.lrc.album))
            diff = abs(duration-e.lrc.duration) if duration and e.lrc.duration else None
            if diff is not None and diff>max(5000, duration*.03):
                continue
            # Filename can distinguish two identically tagged tracks.
            artist_hit = bool(a and (ea == a or stem in (a+t, t+a)))
            scores.append(((artist_hit, album_hit, score), diff, e))
        if not scores:
            return None
        top = max(score for score, _, _ in scores)
        matches = [(diff, e) for score, diff, e in scores if score == top]
        if len(matches) == 1:
            return matches[0][1]
        # No assumption about length from the last timed line. A tie stays
        # unresolved unless a length tag provides decisive evidence.
        known = sorted((diff, i) for i, (diff, _) in enumerate(matches) if diff is not None)
        if known and known[0][0] <= 1500 and (len(known) == 1 or known[1][0]-known[0][0] >= 1500):
            return matches[known[0][1]][1]
        self.ambiguous = True
        return None
