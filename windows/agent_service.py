"""Short-lived validation and long-running sync use different spawned processes.

The tray owns the live configuration. A validation job never replaces it.
Each child has private IPC. No credentials in argv, status logs or settings JSON.
"""
import multiprocessing as mp
import os, threading, time, queue
import agent_config as config
from agent_link import AgentDevice, verify_pair
from agent_runtime import Runtime
from protocol import DeviceError
from usb_transport import USBError


def validate(data, pw, port, report):
    d = dict(data)
    if port:
        report('phase', '验证所选 USB 设备')
        d['pair'] = verify_pair(port, pw)
    d = config.clean(d)
    if not port:
        # Re-check an existing pairing too. The old agent simply persisted an
        # edited password if the user selected "keep paired USB".
        report('phase', '验证已配对 USB 或备用连接' if d['pair'] else '验证 Wi-Fi 连接')
        dev = AgentDevice(d['pair'], d['ip'], pw)
        try:
            info = dev.status()
            if not isinstance(info, dict) or not info.get('device', {}).get('version'):
                raise ValueError('没有收到 MoeDesk 版本信息')
            if dev.transport == 'usb' and info.get('transport') != 'usb':
                raise ValueError('USB 设备响应不符')
        finally:
            dev.close()
    report('phase', '校验 Windows 凭据')
    slot = config.prepare(d, pw)
    report('prepared', (d, slot))


def serve(conn, cfg, pw, client):
    r = Runtime(cfg, pw)
    r.device.client = client
    r.start()
    last = time.monotonic()
    next_sample = rss = 0
    while True:
        if conn.poll(.35):
            op = conn.recv()
            if op == 'stop':
                break
            if op == 'clear':
                if r.worker:
                    r.inbox.put(('clear_cache', None))
                else:
                    from lyric_cache import LyricCache
                    conn.send(('cache', LyricCache().clear()))
            if op == 'wake':
                r.device.wake.set()
            if isinstance(op, tuple) and len(op) == 3 and op[0] == 'lyric_action' and r.worker:
                r.inbox.put(('lyric_action', op[1:]))
        now = time.monotonic()
        if now-last > 12:
            # Give the resumed workers a chance to renew their heartbeats.
            r.device.wake.set()
            r.office_tick = now
            if r.worker:
                r.worker.heartbeat = now
        last = now
        if now >= next_sample:
            next_sample = now + 60
            try:
                import psutil
                rss = psutil.Process().memory_info().rss // 1024
            except Exception:
                rss = 0
        conn.send(('health', dict(r.health(), rss_kib=rss)))
    r.stop()
    while not r.stopped():
        time.sleep(.04)
    r.close()


def _watch_parent():
    parent = mp.parent_process()
    if parent is None:
        return
    parent.join()
    # No independent background agent may outlive the tray's single-instance lock.
    os._exit(0)


def child(conn, kind, args):
    threading.Thread(target=_watch_parent, daemon=True).start()
    def report(k, v):
        conn.send((k, v))
    try:
        if kind == 'run':
            serve(conn, *args)
        elif kind == 'check':
            validate(*args, report)
        elif kind == 'finish':
            warning = []
            if args[0] is not None:
                try:
                    config.startup(args[0])
                except Exception:
                    warning.append('启动项未更新，请检查 Windows 策略')
            try:
                config.clean_spare()
            except Exception:
                warning.append('旧凭据未清理')
            report('finished', '。'.join(warning))
        else:
            raise ValueError('未知任务')
    except (EOFError, BrokenPipeError):
        pass
    except Exception as e:
        if isinstance(e, DeviceError):
            msg = str(e)
        elif isinstance(e, USBError):
            if 'PermissionError' in str(e):
                msg = '串口被占用或无权限，请关闭串口监视器后重试'
            else:
                msg = 'USB 无响应，请检查配对、数据线和串口占用'
        elif isinstance(e, OSError):
            msg = '连接或文件读写失败，请核对备用 IP 和本机权限'
        elif isinstance(e, ValueError):
            msg = '设置或设备响应无效，请检查输入和配对'
        else:
            msg = '操作失败，请检查本机凭据与运行环境'
        report('error', (msg, type(e).__name__))
    finally:
        conn.close()


class Job:
    """Owned by the tray. Never wait on blocking join or recycle an old pipe."""
    def __init__(self, kind, *args, target=child):
        ctx = mp.get_context('spawn')
        self.kind = kind
        self.pipe, other = ctx.Pipe()
        self.process = ctx.Process(target=target, args=(other, kind, args), daemon=True,
                                   name='MoeDesk-'+kind)
        try:
            self.process.start()
        except BaseException:
            self.pipe.close()
            raise
        finally:
            other.close()

        # Never let a stalled child block Tk's deadline/cancel callbacks.
        self.commands = queue.Queue(maxsize=16)
        self.closing = threading.Event()
        if kind == 'run':
            threading.Thread(target=self._send_loop, daemon=True, name='MoeDesk-commands').start()

    def _send_loop(self):
        while not self.closing.is_set():
            try:
                op = self.commands.get(timeout=.25)
            except queue.Empty:
                continue
            try:
                self.pipe.send(op)
            except (OSError, ValueError, EOFError):
                return

    def send(self, op):
        if self.closing.is_set():
            return False
        try:
            self.commands.put_nowait(op)
        except queue.Full:
            return False
        return True

    def messages(self):
        try:
            for _ in range(24):
                if not self.pipe.poll():
                    break
                yield self.pipe.recv()
        except (EOFError, OSError, ValueError):
            pass

    def alive(self):
        return self.process.is_alive()

    def end(self):
        if self.alive():
            try:
                self.process.terminate()
            except OSError:
                pass

    def dispose(self):
        self.closing.set()
        self.pipe.close()
        self.process.join(0)
        self.process.close()
