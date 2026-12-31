"""Keep playback, the USB heartbeat and slow DNS/ICMP work independent."""
import queue, threading, time
from worker import Worker
from office_bridge import Collector, ping_probe, dns_probe, send
from agent_link import AgentDevice


class NetworkSample:
    """One in-flight sample at most. An expired result must not look current."""
    def __init__(self, cfg, clock=time.monotonic, ping=ping_probe, dns=dns_probe):
        self.cfg, self.clock, self.ping, self.dns = cfg, clock, ping, dns
        self.thread = None
        self.began = 0.
        self.result = (0., {})
        self.enabled = any(cfg[k] for k in ('gateway', 'server', 'dns'))

    def collect(self, stop):
        values = {}
        try:
            for k in ('gateway', 'server'):
                if stop.is_set():
                    return
                if self.cfg[k]:
                    values[k+'_ms'], values[k+'_loss'] = self.ping(self.cfg[k])
            if self.cfg['dns'] and not stop.is_set():
                values['dns'] = self.dns(self.cfg['dns'])
            if not stop.is_set():
                self.result = (self.began, values)
        except Exception:
            self.result = (0., {})

    def read(self, stop):
        data = dict.fromkeys(('gateway_ms', 'gateway_loss', 'server_ms', 'server_loss', 'dns'), -1)
        if not self.enabled:
            return data
        now = self.clock()
        if (not self.thread or not self.thread.is_alive()) and not stop.is_set():
            self.began = now
            self.thread = threading.Thread(target=self.collect, args=(stop,), daemon=True,
                                           name='moedesk-probes')
            self.thread.start()
        observed, values = self.result
        if 0 <= now-observed < 30:
            data.update(values)
        return data


class Runtime:
    def __init__(self, cfg, pw, device_factory=AgentDevice, worker_factory=Worker,
                 sampler=None, sender=send, collector_factory=None):
        self.cfg, self.pw = cfg, pw
        self.inbox, self.outbox = queue.Queue(), queue.Queue()
        self.stop_event = threading.Event()
        self.device = device_factory(cfg['pair'], cfg['ip'], pw)
        self.worker_factory, self.worker, self.office = worker_factory, None, None
        self.sampler, self.sender, self.collector_factory = sampler, sender, collector_factory
        self.network = NetworkSample(cfg)
        self.office_status = '准备采集' if cfg['monitor'] else '未启用'
        self.lyric_status = '准备连接' if cfg['lyrics'] else '未启用'
        self.started = False
        self.office_tick = time.monotonic()
        self.last_sync = 0.
        self.lyric_snapshot = None
        self.lyric_seen = 0.

    def start(self):
        if self.started:
            return
        self.started = True
        if self.cfg['lyrics']:
            self.worker = self.worker_factory(self.inbox, self.outbox, device_factory=lambda *_:self.device)
            self.worker.start()
            args = dict(self.cfg, password=self.pw, mode='auto', title='', artist='',
                        position=0, auto_page=False, agent_mode=True)
            self.inbox.put(('start', args))
        if self.cfg['monitor'] or self.cfg['lyrics']:
            self.office = threading.Thread(target=self.monitor, daemon=True, name='moedesk-monitor')
            self.office.start()

    def monitor(self):
        collector = None
        next_push = next_sample = 0.
        while not self.stop_event.is_set():
            self.office_tick = time.monotonic()
            if self.device.auth_failed:
                break
            pushing = False
            try:
                if self.cfg['monitor'] and self.office_tick >= next_push:
                    if collector is None:
                        if self.collector_factory:
                            collector = self.collector_factory()
                        else:
                            import psutil
                            collector = Collector(psutil)
                    if self.sampler:
                        payload = self.sampler(collector, self.cfg['gateway'], self.cfg['server'], self.cfg['dns'])
                    else:
                        payload = dict(op='telemetry', **collector.performance(),
                                       **self.network.read(self.stop_event))
                    if self.stop_event.is_set():
                        break
                    pushing = True
                    self.sender(self.device, payload)
                    self.last_sync = time.monotonic()
                    self.office_status = '已同步'
                    next_push = self.last_sync + 10
            except Exception:
                if pushing:
                    self.office_status = '等待重试'
                    self.stop_event.wait(2)
                    continue
                # A broken local collector must not suppress the USB heartbeat.
                self.office_status = '采集失败，稍后重试'
                next_push = self.office_tick + 10
            try:
                if self.stop_event.is_set() or self.device.auth_failed:
                    break
                wake = getattr(self.device, 'wake', None)
                if (self.office_tick >= next_sample or (wake and wake.is_set())
                    or self.device.transport == 'waiting' or not self.device.last_ok
                    or self.office_tick - self.device.last_ok >= 3
                    or (self.device.transport == 'wifi' and self.device.pair)):
                    self.device.status()
                    next_sample = time.monotonic() + 60
            except Exception:
                if self.cfg['monitor']:
                    self.office_status = '等待重试'
            self.stop_event.wait(2)

    def drain(self):
        while True:
            try:
                k, v = self.outbox.get_nowait()
            except queue.Empty:
                break
            if k == 'status':
                self.lyric_status = str(v)[:96]
            elif k == 'lyric_snapshot':
                self.lyric_snapshot = v
                self.lyric_seen = time.monotonic()
            elif k == 'auth_error':
                self.lyric_status = '口令错误，请重新设置'
        if self.device.auth_failed:
            return '口令错误 · 请重新设置'
        if not self.cfg['lyrics'] and not self.cfg['monitor']:
            return '同步已禁用'
        tx = self.device.transport.upper() if self.device.last_ok and time.monotonic()-self.device.last_ok<45 else '等待连接'
        if tx == 'WAITING':
            tx = '等待连接'
        state = self.lyric_status
        if (self.lyric_snapshot and not self.lyric_snapshot.get('total')
            and time.monotonic()-self.lyric_seen<8 and state.startswith('同步中')):
            state = '仅歌名'
        return f'{tx} · 歌词 {state} · 监控 {self.office_status}'

    def health(self):
        now = time.monotonic()
        d = self.device
        fault = ''
        if not d.auth_failed:
            if self.worker and (not self.worker.is_alive() or now - self.worker.heartbeat > 60):
                fault = 'lyrics'
            elif self.office and (not self.office.is_alive() or now-self.office_tick > 35):
                fault = 'monitor'
            elif self.network.thread and self.network.thread.is_alive() and now-self.network.began > 90:
                fault = 'probe'
        metrics = getattr(d, 'metrics', None)
        snapshot = metrics.read(now) if metrics else {}
        if d.auth_failed or d.transport == 'waiting':
            snapshot['board'] = None
        status = self.drain()
        lyric = None
        if not d.auth_failed and not fault and now-self.lyric_seen<8:
            lyric = self.lyric_snapshot
        return dict(text=status, mode=d.transport, last_ok=d.last_ok, lyric=lyric,
                    last_sync=self.last_sync, switches=d.switches, fault=fault,
                    issue=d.issue or d.usb_issue, auth=d.auth_failed, **snapshot)

    def stop(self):
        if self.stop_event.is_set():
            return
        self.stop_event.set()
        if self.worker:
            self.inbox.put(('quit', None))

    def stopped(self):
        return not any(t and t.is_alive() for t in (self.worker, self.office))

    def close(self):
        if self.stopped():
            self.device.close()
