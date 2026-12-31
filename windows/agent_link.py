"""One shared USB link with explicit Wi-Fi fallback and bounded reconnect traffic."""
from __future__ import annotations
import threading, time
from agent_diagnostics import Observations
from protocol import Device, DeviceError, address
from usb_transport import DualDevice, SerialLink, USBError


def ports():
    from serial.tools.list_ports import comports
    return list(comports())

def identity(p):
    if p.vid is None or p.pid is None:
        return None
    serial = str(p.serial_number or '').strip()
    location = str(p.location or '').strip()
    if not serial and not location:
        return None
    return {'vid':p.vid, 'pid':p.pid, 'serial':serial, 'location':location}

def matching(pair, items):
    if not pair:
        return []
    matches = []
    for p in items:
        info = identity(p)
        if not info or (info['vid'], info['pid']) != (pair['vid'], pair['pid']):
            continue
        if pair['serial']:
            if info['serial'] != pair['serial']:
                continue
        elif info['location'] != pair['location']:
            continue
        matches.append(p.device)
    return matches

def resolve(pair, items):
    matches = matching(pair, items)
    return matches[0] if len(matches) == 1 else None


class AgentDevice(Device):
    """Never send to an unpaired COM, never fail over on an application error."""
    def __init__(self, pair, ip, password, list_ports=ports, link_factory=SerialLink,
                 connect=None, clock=time.monotonic):
        super().__init__(address(ip) if ip else '192.168.4.1', password, connect)
        if not pair and not ip:
            raise ValueError('请选择 USB 设备或配置备用 IP')
        self.pair, self.fallback = pair, bool(ip)
        self.list_ports, self.link_factory, self.clock = list_ports, link_factory, clock
        self.link = self.com = self.resolved = None
        self.probe_at = self.usb_errors = 0
        self.next_scan = self.last_ok = self.next_wifi = 0.
        self.wifi_errors = self.switches = 0
        self.transport = 'waiting'
        self.previous = None
        self.usb_issue = self.issue = ''
        self.auth_failed = False
        self.metrics = Observations()
        self.guard = threading.RLock()
        self.wake = threading.Event()

    def close(self):
        with self.guard:
            if self.link:
                self.link.close()
            self.link = self.com = self.resolved = None
            self.next_scan = self.probe_at = self.usb_errors = 0.

    def _scan(self):
        if self.wake.is_set():
            self.wake.clear()
            self.close()
            self.next_wifi = 0.
            self.wifi_errors = 0
        if not self.pair or self.clock() < self.next_scan:
            return
        self.next_scan = self.clock() + 2
        try:
            matches = matching(self.pair, self.list_ports())
            self.resolved = matches[0] if len(matches) == 1 else None
            if not matches:
                self.usb_issue = '未发现已配对的 USB'
            elif not self.resolved:
                self.usb_issue = '多个 USB 匹配，已跳过串口'
            elif self.resolved != self.com:
                self.usb_issue = ''
        except Exception:
            self.resolved = None
            self.usb_issue = '串口列表读取失败'
        if self.resolved != self.com:
            self.probe_at = self.usb_errors = 0
            if self.link:
                self.link.close()
            self.link = self.com = None
            if self.resolved:
                try:
                    self.link = self.link_factory(self.resolved)
                except (OSError, USBError):
                    self.usb_issue = '打开串口失败，等待重试'
                    return
                self.com = self.resolved

    def _success(self, transport, result):
        if self.previous and self.previous != transport:
            self.switches += 1
        self.transport = self.previous = transport
        self.last_ok = self.clock()
        self.metrics.success(transport, self.began, self.last_ok, result, self.status_request)
        self.wifi_errors = self.next_wifi = 0
        self.issue = ''
        if transport == 'usb':
            self.usb_issue = ''
            self.probe_at = self.usb_errors = 0
        return result

    def _request(self, method, path, body, headers):
        self._scan()
        if self.link and self.clock() >= self.probe_at:
            # The P8 op encoding and client ID must be identical on both links.
            usb = object.__new__(DualDevice)
            usb.link, usb.fallback = self.link, False
            usb._password, usb.client = self._password, self.client
            try:
                return self._success('usb', usb.request(method, path, body, headers))
            except USBError as exc:
                # A present but unresponsive COM must not delay every lyric line.
                if self.fallback and '重连等待' not in str(exc):
                    self.usb_errors = min(4, self.usb_errors+1)
                    if self.usb_errors >= 2:
                        self.probe_at = self.clock() + (5, 10, 20)[self.usb_errors-2]
                if not self.probe_at:
                    self.next_scan = 0.
                cause = exc.__cause__
                if isinstance(cause, PermissionError) or 'PermissionError' in str(cause):
                    self.usb_issue = '串口被占用或无权限'
                elif '重连等待' not in str(exc) or not self.usb_issue:
                    self.usb_issue = 'USB 无响应，正在重试'
        if not self.fallback:
            self.issue = self.usb_issue or '等待已配对 USB'
            raise USBError(self.issue)
        if self.clock() < self.next_wifi:
            raise OSError('等待 Wi-Fi 重试')
        try:
            result = super().request(method, path, body, headers)
            if method == 'GET' and path == '/api/status' and (
                    not isinstance(result, dict) or not isinstance(result.get('device'), dict)
                    or not result['device'].get('version')):
                raise ValueError('备用地址未返回 MoeDesk 状态')
            return self._success('wifi', result)
        except DeviceError:
            raise
        except Exception:
            self.probe_at = 0.  # Both paths are down; allow the next USB attempt.
            self.wifi_errors = min(3, self.wifi_errors+1)
            self.next_wifi = self.clock() + (1, 2, 4)[self.wifi_errors-1]
            self.issue = 'Wi-Fi 未响应，请核对备用 IP'
            raise

    def request(self, method, path, body=None, headers=None):
        with self.guard:
            if self.auth_failed:
                raise DeviceError(401)
            self.began = self.clock()
            self.status_request = (method, path) == ('GET', '/api/status')
            try:
                return self._request(method, path, body, headers)
            except DeviceError as e:
                if e.status == 401:
                    self.auth_failed = True
                    self.transport = 'waiting'
                    self.issue = '管理口令错误，已停止重试'
                raise
            except Exception:
                self.metrics.failed(self.began)
                self.transport = 'waiting'
                raise


def verify_pair(port, password, list_ports=ports, link_factory=SerialLink):
    items = list_ports()
    chosen = [p for p in items if p.device == port]
    pair = identity(chosen[0]) if len(chosen) == 1 else None
    if not pair or resolve(pair, items) != port:
        raise ValueError('串口缺少唯一 USB 标识，请重新连接或使用明确的 Wi-Fi IP')
    dev = AgentDevice(pair, '', password, list_ports, link_factory)
    try:
        status = dev.status()
        if not status.get('device', {}).get('version') or status.get('transport') != 'usb':
            raise ValueError('未识别到 MoeDesk USB 协议')
        return pair
    finally:
        dev.close()
