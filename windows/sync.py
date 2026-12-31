"""Pure synchronization engine. Network happens off the UI thread."""
from __future__ import annotations
import time
from render import compose
from protocol import DeviceError
from media import valid_ms
class Sync:
    def __init__(self, device, clock=time.monotonic, renderer=compose, auto_page=False):
        self.device = device
        self.clock = clock
        self.render = renderer
        self.last = None
        self.last_sent = -100.
        self.retry = 0.
        self.owned = False
        self.last_preview = None
        self.rendered_key = None
        self.status = '等待播放器'
        self.page_pending = auto_page
        self.auth_error = False
        self.blocked = False
    def update(self, track, lrc, offset=0, missing='等待匹配的 LRC'):
        now = self.clock()
        if now<self.retry:
            return
        if track is None:
            if self.owned:
                self.stop()
            self.status = '设备就绪 · 等待播放器'
            return
        pos = valid_ms(track.position)
        if lrc is not None and pos is not None:
            line, nextline = lrc.display_at(pos+offset)
            if line == '♪':
                line = '...'
        else:
            line, nextline = '...', ('播放时间轴异常，等待校准' if lrc is not None and track.position is not None else '播放器未提供播放进度' if lrc is not None else missing)
        mode = 'playing' if track.playing else 'paused'
        key = (track.id, track.title, track.artist, line, nextline, mode)
        if key == self.last and now-self.last_sent<5:
            return
        if key != self.rendered_key or self.last_preview is None:
            self.bits, self.last_preview = self.render(track.title, track.artist, line, nextline)
            self.rendered_key = key
        try:
            self.device.send(self.bits, mode)
            self.last = key
            self.last_sent = self.clock()
            self.owned = True
            self.blocked = False
            self.status = '同步中' if track.playing else '已暂停'
            if hasattr(self.device, 'transport'):
                self.status += ' · '+self.device.transport.upper()
            # Only open the display after the first accepted frame. No forced
            # source selection or repeated page stealing during normal playback.
            if self.page_pending:
                try:
                    self.device.page()
                    self.page_pending = False
                except Exception:
                    self.status = '歌词已发送 · 自动切页待重试'
        except Exception as e:
            self.auth_error = isinstance(e, DeviceError) and e.status == 401
            self.blocked = isinstance(e, DeviceError) and e.status == 409
            self.status = str(e) or '连接失败'
            self.retry = self.clock()+2
    def stop(self):
        try:
            if self.owned:
                self.device.clear()
        except Exception:
            pass
        self.owned = False
        self.last = None
        self.last_preview = None
        self.rendered_key = None
        self.blocked = False
        self.status = '已停止'
