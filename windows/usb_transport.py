"""P8.2 explicit COM + optional RFC1918 fallback, one shared serial port.
No scanning or automatic transmission of credentials to unidentified ports."""
from __future__ import annotations
import json, re, secrets, struct, threading, time, uuid, zlib
from protocol import Device, DeviceError, address, FRAME_BYTES
METRICS = ('cpu', 'ram', 'disk', 'rx', 'tx', 'gateway_ms', 'gateway_loss', 'server_ms', 'server_loss', 'dns')
MAX = 11300
def endpoint(value):
    val = value.strip()
    if '|' in val:
        com, ip = map(str.strip, val.split('|', 1))
        if not re.fullmatch(r'COM[1-9][0-9]{0,3}', com, re.I):
            raise ValueError('格式：COM3 | 192.168.1.20')
        return com.upper()+'|'+address(ip)
    if re.fullmatch(r'COM[1-9][0-9]{0,3}', val, re.I):
        return val.upper()
    return address(val)
def packet(magic, payload):
    if len(payload)>MAX:
        raise ValueError('USB 数据过长')
    return magic+struct.pack('<HI', len(payload), zlib.crc32(payload))+payload
class USBError(OSError):
    pass
def receive(port, nonce, timeout=2.5, clock=time.monotonic):
    deadline = clock()+timeout
    buf = bytearray()
    while clock()<deadline:
        data = port.read(256)
        if data:
            buf.extend(data)
        while True:
            idx = buf.find(b'MR8!')
            if idx<0:
                del buf[:-3]
                break
            if idx:
                del buf[:idx]
            if len(buf)<10:
                break
            n, crc = struct.unpack_from('<HI', buf, 4)
            if not 6 <= n <= 300:
                del buf[0]
                continue
            if len(buf)<10+n:
                break
            payload = bytes(buf[10:10+n])
            del buf[:10+n]
            if zlib.crc32(payload) != crc or payload[:4] != nonce:
                continue
            code = struct.unpack_from('<H', payload, 4)[0]
            if code != 200:
                raise DeviceError(code)
            try:
                return json.loads(payload[6:].decode('utf-8'))
            except ValueError as e:
                raise USBError('USB 响应格式错误') from e
    raise USBError('USB 设备响应超时')
class SerialLink:
    def __init__(self, com, opener=None):
        self.com = com
        self.lock = threading.Lock()
        self.port = None
        self.retry = 0
        self.opener = opener
    def close(self):
        if self.port is not None:
            try:
                self.port.close()
            except Exception:
                pass
            self.port = None
    def exchange(self, op, password, client, data=b''):
        nonce = secrets.token_bytes(4)
        pw = password.encode('ascii')
        frame = packet(b'MD8!', nonce+bytes((op, len(pw)))+client.encode('ascii')+pw+data)
        with self.lock:
            if time.monotonic()<self.retry:
                raise USBError('USB 重连等待中')
            try:
                if self.port is None:
                    if self.opener:
                        self.port = self.opener(self.com)
                    else:
                        import serial
                        self.port = serial.Serial(port=None, baudrate=115200, timeout=.05, write_timeout=2)
                        self.port.dtr = False
                        self.port.rts = False
                        self.port.port = self.com
                        self.port.open()
                    self.port.reset_input_buffer()
                    # Allow boot output and partial frames from previous session to expire.
                    time.sleep(1.05)
                if self.port.write(frame) != len(frame):
                    raise USBError('USB 写入不完整')
                return receive(self.port, nonce)
            except DeviceError:
                raise
            except Exception as e:
                self.close()
                self.retry = time.monotonic()+5
                raise USBError('USB 未连接或响应异常 · '+str(e)) from e
_links = {}
_lock = threading.Lock()
def serial_link(com):
    with _lock:
        if com not in _links:
            _links[com] = SerialLink(com)
        return _links[com]
class DualDevice(Device):
    def __init__(self, value, password):
        value = endpoint(value)
        com, _, ip = value.partition('|')
        super().__init__(ip or '192.168.4.1', password)
        self.link = serial_link(com)
        self.fallback = bool(ip)
        self.transport = 'usb'
    def request(self, method, path, body=None, headers=None):
        headers = headers or {}
        data = b''
        if (method, path) == ('GET', '/api/status'):
            op = 1
        elif (method, path) == ('PUT', '/api/lyrics'):
            mode = headers.get('X-Lyrics-State')
            if mode not in ('playing', 'paused') or len(body or b'') != FRAME_BYTES:
                raise ValueError('歌词数据无效')
            op = 2
            data = bytes((1 if mode == 'playing' else 2,))+body
        elif (method, path) == ('DELETE', '/api/lyrics'):
            op = 3
        elif (method, path) == ('PUT', '/api/lyrics/source'):
            if json.loads(body).get('source') != 'windows':
                raise ValueError('仅支持 Windows 来源')
            op = 4
        elif (method, path) == ('PUT', '/api/page'):
            pages = ('home', 'clock', 'lyrics', 'daily', 'wallpaper', 'work', 'network', 'pc')
            op = 5
            data = bytes((pages.index(json.loads(body)['page']),))
        elif (method, path) == ('POST', '/api/office'):
            obj = json.loads(body)
            if obj.get('op') != 'telemetry':
                raise ValueError('仅支持监控推送')
            op = 6
            data = struct.pack('<10i', *(obj[k] for k in METRICS))
        elif (method, path) == ('PUT', '/api/time'):
            obj = json.loads(body)
            year = obj['year']-2000
            if not 0 <= year <= 99:
                raise ValueError('年份须在 2000–2099')
            op = 7
            data = bytes((year, obj['month'], obj['day'], obj['hour'], obj['minute'], obj['second']))
        else:
            raise ValueError('该功能暂不支持 USB')
        try:
            result = self.link.exchange(op, self._password, self.client, data)
            self.transport = 'usb'
            return result
        except USBError:
            if not self.fallback:
                raise
            result = super().request(method, path, body, headers)
            self.transport = 'wifi'
            return result
def make_device(ip, password):
    val = endpoint(ip)
    return DualDevice(val, password) if val.startswith('COM') else Device(val, password)
