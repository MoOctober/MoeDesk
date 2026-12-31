import pathlib,sys,struct,json,unittest.mock as mock
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/'windows'))
import usb_transport as u
from protocol import Device,DeviceError
assert u.endpoint('com6 | 192.168.1.10')=='COM6|192.168.1.10'
assert u.endpoint('192.168.4.1')=='192.168.4.1'
for bad in ('COM0','COM6|8.8.8.8','COM2|COM1','https://x'):
    try:u.endpoint(bad)
    except ValueError:pass
    else:raise AssertionError(bad)
class Port:
    def __init__(self,raw):self.raw=raw
    def read(self,n):v,self.raw=self.raw[:5],self.raw[5:];return v
nonce=b'1234'
wrong=u.packet(b'MR8!',b'bad!'+struct.pack('<H',200)+b'{}')
corrupt=bytearray(u.packet(b'MR8!',nonce+struct.pack('<H',200)+b'{}'));corrupt[6]^=1
good=u.packet(b'MR8!',nonce+struct.pack('<H',200)+b'{"ok":true}')
assert u.receive(Port(b'boot text'+wrong+corrupt+good),nonce)=={'ok':True}
try:u.receive(Port(u.packet(b'MR8!',nonce+struct.pack('<H',401)+b'{}')),nonce)
except DeviceError as e:assert e.status==401
else:raise AssertionError
d=u.make_device('COM6|192.168.1.10','test-pass')
assert d.link is u.make_device('COM6','test-pass').link
with mock.patch.object(d.link,'exchange',return_value={'ok':True}) as exchange:
    d.send(bytes(11200),'playing')
    op,pw,client,data=exchange.call_args.args
    assert (op,pw,client,len(data),data[0])==(2,'test-pass',d.client,11201,1)
    d.clear();assert exchange.call_args.args[0]==3
    d.page();assert exchange.call_args.args[3]==b'\x02'
    d.select();assert exchange.call_args.args[0]==4
    d.request('PUT','/api/time',json.dumps(dict(year=2028,month=2,day=29,hour=12,minute=34,second=56)).encode());assert exchange.call_args.args[0]==7 and exchange.call_args.args[3]==bytes((28,2,29,12,34,56))
    p={'op':'telemetry',**{k:-1 for k in u.METRICS}}
    d.request('POST','/api/office',json.dumps(p).encode())
    assert exchange.call_args.args[3]==b'\xff'*40
with mock.patch.object(d.link,'exchange',side_effect=u.USBError('unplugged')), mock.patch.object(Device,'request',return_value={'ok':True}) as wifi:
    d.send(bytes(11200),'paused')
    assert d.transport=='wifi' and wifi.call_args.args[3]['X-Lyrics-Client']==d.client
    try:u.make_device('COM6','test-pass').status()
    except u.USBError:pass
    else:raise AssertionError
with mock.patch.object(d.link,'exchange',side_effect=DeviceError(401)), mock.patch.object(Device,'request') as wifi:
    try:d.status()
    except DeviceError as e:assert e.status==401
    else:raise AssertionError
    wifi.assert_not_called()
with mock.patch.object(d.link,'exchange',return_value={'ok':True}):
    d.status();assert d.transport=='usb'
print('P8 Python USB wire, CRC/noise, nonce, shared COM, operation maps, Wi-Fi fallback and no auth bypass passed')
