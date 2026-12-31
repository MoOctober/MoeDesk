"""Offline tests for one-click start, source safety and automatic page switching."""
import sys,tempfile,queue
from pathlib import Path
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'windows'))
import worker
from protocol import DeviceError
from media import Track
from sync import Sync
class FakeDevice:
    instances=[]
    def __init__(self,ip,password):
        self.events=[];self.policy='auto';self.failure=None;self.fail_send=None;self.fail_page=False
        self.instances.append(self)
    def status(self):
        self.events.append('status')
        if self.failure:raise self.failure
        return {'lyrics_policy':self.policy,'lyrics_source':'none'}
    def send(self,bits,mode):
        assert len(bits)==11200
        self.events.append('send')
        if self.fail_send:raise self.fail_send
    def page(self):
        self.events.append('page')
        if self.fail_page:raise OSError('temporary')
    def clear(self):self.events.append('clear')
    def select(self):self.events.append('select')
class FakeMedia:
    track=None
    def poll(self,f):return self.track
    def close(self):pass
worker.Device=FakeDevice;worker.WindowsMedia=FakeMedia
cfg={'ip':'192.168.1.5','password':'test','mode':'auto','filter':'','offset':0,'title':'','artist':'','position':0,'auto_page':True}
def events(w):
    result=[]
    while not w.outbox.empty():result.append(w.outbox.get_nowait())
    return result
with tempfile.TemporaryDirectory() as d:
    (Path(d)/'snow.lrc').write_text('[ti:雪光]\n[ar:MoeDesk]\n[00:00]初雪',encoding='utf-8')
    w=worker.Worker(queue.Queue(),queue.Queue());c=dict(cfg,folder=d)
    w.command('start',c);device=w.engine.device
    # Offline on startup, waits and reconnects automatically.
    device.failure=OSError('offline');w.poll();assert w.active and not w.connected and device.events==['status']
    device.failure=None;device.policy='web';w.next_connect=0;w.poll()
    assert not w.connected and device.events==['status','status']
    assert any(kind=='blocked' and data for kind,data in events(w))
    # Source lock removed externally. No automatic select/claim before first song.
    device.policy='auto';w.next_connect=0;w.poll()
    assert w.connected and device.events==['status','status','status']
    w.media.track=Track('player','雪光','MoeDesk',0,True);w.poll()
    assert w.match and w.engine.owned and device.events[-2:]==['send','page']
    w.media.track=Track('player','NoMatch','MoeDesk',0,True);w.poll()
    assert w.match is None and device.events.count('page')==1 and 'select' not in device.events
    w.media.track=None;w.poll();assert device.events[-1]=='clear'
    w.command('stop',None);assert not w.active
    # Invalid credentials open setup rather than polling indefinitely.
    w.command('start',c);w.engine.device.failure=DeviceError(401);w.poll()
    assert not w.active and any(k=='auth_error' for k,v in events(w))
    # Lease held by another client: no auto page and no forced source switch.
    w.command('start',c);w.engine.device.fail_send=DeviceError(409);w.media.track=Track('player','雪光','MoeDesk',0,True);w.poll()
    assert w.active and w.engine.blocked and 'page' not in w.engine.device.events and 'select' not in w.engine.device.events
    w.engine.device.fail_send=None;w.engine.retry=0;w.poll()
    assert w.engine.device.events[-2:]==['send','page'] and not w.engine.blocked
    w.command('stop',None)
# A failed page request retries on the next accepted heartbeat, not every frame.
t=[0.];device=FakeDevice('192.168.1.5','test');device.fail_page=True
s=Sync(device,clock=lambda:t[0],renderer=lambda *x:(bytes(11200),object()),auto_page=True)
tr=Track('x','snow','artist',0,True)
s.update(tr,None);assert s.page_pending and device.events==['send','page']
t[0]=1;s.update(tr,None);assert device.events==['send','page']
device.fail_page=False;t[0]=6;s.update(tr,None);assert not s.page_pending and device.events==['send','page','send','page']
t[0]=12;s.update(tr,None);assert device.events[-1]=='send' and device.events.count('page')==2
print('Auto Bridge: reconnect, authorization, local match, conflicting source safety, first successful frame auto-page, and one-time page retry OK')
