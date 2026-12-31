"""Host tests for pair resolution, USB migration, Wi-Fi fallback, auth latch and combined runtime."""
import sys,types,time,queue,threading,tempfile,json
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'windows'))
from agent_link import AgentDevice,resolve,identity,verify_pair
from protocol import DeviceError
from usb_transport import USBError
from agent_runtime import Runtime
import agent_config as conf
P=lambda name,serial='dev-a',location='1-2',vid=0x303a:types.SimpleNamespace(device=name,serial_number=serial,location=location,vid=vid,pid=0x1001)
pair=identity(P('COM3'));assert resolve(pair,[P('COM8')])=='COM8'
assert resolve(pair,[P('COM8'),P('COM9')]) is None
assert resolve(pair,[P('COM3','other')]) is None
assert resolve(pair,[P('COM3','dev-a',vid=1)]) is None
assert resolve(identity(P('COM3','')),[P('COM7','','1-2')])=='COM7'
assert resolve(identity(P('COM3','')),[P('COM7','','1-3')]) is None
opened=[];ports=[P('COM3')];fail=None
class Link:
    def __init__(self,com):self.com=com;opened.append(com)
    def close(self):opened.append('close:'+self.com)
    def exchange(self,op,pw,client,data):
        assert pw=='pass'
        if fail:raise fail
        return {'device':{'version':'test'},'transport':'usb'}
class Resp:
    status=200
    def read(self,n):return b'{"device":{"version":"test"}}'
class Conn:
    def request(self,*a,**kw):opened.append('wifi')
    def getresponse(self):return Resp()
    def close(self):pass
dev=AgentDevice(pair,'192.168.1.10','pass',lambda:ports,Link,lambda x:Conn())
assert dev.status()['transport']=='usb' and opened==['COM3']
ports[:]=[P('COM6')];dev.next_scan=0
assert dev.status()['transport']=='usb' and opened[-2:]==['close:COM3','COM6']
ports[:]=[P('COM3','other')];dev.next_scan=0
dev.status();assert dev.transport=='wifi' and opened[-1]=='wifi' and opened.count('COM3')==1
ports[:]=[P('COM6')];dev.next_scan=0
fail=USBError('offline');dev.status();assert dev.transport=='wifi'
fail=None;dev.next_scan=0;dev.status();assert dev.transport=='usb'
fail=DeviceError(401);before=opened.count('wifi')
try:dev.status();assert False
except DeviceError as e:assert e.status==401
fail=None
try:dev.status();assert False
except DeviceError:pass
assert dev.auth_failed and opened.count('wifi')==before
assert verify_pair('COM6','pass',lambda:ports,Link)==pair
try:verify_pair('COM3','pass',lambda:ports,Link);assert False
except ValueError:pass
cfg=conf.clean({'pair':pair,'ip':'','lyrics':True,'monitor':True,'online':False,'lrclib':True,'password':'never save'})
assert 'password' not in cfg and cfg['lrclib'] is False
assert cfg['gateway']==cfg['server']==cfg['dns']==''
evt=threading.Event()
class FakeWorker(threading.Thread):
    def __init__(self,iq,oq,device_factory):super().__init__();self.iq=iq;self.oq=oq;self.d=device_factory('','')
    def run(self):
        op,a=self.iq.get(timeout=2);assert op=='start' and a['auto_page'] is False
        self.oq.put(('status','sync'));evt.set()
        assert self.iq.get(timeout=5)[0]=='quit'
class FakeDev:
    def __init__(self,*a):self.auth_failed=False;self.transport='usb';self.last_ok=time.monotonic();self.closed=False
    def close(self):self.closed=True
seen=[]
def sender(d,p):seen.append((d,p))
r=Runtime(cfg,'pass',FakeDev,FakeWorker,lambda *a:{'op':'telemetry'},sender,lambda:object())
r.start();assert evt.wait(2)
for _ in range(50):
    if seen:break
    time.sleep(.02)
assert seen and seen[0][0] is r.worker.d is r.device
assert 'USB' in r.drain()
r.stop()
for _ in range(50):
    if r.stopped():break
    time.sleep(.02)
assert r.stopped();r.close();assert r.device.closed
print('PASS: USB unique pairing, COM migration, unmatched rejection, fallback/recovery, auth latch, config whitelist, shared background workers and shutdown')
