"""Serialize media reads and network traffic on one worker."""
from dataclasses import replace
import queue, threading, time
from lrc import Library, load
from media import Track, WindowsMedia
from protocol import DeviceError
from usb_transport import make_device as Device
from sync import Sync
from lyric_cache import LyricCache
from lyric_session import SongSession, IndexJob
from netease import OnlineLyrics, parse_song_link, automatic_fetch
class Worker(threading.Thread):
    def __init__(self, inbox, outbox, device_factory=None):
        super().__init__(name='moedesk-sync', daemon=False)
        self.heartbeat = time.monotonic()
        self.inbox = inbox
        self.outbox = outbox
        self.media = None
        self.device_factory = device_factory or Device
        self.lib = Library()
        self.folder = ''
        self.imported = None
        self.binding = None
        self.engine = None
        self.track = None
        self.offset = 0
        self.mode = 'auto'
        self.filter = ''
        self.manual_title = 'MoeDesk Music'
        self.manual_artist = ''
        self.manual_play = False
        self.manual_pos = 0
        self.anchor = 0
        self.last_match = None
        self.match = None
        self.last_image = None
        self.active = False
        self.pending = None
        self.next_connect = 0.
        self.connected = False
        self.reported = False
        self.session = SongSession()
        self.index_job = None
        self.index_notice = ''
        self.cache = LyricCache()
        self.cache_enabled = False
        self.online = False
        self.remote = OnlineLyrics()
        self.overrides = {}
    def emit(self, kind, value):
        self.outbox.put((kind, value))
    def current_pos(self):
        return self.manual_pos+int((time.monotonic()-self.anchor)*1000) if self.manual_play else self.manual_pos
    def command(self, op, arg):
        if op == 'start':
            device = self.device_factory(arg['ip'], arg['password'])
            if self.engine:
                self.engine.stop()
            self.engine = Sync(device, auto_page=arg.get('auto_page', False))
            self.mode = arg['mode']
            self.filter = arg['filter']
            self.offset = arg['offset']
            self.pending = arg
            self.next_connect = 0.
            self.connected = False
            self.reported = False
            self.cache_enabled = bool(arg.get('cache_lyrics', False))
            self.online = bool(arg.get('online', False))
            self.lrclib = bool(arg.get('lrclib', False)) and self.online
            self.remote = OnlineLyrics(fetcher=lambda track:automatic_fetch(track, True)) if self.lrclib else OnlineLyrics()
            self.session = SongSession()
            self.index_job = None
            self.index_notice = ''
            if 'folder' in arg:
                self.lib = Library()
                self.folder = ''
                if arg.get('agent_mode') and arg['folder']:
                    self.folder = arg['folder']
                    self.index_job = IndexJob(self.folder)
                elif arg['folder']:
                    try:
                        from pathlib import Path
                        if not Path(arg['folder']).is_dir():
                            raise ValueError('歌词目录不存在')
                        self.command('scan', arg['folder'])
                    except (OSError, ValueError) as e:
                        self.emit('library', str(e)+'，将仅显示歌名。')
            self.track = None
            self.manual_pos = arg['position']
            self.manual_title = arg['title'] or (self.imported.title if self.imported else '') or 'MoeDesk Music'
            self.manual_artist = arg['artist'] or (self.imported.artist if self.imported else '')
            self.manual_play = self.mode == 'manual'
            self.anchor = time.monotonic()
            self.active = True
            self.last_match = None
            self.match = None
            self.last_image = None
            self.emit('active', True)
            self.emit('blocked', False)
            self.emit('status', '正在连接开发板…')
        elif op == 'stop':
            if self.engine:
                self.engine.stop()
            self.active = False
            self.manual_play = False
            self.pending = None
            self.connected = False
            self.emit('active', False)
            self.emit('blocked', False)
            self.emit('status', '已停止同步')
        elif op == 'lyric_action':
            self.session.accept(arg)
        elif op == 'clear_cache':
            self.session.suppress_cache = True
            self.session.remote_hit = None
            if hasattr(self.remote, 'forget'):
                self.remote.forget()
            self.emit('status', '歌词缓存已清空' if self.cache.clear() else '缓存清理失败')
        elif op == 'scan':
            lib = Library()
            lib.scan(arg)
            self.lib = lib
            self.folder = arg
            self.last_match = None
            self.match = None
            self.emit('library', f'已索引 {len(lib.entries)} 首 · 跳过 {lib.skipped} 个文件')
        elif op == 'import':
            self.imported = load(arg)
            self.binding = None
            self.emit('file', (self.imported.title, self.imported.artist, f'已导入 {len(self.imported.lines)} 行；自动模式需绑定'))
        elif op == 'netease_bind':
            key, link = arg
            if not self.online or self.mode != 'auto':
                raise ValueError('请先启用网易云自动查询')
            if not self.track or self.track.id != key:
                raise ValueError('歌曲已切换，请为当前歌曲重新指定链接')
            sid = parse_song_link(link)
            if len(self.overrides) >= 64:
                self.overrides.pop(next(iter(self.overrides)))
            self.overrides[key] = sid
            self.remote = OnlineLyrics(fetcher=lambda track:automatic_fetch(track, True)) if self.lrclib else OnlineLyrics()
            self.emit('status', '已指定当前歌曲 ID，正在查询…')
        elif op == 'bind':
            if not self.track or not self.imported:
                raise ValueError('请先开始同步，播放歌曲并导入 LRC')
            self.binding = self.track.id
            self.emit('status', '已绑定当前歌曲')
        elif op == 'offset':
            self.offset = arg
        elif op == 'pause':
            if self.mode != 'manual' or not self.active:
                raise ValueError('仅手动计时模式可暂停/继续')
            self.manual_pos = self.current_pos()
            self.manual_play = not self.manual_play
            self.anchor = time.monotonic()
            self.emit('manual_play', self.manual_play)
        elif op == 'seek':
            if self.mode != 'manual' or not self.active:
                raise ValueError('仅手动计时模式可跳转')
            self.manual_pos = arg
            self.anchor = time.monotonic()
        elif op in ('page', 'source', 'check', 'set_time'):
            d = self.device_factory(arg['ip'], arg['password'])
            if op == 'page':
                d.page()
                self.emit('status', '设备已切到歌词页')
            elif op == 'set_time':
                d.set_time()
                self.emit('status', '已同步电脑本地时间')
            elif op == 'source':
                d.select()
                self.next_connect = 0.
                self.emit('status', '已选择 Windows 来源并释放旧占用')
            else:
                res = d.status()
                ver = res.get('device', {}).get('version', '未知')
                self.emit('status', f"设备 {ver} · 策略 {res.get('lyrics_policy', '旧版')} · 当前 {res.get('lyrics_source', '未知')}")
    def connect(self):
        if self.connected:
            return True
        now = time.monotonic()
        if now<self.next_connect:
            return False
        self.next_connect = now+5
        try:
            status = self.engine.device.status()
            if not self.reported:
                self.emit('connected', self.pending)
                self.reported = True
            policy = status.get('lyrics_policy', 'auto')
            if policy not in ('auto', 'windows'):
                self.emit('status', '设备锁定到其他来源，需切换 Windows。')
                self.emit('blocked', True)
                return False
            self.connected = True
            self.emit('blocked', False)
            self.emit('status', '设备已连接 · 等待播放器')
            return True
        except DeviceError as e:
            if e.status == 401:
                self.active = False
                self.pending = None
                self.emit('active', False)
                self.emit('status', '管理口令错误，请重新设置')
                self.emit('auth_error', None)
            else:
                self.emit('status', str(e)+' · 5 秒后重试')
        except (OSError, ValueError) as e:
            self.emit('status', '暂未连上设备 · 正在自动重试')
        except Exception:
            self.emit('status', '设备连接异常 · 正在自动重试')
        return False
    def poll(self):
        if not self.connect():
            return
        if self.mode == 'manual':
            tr = Track('manual', self.manual_title, self.manual_artist, self.current_pos(), self.manual_play)
        else:
            if self.media is None:
                self.media = WindowsMedia()
            self.media.prefer_netease = self.online
            tr = self.media.poll(self.filter)
        self.track = tr
        if tr and self.session.observe(tr, self.offset):
            if self.index_job is None:
                self.index_job = IndexJob(self.folder)
        if self.index_job:
            try:
                lib, notice = self.index_job.result.get_nowait()
            except queue.Empty:
                pass
            else:
                self.index_job = None
                if lib is not None:
                    self.lib = lib
                    self.last_match = None
                    self.emit('library', f'已索引 {len(lib.entries)} 首 · 合并 {lib.paired} 份译文')
                self.index_notice = notice
                self.session.note = notice
        if tr and self.index_notice and not self.session.note:
            self.session.note = self.index_notice
        if tr and (tr.id, tr.duration) != self.last_match:
            self.match = self.lib.match(tr.title, tr.artist, tr.album, tr.duration)
            self.last_match = (tr.id, tr.duration)
        local = None
        desc = source = '等待播放器'
        if tr:
            if self.imported and (self.mode == 'manual' or tr.id == self.binding):
                local = self.imported
                desc = source = '手动导入'
            elif self.match:
                local = self.match.lrc
                desc = self.match.path.name
                source = '本地 LRC'
                if not self.index_job:
                    self.session.retry = False
            elif self.mode == 'auto':
                sid = self.overrides.get(tr.id)
                target = replace(tr, netease_id=sid) if sid else tr
                cached = self.cache.read(target) if self.cache_enabled else None
                refresh = self.session.retry and not self.index_job
                signature = (target.id, target.duration)
                held = self.session.remote_hit
                previous = held[1] if held and held[0] == signature else None
                if self.index_job:
                    if cached:
                        local = cached.lrc
                        desc = source = '本地缓存'
                    elif previous:
                        local = previous.lrc
                        desc = source = previous.message
                    else:
                        desc = source = '正在索引本地歌词'
                elif cached and not (refresh and self.online):
                    local = cached.lrc
                    desc = cached.message
                    source = '本地缓存'
                    self.session.retry = False
                elif self.online:
                    if refresh and self.session.invalidate:
                        self.remote.forget(target)
                        self.session.invalidate = False
                    result = self.remote.get(target)
                    local = result.lrc
                    desc = result.message
                    source = desc
                    pending = desc.startswith('正在查询')
                    if not pending:
                        self.session.retry = False
                    if self.cache_enabled and local and not self.session.suppress_cache:
                        self.cache.save(target, result, refresh=refresh)
                    if local and not (cached and result.approximate):
                        self.session.remote_hit = (signature, result)
                    if not cached and previous and pending:
                        local = previous.lrc
                        source = previous.message
                        self.session.note = '正在重新查询'
                    elif cached and (not local or result.approximate):
                        local = cached.lrc
                        source = '本地缓存'
                        self.session.note = '正在重新查询' if pending else '本次没有更好的匹配，沿用原缓存'
                    elif not pending and self.session.note == '正在重新查询':
                        self.session.note = ''
                else:
                    self.session.retry = False
                    desc = source = '本地有多个版本，待区分' if self.lib.ambiguous else '未匹配本地歌词 · 仅显示歌名'
            else:
                desc = source = '未匹配本地歌词 · 仅显示歌名'
            if local:
                desc += f' · {len(local.times)} 行'+(' · 双语' if any(local.translations) else '')
            self.emit('track', (tr, desc))
        else:
            self.session = SongSession()
            self.last_match = None
            self.emit('track', (None, ''))
        offset = self.offset+self.session.delta
        self.engine.update(tr, local, offset, missing=desc)
        self.emit('lyric_snapshot', self.session.summary(tr, local, source, offset, self.engine,
                                                       bool(self.index_job)) if tr else None)
        if self.engine.auth_error:
            self.active = False
            self.connected = False
            self.emit('active', False)
            self.emit('auth_error', None)
        self.emit('blocked', self.engine.blocked)
        self.emit('status', self.engine.status)
        if self.engine.last_preview is not None and self.engine.last_preview is not self.last_image:
            self.last_image = self.engine.last_preview
            self.emit('preview', self.last_image)
    def run(self):
        try:
            while True:
                self.heartbeat = time.monotonic()
                try:
                    op, arg = self.inbox.get(timeout=.3)
                except queue.Empty:
                    op = None
                if op == 'quit':
                    break
                if op:
                    try:
                        self.command(op, arg)
                    except Exception as e:
                        self.emit('status', str(e) or '操作失败')
                if self.active:
                    try:
                        self.poll()
                    except Exception as e:
                        self.emit('lyric_snapshot', None)
                        self.emit('status', f'播放器读取失败：{type(e).__name__}；正在重试，可在高级设置切换手动')
                        time.sleep(.7)
        finally:
            if self.engine:
                self.engine.stop()
            if self.media:
                self.media.close()
            self.emit('closed', None)
