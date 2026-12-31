"""P4 LAN client. Password is sent only to a numeric RFC1918 address."""
from __future__ import annotations
import http.client, ipaddress, json, uuid
FRAME_BYTES = 11200
NETWORKS = tuple(map(ipaddress.IPv4Network, ['10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16']))
def address(value):
    try:
        ip = ipaddress.IPv4Address(value.strip())
    except (ValueError, AttributeError):
        raise ValueError('请输入设备局域网 IPv4 地址') from None
    if not any(ip in n for n in NETWORKS):
        raise ValueError('仅允许私有局域网 IPv4 地址')
    return str(ip)
class DeviceError(Exception):
    def __init__(self, status):
        self.status = status
        msg = {400:'请求格式无效', 401:'设备管理口令不正确', 409:'歌词由其他来源占用，请在控制台切换来源'}.get(status, f'设备 HTTP {status}')
        super().__init__(msg)
class Device:
    def __init__(self, ip, password, connect=None):
        self.ip = address(ip)
        if not isinstance(password, str) or not 4 <= len(password) <= 32 or any(not 32 <= ord(c) <= 126 for c in password):
            raise ValueError('管理口令需为 4–32 个可打印 ASCII 字符')
        self._password = password
        self.client = uuid.uuid4().hex
        self._connect = connect or (lambda host:http.client.HTTPConnection(host, 80, timeout=3))
    def request(self, method, path, body=None, headers=None):
        h = {'X-MoeDesk-Password':self._password, 'Cache-Control':'no-store'}
        if headers:
            h.update(headers)
        conn = self._connect(self.ip)
        try:
            conn.request(method, path, body=body, headers=h)
            res = conn.getresponse()
            if res.status != 200:
                raise DeviceError(res.status)
            data = res.read(32769)
            if len(data)>32768:
                raise ValueError('设备响应过大')
            return json.loads(data.decode('utf-8')) if data else {}
        finally:
            conn.close()
    def source_headers(self):
        return {'X-Lyrics-Source':'windows', 'X-Lyrics-Client':self.client}
    def send(self, bits, mode):
        if len(bits) != FRAME_BYTES or mode not in ('playing', 'paused'):
            raise ValueError('位图或播放状态不合法')
        return self.request('PUT', '/api/lyrics', bits, {**self.source_headers(), 'X-Lyrics-State':mode, 'Content-Type':'application/octet-stream'})
    def clear(self):
        return self.request('DELETE', '/api/lyrics', headers=self.source_headers())
    def page(self):
        return self.request('PUT', '/api/page', b'{"page":"lyrics"}', {'Content-Type':'application/json'})
    def select(self):
        return self.request('PUT', '/api/lyrics/source', b'{"source":"windows"}', {'Content-Type':'application/json'})
    def status(self):
        return self.request('GET', '/api/status')
    def set_time(self):
        from datetime import datetime
        t = datetime.now()
        body = json.dumps(dict(year=t.year, month=t.month, day=t.day, hour=t.hour, minute=t.minute, second=t.second)).encode()
        return self.request('PUT', '/api/time', body, {'Content-Type':'application/json'})
