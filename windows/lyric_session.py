"""Ephemeral playback controls. No titles, paths or lyric text in tray diagnostics."""
from __future__ import annotations
from pathlib import Path
import queue, threading, time, uuid
from lrc import Library
from media import valid_ms

ACTIONS = ('earlier', 'later', 'reset', 'retry')

def stamp(ms):
    if ms is None:
        return '—'
    seconds = ms//1000
    return f'{seconds//60:02}:{seconds%60:02}'

def display(snapshot):
    if not snapshot:
        return '等待播放器或设备连接'
    elapsed = stamp(snapshot['position'])+' / '+stamp(snapshot['duration'])
    phase = '暂停' if not snapshot['playing'] else '播放'
    clock = '估算进度' if snapshot['estimated'] else '播放器进度'
    line = f"{phase}　{elapsed}　{clock}　偏移 {snapshot['offset']:+d} ms"
    if snapshot['total']:
        line += f"\n{snapshot['source']}　{snapshot['index']} / {snapshot['total']} 行　{snapshot['text_mode']}"
    else:
        line += '\n'+snapshot['source']
    if snapshot['note']:
        line += '\n'+snapshot['note']
    return line

class IndexJob:
    """One local scan. The playback thread alone can publish the new index."""
    def __init__(self, folder):
        self.result = queue.Queue(maxsize=1)
        def scan():
            try:
                lib = Library()
                if folder and not Path(folder).is_dir():
                    raise OSError()
                if folder:
                    lib.scan(folder, strict=True)
                self.result.put((lib, ''))
            except (OSError, ValueError, UnicodeError):
                self.result.put((None, '歌词目录读取失败，保留原索引'))
        threading.Thread(target=scan, name='moedesk-local-index', daemon=True).start()

class SongSession:
    def __init__(self):
        self.key = None
        self.token = ''
        self.delta = 0
        self.note = ''
        self.retry = False
        self.command = None
        self.suppress_cache = False
        self.started_retry = None
        self.invalidate = False
        self.last_lrc = None
        self.remote_hit = None
        self.bilingual = False
    def accept(self, value):
        if not isinstance(value, tuple) or len(value) != 2:
            return
        token, action = value
        if token and token == self.token and action in ACTIONS:
            self.command = (token, action)
    def observe(self, track, base):
        # A late album/ID adds evidence. An explicit change is a new edition.
        key = (track.source, track.title, track.artist)
        changed = key != self.key
        if not changed:
            changed = any(a and b and a != b for a, b in (
                (self.album, track.album), (self.sid, track.netease_id))) or bool(
                    self.duration and track.duration and abs(self.duration-track.duration)>1500)
        if changed:
            self.__init__()
            self.token = uuid.uuid4().hex
            self.key = key
        self.album, self.sid, self.duration = track.album, track.netease_id, track.duration
        if not self.command:
            return False
        token, action = self.command
        self.command = None
        if token != self.token:
            return False
        if action == 'retry':
            now = time.monotonic()
            if self.started_retry is not None and now-self.started_retry<5:
                return False
            self.started_retry = now
            self.retry = self.invalidate = True
            self.note = '正在刷新本地索引'
            return True
        if action == 'reset':
            self.delta = 0
        else:
            target = base+self.delta+(500 if action == 'earlier' else -500)
            self.delta = max(-60000, min(60000, target))-base
        return False
    def summary(self, track, lyric, source, offset, engine, scanning=False):
        ms = valid_ms(track.position)
        index = 0
        total = 0
        mode = ''
        if lyric:
            if lyric is not self.last_lrc:
                self.last_lrc = lyric
                self.bilingual = any(lyric.translations) or any('\n' in x for x in lyric.lines)
            total = len(lyric.times)
            index = lyric.index(ms+offset)+1 if ms is not None else 0
            if not index:
                mode = '等待首行'
            elif '\n' in lyric.lines[index-1]:
                mode = '同刻双行'
            elif index <= len(lyric.translations) and lyric.translations[index-1]:
                mode = '原文和译文'
            elif self.bilingual:
                mode = '本行无译文'
            else:
                mode = '未附译文'
        note = '正在读取本地歌词目录' if scanning else self.note
        if self.started_retry is not None and time.monotonic()-self.started_retry<5 and not note:
            note = '已请求重新匹配'
        if engine.blocked:
            note = '其他来源正在同步，等待释放'
        elif engine.auth_error:
            note = '口令错误，已停止同步'
        elif not engine.owned or engine.retry>engine.clock():
            note = '等待设备接收'
        elif not note and track.estimated:
            note = '播放器未持续更新进度，可临时调整本曲偏移'
        return dict(token=self.token, source=source, playing=track.playing, estimated=track.estimated,
                    position=ms, duration=valid_ms(track.duration), offset=offset, index=index, total=total,
                    text_mode=mode, note=note)
