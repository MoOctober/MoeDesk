"""Tray-owned lifecycle. Deterministic transitions; no Tk calls from workers."""
import logging, time, uuid
from logging.handlers import RotatingFileHandler
import prefs
import agent_config as config
from agent_service import Job
from protocol import Device

VERSION = 'P11.6'
BUDGET = 9.5
STOP_GRACE = 1.6
LOG = logging.getLogger('moedesk.agent')


def setup_log():
    try:
        prefs.ROOT.mkdir(parents=True, exist_ok=True)
        handler = RotatingFileHandler(prefs.ROOT/'agent-events.log', maxBytes=256*1024,
                                      backupCount=2, encoding='utf8')
        handler.setFormatter(logging.Formatter('%(asctime)s %(message)s'))
        LOG.addHandler(handler)
        LOG.setLevel(logging.INFO)
    except OSError:
        LOG.addHandler(logging.NullHandler())


class Supervisor:
    """Only transition to a replacement after the OS confirms predecessor exit."""
    def __init__(self, data, pw, factory=Job, clock=time.monotonic, publish=config.commit):
        self.factory, self.clock, self.publish = factory, clock, publish
        self.cfg, self.pw = data, pw
        self.job = None
        self.intent = None
        self.next_job = None
        self.status = '等待首次配置'
        self.note = ''
        self.health = {}
        self.deadline = self.stop_at = self.started = self.restart_at = 0.
        self.last_tick = self.clock()
        self.last_report = self.last_tick
        self.client = uuid.uuid4().hex
        self.paused = self.closed = self.auth_lock = False
        self.saved = self.restarts = self.failures = self.switches = 0
        self._last_mode = self._last_live = ''
        self._draft = None
        self._phase = ''
        self._result = None
        self._old_paused = False
        self._finish_ok = False
        self._next_summary = self._next_board = 0.
        self._boot = self._uptime = None
        self._sequence = 0
        self.latest_change = None
        if self.cfg and self.pw:
            self._run()

    @property
    def busy(self):
        return self.intent is not None or self.stop_at != 0 or self.next_job is not None

    @property
    def can_cancel(self):
        return self.intent == 'save'

    @property
    def progress(self):
        if self.can_cancel:
            return f'{self._phase} · {max(0, int(self.deadline-self.clock()+.99))} 秒内返回'
        return self.note

    def _spawn(self, kind, *args):
        assert self.job is None
        self.started = self.last_report = self.clock()
        self._result = None
        try:
            self.job = self.factory(kind, *args)
            if kind == 'run':
                self.awaiting_start = True
                self._sequence = 0
                self.latest_change = None
                self._boot = self._uptime = None
                self._next_board = 0.
            LOG.info('start job=%s', kind)
        except Exception as e:
            LOG.error('spawn-failure job=%s class=%s', kind, type(e).__name__)
            if kind == 'check':
                self._abort('验证进程无法启动，请检查运行环境')
            elif kind == 'finish':
                self._finished('请检查自启项及 Windows 凭据')
            else:
                self._retry()

    def _run(self):
        self.restart_at = 0.
        if self.auth_lock:
            self.status = '口令错误，请重新设置'
        elif self.paused or not self.cfg or not self.pw:
            self.status = '已暂停' if self.paused else '等待首次配置'
        elif not (self.cfg['lyrics'] or self.cfg['monitor']):
            self.status = '同步已禁用'
        else:
            self.status = '正在连接设备'
            self._spawn('run', self.cfg, self.pw, self.client)

    def _retry(self):
        if self.auth_lock:
            self.status = '口令错误，请重新设置'
            return
        self.restarts += 1
        self.failures = min(self.failures+1, 5)
        delay = min(30, 2**self.failures)
        self.status = f'同步任务异常，{delay} 秒后恢复'
        self.restart_at = self.clock()+delay
        LOG.warning('retry delay=%d count=%d', delay, self.restarts)

    def _stop(self, then, urgent=False):
        self.next_job = then
        self.restart_at = 0.
        if not self.job:
            return
        if urgent or self.job.kind != 'run':
            self.job.end()
            self.stop_at = self.clock()+.4
        else:
            self.job.send('stop')
            self.stop_at = self.clock()+STOP_GRACE

    def save(self, data, pw, port=None):
        if self.busy or self.closed:
            return
        try:
            Device(data.get('ip') or '192.168.4.1', pw)
            # Check non-I/O fields before interrupting the current connection.
            config.clean(dict(data, ip=data.get('ip') or ('192.168.4.1' if port else '')))
        except ValueError as e:
            self.note = str(e)
            return
        self._old_paused = self.paused
        self._draft = (dict(data), pw, port)
        self.intent = 'save'
        self.deadline = self.clock()+BUDGET
        self.note = ''
        self._phase = '释放旧连接' if self.job else '准备验证'
        self._stop('check')
        LOG.info('save requested')

    def _abort(self, reason):
        self.note = reason+'。原设置保留。'
        self._draft = None
        self._result = None
        self.paused = self._old_paused
        self.intent = 'cleanup'
        self._stop('cleanup', urgent=True)
        LOG.info('save aborted')

    def cancel(self):
        if self.can_cancel:
            self._abort('已取消保存')

    def pause_or_resume(self):
        if self.busy:
            return
        self.paused = not self.paused
        self.intent = 'toggle'
        self._stop('resume')

    def quit(self):
        if self.closed or self.intent == 'quit':
            return
        self._draft = self._result = None
        self.intent = 'quit'
        self._stop('quit')

    def clear_cache(self):
        if self.job and self.job.kind == 'run' and not self.busy:
            self.job.send('clear')
        elif not self.busy:
            from lyric_cache import LyricCache
            self.note = '歌词缓存已清空' if LyricCache().clear() else '清理失败'

    def _finished(self, warning):
        if self._finish_ok:
            self.note = '设置已保存。'+warning
            self.saved += 1
        elif warning:
            self.note += warning
        self._finish_ok = False
        self.intent = None
        self._run()

    def _advance(self):
        if self.job or not self.next_job:
            return
        action, self.next_job = self.next_job, None
        self.stop_at = 0.
        if action == 'check':
            self._phase = '准备验证连接'
            self._spawn('check', *self._draft)
        elif action == 'cleanup':
            self._finish_ok = False
            self._spawn('finish', None)
        elif action == 'quit':
            self.closed = True
        elif action == 'retry':
            self.intent = None
            self._retry()
        else:
            self.intent = None
            self._run()

    def _accept(self, result):
        cfg, slot = result
        try:
            self.cfg = self.publish(cfg, slot)
        except Exception as e:
            LOG.error('commit failed class=%s', type(e).__name__)
            self._abort('无法写入本机配置，请检查文件权限')
            return
        self.pw = self._draft[1]
        self._draft = None
        self.auth_lock = self.paused = False
        self.failures = 0
        self.intent = 'finish'
        self._finish_ok = True
        self.note = '设置已保存，正在更新自启项…'
        self._spawn('finish', self.cfg['autostart'])
        LOG.info('save committed')

    def lyric_action(self, action, token):
        from lyric_session import ACTIONS
        snapshot = self.health.get('lyric') or {}
        if not token or action not in ACTIONS or snapshot.get('token') != token:
            return False
        if self.auth_lock or self.busy or self.paused or not self.job or self.job.kind != 'run':
            return False
        return self.job.send(('lyric_action', token, action)) is not False

    def reconnect(self):
        if self.auth_lock:
            self.note = '口令错误，请修改后保存'
        elif not self.busy and self.job and self.job.kind == 'run' and not self.paused:
            if self.job.send('wake') is False:
                self.note = '命令队列已满，正在恢复同步进程'
                self._stop('retry', urgent=True)
                return False
            self.note = '已请求重新检查连接'
            return True
        elif not self.busy:
            self.note = '请先启用并恢复同步'
        return False

    def _diagnostics(self, value, now):
        for seq, src, dst, ms, outage, span in value.get('events', ()):
            if seq <= self._sequence:
                continue
            self._sequence = seq
            if src != dst and src != 'waiting':
                self.latest_change = (dst, ms)
                LOG.info('link change to=%s ms=%d span=%d', dst, ms, span)
            if outage is not None:
                LOG.info('link restored mode=%s gap=%d', dst, outage)
        b = value.get('board')
        if not b:
            return
        if self._boot is not None and (self._boot != b['boot'] or b['up']<self._uptime):
            LOG.info('board restart observed')
            self._next_board = 0.
        self._boot, self._uptime = b['boot'], b['up']
        if now >= self._next_board:
            LOG.info('board up=%d free=%d low=%d largest=%d sd=%d io=%d miss=%d wr=%d',
                     b['up'], b['free'], b['low'], b['largest'], b['sd'], b['io'], b['miss'], b['wr'])
            self._next_board = now+300

    def _receive(self, key, value, now):
        if key == 'health':
            self.awaiting_start = False
            if self.note in ('启动超时，正在重新连接', '同步进程无响应，正在恢复', '命令队列已满，正在恢复同步进程'):
                self.note = ''
            self.last_report = now
            self.health = value
            self._diagnostics(value, now)
            self.status = value['text']
            if value['auth']:
                self.auth_lock = True
            if value['mode'] != self._last_mode:
                if value['mode'] in ('usb', 'wifi'):
                    if self._last_live and value['mode'] != self._last_live:
                        self.switches += 1
                    self._last_live = value['mode']
                self._last_mode = value['mode']
                LOG.info('transport=%s', self._last_mode)
            if now >= self._next_summary:
                self._next_summary = now + 300
                LOG.info('heartbeat mode=%s switches=%d restarts=%d auth_locked=%d rss_kib=%d',
                         value['mode'], self.switches, self.restarts, self.auth_lock, value.get('rss_kib', 0))
            if now-self.started > 90:
                self.failures = 0
            if value.get('fault') and not self.auth_lock:
                LOG.warning('stalled worker=%s', value['fault'])
                self._stop('retry')
        elif key == 'phase':
            self._phase = value
        elif key == 'cache':
            self.note = '歌词缓存已清空' if value else '清理失败'
        elif key in ('prepared', 'finished', 'error'):
            self._result = (key, value)
            if key == 'error':
                LOG.warning('job-error stage=%s class=%s', self.job.kind, value[1])

    def _exited(self):
        kind = self.job.kind
        self.job.dispose()
        self.job = None
        self.stop_at = 0.
        self.health = {}
        if self.next_job:
            return
        key, result = self._result or ('', None)
        self._result = None
        if kind == 'check':
            if key == 'prepared' and self.clock() < self.deadline:
                self._accept(result)
            elif key == 'error':
                self._abort(self._phase+'失败，'+result[0])
            else:
                self._abort('验证中断或超时')
        elif kind == 'finish':
            self._finished(result if key == 'finished' else '请检查自启项及 Windows 凭据')
        else:
            self._retry()

    def tick(self):
        now = self.clock()
        resumed = now-self.last_tick > 12
        self.last_tick = now
        if self.can_cancel and now >= self.deadline:
            self._abort(self._phase+'超时，可重新保存')
        if self.job:
            j = self.job
            if not self.next_job:
                if resumed and j.kind == 'run':
                    j.send('wake')
                    self.last_report = now
                    LOG.info('rescan after sleep or scheduling gap')
                for key, value in j.messages():
                    self._receive(key, value, now)
                    if self.next_job:
                        break
            if not j.alive():
                # A final message may arrive between poll() and process exit.
                if not self.next_job:
                    for key, value in j.messages():
                        self._receive(key, value, now)
                        if self.next_job:
                            break
                self._exited()
            elif self.stop_at and now >= self.stop_at:
                LOG.warning('reclaim job=%s', j.kind)
                j.end()
                self.stop_at = now+.5
            elif j.kind == 'finish' and now-self.started > 2.5:
                j.end()
            elif j.kind == 'run' and not self.next_job and now-self.last_report > (10 if self.awaiting_start else 15):
                self.note = '启动超时，正在重新连接' if self.awaiting_start else '同步进程无响应，正在恢复'
                LOG.warning('missing heartbeat')
                self._stop('retry', urgent=True)
        self._advance()
        if self.restart_at and now >= self.restart_at and not self.job and not self.busy:
            self._run()
